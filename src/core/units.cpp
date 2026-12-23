#include "core/units.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace sing {

// ---------------------------------------------------------------- Dim

bool Dim::isNone() const {
    for (double x : e)
        if (std::fabs(x) > 1e-9) return false;
    return true;
}
bool Dim::operator==(const Dim& o) const {
    for (int i = 0; i < kBaseDims; ++i)
        if (std::fabs(e[i] - o.e[i]) > 1e-9) return false;
    return true;
}
Dim Dim::operator+(const Dim& o) const {
    Dim r;
    for (int i = 0; i < kBaseDims; ++i) r.e[i] = e[i] + o.e[i];
    return r;
}
Dim Dim::operator-(const Dim& o) const {
    Dim r;
    for (int i = 0; i < kBaseDims; ++i) r.e[i] = e[i] - o.e[i];
    return r;
}
Dim Dim::operator*(double k) const {
    Dim r;
    for (int i = 0; i < kBaseDims; ++i) r.e[i] = e[i] * k;
    return r;
}

namespace {

using D7 = std::array<double, kBaseDims>;
constexpr D7 dimOf(double m, double kg = 0, double s = 0, double A = 0, double K = 0, double mol = 0,
                   double cd = 0) {
    return D7{m, kg, s, A, K, mol, cd};
}

struct Atom {
    const char* sym;
    double factor;
    D7 dim;
    bool prefixable;
    double offset = 0.0;
    const char* display = nullptr;  // normalised display symbol
};

const double kDeg = std::numbers::pi / 180.0;

const Atom kAtoms[] = {
    {"m", 1, dimOf(1), true},
    {"g", 1e-3, dimOf(0, 1), true},
    {"s", 1, dimOf(0, 0, 1), true},
    {"A", 1, dimOf(0, 0, 0, 1), true},
    {"K", 1, dimOf(0, 0, 0, 0, 1), true},
    {"mol", 1, dimOf(0, 0, 0, 0, 0, 1), true},
    {"cd", 1, dimOf(0, 0, 0, 0, 0, 0, 1), true},
    {"Hz", 1, dimOf(0, 0, -1), true},
    {"N", 1, dimOf(1, 1, -2), true},
    {"Pa", 1, dimOf(-1, 1, -2), true},
    {"J", 1, dimOf(2, 1, -2), true},
    {"W", 1, dimOf(2, 1, -3), true},
    {"C", 1, dimOf(0, 0, 1, 1), true},
    {"V", 1, dimOf(2, 1, -3, -1), true},
    {"F", 1, dimOf(-2, -1, 4, 2), true},
    {"Ω", 1, dimOf(2, 1, -3, -2), true},
    {"Ω", 1, dimOf(2, 1, -3, -2), true, 0, "Ω"},  // U+2126 ohm sign
    {"Ohm", 1, dimOf(2, 1, -3, -2), true, 0, "Ω"},
    {"ohm", 1, dimOf(2, 1, -3, -2), true, 0, "Ω"},
    {"S", 1, dimOf(-2, -1, 3, 2), true},
    {"H", 1, dimOf(2, 1, -2, -2), true},
    {"T", 1, dimOf(0, 1, -2, -1), true},
    {"Wb", 1, dimOf(2, 1, -2, -1), true},
    {"hz", 1, dimOf(0, 0, -1), false, 0, "Hz"},
    {"hertz", 1, dimOf(0, 0, -1), false, 0, "Hz"},
    {"Hertz", 1, dimOf(0, 0, -1), false, 0, "Hz"},
    {"newton", 1, dimOf(1, 1, -2), false, 0, "N"},
    {"Newton", 1, dimOf(1, 1, -2), false, 0, "N"},
    {"henry", 1, dimOf(2, 1, -2, -2), false, 0, "H"},
    {"Henry", 1, dimOf(2, 1, -2, -2), false, 0, "H"},
    {"weber", 1, dimOf(2, 1, -2, -1), false, 0, "Wb"},
    {"Weber", 1, dimOf(2, 1, -2, -1), false, 0, "Wb"},
    {"webers", 1, dimOf(2, 1, -2, -1), false, 0, "Wb"},
    {"St", 1e-4, dimOf(2, 0, -1), true},  // stokes, kinematic viscosity: 1 cSt = 1 mm^2/s
    {"cst", 1e-6, dimOf(2, 0, -1), false, 0, "cSt"},
    {"L", 1e-3, dimOf(3), true},
    {"l", 1e-3, dimOf(3), true, 0, "L"},
    {"M", 1e3, dimOf(-3, 0, 0, 0, 0, 1), true},  // molar, mol/L
    {"eV", 1.602176634e-19, dimOf(2, 1, -2), true},
    {"Ah", 3600, dimOf(0, 0, 1, 1), true},
    {"Wh", 3600, dimOf(2, 1, -2), true},
    {"bar", 1e5, dimOf(-1, 1, -2), true},
    {"atm", 101325, dimOf(-1, 1, -2), false},
    {"Torr", 101325.0 / 760.0, dimOf(-1, 1, -2), false},
    {"mmHg", 133.322387415, dimOf(-1, 1, -2), false},
    {"min", 60, dimOf(0, 0, 1), false},
    {"h", 3600, dimOf(0, 0, 1), false},
    {"day", 86400, dimOf(0, 0, 1), false},
    {"°C", 1, dimOf(0, 0, 0, 0, 1), false, 273.15},
    {"degC", 1, dimOf(0, 0, 0, 0, 1), false, 273.15, "°C"},
    {"rad", 1, dimOf(0), false},
    {"sr", 1, dimOf(0), false},
    {"°", kDeg, dimOf(0), false},
    {"deg", kDeg, dimOf(0), false, 0, "°"},
    {"%", 0.01, dimOf(0), false},
    {"ppm", 1e-6, dimOf(0), false},
    {"ppb", 1e-9, dimOf(0), false},
    {"AU", 1, dimOf(0), true},  // absorbance
    {"Å", 1e-10, dimOf(1), false},
    {"rpm", 1.0 / 60.0, dimOf(0, 0, -1), false},
};

struct Prefix {
    const char* sym;
    double f;
    const char* display;
};
// "da" first so that it wins over "d".
const Prefix kPrefixes[] = {
    {"da", 1e1, "da"}, {"Y", 1e24, "Y"}, {"Z", 1e21, "Z"}, {"E", 1e18, "E"}, {"P", 1e15, "P"},
    {"T", 1e12, "T"},  {"G", 1e9, "G"},  {"M", 1e6, "M"},  {"k", 1e3, "k"},  {"h", 1e2, "h"},
    {"d", 1e-1, "d"},  {"c", 1e-2, "c"}, {"m", 1e-3, "m"}, {"µ", 1e-6, "µ"}, {"μ", 1e-6, "µ"},
    {"u", 1e-6, "µ"},  {"n", 1e-9, "n"}, {"p", 1e-12, "p"}, {"f", 1e-15, "f"}, {"a", 1e-18, "a"},
    {"z", 1e-21, "z"}, {"y", 1e-24, "y"},
};

const Atom* findAtom(std::string_view s) {
    for (const Atom& a : kAtoms)
        if (s == a.sym) return &a;
    return nullptr;
}

bool startsWith(std::string_view s, size_t pos, std::string_view what) {
    return s.size() - pos >= what.size() && s.compare(pos, what.size(), what) == 0;
}

// Multi-byte characters that belong to unit symbols.
const char* kSymbolChars[] = {"°", "µ", "μ", "Ω", "Ω", "Å"};
const char* kMulChars[] = {"·", "⋅", "×", "*"};

int symbolCharLen(std::string_view s, size_t pos) {
    unsigned char c = static_cast<unsigned char>(s[pos]);
    if (sing::ascii::isAlpha(c) || c == '%') return 1;
    for (const char* m : kSymbolChars)
        if (startsWith(s, pos, m)) return static_cast<int>(std::char_traits<char>::length(m));
    return 0;
}

int mulCharLen(std::string_view s, size_t pos) {
    for (const char* m : kMulChars)
        if (startsWith(s, pos, m)) return static_cast<int>(std::char_traits<char>::length(m));
    return 0;
}

struct Superscript {
    const char* s;
    char c;
};
const Superscript kSup[] = {{"⁰", '0'}, {"¹", '1'}, {"²", '2'}, {"³", '3'}, {"⁴", '4'}, {"⁵", '5'},
                            {"⁶", '6'}, {"⁷", '7'}, {"⁸", '8'}, {"⁹", '9'}, {"⁻", '-'}, {"⁺", '+'}};

int superscriptAt(std::string_view s, size_t pos, char* out) {
    for (const Superscript& x : kSup)
        if (startsWith(s, pos, x.s)) {
            *out = x.c;
            return static_cast<int>(std::char_traits<char>::length(x.s));
        }
    return 0;
}

std::string expString(double k) {
    double r = std::round(k);
    if (std::fabs(k - r) < 1e-9) return std::to_string(static_cast<int>(r));
    return sing::ascii::formatG(k, 6);
}

std::string supString(double k) {
    double r = std::round(k);
    if (std::fabs(k - r) > 1e-9) return "^" + expString(k);
    std::string digits = expString(r), out;
    for (char c : digits) {
        if (c == '-') { out += "⁻"; continue; }
        out += kSup[c - '0'].s;
    }
    return out;
}

Unit atomUnit(const Atom& a, double prefix, const std::string& display) {
    Unit u;
    u.factor = a.factor * prefix;
    u.offset = prefix == 1.0 ? a.offset : 0.0;
    u.dim.e = a.dim;
    u.terms.push_back({display, 1.0});
    return u;
}

bool lookupSymbol(std::string_view tok, Unit& out) {
    if (const Atom* a = findAtom(tok)) {
        out = atomUnit(*a, 1.0, a->display ? a->display : a->sym);
        return true;
    }
    for (const Prefix& p : kPrefixes) {
        std::string_view ps = p.sym;
        if (tok.size() <= ps.size() || tok.substr(0, ps.size()) != ps) continue;
        const Atom* a = findAtom(tok.substr(ps.size()));
        if (a && a->prefixable) {
            out = atomUnit(*a, p.f, std::string(p.display) + (a->display ? a->display : a->sym));
            return true;
        }
    }
    return false;
}

void mergeTerms(std::vector<std::pair<std::string, double>>& t, const std::vector<std::pair<std::string, double>>& o,
                double sign) {
    for (const auto& [s, k] : o) {
        auto it = std::find_if(t.begin(), t.end(), [&](const auto& x) { return x.first == s; });
        if (it == t.end())
            t.push_back({s, k * sign});
        else
            it->second += k * sign;
    }
    t.erase(std::remove_if(t.begin(), t.end(), [](const auto& x) { return std::fabs(x.second) < 1e-12; }), t.end());
}

// Splits a display term into prefix factor and atom ("mA" -> 1e-3, A).
bool splitTerm(const std::string& t, double& prefix, std::string& base) {
    if (const Atom* a = findAtom(t)) {
        prefix = 1.0;
        base = a->display ? a->display : a->sym;
        return true;
    }
    for (const Prefix& p : kPrefixes) {
        std::string_view ps = p.sym;
        if (t.size() <= ps.size() || t.compare(0, ps.size(), ps) != 0) continue;
        const Atom* a = findAtom(std::string_view(t).substr(ps.size()));
        if (a && a->prefixable) {
            prefix = p.f;
            base = a->display ? a->display : a->sym;
            return true;
        }
    }
    return false;
}

std::string prefixFor(double f) {
    if (std::fabs(f - 1.0) < 1e-9) return "";
    for (const Prefix& p : kPrefixes)
        if (std::fabs(f / p.f - 1.0) < 1e-9 && std::string_view(p.sym) != "u" && std::string_view(p.sym) != "μ")
            return p.display;
    return "?";
}

// Products and ratios with their own name: A·h -> Ah, µA·s -> µC, C/V -> F ...
// squares: also inside a power, for A^2·Ω -> A·V -> W and V^2/Ω -> V·A -> W.
struct Compound {
    const char* a;
    const char* b;
    const char* result;
    bool squares = false;
    int power = 1;  // of b, in a ratio: N/m^2
};
const Compound kProducts[] = {
    {"A", "h", "Ah"}, {"A", "s", "C"}, {"W", "h", "Wh"}, {"W", "s", "J"},
    {"V", "s", "Wb"}, {"V", "C", "J"}, {"Ω", "F", "s"},  {"Ω", "A", "V", true},
    {"V", "A", "W"}, {"Ah", "V", "Wh"}, {"F", "V", "C", true}, {"S", "V", "A", true}, {"S", "s", "F"},
    {"Ω", "s", "H"}, {"H", "A", "Wb", true}, {"Wb", "A", "J"},
};
const Compound kRatios[] = {
    {"C", "V", "F"},   {"C", "F", "V", true}, {"V", "A", "Ω"},  {"A", "V", "S"},  {"V", "Ω", "A", true}, {"A", "S", "V", true},
    {"C", "s", "A"},   {"C", "A", "s"},       {"J", "C", "V"},  {"J", "V", "C"},  {"J", "s", "W"},       {"J", "W", "s"},
    {"W", "A", "V"},   {"W", "V", "A"},       {"F", "s", "S"},  {"F", "S", "s"},  {"s", "Ω", "F"},       {"s", "F", "Ω"},
    {"Ah", "h", "A"},  {"Ah", "A", "h"},      {"Wh", "h", "W"}, {"Wh", "W", "h"}, {"Wh", "Ah", "V"},     {"Wh", "V", "Ah"},
    {"Wb", "s", "V"},  {"Wb", "V", "s"},      {"Wb", "A", "H"}, {"Wb", "H", "A"}, {"H", "s", "Ω"},       {"H", "Ω", "s"},
    {"J", "A", "Wb"},  {"J", "Wb", "A"},      {"J", "m", "N"},  {"J", "N", "m"},  {"N", "m", "Pa", false, 2}, {"Wb", "m", "T", false, 2},
};

using Terms = std::vector<std::pair<std::string, double>>;

// One replacement, if there is one to make. sign: +1 products, -1 ratios.
template <size_t N>
bool simplifyOnce(Terms& t, const Compound (&table)[N], double sign) {
    for (size_t i = 0; i < t.size(); ++i) {
        double pi;
        std::string bi;
        if (t[i].second < 1 - 1e-12 || !splitTerm(t[i].first, pi, bi)) continue;
        for (size_t j = 0; j < t.size(); ++j) {
            double pj;
            std::string bj;
            if (j == i || !splitTerm(t[j].first, pj, bj)) continue;
            const bool one = std::fabs(t[i].second - 1) < 1e-12;
            for (const Compound& c : table) {
                // a square is of the unit written second in the products (A^2·Ω)
                const bool direct = bi == c.a && bj == c.b, swapped = sign > 0 && bi == c.b && bj == c.a;
                if (std::fabs(t[j].second - sign * c.power) > 1e-12) continue;
                if (one ? !(direct || swapped) : !(c.squares && (sign > 0 ? swapped : direct))) continue;
                const Atom* r = findAtom(c.result);
                const std::string pre = prefixFor(sign > 0 ? pi * pj : pi / std::pow(pj, c.power));
                if (pre == "?" || pre == "h" || pre == "da" || pre == "d" || pre == "c" || (!pre.empty() && !(r && r->prefixable))) continue;
                const std::string name = pre + c.result;
                Terms made;
                const size_t at = one ? (sign > 0 ? std::min(i, j) : i) : i;
                for (size_t k = 0; k < t.size(); ++k) {
                    if (k == at) made.push_back({name, 1.0});
                    if (k == i && !one) made.push_back({t[k].first, t[k].second - 1});
                    if (k != i && k != j) made.push_back(t[k]);
                }
                t.clear();
                mergeTerms(t, made, 1.0);  // the new term may be there already
                return true;
            }
        }
    }
    return false;
}

// kg·m/s^2 -> N, g·mm/s^2 -> µN
bool simplifyForce(Terms& t) {
    size_t mass = t.size(), length = t.size(), time = t.size();
    double pm = 1, pl = 1, pt = 1;
    for (size_t k = 0; k < t.size(); ++k) {
        double p;
        std::string b;
        if (!splitTerm(t[k].first, p, b)) continue;
        if (b == "g" && std::fabs(t[k].second - 1) < 1e-12) mass = k, pm = p;
        else if (b == "m" && std::fabs(t[k].second - 1) < 1e-12) length = k, pl = p;
        else if (b == "s" && std::fabs(t[k].second + 2) < 1e-12) time = k, pt = p;
    }
    if (mass == t.size() || length == t.size() || time == t.size()) return false;
    const std::string pre = prefixFor(1e-3 * pm * pl / (pt * pt));
    if (pre == "?" || pre == "h" || pre == "da" || pre == "d" || pre == "c") return false;
    Terms made{{pre + "N", 1.0}};
    for (size_t k = 0; k < t.size(); ++k)
        if (k != mass && k != length && k != time) made.push_back(t[k]);
    t.clear();
    mergeTerms(t, made, 1.0);
    return true;
}

// s^-1 alone is Hz, and Hz^-1 alone is s; beside other units Hz goes back to
// s^-1, so that a voltage times a frequency is V/s.
void frequency(Terms& t, bool alone) {
    for (size_t k = 0; k < t.size(); ++k) {
        double p;
        std::string b;
        if (!splitTerm(t[k].first, p, b)) continue;
        const double e = t[k].second;
        const bool toHz = alone && t.size() == 1 && b == "s" && std::fabs(e + 1) < 1e-12;
        const bool toSeconds = b == "Hz" && (alone ? t.size() == 1 && std::fabs(e + 1) < 1e-12 : std::fabs(e - 1) < 1e-12);
        if (!toHz && !toSeconds) continue;
        const std::string pre = prefixFor(1 / p);
        if (pre == "?") continue;
        const std::string name = pre + (toHz ? "Hz" : "s");
        t.erase(t.begin() + static_cast<long>(k));
        mergeTerms(t, {{name, toHz ? 1.0 : -e}}, 1.0);
        return;
    }
}

void simplifyCompounds(Terms& t) {
    if (t.size() > 1) frequency(t, false);
    // products first: µA·s/mV is µC/mV, then mF. The terms never grow, but two
    // rules might undo each other: a limit keeps it finite.
    for (int k = 0; k < 20 && (simplifyForce(t) || simplifyOnce(t, kProducts, 1.0) || simplifyOnce(t, kRatios, -1.0)); ++k) {}
    frequency(t, true);
}

// ------------------------------------------------------------ parser

Unit combineRaw(const Unit& a, const Unit& b, double sign) {
    Unit r;
    r.factor = sign > 0 ? a.factor * b.factor : a.factor / b.factor;
    r.dim = sign > 0 ? a.dim + b.dim : a.dim - b.dim;
    r.terms = a.terms;
    mergeTerms(r.terms, b.terms, sign);
    return r;
}

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    bool parse(Unit& out, std::string& err) {
        skipSpaces();
        if (pos_ >= s_.size()) { out = Unit{}; return true; }
        if (!product(out, err)) return false;
        skipSpaces();
        if (pos_ < s_.size()) {
            err = loc("carattere inatteso '") + std::string(s_.substr(pos_, 1)) + "'";
            return false;
        }
        return true;
    }

private:
    std::string_view s_;
    size_t pos_ = 0;

    void skipSpaces() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t')) ++pos_;
    }
    bool atTermStart() const {
        if (pos_ >= s_.size()) return false;
        return s_[pos_] == '(' || sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_])) || symbolCharLen(s_, pos_) > 0;
    }

    bool product(Unit& out, std::string& err) {
        Unit acc;
        bool divide = false;
        int count = 0;
        for (;;) {
            Unit t;
            if (!term(t, err)) return false;
            // as typed: no compound simplification (V·A stays V·A)
            acc = (count++ == 0 && !divide) ? t : combineRaw(acc, t, divide ? -1.0 : 1.0);
            size_t before = pos_;
            skipSpaces();
            if (pos_ >= s_.size() || s_[pos_] == ')') break;
            if (int n = mulCharLen(s_, pos_)) { pos_ += n; divide = false; skipSpaces(); continue; }
            if (s_[pos_] == '.') { ++pos_; divide = false; skipSpaces(); continue; }
            if (s_[pos_] == '/') { ++pos_; divide = true; skipSpaces(); continue; }
            if (pos_ > before && atTermStart()) { divide = false; continue; }  // implicit product "V s"
            err = loc("carattere inatteso '") + std::string(s_.substr(pos_, 1)) + "'";
            return false;
        }
        // keep the offset only for a single, unprefixed term (°C)
        if (!(acc.terms.size() == 1 && acc.terms[0].second == 1.0)) acc.offset = 0.0;
        out = acc;
        return true;
    }

    bool number(double& v) {
        size_t start = pos_;
        if (pos_ < s_.size() && (s_[pos_] == '-' || s_[pos_] == '+')) ++pos_;
        size_t digitsStart = pos_;
        while (pos_ < s_.size() && (sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '.')) ++pos_;
        if (pos_ == digitsStart) { pos_ = start; return false; }
        v = sing::ascii::toDouble(std::string(s_.substr(start, pos_ - start)));
        // fraction: ^-1/2
        if (pos_ + 1 < s_.size() && s_[pos_] == '/' && sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_ + 1]))) {
            ++pos_;
            size_t ds = pos_;
            while (pos_ < s_.size() && sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            v /= sing::ascii::toDouble(std::string(s_.substr(ds, pos_ - ds)));
        }
        return true;
    }

    bool exponent(double& k, bool& has) {
        has = false;
        if (pos_ < s_.size() && s_[pos_] == '^') {
            ++pos_;
            bool paren = pos_ < s_.size() && s_[pos_] == '(';
            if (paren) ++pos_;
            if (!number(k)) return false;
            if (paren) {
                if (pos_ >= s_.size() || s_[pos_] != ')') return false;
                ++pos_;
            }
            has = true;
            return true;
        }
        std::string sup;
        char c;
        while (pos_ < s_.size()) {
            int n = superscriptAt(s_, pos_, &c);
            if (!n) break;
            sup += c;
            pos_ += n;
        }
        if (!sup.empty()) {
            try { k = sing::ascii::toDouble(sup); } catch (...) { return false; }
            has = true;
        }
        return true;
    }

    bool term(Unit& out, std::string& err) {
        if (pos_ >= s_.size()) { err = loc("unità mancante"); return false; }
        Unit base;
        if (s_[pos_] == '(') {
            ++pos_;
            skipSpaces();
            if (!product(base, err)) return false;
            skipSpaces();
            if (pos_ >= s_.size() || s_[pos_] != ')') { err = loc("parentesi non chiusa"); return false; }
            ++pos_;
        } else if (sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_]))) {
            double v;
            number(v);
            if (v != 1.0) { err = loc("numero non ammesso nell'unità"); return false; }
            base = Unit{};
        } else {
            size_t start = pos_;
            while (pos_ < s_.size()) {
                int n = symbolCharLen(s_, pos_);
                if (!n) break;
                pos_ += n;
            }
            std::string_view tok = s_.substr(start, pos_ - start);
            if (tok.empty()) { err = loc("carattere inatteso '") + std::string(s_.substr(pos_, 1)) + "'"; return false; }
            if (!lookupSymbol(tok, base)) { err = loc("unità sconosciuta '") + std::string(tok) + "'"; return false; }
            // trailing exponent without '^': cm2, s-1
            if (pos_ < s_.size()) {
                size_t p = pos_;
                if (s_[p] == '-' && p + 1 < s_.size() && sing::ascii::isDigit(static_cast<unsigned char>(s_[p + 1]))) ++p;
                if (p < s_.size() && sing::ascii::isDigit(static_cast<unsigned char>(s_[p]))) {
                    size_t ds = pos_;
                    pos_ = p;
                    while (pos_ < s_.size() && sing::ascii::isDigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
                    double k = sing::ascii::toDouble(std::string(s_.substr(ds, pos_ - ds)));
                    out = base.pow(k);
                    return true;
                }
            }
        }
        double k = 1;
        bool has = false;
        if (!exponent(k, has)) { err = loc("esponente non valido"); return false; }
        out = has ? base.pow(k) : base;
        return true;
    }
};

}  // namespace

// ---------------------------------------------------------------- Unit

Unit Unit::operator*(const Unit& o) const {
    Unit r;
    r.factor = factor * o.factor;
    r.dim = dim + o.dim;
    r.terms = terms;
    mergeTerms(r.terms, o.terms, 1.0);
    simplifyCompounds(r.terms);
    return r;
}

Unit Unit::operator/(const Unit& o) const {
    Unit r;
    r.factor = factor / o.factor;
    r.dim = dim - o.dim;
    r.terms = terms;
    mergeTerms(r.terms, o.terms, -1.0);
    simplifyCompounds(r.terms);
    return r;
}

Unit Unit::pow(double k) const {
    if (k == 1.0) return *this;
    Unit r;
    r.factor = std::pow(factor, k);
    r.dim = dim * k;
    for (const auto& [s, e] : terms)
        if (std::fabs(e * k) > 1e-12) r.terms.push_back({s, e * k});
    return r;
}

static std::string formatTerms(const std::vector<std::pair<std::string, double>>& terms, bool prettyExp) {
    auto expo = [&](double k) -> std::string {
        if (std::fabs(k - 1.0) < 1e-12) return "";
        return prettyExp ? supString(k) : "^" + expString(k);
    };
    std::vector<std::pair<std::string, double>> num, den;
    for (const auto& t : terms) (t.second > 0 ? num : den).push_back(t);
    std::string out;
    if (num.empty()) {
        for (size_t i = 0; i < den.size(); ++i) {
            if (i) out += "·";
            out += den[i].first + (prettyExp ? supString(den[i].second) : "^" + expString(den[i].second));
        }
        return out;
    }
    for (size_t i = 0; i < num.size(); ++i) {
        if (i) out += "·";
        out += num[i].first + expo(num[i].second);
    }
    if (den.empty()) return out;
    out += "/";
    if (den.size() > 1) out += "(";
    for (size_t i = 0; i < den.size(); ++i) {
        if (i) out += "·";
        out += den[i].first + expo(-den[i].second);
    }
    if (den.size() > 1) out += ")";
    return out;
}

std::string Unit::symbol() const { return formatTerms(terms, false); }
std::string Unit::pretty() const { return formatTerms(terms, true); }

UnitParse parseUnit(std::string_view text) {
    UnitParse r;
    // trim
    size_t a = 0, b = text.size();
    while (a < b && sing::ascii::isSpace(static_cast<unsigned char>(text[a]))) ++a;
    while (b > a && sing::ascii::isSpace(static_cast<unsigned char>(text[b - 1]))) --b;
    std::string_view t = text.substr(a, b - a);
    if (t.empty() || t == "-" || t == "1" || t == "a.u." || t == "u.a." || t == "au" || t == "ua") {
        r.ok = true;
        return r;
    }
    Parser p(t);
    r.ok = p.parse(r.unit, r.error);
    return r;
}

double convertValue(double v, const Unit& from, const Unit& to) {
    return (v * from.factor + from.offset - to.offset) / to.factor;
}

Quad convertQuad(const Quad& v, const Unit& from, const Unit& to) {
    if (from.factor == to.factor && from.offset == to.offset) return v;
    const Quad si = v * quadFactor(from.factor) + quadFactor(from.offset) - quadFactor(to.offset);
    return si / quadFactor(to.factor);
}

bool convertValues(std::vector<double>& v, const Unit& from, const Unit& to, std::string* err) {
    if (!from.compatible(to)) {
        if (err) *err = loc("unità incompatibili: ") + from.symbol() + " → " + to.symbol();
        return false;
    }
    for (double& x : v) x = convertValue(x, from, to);
    return true;
}

// --------------------------------------------------------- SI naming

namespace {
struct Named {
    const char* sym;
    D7 dim;
};
const Named kNamedSI[] = {
    {"m", dimOf(1)},           {"kg", dimOf(0, 1)},          {"s", dimOf(0, 0, 1)},
    {"A", dimOf(0, 0, 0, 1)},  {"K", dimOf(0, 0, 0, 0, 1)},  {"mol", dimOf(0, 0, 0, 0, 0, 1)},
    {"cd", dimOf(0, 0, 0, 0, 0, 0, 1)},
    {"Hz", dimOf(0, 0, -1)},   {"N", dimOf(1, 1, -2)},       {"Pa", dimOf(-1, 1, -2)},
    {"J", dimOf(2, 1, -2)},    {"W", dimOf(2, 1, -3)},       {"C", dimOf(0, 0, 1, 1)},
    {"V", dimOf(2, 1, -3, -1)}, {"F", dimOf(-2, -1, 4, 2)},  {"Ω", dimOf(2, 1, -3, -2)},
    {"S", dimOf(-2, -1, 3, 2)}, {"H", dimOf(2, 1, -2, -2)},  {"T", dimOf(0, 1, -2, -1)},
    {"Wb", dimOf(2, 1, -2, -1)},
};
const char* kBaseSym[kBaseDims] = {"m", "kg", "s", "A", "K", "mol", "cd"};

struct QName {
    const char* name;
    D7 dim;
};
// i18n: begin (texts translated where shown)
const QName kQuantities[] = {
    {"Lunghezza", dimOf(1)},
    {"Area", dimOf(2)},
    {"Volume", dimOf(3)},
    {"Massa", dimOf(0, 1)},
    {"Tempo", dimOf(0, 0, 1)},
    {"Corrente elettrica", dimOf(0, 0, 0, 1)},
    {"Temperatura", dimOf(0, 0, 0, 0, 1)},
    {"Quantità di sostanza", dimOf(0, 0, 0, 0, 0, 1)},
    {"Intensità luminosa", dimOf(0, 0, 0, 0, 0, 0, 1)},
    {"Frequenza", dimOf(0, 0, -1)},
    {"Velocità", dimOf(1, 0, -1)},
    {"Accelerazione", dimOf(1, 0, -2)},
    {"Forza", dimOf(1, 1, -2)},
    {"Pressione", dimOf(-1, 1, -2)},
    {"Energia", dimOf(2, 1, -2)},
    {"Potenza", dimOf(2, 1, -3)},
    {"Carica elettrica", dimOf(0, 0, 1, 1)},
    {"Potenziale elettrico", dimOf(2, 1, -3, -1)},
    {"Capacità elettrica", dimOf(-2, -1, 4, 2)},
    {"Resistenza / impedenza", dimOf(2, 1, -3, -2)},
    {"Conduttanza", dimOf(-2, -1, 3, 2)},
    {"Induttanza", dimOf(2, 1, -2, -2)},
    {"Induzione magnetica", dimOf(0, 1, -2, -1)},
    {"Flusso magnetico", dimOf(2, 1, -2, -1)},
    {"Concentrazione", dimOf(-3, 0, 0, 0, 0, 1)},
    {"Densità di corrente", dimOf(-2, 0, 0, 1)},
    {"Densità di carica", dimOf(-2, 0, 1, 1)},
    {"Velocità di scansione", dimOf(2, 1, -4, -1)},
    {"Conducibilità", dimOf(-3, -1, 3, 2)},
    {"Resistività", dimOf(3, 1, -3, -2)},
    {"Densità", dimOf(-3, 1)},
    {"Capacità specifica", dimOf(-4, -1, 4, 2)},
    {"Energia molare", dimOf(2, 1, -2, 0, 0, -1)},
    {"Entropia / capacità termica", dimOf(2, 1, -2, 0, -1)},
    {"Carica molare", dimOf(0, 0, 1, 1, 0, -1)},
    {"Coefficiente di Warburg", dimOf(2, 1, -3.5, -2)},
    {"Diffusività / viscosità cinematica", dimOf(2, 0, -1)},
    {"Capacità di carica (massica)", dimOf(0, -1, 1, 1)},
};
// i18n: end
}  // namespace

std::string siSymbol(const Dim& d) {
    if (d.isNone()) return "";
    for (const Named& n : kNamedSI)
        if (Dim{n.dim} == d) return n.sym;
    std::vector<std::pair<std::string, double>> terms;
    for (int i = 0; i < kBaseDims; ++i)
        if (std::fabs(d.e[i]) > 1e-9) terms.push_back({kBaseSym[i], d.e[i]});
    return formatTerms(terms, false);
}

Unit siUnit(const Dim& d) {
    Unit u;
    u.dim = d;
    if (d.isNone()) return u;
    for (const Named& n : kNamedSI)
        if (Dim{n.dim} == d) {
            u.terms.push_back({n.sym, 1.0});
            return u;
        }
    for (int i = 0; i < kBaseDims; ++i)
        if (std::fabs(d.e[i]) > 1e-9) u.terms.push_back({kBaseSym[i], d.e[i]});
    return u;
}

std::string quantityName(const Dim& d) {
    if (d.isNone()) return loc("Adimensionale");
    for (const QName& q : kQuantities)
        if (Dim{q.dim} == d) return loc(q.name);
    return "";
}

std::string formatWithPrefix(double si, const std::string& symbol, int digits) {
    if (!std::isfinite(si) || si == 0.0 || symbol.empty()) {
        std::string b = sing::ascii::formatG(si, digits);
        return symbol.empty() ? b : b + " " + symbol;
    }
    static const struct { int e; const char* p; } kP[] = {
        {-24, "y"}, {-21, "z"}, {-18, "a"}, {-15, "f"}, {-12, "p"}, {-9, "n"}, {-6, "µ"}, {-3, "m"},
        {0, ""},    {3, "k"},   {6, "M"},   {9, "G"},   {12, "T"},  {15, "P"}, {18, "E"}, {21, "Z"}, {24, "Y"}};
    int e3 = static_cast<int>(std::floor(std::log10(std::fabs(si)) / 3.0)) * 3;
    e3 = std::clamp(e3, -24, 24);
    const char* p = "";
    for (const auto& x : kP)
        if (x.e == e3) p = x.p;
    return sing::ascii::formatG(si / std::pow(10.0, e3), digits) + " " + p + symbol;
}

std::vector<std::pair<std::string, double>> unitPrefixes() {
    std::vector<std::pair<std::string, double>> out;
    for (const Prefix& p : kPrefixes)
        if (std::string_view(p.sym) != "μ") out.push_back({p.sym, p.f});
    return out;
}

std::vector<std::string> knownUnitSymbols() {
    std::vector<std::string> out;
    for (const Atom& a : kAtoms)
        if (!a.display) out.push_back(a.sym);
    return out;
}

}  // namespace sing
