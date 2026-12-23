#include "core/tables.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>

#include "core/expr.h"
#include "core/i18n.h"
#include "stats/stats.h"

namespace sing {

namespace {

[[noreturn]] void refuse(const std::string& why) { throw std::invalid_argument(why); }

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool isEmptyAt(const Column& c, size_t row) {
    if (c.kind == ColumnKind::Text) return trimmed(c.textAt(row)).empty();
    return isEmptyCell(c.value(row));
}

// Words with the numbers in them in order: "C2" before "C10".
bool before(const std::string& x, const std::string& y) {
    const std::string a = folded(x), b = folded(y);
    auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            size_t p = i, q = j;
            while (p < a.size() && digit(a[p])) ++p;
            while (q < b.size() && digit(b[q])) ++q;
            while (i + 1 < p && a[i] == '0') ++i;
            while (j + 1 < q && b[j] == '0') ++j;
            if (p - i != q - j) return p - i < q - j;
            if (const int k = a.compare(i, p - i, b, j, q - j); k != 0) return k < 0;
            i = p;
            j = q;
        } else {
            if (a[i] != b[j]) return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[j]);
            ++i;
            ++j;
        }
    }
    if (a.size() - i != b.size() - j) return a.size() - i < b.size() - j;
    return x < y;
}

std::string cellText(const Column& c, size_t row, char decimal) {
    if (c.kind == ColumnKind::Text) return c.textAt(row);
    std::string t = c.numberText(row, true);
    if (decimal != '.') std::replace(t.begin(), t.end(), '.', decimal);
    return t;
}

bool asNumber(std::string t, char decimal, double& v) {
    t = trimmed(t);
    if (decimal != '.') std::replace(t.begin(), t.end(), decimal, '.');
    Column probe;
    if (t.empty() || !probe.setNumberText(0, t)) return false;
    v = probe.value(0);
    return std::isfinite(v);
}

std::string shown(double v) {
    Column c;
    c.setValue(0, v);
    return c.numberText(0, false);
}

}  // namespace

std::string folded(const std::string& s) {
    std::string t = s;
    for (size_t i = 0; i < t.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(t[i]);
        if (c >= 'A' && c <= 'Z') t[i] = static_cast<char>(c + 32);
        if (i + 1 >= t.size()) continue;
        const unsigned char d = static_cast<unsigned char>(t[i + 1]);
        if (c == 0xC3 && d >= 0x80 && d <= 0x9E && d != 0x97) t[i + 1] = static_cast<char>(d + 0x20);  // À..Þ
        if (c == 0xCE && d >= 0x91 && d <= 0x9F) t[i + 1] = static_cast<char>(d + 0x20);               // Α..Ο
        if (c == 0xCE && d >= 0xA0 && d <= 0xA9 && d != 0xA2) {                                         // Π..Ω
            t[i] = static_cast<char>(0xCF);
            t[i + 1] = static_cast<char>(d - 0x20);
        }
        if (c >= 0xC2) ++i;
    }
    return t;
}

bool sameNumber(double a, double b) { return a == b || std::fabs(a - b) <= 1e-9 * std::max(std::fabs(a), std::fabs(b)); }

// ================================================================= filters

bool passes(const Column& c, size_t row) {
    if (!c.filter) return true;
    const Filter& f = *c.filter;
    const bool empty = isEmptyAt(c, row);
    if (f.op == Filter::Empty) return empty;
    if (f.op == Filter::NotEmpty) return !empty;
    if (empty) return false;
    if (c.kind == ColumnKind::Text) {
        if (Filter::forNumbers(f.op)) return true;  // it was a column of numbers
        const std::string t = folded(trimmed(c.textAt(row)));
        auto is = [&](const std::string& s) { return t == folded(trimmed(s)); };
        if (f.op == Filter::OneOf) return std::any_of(f.texts.begin(), f.texts.end(), is);
        const std::string s = f.texts.empty() ? std::string() : folded(trimmed(f.texts[0]));
        switch (f.op) {
            case Filter::Equal: return t == s;
            case Filter::NotEqual: return t != s;
            case Filter::Contains: return t.find(s) != std::string::npos;
            case Filter::NotContains: return t.find(s) == std::string::npos;
            default: return t.compare(0, s.size(), s) == 0;
        }
    }
    if (Filter::forText(f.op)) return true;
    const double v = c.value(row);
    if (std::isnan(v)) return false;
    switch (f.op) {
        case Filter::Equal: return sameNumber(v, f.a);
        case Filter::NotEqual: return !sameNumber(v, f.a);
        case Filter::Greater: return v > f.a;
        case Filter::GreaterEqual: return v >= f.a;
        case Filter::Less: return v < f.a;
        case Filter::LessEqual: return v <= f.a;
        case Filter::Between: return v >= std::min(f.a, f.b) && v <= std::max(f.a, f.b);
        case Filter::Outside: return v < std::min(f.a, f.b) || v > std::max(f.a, f.b);
        default: return std::any_of(f.numbers.begin(), f.numbers.end(), [v](double x) { return sameNumber(x, v); });
    }
}

std::string filterText(const Column& c) {
    if (!c.filter) return {};
    const Filter& f = *c.filter;
    const bool text = c.kind == ColumnKind::Text;
    const UnitParse u = c.parsedUnit();
    const std::string unit = text || c.unit.empty() ? std::string() : " " + (u.ok ? u.unit.pretty() : c.unit);
    const std::string a = text ? (f.texts.empty() ? std::string() : f.texts[0]) : shown(f.a) + unit;
    switch (f.op) {
        case Filter::Equal: return "= " + a;
        case Filter::NotEqual: return "≠ " + a;
        case Filter::Greater: return "> " + a;
        case Filter::GreaterEqual: return "≥ " + a;
        case Filter::Less: return "< " + a;
        case Filter::LessEqual: return "≤ " + a;
        case Filter::Between: return loc("tra ") + shown(std::min(f.a, f.b)) + loc(" e ") + shown(std::max(f.a, f.b)) + unit;
        case Filter::Outside: return loc("fuori da ") + shown(std::min(f.a, f.b)) + " … " + shown(std::max(f.a, f.b)) + unit;
        case Filter::Empty: return loc("vuota");
        case Filter::NotEmpty: return loc("non vuota");
        case Filter::Contains: return loc("contiene ") + a;
        case Filter::NotContains: return loc("non contiene ") + a;
        case Filter::StartsWith: return loc("inizia con ") + a;
        case Filter::OneOf: break;
    }
    std::string t;
    const size_t n = text ? f.texts.size() : f.numbers.size();
    for (size_t i = 0; i < std::min<size_t>(n, 6); ++i) t += (i ? ", " : "") + (text ? f.texts[i] : shown(f.numbers[i]));
    return t + (n > 6 ? ", …" : "") + unit;
}

std::vector<size_t> distinctRows(const Column& c, size_t rows) {
    std::vector<size_t> r;
    for (size_t i = 0; i < std::min(rows, c.size()); ++i)
        if (!isEmptyAt(c, i) && (c.kind == ColumnKind::Text || !std::isnan(c.value(i)))) r.push_back(i);
    const bool text = c.kind == ColumnKind::Text;
    std::stable_sort(r.begin(), r.end(), [&](size_t a, size_t b) { return text ? before(trimmed(c.textAt(a)), trimmed(c.textAt(b))) : c.value(a) < c.value(b); });
    r.erase(std::unique(r.begin(), r.end(), [&](size_t a, size_t b) { return text ? trimmed(c.textAt(a)) == trimmed(c.textAt(b)) : sameNumber(c.value(a), c.value(b)); }), r.end());
    return r;
}

// ======================================================== find and replace

bool matches(const Column& c, size_t row, const Search& s) {
    if (s.what.empty()) return s.whole && isEmptyAt(c, row);
    if (isEmptyAt(c, row)) return false;
    double wanted;
    if (s.whole && c.kind == ColumnKind::Number && asNumber(s.what, s.decimal, wanted)) return sameNumber(c.value(row), wanted);
    std::string t = cellText(c, row, s.decimal), w = s.what;
    if (!s.matchCase) t = folded(t), w = folded(w);
    return s.whole ? trimmed(t) == trimmed(w) : t.find(w) != std::string::npos;
}

bool replaceIn(Column& c, size_t row, const Search& s, const std::string& with) {
    if (!c.formula.empty() || !matches(c, row, s)) return false;
    std::string now = with;
    if (!s.whole) {
        const std::string t = cellText(c, row, s.decimal), in = s.matchCase ? t : folded(t), w = s.matchCase ? s.what : folded(s.what);
        now.clear();
        size_t from = 0;
        for (size_t k; (k = in.find(w, from)) != std::string::npos; from = k + w.size()) now += t.substr(from, k - from) + with;
        now += t.substr(from);
    }
    if (c.kind == ColumnKind::Text) {
        c.setText(row, now);
        return true;
    }
    now = trimmed(now);
    if (now.empty()) {
        c.clearCell(row);
        return true;
    }
    if (s.decimal != '.') std::replace(now.begin(), now.end(), s.decimal, '.');
    Column probe;  // the cell stays as it was if this is not a number
    if (!probe.setNumberText(0, now)) return false;
    return c.setNumberText(row, now);
}

// ================================================================== tables

Column gathered(const Column& c, const std::vector<long>& rows) {
    Column d;
    d.name = c.name;
    d.longName = c.longName;
    d.unit = c.unit;
    d.unitAuto = false;
    d.comment = c.comment;
    d.role = c.role;
    d.kind = c.kind;
    d.type = c.type;
    d.bits = c.bits;
    if (c.reference) {
        d.reference = c.reference;
        d.reference->original.assign(rows.size(), Quad(kNaN));
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i] < 0) continue;
        const size_t r = static_cast<size_t>(rows[i]);
        if (c.kind == ColumnKind::Text) {
            d.setText(i, c.textAt(r));
            continue;
        }
        if (r < c.data.size()) d.copyCell(i, c, r);
        if (c.isMasked(r)) d.masked.insert(i);
        if (c.reference && r < c.reference->original.size()) d.reference->original[i] = c.reference->original[r];
    }
    if (c.kind == ColumnKind::Text) d.text.resize(rows.size());
    else d.data.resize(rows.size(), kNaN);
    if (d.wide()) d.lo.resize(rows.size(), 0.0);
    return d;
}

static void add(Worksheet& w, Column c) {
    c.name = w.nextColumnName();
    w.columns.push_back(std::move(c));
}

static bool isOutRow(const Worksheet& w, size_t r) { return !w.columns.empty() && w.columns[0].isFiltered(r); }

void copyVisible(const Worksheet& from, Worksheet& to) {
    std::vector<long> rows;
    for (size_t r = 0; r < from.rowCount(); ++r)
        if (!isOutRow(from, r)) rows.push_back(static_cast<long>(r));
    for (const Column& c : from.columns) add(to, gathered(c, rows));
}

void join(const Worksheet& a, int keyA, const Worksheet& b, int keyB, const Join& how, Worksheet& out) {
    const Column &ka = a.columns.at(static_cast<size_t>(keyA)), &kb = b.columns.at(static_cast<size_t>(keyB));
    if (ka.kind != kb.kind) refuse(loc("Una delle due colonne in comune contiene parole e l'altra numeri"));
    const bool text = ka.kind == ColumnKind::Text;
    const UnitParse ua = ka.parsedUnit(), ub = kb.parsedUnit();
    bool convert = false;
    if (!text) {
        const bool same = ua.ok && ub.ok ? ua.unit.isPlain() == ub.unit.isPlain() && ua.unit.compatible(ub.unit) : ka.unit == kb.unit;
        if (!same)
            refuse(loc("Le colonne in comune hanno unità non compatibili: ") + (ka.unit.empty() ? loc("nessuna") : ka.unit) + ", " + (kb.unit.empty() ? loc("nessuna") : kb.unit));
        convert = ua.ok && ub.ok;
        if (ka.reference && kb.reference && ka.reference->shown.name != kb.reference->shown.name)
            refuse(loc("I potenziali in comune sono contro elettrodi diversi: ") + ka.reference->shown.name + ", " + kb.reference->shown.name);
    }
    auto numberB = [&](size_t r) { return convert ? convertValue(kb.value(r), ub.unit, ua.unit) : kb.value(r); };

    std::vector<size_t> rb;  // of b, sorted by key
    for (size_t r = 0; r < kb.size(); ++r)
        if (!isEmptyAt(kb, r) && !isOutRow(b, r) && (text || std::isfinite(kb.value(r)))) rb.push_back(r);
    std::map<std::string, std::vector<size_t>> words;
    std::vector<double> keys;
    if (text) {
        for (size_t r : rb) words[trimmed(kb.textAt(r))].push_back(r);
    } else {
        std::vector<double> v(kb.size(), kNaN);
        for (size_t r : rb) v[r] = numberB(r);
        std::stable_sort(rb.begin(), rb.end(), [&](size_t x, size_t y) { return v[x] < v[y]; });
        for (size_t r : rb) keys.push_back(v[r]);
    }

    std::vector<long> left, right;
    std::vector<bool> used(kb.size(), false);
    auto pair = [&](long x, long y) {
        left.push_back(x);
        right.push_back(y);
        if (y >= 0) used[static_cast<size_t>(y)] = true;
        if (left.size() > 2000000) refuse(loc("Il risultato supera due milioni di righe: la colonna in comune ha troppi valori ripetuti"));
    };
    const size_t rowsA = a.rowCount();
    for (size_t r = 0; r < rowsA; ++r) {
        if (isOutRow(a, r)) continue;
        bool any = false;
        if (!isEmptyAt(ka, r)) {
            if (text) {
                if (const auto it = words.find(trimmed(ka.textAt(r))); it != words.end())
                    for (size_t y : it->second) pair(static_cast<long>(r), static_cast<long>(y)), any = true;
            } else if (const double k = ka.value(r); std::isfinite(k)) {
                const double reach = std::max(how.tolerance, 1e-9 * std::fabs(k));
                size_t i = static_cast<size_t>(std::lower_bound(keys.begin(), keys.end(), k - reach) - keys.begin());
                if (how.tolerance > 0) {
                    size_t best = keys.size();
                    for (; i < keys.size() && keys[i] <= k + reach; ++i)
                        if (best == keys.size() || std::fabs(keys[i] - k) < std::fabs(keys[best] - k)) best = i;
                    if (best < keys.size()) pair(static_cast<long>(r), static_cast<long>(rb[best])), any = true;
                } else {
                    for (; i < keys.size() && keys[i] <= k + reach; ++i) pair(static_cast<long>(r), static_cast<long>(rb[i])), any = true;
                }
            }
        }
        if (!any && how.keep != Join::Common) pair(static_cast<long>(r), -1);
    }
    if (how.keep == Join::All)
        for (size_t r = 0; r < b.rowCount(); ++r)
            if (!isOutRow(b, r) && !(r < used.size() && used[r])) pair(-1, static_cast<long>(r));
    if (left.empty()) refuse(loc("Nessuna riga in comune fra i due fogli"));

    Column key = gathered(ka, left);
    for (size_t i = 0; i < left.size(); ++i) {
        if (left[i] >= 0) continue;
        const size_t r = static_cast<size_t>(right[i]);
        if (text) key.setText(i, kb.textAt(r));
        else if (std::isfinite(kb.value(r))) key.setValue(i, numberB(r));
    }
    const size_t first = out.columns.size();
    add(out, std::move(key));
    for (int c : how.left)
        if (c != keyA) add(out, gathered(a.columns.at(static_cast<size_t>(c)), left));
    const size_t half = out.columns.size();
    for (int c : how.right)
        if (c != keyB) add(out, gathered(b.columns.at(static_cast<size_t>(c)), right));
    // two columns with the same name: the sheet they come from tells them apart
    const std::vector<Column> all(out.columns.begin(), out.columns.end());
    for (size_t i = first + 1; i < all.size(); ++i)
        for (size_t j = first; j < all.size(); ++j)
            if (i != j && !all[i].longName.empty() && all[i].longName == all[j].longName && (i < half) != (j < half))
                out.columns[i].longName = all[i].longName + " (" + (i < half ? a.name : b.name) + ")";
}

namespace {

// For each row the number of its group (-1 none), and a row of each group.
std::vector<int> groupsOf(const Worksheet& w, int column, std::vector<size_t>& of) {
    const Column& c = w.columns.at(static_cast<size_t>(column));
    const size_t n = w.rowCount();
    std::vector<int> g(n, -1);
    of = distinctRows(c, n);
    if (c.kind == ColumnKind::Text) {
        std::map<std::string, int> k;
        for (size_t i = 0; i < of.size(); ++i) k[trimmed(c.textAt(of[i]))] = static_cast<int>(i);
        for (size_t r = 0; r < n; ++r)
            if (const auto it = k.find(trimmed(c.textAt(r))); it != k.end()) g[r] = it->second;
        return g;
    }
    std::vector<double> v;
    for (size_t r : of) v.push_back(c.value(r));
    for (size_t r = 0; r < n; ++r) {
        const double x = c.value(r);
        if (std::isnan(x) || v.empty()) continue;
        size_t i = static_cast<size_t>(std::upper_bound(v.begin(), v.end(), x) - v.begin());
        i = i ? i - 1 : 0;
        if (i + 1 < v.size() && !sameNumber(v[i], x)) ++i;
        g[r] = static_cast<int>(i);
    }
    return g;
}

double statOf(Stat s, const std::vector<double>& v) {
    if (s == Stat::Count) return static_cast<double>(v.size());
    if (v.empty() || ((s == Stat::Sd || s == Stat::Sem) && v.size() < 2)) return kNaN;
    const stats::Descriptive d = stats::describe(v);
    switch (s) {
        case Stat::Sum: return d.sum;
        case Stat::Mean: return d.mean;
        case Stat::Sd: return d.sd;
        case Stat::Sem: return d.sem;
        case Stat::Min: return d.min;
        case Stat::Max: return d.max;
        default: return d.median;
    }
}

std::string statName(Stat s) {
    switch (s) {
        case Stat::Count: return "n";
        case Stat::Sum: return loc("somma");
        case Stat::Mean: return loc("media");
        case Stat::Sd: return loc("dev. standard");
        case Stat::Sem: return loc("errore standard");
        case Stat::Min: return loc("minimo");
        case Stat::Max: return loc("massimo");
        default: return loc("mediana");
    }
}

}  // namespace

size_t pivot(const Worksheet& w, const Pivot& how, Worksheet& out) {
    if (how.rows.empty() || how.rows.size() > 2) refuse(loc("Scegli una o due colonne per le righe"));
    if (how.stats.empty()) refuse(loc("Scegli almeno un calcolo"));
    if (how.values.empty() && (how.stats.size() != 1 || how.stats[0] != Stat::Count)) refuse(loc("Scegli almeno una colonna di valori"));
    for (int v : how.values)
        if (w.columns.at(static_cast<size_t>(v)).kind != ColumnKind::Number && (how.stats.size() != 1 || how.stats[0] != Stat::Count))
            refuse(loc("Una colonna di parole si può solo contare: ") + w.columns[static_cast<size_t>(v)].displayName());
    const size_t n = w.rowCount();
    std::vector<std::vector<int>> g;
    std::vector<std::vector<size_t>> of;
    std::vector<int> by = how.rows;
    if (how.column >= 0) by.push_back(how.column);
    for (int c : by) {
        of.emplace_back();
        g.push_back(groupsOf(w, c, of.back()));
    }
    const size_t across = how.column >= 0 ? of.back().size() : 1;
    const size_t perGroup = std::max<size_t>(how.values.size(), 1) * how.stats.size();
    if (across * perGroup > 500) refuse(loc("Il risultato avrebbe più di 500 colonne: per le colonne scegli un gruppo con meno valori diversi"));

    // the groups of rows there are, in order
    std::map<std::pair<int, int>, std::vector<size_t>> rows;
    size_t skipped = 0;
    for (size_t r = 0; r < n; ++r) {
        if (isOutRow(w, r)) continue;
        bool any = false, whole = true;
        for (size_t k = 0; k < by.size(); ++k) {
            whole = whole && g[k][r] >= 0 && !w.columns[static_cast<size_t>(by[k])].isMasked(r);
            any = any || g[k][r] >= 0;
        }
        for (int v : how.values) any = any || !isEmptyAt(w.columns[static_cast<size_t>(v)], r);
        if (whole) rows[{g[0][r], how.rows.size() > 1 ? g[1][r] : 0}].push_back(r);
        else skipped += any;
    }
    if (rows.empty()) refuse(loc("Nessuna riga da raggruppare"));

    std::vector<long> first, second;
    for (const auto& [k, r] : rows) {
        first.push_back(static_cast<long>(of[0][static_cast<size_t>(k.first)]));
        if (how.rows.size() > 1) second.push_back(static_cast<long>(of[1][static_cast<size_t>(k.second)]));
    }
    auto group = [&](int c, const std::vector<long>& at, ColumnRole number) {
        Column d = gathered(w.columns[static_cast<size_t>(c)], at);
        d.masked.clear();
        d.role = d.kind == ColumnKind::Text ? ColumnRole::Label : number;
        if (d.longName.empty()) d.longName = d.name;
        add(out, std::move(d));
    };
    group(how.rows[0], first, ColumnRole::X);
    if (how.rows.size() > 1) group(how.rows[1], second, ColumnRole::None);

    const std::vector<int> values = how.values.empty() ? std::vector<int>{-1} : how.values;
    for (int v : values) {
        const Column* c = v >= 0 ? &w.columns[static_cast<size_t>(v)] : nullptr;
        // where the numbers of a cell are, once for all the calculations on it
        std::vector<std::vector<std::vector<double>>> cell(across, std::vector<std::vector<double>>(rows.size()));
        size_t i = 0;
        for (const auto& [k, all] : rows) {
            for (size_t r : all) {
                const size_t j = how.column >= 0 ? static_cast<size_t>(g.back()[r]) : 0;
                if (!c) cell[j][i].push_back(1);
                else if (c->isMasked(r) || isEmptyAt(*c, r)) continue;
                else if (c->kind == ColumnKind::Text) cell[j][i].push_back(1);
                else if (std::isfinite(c->value(r))) cell[j][i].push_back(c->value(r));
            }
            ++i;
        }
        for (size_t j = 0; j < across; ++j) {
            std::string label;
            if (how.column >= 0) {
                const Column& h = w.columns[static_cast<size_t>(how.column)];
                const size_t r = of.back()[j];
                label = h.kind == ColumnKind::Text ? trimmed(h.textAt(r)) : h.numberText(r, false);
                if (h.kind == ColumnKind::Number && !h.unit.empty()) label += " " + (h.parsedUnit().ok ? h.parsedUnit().unit.pretty() : h.unit);
            }
            for (size_t s = 0; s < how.stats.size(); ++s) {
                const Stat stat = how.stats[s];
                const bool error = stat == Stat::Sd || stat == Stat::Sem;
                Column d;
                d.unitAuto = false;
                d.longName = c ? c->displayName() + ", " + statName(stat) : std::string("n");
                d.comment = label;
                d.role = error && s > 0 && how.stats[s - 1] == Stat::Mean ? ColumnRole::YErr : ColumnRole::Y;
                double scale = 1;
                if (c && stat != Stat::Count) {
                    d.unit = c->unit;
                    if (const UnitParse u = c->parsedUnit(); error && u.ok && u.unit.offset != 0) d.unit = "K", scale = u.unit.factor;  // a difference of temperatures
                    else if (!error && stat != Stat::Sum && c->reference) d.reference = c->reference;
                }
                for (size_t k = 0; k < rows.size(); ++k) d.data.push_back(statOf(stat, cell[j][k]) * scale);
                if (d.reference) d.reference->original.clear(), d.syncReference();
                add(out, std::move(d));
            }
        }
    }
    return skipped;
}

}  // namespace sing
