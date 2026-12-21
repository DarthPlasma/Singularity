#include "core/textio.h"
#include "core/i18n.h"
#include "core/ascii.h"
#include <cmath>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "core/units.h"

namespace sing {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && sing::ascii::isSpace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && sing::ascii::isSpace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string unquote(std::string s) {
    s = trim(s);
    if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
        s = s.substr(1, s.size() - 2);
    return trim(s);
}

std::string guessDelimiter(const std::string& line, char decimal) {
    if (line.find('\t') != std::string::npos) return "\t";
    if (line.find(';') != std::string::npos) return ";";
    if (line.find(',') != std::string::npos && decimal == '.') return ",";
    return "space";
}

bool unitOk(const std::string& u) {
    if (u.empty()) return false;
    if (std::all_of(u.begin(), u.end(), [](char c) { return sing::ascii::isDigit(static_cast<unsigned char>(c)) || c == '.'; }))
        return false;
    return parseUnit(u).ok;
}

}  // namespace

std::vector<std::string> splitLine(const std::string& line, const std::string& delimiter) {
    std::vector<std::string> out;
    if (delimiter == "space") {
        std::istringstream is(line);
        std::string t;
        while (is >> t) out.push_back(t);
        return out;
    }
    size_t start = 0;
    for (;;) {
        size_t p = line.find(delimiter, start);
        out.push_back(line.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + delimiter.size();
    }
    return out;
}

bool parseNumber(const std::string& raw, char decimal, double& v) {
    std::string s = unquote(raw);
    if (s.empty()) return false;
    if (decimal == ',') std::replace(s.begin(), s.end(), ',', '.');
    while (!s.empty() && sing::ascii::isSpace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::string low;
    for (char c : s) low += static_cast<char>(sing::ascii::toLower(static_cast<unsigned char>(c)));
    if (low == "nan" || low == "-nan") { v = std::nan(""); return true; }
    if (low == "inf" || low == "+inf" || low == "infinity") { v = HUGE_VAL; return true; }
    if (low == "-inf" || low == "-infinity") { v = -HUGE_VAL; return true; }
    try {
        size_t used = 0;
        v = sing::ascii::toDouble(s, &used);
        return used == s.size();
    } catch (...) {
        return false;
    }
}

void splitNameUnit(const std::string& label, std::string& name, std::string& unit) {
    std::string s = unquote(label);
    name = s;
    unit.clear();
    if (s.empty()) return;
    // "Name (unit)" / "Name [unit]" / "Name {unit}"
    static const std::pair<char, char> kBr[] = {{'(', ')'}, {'[', ']'}, {'{', '}'}};
    for (auto [o, c] : kBr) {
        if (s.back() != c) continue;
        int depth = 0;
        for (size_t i = s.size(); i-- > 0;) {
            if (s[i] == c) ++depth;
            else if (s[i] == o && --depth == 0) {
                std::string u = trim(s.substr(i + 1, s.size() - i - 2));
                std::string n = trim(s.substr(0, i));
                if (!n.empty() && n.back() == '/') n = trim(n.substr(0, n.size() - 1));  // "v/(mV/s)"
                if (!n.empty() && unitOk(u)) {
                    name = n;
                    unit = u;
                    return;
                }
                break;
            }
        }
    }
    // "Ewe/V", "Re(Z)/Ohm"
    size_t sl = s.rfind('/');
    if (sl != std::string::npos && sl > 0 && sl + 1 < s.size()) {
        std::string n = trim(s.substr(0, sl)), u = trim(s.substr(sl + 1));
        if (!n.empty() && unitOk(u)) {
            name = n;
            unit = u;
            return;
        }
    }
    // "freq_Hz", "-Zim_Ohm"
    size_t us = s.rfind('_');
    if (us != std::string::npos && us > 0 && us + 1 < s.size()) {
        std::string n = s.substr(0, us), u = s.substr(us + 1);
        if (unitOk(u)) {
            name = n;
            unit = u;
        }
    }
}

ImportResult parseTable(const std::string& text, const ImportOptions& opt) {
    ImportResult res;
    std::vector<std::string> lines;
    {
        std::istringstream is(text);
        std::string l;
        while (std::getline(is, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
        }
    }
    // UTF-8 BOM
    if (!lines.empty() && lines[0].rfind("\xEF\xBB\xBF", 0) == 0) lines[0] = lines[0].substr(3);
    if (opt.skipRows > 0) lines.erase(lines.begin(), lines.begin() + std::min<size_t>(lines.size(), opt.skipRows));

    std::vector<std::vector<double>> rows;
    std::string lastHeader, headerDelim;
    for (const std::string& raw : lines) {
        std::string line = trim(raw);
        if (line.empty()) continue;
        if (line[0] == '#' || line[0] == '%' || line[0] == '!') {
            res.header.push_back(line);
            if (rows.empty()) lastHeader = trim(line.substr(1));
            continue;
        }
        std::string delim = opt.delimiter == "auto" ? guessDelimiter(line, opt.decimal) : opt.delimiter;
        std::vector<std::string> parts;
        for (const std::string& p : splitLine(line, delim)) {
            std::string t = trim(p);
            if (!t.empty()) parts.push_back(t);
        }
        std::vector<double> row;
        bool ok = !parts.empty();
        for (const std::string& p : parts) {
            double v;
            if (!parseNumber(p, opt.decimal, v)) { ok = false; break; }
            row.push_back(v);
        }
        if (ok) {
            rows.push_back(std::move(row));
            if (headerDelim.empty()) headerDelim = delim;
        } else if (rows.empty()) {
            res.header.push_back(line);
            lastHeader = line;
        }
    }
    if (rows.empty()) {
        res.error = loc("Nessuna riga numerica trovata nel file");
        return res;
    }
    std::map<size_t, int> counts;
    for (const auto& r : rows) counts[r.size()]++;
    size_t ncol = std::max_element(counts.begin(), counts.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;

    res.columns.resize(ncol);
    for (const auto& r : rows) {
        if (r.size() != ncol) { ++res.skippedRows; continue; }
        for (size_t k = 0; k < ncol; ++k) res.columns[k].data.push_back(r[k]);
    }
    // names and units from the last header line
    if (!lastHeader.empty()) {
        std::string d = opt.delimiter == "auto" ? (headerDelim.empty() ? guessDelimiter(lastHeader, opt.decimal) : headerDelim)
                                               : opt.delimiter;
        std::vector<std::string> names;
        for (const std::string& p : splitLine(lastHeader, d)) {
            std::string t = trim(p);
            if (!t.empty() || d != "space") names.push_back(t);
        }
        if (names.size() != ncol && d != "space") {  // header written with spaces
            names.clear();
            for (const std::string& p : splitLine(lastHeader, "space")) names.push_back(p);
        }
        if (names.size() == ncol)
            for (size_t k = 0; k < ncol; ++k) splitNameUnit(names[k], res.columns[k].longName, res.columns[k].unit);
    }
    res.ok = true;
    return res;
}

ImportResult readTable(const std::string& path, const ImportOptions& opt) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        ImportResult r;
        r.error = loc("Impossibile aprire il file ") + path;
        return r;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    return parseTable(ss.str(), opt);
}

}  // namespace sing
