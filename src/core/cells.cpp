#include "core/cells.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/i18n.h"
#include "core/units.h"

namespace sing {

namespace {

std::string number(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.10g", v);
    std::string s = b;
    std::replace(s.begin(), s.end(), ',', '.');  // whatever the locale
    return s;
}

// "2026-12-23 10:30:00" from the days of a spreadsheet
std::string isoDate(double days, bool from1904) {
    if (from1904) days += 1462;
    const long long secs = std::llround((days - 25569) * 86400);
    long long d = secs / 86400, s = secs % 86400;
    if (s < 0) s += 86400, --d;
    d += 719468;
    const long long era = (d >= 0 ? d : d - 146096) / 146097, doe = d - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;
    char b[96];
    std::snprintf(b, sizeof b, "%04lld-%02lld-%02lld %02lld:%02lld:%02lld", yoe + era * 400 + (month <= 2), month, day, s / 3600, s / 60 % 60, s % 60);
    return b;
}

// "(mA)" -> "mA"; false if it is not a unit. "-": no unit, and it is said.
bool asUnit(std::string s, std::string& unit) {
    if (s.size() > 2 && ((s.front() == '(' && s.back() == ')') || (s.front() == '[' && s.back() == ']'))) s = s.substr(1, s.size() - 2);
    unit.clear();
    if (s == "-" || s == "–" || s == "—") return true;
    if (std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || c == '.' || c == ','; })) return false;
    unit = s;
    return parseUnit(s).ok;
}

}  // namespace

bool seemsDecimalComma(const CellTable& t) {
    return std::any_of(t.strings.begin(), t.strings.end(), [](const std::string& s) {
        double v;
        return std::count(s.begin(), s.end(), ',') == 1 && !parseNumber(s, '.', v) && parseNumber(s, ',', v);
    });
}

ImportResult tableFromCells(const CellTable& t, char decimal, int skipRows) {
    ImportResult res;
    // numbers written as text are numbers
    std::vector<double> value(t.strings.size(), 0);
    std::vector<char> numeric(t.strings.size(), 0);
    for (size_t i = 0; i < t.strings.size(); ++i) numeric[i] = parseNumber(t.strings[i], decimal, value[i]);
    const size_t start = static_cast<size_t>(std::max(0, skipRows)), end = t.rows.size();
    static const Cell none;
    auto cell = [&](size_t r, size_t c) -> const Cell& { return c < t.rows[r].size() ? t.rows[r][c] : none; };
    auto isNumber = [&](const Cell& c) { return c.kind == Cell::Kind::Number || (c.kind == Cell::Kind::Text && numeric[static_cast<size_t>(c.text)]); };
    auto isText = [&](const Cell& c) { return c.kind == Cell::Kind::Text && !numeric[static_cast<size_t>(c.text)]; };
    auto valueOf = [&](const Cell& c) { return c.kind == Cell::Kind::Number ? c.number : value[static_cast<size_t>(c.text)]; };
    auto textOf = [&](const Cell& c) {
        return c.kind == Cell::Kind::Text ? t.strings[static_cast<size_t>(c.text)] : c.kind == Cell::Kind::Number && std::isfinite(c.number) ? number(c.number) : std::string();
    };
    auto count = [&](size_t r) { return static_cast<size_t>(std::count_if(t.rows[r].begin(), t.rows[r].end(), isNumber)); };
    auto blank = [&](size_t r) { return std::all_of(t.rows[r].begin(), t.rows[r].end(), [](const Cell& c) { return c.kind == Cell::Kind::Empty; }); };

    // the first row as full as most of them, then up over those with gaps
    std::map<size_t, size_t> counts;
    for (size_t r = start; r < end; ++r)
        if (const size_t n = count(r)) ++counts[n];
    if (counts.empty()) {
        res.error = loc("Nessuna riga numerica trovata nel foglio");
        return res;
    }
    size_t usual = 0, times = 0;
    for (const auto& [n, k] : counts)
        if (k >= times) usual = n, times = k;
    size_t first = start;
    while (count(first) < usual) ++first;
    while (first > start) {
        const auto& above = t.rows[first - 1];
        bool same = count(first - 1) > 0;
        for (size_t c = 0; c < above.size() && same; ++c)
            if ((isNumber(above[c]) && isText(cell(first, c))) || (isText(above[c]) && !isText(cell(first, c)))) same = false;
        if (!same) break;
        --first;
    }

    struct Found {
        size_t at;
        bool text, date;
    };
    std::vector<Found> cols;
    size_t width = 0;
    for (size_t r = first; r < end; ++r) width = std::max(width, t.rows[r].size());
    std::vector<size_t> numbers(width, 0), words(width, 0), dates(width, 0);
    for (size_t r = first; r < end; ++r)
        for (size_t c = 0; c < t.rows[r].size(); ++c) {
            const Cell& x = t.rows[r][c];
            numbers[c] += isNumber(x);
            words[c] += isText(x);
            dates[c] += x.kind == Cell::Kind::Number && x.date;
        }
    for (size_t c = 0; c < width; ++c)
        if (numbers[c] + words[c]) cols.push_back({c, words[c] > numbers[c], 2 * dates[c] > numbers[c]});
    res.columns.resize(cols.size());
    for (size_t r = first; r < end; ++r) {
        if (blank(r)) continue;
        if (std::none_of(cols.begin(), cols.end(), [&](const Found& f) { return !f.text && isNumber(cell(r, f.at)); })) {
            ++res.skippedRows;  // words only: a title or a note
            continue;
        }
        for (size_t k = 0; k < cols.size(); ++k) {
            const Cell& x = cell(r, cols[k].at);
            res.columns[k].data.push_back(!cols[k].text && isNumber(x) ? valueOf(x) : std::nan(""));
            if (cols[k].text) res.columns[k].text.push_back(textOf(x));
        }
    }

    // ---- names and units, above
    std::vector<size_t> heads;  // the nearest first
    for (size_t r = first; r-- > start;) {
        if (blank(r)) continue;
        std::string line;
        for (const Cell& x : t.rows[r])
            if (x.kind != Cell::Kind::Empty) line += (line.empty() ? "" : "\t") + textOf(x);
        res.header.insert(res.header.begin(), line);
        if (heads.size() < 3) heads.push_back(r);
    }
    auto named = [&](size_t r) {
        size_t n = 0;
        for (const Found& f : cols) n += isText(cell(r, f.at));
        return n;
    };
    size_t names = heads.size(), units = heads.size();
    for (size_t k = 0; k + 1 < heads.size() && units == heads.size(); ++k) {
        bool all = named(heads[k]) > 0;
        for (const Found& f : cols) {
            std::string u;
            const Cell& x = cell(heads[k], f.at);
            if (x.kind != Cell::Kind::Empty && (!isText(x) || !asUnit(textOf(x), u))) all = false;
        }
        if (all && 2 * named(heads[k + 1]) >= named(heads[k])) units = k, names = k + 1;
    }
    if (names == heads.size() && !heads.empty() && named(heads[0]) > 0) names = 0;
    for (size_t k = 0; k < cols.size(); ++k) {
        ImportedColumn& c = res.columns[k];
        if (names < heads.size()) {
            const std::string label = textOf(cell(heads[names], cols[k].at));
            if (units < heads.size()) {
                c.longName = label;
                asUnit(textOf(cell(heads[units], cols[k].at)), c.unit);
            } else {
                splitNameUnit(label, c.longName, c.unit);
            }
        }
        if (cols[k].text || !cols[k].date) continue;
        // times of the day and durations as they are, dates from the first one
        double from = std::nan("");
        bool duration = true;
        for (double v : c.data) {
            if (!std::isfinite(v)) continue;
            if (std::isnan(from)) from = v;
            duration = duration && std::fabs(v) < 366;
        }
        if (duration) from = 0;
        else c.note = isoDate(from, t.from1904);
        // a date of today has less than a thousandth of a second to spare
        const double grain = duration ? 1e6 : 1e3;
        for (double& v : c.data) v = std::round((v - from) * 86400 * grain) / grain;
        c.unit = "s";
    }
    res.ok = true;
    return res;
}

}  // namespace sing
