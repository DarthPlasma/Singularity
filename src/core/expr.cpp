#include "core/expr.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <numbers>
#include <numeric>
#include <set>
#include <type_traits>
#include <unordered_map>

namespace sing {

void EvalContext::warn(const std::string& w) {
    if (std::find(warnings.begin(), warnings.end(), w) == warnings.end()) warnings.push_back(w);
}

// =================================================================== AST

struct ExprNode {
    enum Kind { Num, Str, Ident, Call, Unary, Binary } kind;
    double num = 0;
    std::string text;  // identifier, function name, operator, string, unit of a literal
    std::string unitText;
    bool imaginary = false;
    std::vector<std::shared_ptr<ExprNode>> args;
};
using NodeP = std::shared_ptr<ExprNode>;

namespace {

// ================================================================= lexer

struct Token {
    enum Kind { End, Num, Str, Ident, Op, LParen, RParen, Comma, UnitLit } kind = End;
    std::string text;
    double num = 0;
    size_t pos = 0, end = 0;
    bool imaginary = false;  // 2i
};

bool lex(const std::string& s, std::vector<Token>& out, std::string& err) {
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (sing::ascii::isSpace(c)) { ++i; continue; }
        Token t;
        t.pos = i;
        if (sing::ascii::isDigit(c) || (c == '.' && i + 1 < s.size() && sing::ascii::isDigit(static_cast<unsigned char>(s[i + 1])))) {
            size_t j = i;
            while (j < s.size() && (sing::ascii::isDigit(static_cast<unsigned char>(s[j])) || s[j] == '.')) ++j;
            if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
                size_t k = j + 1;
                if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
                if (k < s.size() && sing::ascii::isDigit(static_cast<unsigned char>(s[k]))) {
                    j = k;
                    while (j < s.size() && sing::ascii::isDigit(static_cast<unsigned char>(s[j]))) ++j;
                }
            }
            t.kind = Token::Num;
            try {
                t.num = sing::ascii::toDouble(s.substr(i, j - i));
            } catch (...) {
                err = loc("numero non valido: ") + s.substr(i, j - i);
                return false;
            }
            t.text = s.substr(i, j - i);
            // 2i, 1.5j: imaginary (i alone is the row)
            if (j < s.size() && (s[j] == 'i' || s[j] == 'j')) {
                const unsigned char d = j + 1 < s.size() ? static_cast<unsigned char>(s[j + 1]) : ' ';
                if (!sing::ascii::isAlnum(d) && d != '_' && d < 0x80 && d != '(') {
                    t.imaginary = true;
                    ++j;
                }
            }
            i = j;
        } else if (sing::ascii::isAlpha(c) || c == '_' || c >= 0x80 || c == '$') {
            size_t j = c == '$' ? i + 1 : i;  // $name: a constant of the project
            while (j < s.size()) {
                unsigned char d = static_cast<unsigned char>(s[j]);
                if (sing::ascii::isAlnum(d) || d == '_' || d >= 0x80) ++j;
                else break;
            }
            t.kind = Token::Ident;
            t.text = s.substr(i, j - i);
            if (t.text == "$" || (c == '$' && sing::ascii::isDigit(static_cast<unsigned char>(t.text[1])))) {
                err = loc("dopo $ serve il nome di una costante");
                return false;
            }
            i = j;
        } else if (c == '"' || c == '\'') {
            size_t j = s.find(static_cast<char>(c), i + 1);
            if (j == std::string::npos) { err = loc("stringa non chiusa"); return false; }
            t.kind = Token::Str;
            t.text = s.substr(i + 1, j - i - 1);
            i = j + 1;
        } else if (c == '[') {
            size_t j = s.find(']', i + 1);
            if (j == std::string::npos) { err = loc("parentesi quadra non chiusa"); return false; }
            t.kind = Token::UnitLit;
            t.text = s.substr(i + 1, j - i - 1);
            i = j + 1;
        } else if (c == '(') { t.kind = Token::LParen; ++i; }
        else if (c == ')') { t.kind = Token::RParen; ++i; }
        else if (c == ',' || c == ';') { t.kind = Token::Comma; ++i; }
        else {
            static const char* ops2[] = {"<=", ">=", "==", "!=", "&&", "||"};
            bool done = false;
            for (const char* o : ops2)
                if (s.compare(i, 2, o) == 0) {
                    t.kind = Token::Op;
                    t.text = o;
                    i += 2;
                    done = true;
                    break;
                }
            if (!done) {
                if (std::string("+-*/^<>!").find(static_cast<char>(c)) == std::string::npos) {
                    err = std::string(loc("carattere non valido '")) + static_cast<char>(c) + "'";
                    return false;
                }
                t.kind = Token::Op;
                t.text = std::string(1, static_cast<char>(c));
                ++i;
            }
        }
        t.end = i;
        out.push_back(t);
    }
    Token e;
    e.pos = s.size();
    out.push_back(e);
    return true;
}

// ================================================================ parser

class Parser {
public:
    explicit Parser(std::vector<Token> t) : t_(std::move(t)) {}

    NodeP parseAll() {
        NodeP n = expr(1);
        if (peek().kind != Token::End) throw EvalError(loc("simbolo inatteso alla posizione ") + std::to_string(peek().pos + 1));
        return n;
    }

private:
    std::vector<Token> t_;
    size_t p_ = 0;

    const Token& peek() const { return t_[p_]; }
    Token next() { return t_[p_++]; }

    static int prec(const Token& t) {
        if (t.kind != Token::Op) return -1;
        const std::string& o = t.text;
        if (o == "||") return 1;
        if (o == "&&") return 2;
        if (o == "==" || o == "!=" || o == "<" || o == ">" || o == "<=" || o == ">=") return 3;
        if (o == "+" || o == "-") return 4;
        if (o == "*" || o == "/") return 5;
        if (o == "^") return 7;
        return -1;
    }

    NodeP expr(int minPrec) {
        NodeP left = unary();
        for (;;) {
            int pr = prec(peek());
            if (pr < minPrec) break;
            Token op = next();
            NodeP right = expr(op.text == "^" ? pr : pr + 1);
            auto n = std::make_shared<ExprNode>();
            n->kind = ExprNode::Binary;
            n->text = op.text;
            n->args = {left, right};
            left = n;
        }
        return left;
    }

    NodeP unary() {
        if (peek().kind == Token::Op && (peek().text == "-" || peek().text == "+" || peek().text == "!")) {
            Token op = next();
            NodeP a = expr(6);
            if (op.text == "+") return a;
            auto n = std::make_shared<ExprNode>();
            n->kind = ExprNode::Unary;
            n->text = op.text;
            n->args = {a};
            return n;
        }
        return primary();
    }

    NodeP primary() {
        Token t = next();
        auto n = std::make_shared<ExprNode>();
        switch (t.kind) {
        case Token::Num:
            n->kind = ExprNode::Num;
            n->num = t.num;
            n->text = t.text;
            n->imaginary = t.imaginary;
            if (peek().kind == Token::UnitLit) n->unitText = next().text;
            return n;
        case Token::Str:
            n->kind = ExprNode::Str;
            n->text = t.text;
            return n;
        case Token::Ident:
            if (peek().kind == Token::LParen) {
                next();
                n->kind = ExprNode::Call;
                n->text = t.text;
                if (peek().kind != Token::RParen) {
                    for (;;) {
                        n->args.push_back(expr(1));
                        if (peek().kind == Token::Comma) { next(); continue; }
                        break;
                    }
                }
                if (next().kind != Token::RParen) throw EvalError(loc("manca ')' dopo gli argomenti di ") + t.text);
                return n;
            }
            n->kind = ExprNode::Ident;
            n->text = t.text;
            return n;
        case Token::LParen: {
            NodeP e = expr(1);
            if (next().kind != Token::RParen) throw EvalError(loc("manca ')'"));
            return e;
        }
        case Token::End:
            throw EvalError(loc("espressione incompleta"));
        default:
            throw EvalError(loc("simbolo inatteso alla posizione ") + std::to_string(t.pos + 1));
        }
    }
};

// ============================================================ constants

// i18n: begin (texts translated where shown)
const std::vector<ConstantInfo> kConstants = {
    {"pi", std::numbers::pi, "", "π"},
    {"pigreco", std::numbers::pi, "", "π, come pi"},
    {"e", std::numbers::e, "", "numero di Nepero"},
    {"c_F", 96485.33212, "C/mol", "costante di Faraday"},
    {"c_R", 8.314462618, "J/(mol·K)", "costante dei gas"},
    {"c_kB", 1.380649e-23, "J/K", "costante di Boltzmann"},
    {"c_NA", 6.02214076e23, "mol^-1", "numero di Avogadro"},
    {"c_e", 1.602176634e-19, "C", "carica elementare"},
    {"c_h", 6.62607015e-34, "J·s", "costante di Planck"},
    {"c_c", 299792458.0, "m/s", "velocità della luce"},
    {"c_eps0", 8.8541878128e-12, "F/m", "permittività del vuoto"},
    {"c_mu0", 1.25663706212e-6, "H/m", "permeabilità del vuoto"},
    {"c_g", 9.80665, "m/s^2", "accelerazione di gravità"},
    {"nan", kNaN, "", "valore mancante (cella vuota)"},
    {"inf", HUGE_VAL, "", "infinito"},
};
// i18n: end

// Functions found for both kinds of number: these for double, sing::exp(Quad)... for Quad.
using std::acos, std::acosh, std::asin, std::asinh, std::atan, std::atan2, std::atanh, std::cbrt, std::ceil, std::cos,
    std::cosh, std::erf, std::erfc, std::exp, std::expm1, std::fabs, std::floor, std::fmod, std::hypot, std::isfinite,
    std::isnan, std::lgamma, std::llround, std::log, std::log10, std::log1p, std::log2, std::lround, std::pow, std::round,
    std::sin, std::sinh, std::sqrt, std::tan, std::tanh, std::tgamma, std::trunc;

template <class T>
constexpr bool kIsQuad = std::is_same_v<T, Quad>;

template <class T>
T piOf() {
    if constexpr (kIsQuad<T>) return quadPi();
    else return std::numbers::pi;
}

// Factors of units and constants are decimal numbers: 0.001 to all the digits.
template <class T>
T factorOf(double f) {
    if constexpr (kIsQuad<T>) return quadFactor(f);
    else return f;
}

template <class T>
T convertTo(const T& x, const Unit& from, const Unit& to) {
    if constexpr (kIsQuad<T>) return convertQuad(x, from, to);
    else return convertValue(x, from, to);
}

// ============================================================ helpers

bool keepDimensionless(const Unit& u) {
    if (u.terms.size() != 1 || fabs(u.terms[0].second - 1.0) > 1e-12) return false;
    const std::string& s = u.terms[0].first;
    return s == "°" || s == "%" || s == "rad" || s == "ppm" || s == "sr" || s == "AU" || s == "mAU";
}

// The complex numbers of a value, converted like its real ones.
template <class T>
void convertComplex(BasicValue<T>& v, const Unit& from, const Unit& to) {
    for (CQuad& z : v.cx) z = {convertQuad(z.re, from, to), z.im * quadFactor(from.factor) / quadFactor(to.factor)};
}

// What to write where a calculation on x and y gave NaN: the error it comes from, or an empty cell.
inline double inherited(double x, double y) {
    const Mark a = markOf(x), b = markOf(y);
    if (a == Mark::DivZero || b == Mark::DivZero) return marked(Mark::DivZero);
    if (a == Mark::NotANumber || b == Mark::NotANumber) return marked(Mark::NotANumber);
    return isEmptyCell(x) || isEmptyCell(y) ? kNaN : marked(Mark::NotANumber);
}

using ComplexFn = std::function<CQuad(CQuad, CQuad)>;

// numbers of a dimensionless value in SI (deg -> rad, % -> fraction)
template <class T>
std::vector<T> plainNumbers(const BasicValue<T>& a, EvalContext& ctx, const char* fn) {
    std::vector<T> out = a.v;
    if (a.unit.dimensionless()) {
        if (a.unit.factor != 1.0) {
            const T k = factorOf<T>(a.unit.factor);
            for (T& x : out) x *= k;
        }
    } else {
        ctx.warn(std::string(fn) + loc("() applicata a una grandezza con unità (") + a.unit.pretty() +
                 loc("): uso i numeri così come sono"));
    }
    return out;
}

// mV/V, cm/m: a plain number, unless the unit is an angle, %, ppm
template <class T>
void foldDimensionless(BasicValue<T>& v) {
    if (!v.unit.dimensionless() || v.unit.isPlain() || keepDimensionless(v.unit)) return;
    if (v.unit.factor != 1.0) {
        const T k = factorOf<T>(v.unit.factor);
        for (T& x : v.v) x *= k;
        for (CQuad& z : v.cx) z = z * CQuad(Quad(k));
    }
    v.unit = Unit{};
}

template <class T>
BasicValue<T> sameShape(const BasicValue<T>& a, std::vector<T> v, Unit u = {}) {
    BasicValue<T> r;
    r.v = std::move(v);
    r.unit = std::move(u);
    r.scalar = a.scalar;
    return r;
}

// b expressed in a's unit, for sums and comparisons. Returns the common unit.
template <class T>
Unit commonUnit(const BasicValue<T>& a, BasicValue<T>& b, const std::string& what) {
    if (b.unit.isPlain()) return a.unit;
    if (a.unit.isPlain()) return b.unit;
    if (!a.unit.compatible(b.unit))
        throw EvalError(std::string(loc("unità incompatibili in ")) + what + ": " + a.unit.pretty() + " e " +
                        b.unit.pretty());
    for (T& x : b.v) x = convertTo(x, b.unit, a.unit);
    convertComplex(b, b.unit, a.unit);
    b.unit = a.unit;
    return a.unit;
}

template <class T>
BasicValue<T> elementwise(const BasicValue<T>& a, const BasicValue<T>& b, const std::type_identity_t<std::function<T(T, T)>>& f, Unit u,
                          const ComplexFn& fc = {}) {
    BasicValue<T> r;
    r.unit = std::move(u);
    r.scalar = a.scalar && b.scalar;
    size_t n = r.scalar ? 1 : std::max(a.scalar ? 0 : a.v.size(), b.scalar ? 0 : b.v.size());
    r.v.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const T x = a.at(i), y = b.at(i);
        r.v[i] = f(x, y);
        if (!isnan(r.v[i]) || markOf(r.v[i]) == Mark::DivZero) continue;
        const double hx = static_cast<double>(x), hy = static_cast<double>(y);
        auto usable = [](double h) { return !std::isnan(h) || markOf(h) == Mark::Complex; };
        if (fc && usable(hx) && usable(hy)) r.set(i, fc(a.cat(i), b.cat(i)));
        else r.v[i] = T(inherited(hx, hy));
    }
    return r;
}

template <class T>
std::vector<T> finite(const std::vector<T>& v) {
    std::vector<T> o;
    o.reserve(v.size());
    for (T x : v)
        if (!isnan(x)) o.push_back(x);
    return o;
}

template <class T>
T percentile(std::vector<T> v, std::type_identity_t<T> p) {
    v = finite(v);
    if (v.empty()) return T(kNaN);
    std::sort(v.begin(), v.end());
    T pos = std::clamp(p, T(0.0), T(100.0)) / 100.0 * static_cast<T>(v.size() - 1);
    size_t lo = static_cast<size_t>(floor(pos));
    size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (pos - static_cast<T>(lo)) * (v[hi] - v[lo]);
}

template <class T>
T scalarOf(const BasicValue<T>& v, const char* fn) {
    if (!v.scalar) throw EvalError(std::string(fn) + loc("(): l'argomento deve essere un numero singolo"));
    return v.at(0);
}

void requireArgs(const std::string& fn, size_t n, size_t lo, size_t hi) {
    if (n < lo || n > hi) {
        std::string want = lo == hi ? std::to_string(lo) : std::to_string(lo) + "–" + std::to_string(hi);
        throw EvalError(fn + loc("() richiede ") + want + " argomenti");
    }
}

// x of a (y, x) pair: row index when absent
template <class T>
std::vector<T> xOrIndex(const std::vector<BasicValue<T>>& a, size_t xi, size_t n, Unit& xu) {
    if (a.size() > xi) {
        xu = a[xi].unit;
        std::vector<T> x(n);
        for (size_t i = 0; i < n; ++i) x[i] = a[xi].at(i);
        return x;
    }
    xu = Unit{};
    std::vector<T> x(n);
    for (size_t i = 0; i < n; ++i) x[i] = static_cast<T>(i + 1);
    return x;
}

bool isFunction(const std::string& name);

// ============================================================ evaluator

template <class T>
class Evaluator {
public:
    explicit Evaluator(EvalContext& c) : ctx(c) {}
    EvalContext& ctx;

    BasicValue<T> eval(const ExprNode& n) {
        switch (n.kind) {
        case ExprNode::Num: {
            BasicValue<T> v = BasicValue<T>::number(n.num);
            if constexpr (kIsQuad<T>) parseQuad(n.text, v.v[0]);  // all the digits typed
            if (n.imaginary) v.set(0, {0.0, Quad(v.v[0])});
            if (!n.unitText.empty()) {
                UnitParse up = parseUnit(n.unitText);
                if (!up.ok) throw EvalError(loc("unità non valida [") + n.unitText + "]: " + up.error);
                v.unit = up.unit;
            }
            return v;
        }
        case ExprNode::Str: {
            BasicValue<T> v;
            v.isString = true;
            v.str = n.text;
            return v;
        }
        case ExprNode::Ident:
            return ident(n.text);
        case ExprNode::Unary: {
            BasicValue<T> a = eval(*n.args[0]);
            noString(a);
            if (n.text == "-") {
                for (T& x : a.v)
                    if (!isnan(x)) x = -x;
                for (CQuad& z : a.cx) z = -z;
                return a;
            }
            for (T& x : a.v)
                if (!isnan(x)) x = (x == 0.0) ? 1.0 : 0.0;
            a.unit = Unit{};
            return a;
        }
        case ExprNode::Binary:
            return binary(n.text, eval(*n.args[0]), eval(*n.args[1]));
        case ExprNode::Call:
            return call(n);
        }
        return {};
    }

private:
    static void noString(const BasicValue<T>& v) {
        if (v.isString) throw EvalError(loc("una stringa non può essere usata come numero"));
    }

    // What a sheet or a fit gives is made of doubles, with their low halves apart.
    static BasicValue<T> given(Value&& v) {
        if constexpr (!kIsQuad<T>) {
            v.lo.clear();
            return std::move(v);  // complex numbers and all
        } else {
            BasicValue<T> r;
            r.unit = v.unit;
            r.scalar = v.scalar;
            r.cx = std::move(v.cx);
            r.v.resize(v.v.size());
            for (size_t k = 0; k < v.v.size(); ++k) r.v[k] = Quad(v.v[k], k < v.lo.size() ? v.lo[k] : 0.0);
            return r;
        }
    }

    BasicValue<T> ident(const std::string& name) {
        Value v;
        if (name[0] == '$') {
            if (ctx.constant(name.substr(1), v)) return given(std::move(v));
            throw EvalError(loc("costante sconosciuta '") + name + "'");
        }
        if (ctx.variable(name, v)) return given(std::move(v));
        if (name == "i") {
            std::vector<T> idx(ctx.rows());
            for (size_t k = 0; k < idx.size(); ++k) idx[k] = static_cast<T>(k + 1);
            return BasicValue<T>::vector(std::move(idx));
        }
        if (ctx.column(name, v)) return given(std::move(v));
        for (const ConstantInfo& c : kConstants)
            if (name == c.name) {
                BasicValue<T> r = BasicValue<T>::number(c.value);
                if constexpr (kIsQuad<T>)
                    r.v[0] = name == "pi" || name == "pigreco" ? quadPi() : name == "e" ? quadE() : quadFromDecimal(c.value);
                if (*c.unit) r.unit = parseUnit(c.unit).unit;
                return r;
            }
        if (Value c; ctx.constant(name, c)) throw EvalError("'" + name + loc("' è una costante del progetto: scrivi $") + name);
        throw EvalError(loc("nome sconosciuto '") + name + "'");
    }

    BasicValue<T> binary(const std::string& op, BasicValue<T> a, BasicValue<T> b) {
        noString(a);
        noString(b);
        if (op == "+" || op == "-") {
            Unit u = commonUnit(a, b, op == "+" ? loc("una somma") : loc("una differenza"));
            if (op == "+") return elementwise(a, b, [](T x, T y) { return x + y; }, u, [](CQuad x, CQuad y) { return x + y; });
            return elementwise(a, b, [](T x, T y) { return x - y; }, u, [](CQuad x, CQuad y) { return x - y; });
        }
        if (op == "*") {
            BasicValue<T> r = elementwise(a, b, [](T x, T y) { return x * y; }, a.unit * b.unit,
                                [](CQuad x, CQuad y) { return x * y; });
            foldDimensionless(r);
            return r;
        }
        if (op == "/") {
            BasicValue<T> r = elementwise(a, b, [](T x, T y) -> T {
                if (y == 0.0 && (!isnan(x) || markOf(x) == Mark::Complex)) return T(marked(Mark::DivZero));
                return x / y;
            }, a.unit / b.unit, [](CQuad x, CQuad y) { return x / y; });
            foldDimensionless(r);
            return r;
        }
        if (op == "^") {
            std::vector<T> e = plainNumbers(b, ctx, "^");
            b.v = e;
            for (CQuad& z : b.cx)
                if (b.unit.dimensionless()) z = z * CQuad(quadFactor(b.unit.factor));
            Unit u;
            if (!a.unit.isPlain()) {
                if (!b.scalar) throw EvalError(loc("l'esponente di una grandezza con unità deve essere un numero singolo"));
                u = a.unit.pow(static_cast<double>(b.at(0))) * Unit{};  // named again: s^-1 is Hz
            }
            BasicValue<T> r = elementwise(a, b, [](T x, T y) -> T {
                if (x == 0.0 && y < 0.0) return T(marked(Mark::DivZero));
                return pow(x, y);
            }, u, [](CQuad x, CQuad y) { return pow(x, y); });
            foldDimensionless(r);
            return r;
        }
        if (op == "&&" || op == "||") {
            bool isAnd = op == "&&";
            return elementwise(a, b, [isAnd](T x, T y) -> T {
                if (isnan(x) || isnan(y)) return T(kNaN);
                bool r = isAnd ? (x != 0 && y != 0) : (x != 0 || y != 0);
                return r ? 1.0 : 0.0;
            }, Unit{});
        }
        commonUnit(a, b, loc("un confronto"));
        std::function<bool(T, T)> f;
        if (op == "<") f = [](T x, T y) { return x < y; };
        else if (op == ">") f = [](T x, T y) { return x > y; };
        else if (op == "<=") f = [](T x, T y) { return x <= y; };
        else if (op == ">=") f = [](T x, T y) { return x >= y; };
        else if (op == "==") f = [](T x, T y) { return x == y; };
        else f = [](T x, T y) { return x != y; };
        return elementwise(a, b, [f](T x, T y) -> T {
            if (isnan(x) || isnan(y)) return T(kNaN);
            return f(x, y) ? 1.0 : 0.0;
        }, Unit{});
    }

    BasicValue<T> call(const ExprNode& n) {
        const std::string& fn = n.text;
        // col() takes a string or position before evaluation of names
        if (fn == "col") {
            requireArgs(fn, n.args.size(), 1, 1);
            BasicValue<T> a = eval(*n.args[0]);
            Value v;
            if (a.isString) {
                if (ctx.column(a.str, v)) return given(std::move(v));
                throw EvalError(loc("colonna sconosciuta \"") + a.str + "\"");
            }
            int k = static_cast<int>(lround(scalarOf(a, "col")));
            if (ctx.columnAt(k, v)) return given(std::move(v));
            throw EvalError(loc("colonna numero ") + std::to_string(k) + loc(" inesistente"));
        }
        std::vector<BasicValue<T>> a;
        for (const auto& arg : n.args) a.push_back(eval(*arg));
        if (fn != "to")
            for (const BasicValue<T>& v : a) noString(v);
        return function(fn, a);
    }

    static BasicValue<T> cells(const std::string& name, const BasicValue<T>& c, const BasicValue<T>& row) {
        if (!row.unit.isPlain()) throw EvalError(name + loc("(): il numero di riga non può avere un'unità"));
        std::vector<T> o(row.v.size(), T(kNaN));
        for (size_t k = 0; k < o.size(); ++k) {
            const T r = row.v[k];
            if (isfinite(r) && r != floor(r)) throw EvalError(name + loc("(): la riga deve essere un numero intero"));
            if (r >= 1 && r <= static_cast<T>(c.v.size())) o[k] = c.v[static_cast<size_t>(r) - 1];
        }
        BasicValue<T> out;
        out.unit = c.unit;
        out.scalar = row.scalar;
        out.v = std::move(o);
        for (size_t k = 0; k < out.v.size(); ++k)
            if (markOf(out.v[k]) == Mark::Complex) out.set(k, c.cat(static_cast<size_t>(row.v[k]) - 1));
        if (row.scalar) {
            if (isnan(out.v[0]) && markOf(out.v[0]) == Mark::None) {
                const T r = row.v[0];
                throw EvalError(loc("la cella ") + name + "(" + (isfinite(r) ? std::to_string(lround(r)) : "?") + loc(") è vuota o non esiste"));
            }
        }
        return out;
    }

    BasicValue<T> math1(const std::string& fn, const std::vector<BasicValue<T>>& a, T (*f)(T)) {
        requireArgs(fn, a.size(), 1, 1);
        std::vector<T> x = plainNumbers(a[0], ctx, fn.c_str());
        BasicValue<T> r = sameShape(a[0], x);
        const Quad k = a[0].unit.dimensionless() ? quadFactor(a[0].unit.factor) : Quad(1.0);
        const auto fc = complexFunction(fn);
        static const std::set<std::string> kPoles = {"cot", "csc", "coth", "csch"};
        for (size_t i = 0; i < x.size(); ++i) {
            r.v[i] = f(x[i]);
            if (kPoles.count(fn) && x[i] == 0.0) r.v[i] = T(marked(Mark::DivZero));
            if (!isnan(r.v[i]) || markOf(r.v[i]) == Mark::DivZero) continue;
            const double h = static_cast<double>(x[i]);
            if (fc && markOf(h) == Mark::Complex) r.set(i, fc(a[0].cat(i) * CQuad(k)));
            else if (fc && !std::isnan(h)) r.set(i, fc(CQuad(Quad(x[i]))));
            else r.v[i] = T(inherited(h, 0.0));
        }
        return r;
    }

    // The functions that go on outside the real numbers: sqrt(-1), ln(-1), asin(2)...
    static CQuad (*complexFunction(const std::string& fn))(CQuad) {
        using C = CQuad (*)(CQuad);
        static const std::unordered_map<std::string, C> k = {
            {"exp", [](CQuad z) { return exp(z); }},     {"ln", [](CQuad z) { return log(z); }},
            {"log", [](CQuad z) { return log(z) / CQuad(log(Quad(10.0))); }},
            {"log10", [](CQuad z) { return log(z) / CQuad(log(Quad(10.0))); }},
            {"log2", [](CQuad z) { return log(z) / CQuad(log(Quad(2.0))); }},
            {"log1p", [](CQuad z) { return log(z + CQuad(1.0)); }},
            {"expm1", [](CQuad z) { return exp(z) - CQuad(1.0); }},
            {"exp10", [](CQuad z) { return pow(CQuad(10.0), z); }},
            {"sqrt", [](CQuad z) { return sqrt(z); }},
            {"cbrt", [](CQuad z) { return pow(z, CQuad(Quad(1.0) / Quad(3.0))); }},
            {"sin", [](CQuad z) { return sin(z); }},     {"cos", [](CQuad z) { return cos(z); }},
            {"tan", [](CQuad z) { return tan(z); }},     {"asin", [](CQuad z) { return asin(z); }},
            {"acos", [](CQuad z) { return acos(z); }},   {"atan", [](CQuad z) { return atan(z); }},
            {"sinh", [](CQuad z) { return sinh(z); }},   {"cosh", [](CQuad z) { return cosh(z); }},
            {"tanh", [](CQuad z) { return tanh(z); }},   {"asinh", [](CQuad z) { return asinh(z); }},
            {"acosh", [](CQuad z) { return acosh(z); }}, {"atanh", [](CQuad z) { return atanh(z); }},
        };
        const auto it = k.find(fn);
        return it == k.end() ? nullptr : it->second;
    }

    // The function, then its cells that are not numbers: errors stay errors.
    BasicValue<T> function(const std::string& fn, std::vector<BasicValue<T>>& a) {
        const bool complexIn = std::any_of(a.begin(), a.end(), [](const auto& v) { return !v.cx.empty(); });
        const std::vector<BasicValue<T>> in = a;
        BasicValue<T> r = compute(fn, a);
        if (!isFunction(fn)) return r;  // a cell, C(1)
        static const std::set<std::string> kComplex = {"if", "to", "abs", "re", "im", "arg", "conj", "sqr", "pow", "logn", "isnan"};
        if (complexIn && !complexFunction(fn) && !kComplex.count(fn)) ctx.warn(fn + loc("(): i valori complessi sono saltati"));
        static const std::set<std::string> kMoves = {"shift", "rev", "sort", "interp", "diff", "if", "isnan", "seq", "linspace", "logspace"};
        if (!in.empty() && !kMoves.count(fn)) {
            const auto& v0 = in[0].v;
            if (r.v.size() == v0.size() && r.scalar == in[0].scalar) {
                for (size_t i = 0; i < r.v.size(); ++i)
                    if (isnan(r.v[i]) && markOf(r.v[i]) == Mark::None && markOf(v0[i]) != Mark::None)
                        r.v[i] = T(inherited(static_cast<double>(v0[i]), 0.0));
            } else if (r.scalar && r.v.size() == 1 && isnan(r.v[0]) &&
                       std::any_of(v0.begin(), v0.end(), [](const T& x) { return !isnan(x); })) {
                r.v[0] = T(marked(Mark::NotANumber));  // std of one number
            }
        }
        // a complex number moved away from its value
        if (r.cx.size() != r.v.size())
            for (T& x : r.v)
                if (markOf(x) == Mark::Complex) x = T(marked(Mark::NotANumber));
        return r;
    }

    BasicValue<T> compute(const std::string& fn, std::vector<BasicValue<T>>& a) {
        using F1 = T (*)(T);
        static const std::unordered_map<std::string, F1> kMath = {
            {"exp", [](T x) { return exp(x); }},   {"ln", [](T x) { return log(x); }},
            {"log", [](T x) { return log10(x); }}, {"log10", [](T x) { return log10(x); }},
            {"log2", [](T x) { return log2(x); }}, {"sin", [](T x) { return sin(x); }},
            {"cos", [](T x) { return cos(x); }},   {"tan", [](T x) { return tan(x); }},
            {"asin", [](T x) { return asin(x); }}, {"acos", [](T x) { return acos(x); }},
            {"atan", [](T x) { return atan(x); }}, {"sinh", [](T x) { return sinh(x); }},
            {"cosh", [](T x) { return cosh(x); }}, {"tanh", [](T x) { return tanh(x); }},
            {"asinh", [](T x) { return asinh(x); }}, {"acosh", [](T x) { return acosh(x); }},
            {"atanh", [](T x) { return atanh(x); }}, {"erf", [](T x) { return erf(x); }},
            {"erfc", [](T x) { return erfc(x); }}, {"gamma", [](T x) { return tgamma(x); }},
            {"lgamma", [](T x) { return lgamma(x); }},
            {"degrees", [](T x) { return x * 180.0 / piOf<T>(); }},
            {"radians", [](T x) { return x * piOf<T>() / 180.0; }},
            {"exp10", [](T x) { return pow(T(10.0), x); }}, {"log1p", [](T x) { return log1p(x); }},
            {"expm1", [](T x) { return expm1(x); }},
            {"cot", [](T x) { return 1.0 / tan(x); }}, {"sec", [](T x) { return 1.0 / cos(x); }},
            {"csc", [](T x) { return 1.0 / sin(x); }},
            {"acot", [](T x) { return piOf<T>() / 2 - atan(x); }},
            {"coth", [](T x) { return 1.0 / tanh(x); }}, {"sech", [](T x) { return 1.0 / cosh(x); }},
            {"csch", [](T x) { return 1.0 / sinh(x); }},
            {"sind", [](T x) { return sin(x * piOf<T>() / 180.0); }},
            {"cosd", [](T x) { return cos(x * piOf<T>() / 180.0); }},
            {"tand", [](T x) { return tan(x * piOf<T>() / 180.0); }},
            {"asind", [](T x) { return asin(x) * 180.0 / piOf<T>(); }},
            {"acosd", [](T x) { return acos(x) * 180.0 / piOf<T>(); }},
            {"atand", [](T x) { return atan(x) * 180.0 / piOf<T>(); }},
            {"fact", [](T x) { return x < 0 || x != floor(x) ? T(kNaN) : tgamma(x + 1); }},
            {"logistic", [](T x) { return 1.0 / (1.0 + exp(-x)); }},
        };
        if (auto it = kMath.find(fn); it != kMath.end()) return math1(fn, a, it->second);

        // ---- parts of complex numbers
        if (fn == "re" || fn == "im" || fn == "arg" || fn == "conj") {
            requireArgs(fn, a.size(), 1, 1);
            BasicValue<T> r = sameShape(a[0], a[0].v, fn == "arg" ? Unit{} : a[0].unit);
            if (fn == "conj") r.cx = a[0].cx;
            for (size_t i = 0; i < r.v.size(); ++i) {
                if (markOf(a[0].v[i]) != Mark::Complex && isnan(a[0].v[i])) continue;
                const CQuad z = a[0].cat(i);
                if (fn == "conj") r.set(i, {z.re, -z.im});
                else r.v[i] = static_cast<T>(fn == "re" ? z.re : fn == "im" ? z.im : arg(z));
            }
            return r;
        }

        // ---- unit-preserving row functions
        if (fn == "trunc" || fn == "int" || fn == "frac") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> x = a[0].v;
            for (T& v : x) v = fn == "frac" ? v - trunc(v) : trunc(v);
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "sqr") {
            requireArgs(fn, a.size(), 1, 1);
            return binary("^", a[0], BasicValue<T>::number(2));
        }
        if (fn == "signif") {
            requireArgs(fn, a.size(), 2, 2);
            int d = static_cast<int>(lround(scalarOf(a[1], "signif")));
            std::vector<T> x = a[0].v;
            for (T& v : x)
                if (isfinite(v) && v != 0 && d > 0) {
                    T m = pow(T(10.0), d - 1 - static_cast<int>(floor(log10(fabs(v)))));
                    v = round(v * m) / m;
                }
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "clip") {
            requireArgs(fn, a.size(), 3, 3);
            Unit u = commonUnit(a[0], a[1], "clip()");
            commonUnit(a[0], a[2], "clip()");
            BasicValue<T> r = a[0];
            r.unit = u;
            for (size_t i = 0; i < r.v.size(); ++i) {
                T lo = a[1].at(i), hi = a[2].at(i), v = r.v[i];
                if (!isnan(v)) r.v[i] = std::min(std::max(v, lo), hi);
            }
            return r;
        }
        if (fn == "comb" || fn == "perm" || fn == "logn" || fn == "gcd" || fn == "lcm") {
            requireArgs(fn, a.size(), 2, 2);
            std::vector<T> x = plainNumbers(a[0], ctx, fn.c_str()), y = plainNumbers(a[1], ctx, fn.c_str());
            BasicValue<T> px = sameShape(a[0], std::move(x)), py = sameShape(a[1], std::move(y));
            px.cx = a[0].cx;
            py.cx = a[1].cx;
            px.unit = Unit{};
            py.unit = Unit{};
            if (fn == "logn") return elementwise(px, py, [](T v, T b) { return log(v) / log(b); }, Unit{},
                                                  [](CQuad v, CQuad b) { return log(v) / log(b); });
            if (fn == "gcd" || fn == "lcm") {
                bool g = fn == "gcd";
                return elementwise(px, py, [g](T p, T q) -> T {
                    if (isnan(p) || isnan(q) || p != floor(p) || q != floor(q)) return T(kNaN);
                    long long m = std::llabs(llround(p)), n = std::llabs(llround(q));
                    long long d = std::gcd(m, n);
                    return g ? static_cast<T>(d) : (d ? static_cast<T>(m / d * n) : 0.0);
                }, Unit{});
            }
            bool c = fn == "comb";
            return elementwise(px, py, [c](T n, T k) -> T {
                if (isnan(n) || isnan(k) || k < 0 || k > n || n != floor(n) || k != floor(k)) return T(kNaN);
                T r = lgamma(n + 1) - lgamma(n - k + 1) - (c ? lgamma(k + 1) : 0.0);
                return round(exp(r));
            }, Unit{});
        }
        if (fn == "abs" || fn == "floor" || fn == "ceil" || fn == "sign") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> x = a[0].v;
            if (fn == "abs")
                for (size_t i = 0; i < x.size(); ++i)
                    if (markOf(x[i]) == Mark::Complex) x[i] = static_cast<T>(abs(a[0].cat(i)));
            for (T& v : x) {
                if (isnan(v)) continue;
                if (fn == "abs") v = fabs(v);
                else if (fn == "floor") v = floor(v);
                else if (fn == "ceil") v = ceil(v);
                else v = isnan(v) ? T(kNaN) : (v > 0) - (v < 0);
            }
            return sameShape(a[0], std::move(x), fn == "sign" ? Unit{} : a[0].unit);
        }
        if (fn == "round") {
            requireArgs(fn, a.size(), 1, 2);
            T d = a.size() > 1 ? scalarOf(a[1], "round") : 0.0;
            T m = pow(T(10.0), d);
            std::vector<T> x = a[0].v;
            for (T& v : x) v = round(v * m) / m;
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "sqrt" || fn == "cbrt") {
            requireArgs(fn, a.size(), 1, 1);
            const double k = fn == "sqrt" ? 0.5 : 1.0 / 3.0;
            std::vector<T> x = a[0].v;
            for (T& v : x) v = fn == "sqrt" ? sqrt(v) : cbrt(v);
            BasicValue<T> r = sameShape(a[0], std::move(x), a[0].unit.isPlain() ? Unit{} : a[0].unit.pow(k));
            for (size_t i = 0; i < r.v.size(); ++i) {
                const T was = a[0].v[i];
                if (!isnan(r.v[i])) continue;
                if (!isnan(was) || markOf(was) == Mark::Complex) r.set(i, complexFunction(fn)(a[0].cat(i)));
                else r.v[i] = T(inherited(static_cast<double>(was), 0.0));
            }
            foldDimensionless(r);
            return r;
        }
        if (fn == "pow") {
            requireArgs(fn, a.size(), 2, 2);
            return binary("^", a[0], a[1]);
        }
        if (fn == "atan2" || fn == "hypot" || fn == "mod") {
            requireArgs(fn, a.size(), 2, 2);
            Unit u = commonUnit(a[0], a[1], fn.c_str());
            if (fn == "atan2") return elementwise(a[0], a[1], [](T y, T x) { return atan2(y, x); }, Unit{});
            if (fn == "hypot") return elementwise(a[0], a[1], [](T y, T x) { return hypot(y, x); }, u);
            return elementwise(a[0], a[1], [](T y, T x) { return x == 0.0 && !isnan(y) ? T(marked(Mark::DivZero)) : fmod(y, x); }, u);
        }
        if (fn == "if") {
            requireArgs(fn, a.size(), 3, 3);
            Unit u = commonUnit(a[1], a[2], "if()");
            BasicValue<T> r;
            r.unit = u;
            r.scalar = a[0].scalar && a[1].scalar && a[2].scalar;
            size_t n = r.scalar ? 1 : std::max({a[0].scalar ? 0 : a[0].v.size(), a[1].scalar ? 0 : a[1].v.size(),
                                                a[2].scalar ? 0 : a[2].v.size()});
            r.v.resize(n);
            for (size_t i = 0; i < n; ++i) {
                T c = a[0].at(i);
                const BasicValue<T>& from = c != 0 ? a[1] : a[2];
                if (isnan(c)) r.v[i] = markOf(c) == Mark::None ? T(kNaN) : T(inherited(static_cast<double>(c), 0.0));
                else if (markOf(from.at(i)) == Mark::Complex) r.set(i, from.cat(i));
                else r.v[i] = from.at(i);
            }
            return r;
        }
        if (fn == "isnan") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> x = a[0].v;
            for (T& v : x) v = isnan(v) && markOf(v) != Mark::Complex ? 1.0 : 0.0;
            return sameShape(a[0], std::move(x));
        }
        if ((fn == "min" || fn == "max") && a.size() == 2) {
            Unit u = commonUnit(a[0], a[1], fn.c_str());
            bool mx = fn == "max";
            return elementwise(a[0], a[1], [mx](T x, T y) -> T {
                if (isnan(x)) return y;
                if (isnan(y)) return x;
                return mx ? std::max(x, y) : std::min(x, y);
            }, u);
        }

        // ---- aggregates (NaN ignored)
        static const char* kAgg[] = {"sum", "mean", "avg", "average", "median", "std", "var", "min", "max", "count",
                                     "rms", "first", "last", "range", "sem", "prod", "sumsq", "geomean", "harmean",
                                     "mode", "skew", "kurt", "iqr", "mad", "cv", "stdp", "varp"};
        for (const char* g : kAgg)
            if (fn == g) return aggregate(fn, a);
        if (fn == "percentile") {
            requireArgs(fn, a.size(), 2, 2);
            return BasicValue<T>::number(percentile(a[0].v, scalarOf(a[1], "percentile")), a[0].unit);
        }
        if (fn == "quantile") {
            requireArgs(fn, a.size(), 2, 2);
            return BasicValue<T>::number(percentile(a[0].v, 100.0 * scalarOf(a[1], "quantile")), a[0].unit);
        }
        if (fn == "quartile") {
            requireArgs(fn, a.size(), 2, 2);
            return BasicValue<T>::number(percentile(a[0].v, 25.0 * scalarOf(a[1], "quartile")), a[0].unit);
        }

        // ---- cumulative and whole-column transforms
        if (fn == "cumprod" || fn == "cummax" || fn == "cummin" || fn == "cummean") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> o = fn == "cumprod" ? plainNumbers(a[0], ctx, "cumprod") : a[0].v;
            T acc = fn == "cumprod" ? 1.0 : T(kNaN), s = 0;
            int n = 0;
            for (T& x : o) {
                if (isnan(x)) continue;
                if (fn == "cumprod") acc *= x;
                else if (fn == "cummax") acc = isnan(acc) ? x : std::max(acc, x);
                else if (fn == "cummin") acc = isnan(acc) ? x : std::min(acc, x);
                else { s += x; acc = s / ++n; }
                x = acc;
            }
            return BasicValue<T>::vector(std::move(o), fn == "cumprod" ? Unit{} : a[0].unit);
        }
        if (fn == "zscore" || fn == "rank") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> v = finite(a[0].v), o = a[0].v;
            if (fn == "zscore") {
                T n = static_cast<T>(v.size()), m = n ? std::accumulate(v.begin(), v.end(), T(0.0)) / n : T(kNaN), ss = 0;
                for (T x : v) ss += (x - m) * (x - m);
                T sd = v.size() > 1 ? sqrt(ss / (n - 1)) : T(kNaN);
                for (T& x : o)
                    if (!isnan(x)) x = sd == 0.0 ? T(marked(Mark::DivZero)) : isnan(sd) ? T(marked(Mark::NotANumber)) : (x - m) / sd;
            } else {  // 1 = smallest; ties get the mean rank
                std::sort(v.begin(), v.end());
                for (T& x : o) {
                    if (isnan(x)) continue;
                    auto lo = std::lower_bound(v.begin(), v.end(), x), hi = std::upper_bound(v.begin(), v.end(), x);
                    x = 0.5 * static_cast<T>((lo - v.begin()) + (hi - v.begin()) + 1);
                }
            }
            return BasicValue<T>::vector(std::move(o), Unit{});
        }

        // ---- vector functions
        if (fn == "diff") {
            requireArgs(fn, a.size(), 1, 1);
            const auto& v = a[0].v;
            std::vector<T> o;
            for (size_t i = 0; i + 1 < v.size(); ++i) o.push_back(v[i + 1] - v[i]);
            return BasicValue<T>::vector(std::move(o), a[0].unit);
        }
        if (fn == "cumsum") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> o = a[0].v;
            T s = 0;
            for (T& x : o) {
                if (!isnan(x)) s += x;
                x = isnan(x) ? T(kNaN) : s;
            }
            return BasicValue<T>::vector(std::move(o), a[0].unit);
        }
        if (fn == "deriv") {
            requireArgs(fn, a.size(), 1, 2);
            size_t n = a[0].v.size();
            Unit xu;
            std::vector<T> x = xOrIndex(a, 1, n, xu);
            const auto& y = a[0].v;
            std::vector<T> d(n, T(kNaN));
            if (n >= 2) {
                d[0] = (y[1] - y[0]) / (x[1] - x[0]);
                d[n - 1] = (y[n - 1] - y[n - 2]) / (x[n - 1] - x[n - 2]);
                for (size_t i = 1; i + 1 < n; ++i) {
                    T h1 = x[i] - x[i - 1], h2 = x[i + 1] - x[i];
                    d[i] = -h2 / (h1 * (h1 + h2)) * y[i - 1] + (h2 - h1) / (h1 * h2) * y[i] +
                           h1 / (h2 * (h1 + h2)) * y[i + 1];
                }
            }
            // two rows with the same x
            for (size_t i = 0; n >= 2 && i < n; ++i) {
                if (isfinite(d[i])) continue;
                bool known = true;
                for (size_t k = i ? i - 1 : 0; k <= std::min(i + 1, n - 1); ++k) known = known && isfinite(y[k]) && isfinite(x[k]);
                if (known) d[i] = T(marked(Mark::DivZero));
            }
            BasicValue<T> r = BasicValue<T>::vector(std::move(d), a[0].unit / xu);
            foldDimensionless(r);
            return r;
        }
        if (fn == "integ" || fn == "trapz") {
            requireArgs(fn, a.size(), 1, 2);
            size_t n = a[0].v.size();
            Unit xu;
            std::vector<T> x = xOrIndex(a, 1, n, xu);
            const auto& y = a[0].v;
            std::vector<T> c(n, T(kNaN));
            T s = 0;
            if (n) c[0] = 0;
            for (size_t i = 1; i < n; ++i) {
                T seg = 0.5 * (y[i] + y[i - 1]) * (x[i] - x[i - 1]);
                if (!isnan(seg)) s += seg;
                c[i] = s;
            }
            Unit u = a[0].unit * xu;
            BasicValue<T> r = fn == "trapz" ? BasicValue<T>::number(s, u) : BasicValue<T>::vector(std::move(c), u);
            foldDimensionless(r);
            return r;
        }
        if (fn == "smooth") {
            requireArgs(fn, a.size(), 2, 2);
            int w = static_cast<int>(lround(scalarOf(a[1], "smooth")));
            if (w < 1) throw EvalError(loc("smooth(): la finestra deve essere almeno 1"));
            const auto& y = a[0].v;
            int n = static_cast<int>(y.size()), h = w / 2;
            std::vector<T> o(y.size(), T(kNaN));
            for (int i = 0; i < n; ++i) {
                T s = 0;
                int c = 0;
                for (int k = std::max(0, i - h); k <= std::min(n - 1, i + h); ++k)
                    if (!isnan(y[k])) { s += y[k]; ++c; }
                o[i] = c ? s / c : T(kNaN);
            }
            return BasicValue<T>::vector(std::move(o), a[0].unit);
        }
        if (fn == "interp") {
            requireArgs(fn, a.size(), 3, 3);
            BasicValue<T> xn = a[0];
            commonUnit(a[1], xn, "interp()");
            std::vector<std::pair<T, T>> pts;
            for (size_t i = 0; i < std::min(a[1].v.size(), a[2].v.size()); ++i)
                if (!isnan(a[1].v[i]) && !isnan(a[2].v[i])) pts.push_back({a[1].v[i], a[2].v[i]});
            std::sort(pts.begin(), pts.end());
            std::vector<T> o(xn.v.size(), T(kNaN));
            for (size_t i = 0; i < xn.v.size(); ++i) {
                T q = xn.v[i];
                if (pts.size() < 2 || isnan(q) || q < pts.front().first || q > pts.back().first) continue;
                auto it = std::lower_bound(pts.begin(), pts.end(), std::make_pair(q, -T(HUGE_VAL)));
                if (it == pts.begin()) { o[i] = it->second; continue; }
                auto lo = it - 1;
                T t = (it->first == lo->first) ? 0.0 : (q - lo->first) / (it->first - lo->first);
                o[i] = lo->second + t * (it->second - lo->second);
            }
            return sameShape(xn, std::move(o), a[2].unit);
        }
        if (fn == "rev" || fn == "sort") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<T> o = a[0].v;
            if (fn == "rev") std::reverse(o.begin(), o.end());
            else std::stable_sort(o.begin(), o.end(), [](T x, T y) {
                if (isnan(y)) return !isnan(x);
                return x < y;
            });
            return sameShape(a[0], std::move(o), a[0].unit);
        }
        if (fn == "shift") {
            requireArgs(fn, a.size(), 2, 2);
            long k = lround(scalarOf(a[1], "shift"));
            const auto& y = a[0].v;
            long n = static_cast<long>(y.size());
            std::vector<T> o(y.size(), T(kNaN));
            for (long i = 0; i < n; ++i)
                if (i - k >= 0 && i - k < n) o[i] = y[i - k];
            return BasicValue<T>::vector(std::move(o), a[0].unit);
        }
        if (fn == "norm") {
            requireArgs(fn, a.size(), 1, 1);
            T m = 0;
            for (T x : a[0].v)
                if (!isnan(x)) m = std::max(m, fabs(x));
            std::vector<T> o = a[0].v;
            for (T& x : o)
                if (!isnan(x)) x = m > 0 ? x / m : T(marked(Mark::DivZero));
            return sameShape(a[0], std::move(o));
        }
        if (fn == "linspace" || fn == "logspace") {
            requireArgs(fn, a.size(), 3, 3);
            BasicValue<T> b = a[1];
            Unit u = fn == "linspace" ? commonUnit(a[0], b, "linspace()") : Unit{};
            T x0 = scalarOf(a[0], fn.c_str()), x1 = scalarOf(b, fn.c_str());
            long n = lround(scalarOf(a[2], fn.c_str()));
            if (n < 1 || n > 10000000) throw EvalError(fn + loc("(): numero di punti non valido"));
            std::vector<T> o(static_cast<size_t>(n));
            for (long i = 0; i < n; ++i) {
                T t = n == 1 ? 0.0 : static_cast<T>(i) / static_cast<T>(n - 1);
                T v = x0 + t * (x1 - x0);
                o[static_cast<size_t>(i)] = fn == "logspace" ? pow(T(10.0), v) : v;
            }
            return BasicValue<T>::vector(std::move(o), u);
        }
        if (fn == "seq") {
            requireArgs(fn, a.size(), 2, 3);
            BasicValue<T> b = a[1];
            Unit u = commonUnit(a[0], b, "seq()");
            T x0 = scalarOf(a[0], "seq"), x1 = scalarOf(b, "seq");
            T st = 1.0;
            if (a.size() > 2) {
                BasicValue<T> s = a[2];
                commonUnit(a[0], s, "seq()");
                st = scalarOf(s, "seq");
            }
            if (st == 0 || (x1 - x0) / st < 0) throw EvalError(loc("seq(): passo non valido"));
            T cnt = floor((x1 - x0) / st + 1e-9) + 1;
            if (cnt > 1e7) throw EvalError(loc("seq(): troppi punti"));
            std::vector<T> o(static_cast<size_t>(cnt));
            for (size_t i = 0; i < o.size(); ++i) o[i] = x0 + st * static_cast<T>(i);
            return BasicValue<T>::vector(std::move(o), u);
        }
        if (fn == "rnd" || fn == "grnd") {
            requireArgs(fn, a.size(), 0, 0);
            std::vector<T> o(ctx.rows());
            std::uniform_real_distribution<double> uni(0.0, 1.0);
            std::normal_distribution<double> nor(0.0, 1.0);
            for (T& x : o) x = fn == "rnd" ? uni(ctx.rng) : nor(ctx.rng);
            return BasicValue<T>::vector(std::move(o));
        }
        if (fn == "nrows") {
            requireArgs(fn, a.size(), 0, 0);
            return BasicValue<T>::number(static_cast<T>(ctx.rows()));
        }
        if (fn == "to") {
            requireArgs(fn, a.size(), 2, 2);
            if (!a[1].isString) throw EvalError(loc("to(): il secondo argomento è un'unità tra virgolette, es. to(A, \"mA\")"));
            noString(a[0]);
            UnitParse up = parseUnit(a[1].str);
            if (!up.ok) throw EvalError(loc("to(): unità non valida \"") + a[1].str + "\": " + up.error);
            BasicValue<T> r = a[0];
            if (r.unit.isPlain()) { r.unit = up.unit; return r; }
            if (!r.unit.compatible(up.unit))
                throw EvalError("to(): " + r.unit.pretty() + loc(" non si converte in ") + up.unit.pretty());
            for (T& x : r.v) x = convertTo(x, r.unit, up.unit);
            convertComplex(r, r.unit, up.unit);
            r.unit = up.unit;
            return r;
        }
        // not a function: a cell of a column, C(1); with a column of rows, C(i+1), one cell per row
        if (Value c; a.size() == 1 && ctx.column(fn, c)) return cells(fn, given(std::move(c)), a[0]);
        throw EvalError(loc("funzione sconosciuta '") + fn + "'");
    }

    BasicValue<T> aggregate(const std::string& fn, const std::vector<BasicValue<T>>& a) {
        requireArgs(fn, a.size(), 1, 1);
        std::vector<T> v = finite(a[0].v);
        const Unit& u = a[0].unit;
        size_t n = v.size();
        auto mean = [&] { return n ? std::accumulate(v.begin(), v.end(), T(0.0)) / static_cast<T>(n) : T(kNaN); };
        auto var = [&]() -> T {
            if (n < 2) return T(kNaN);
            T m = mean(), s = 0;
            for (T x : v) s += (x - m) * (x - m);
            return s / static_cast<T>(n - 1);
        };
        auto sqUnit = [&](T x) {
            BasicValue<T> r = BasicValue<T>::number(x, u.pow(2));
            foldDimensionless(r);
            return r;
        };
        auto moment = [&](int k) {  // central moment / std^k (population)
            T m = mean(), m2 = 0, mk = 0;
            for (T x : v) {
                m2 += (x - m) * (x - m);
                mk += pow(x - m, k);
            }
            m2 /= static_cast<T>(n);
            mk /= static_cast<T>(n);
            return mk / pow(m2, k / 2.0);
        };
        if (fn == "sum") return BasicValue<T>::number(std::accumulate(v.begin(), v.end(), T(0.0)), u);
        if (fn == "mean" || fn == "avg" || fn == "average") return BasicValue<T>::number(mean(), u);
        if (fn == "sumsq") {
            T s = 0;
            for (T x : v) s += x * x;
            return sqUnit(s);
        }
        if (fn == "stdp" || fn == "varp") {
            T m = mean(), s = 0;
            for (T x : v) s += (x - m) * (x - m);
            T vp = n ? s / static_cast<T>(n) : T(kNaN);
            return fn == "stdp" ? BasicValue<T>::number(sqrt(vp), u) : sqUnit(vp);
        }
        if (fn == "prod") {
            T p = 1;
            for (T x : v) p *= x;
            BasicValue<T> r = BasicValue<T>::number(p, u.isPlain() ? Unit{} : u.pow(static_cast<double>(n)));
            foldDimensionless(r);
            return r;
        }
        if (fn == "geomean" || fn == "harmean") {
            T s = 0;
            for (T x : v) {
                if (x <= 0) return BasicValue<T>::number(T(kNaN), u);
                s += fn == "geomean" ? log(x) : 1.0 / x;
            }
            T r = !n ? T(kNaN) : fn == "geomean" ? exp(s / static_cast<T>(n)) : static_cast<T>(n) / s;
            return BasicValue<T>::number(r, u);
        }
        if (fn == "mode") {  // the most frequent value (the smallest of equals)
            std::vector<T> w = v;
            std::sort(w.begin(), w.end());
            T best = T(kNaN);
            size_t bestN = 0;
            for (size_t i = 0; i < w.size();) {
                size_t j = i;
                while (j < w.size() && w[j] == w[i]) ++j;
                if (j - i > bestN) { bestN = j - i; best = w[i]; }
                i = j;
            }
            return BasicValue<T>::number(best, u);
        }
        if (fn == "skew") return BasicValue<T>::number(n > 2 ? moment(3) : T(kNaN));
        if (fn == "kurt") return BasicValue<T>::number(n > 3 ? moment(4) - 3.0 : T(kNaN));
        if (fn == "iqr") return BasicValue<T>::number(percentile(v, 75) - percentile(v, 25), u);
        if (fn == "mad") {
            T med = percentile(v, 50);
            std::vector<T> d;
            for (T x : v) d.push_back(fabs(x - med));
            return BasicValue<T>::number(percentile(d, 50), u);
        }
        if (fn == "cv") return BasicValue<T>::number(100.0 * sqrt(var()) / mean());
        if (fn == "median") return BasicValue<T>::number(percentile(v, 50), u);
        if (fn == "std") return BasicValue<T>::number(sqrt(var()), u);
        if (fn == "sem") return BasicValue<T>::number(n ? sqrt(var() / static_cast<T>(n)) : T(kNaN), u);
        if (fn == "var") {
            BasicValue<T> r = BasicValue<T>::number(var(), u.pow(2));
            foldDimensionless(r);
            return r;
        }
        if (fn == "count") return BasicValue<T>::number(static_cast<T>(n));
        if (n == 0) return BasicValue<T>::number(T(kNaN), u);
        if (fn == "min") return BasicValue<T>::number(*std::min_element(v.begin(), v.end()), u);
        if (fn == "max") return BasicValue<T>::number(*std::max_element(v.begin(), v.end()), u);
        if (fn == "range") return BasicValue<T>::number(*std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()), u);
        if (fn == "first") return BasicValue<T>::number(v.front(), u);
        if (fn == "last") return BasicValue<T>::number(v.back(), u);
        T s = 0;
        for (T x : v) s += x * x;
        return BasicValue<T>::number(sqrt(s / static_cast<T>(n)), u);  // rms
    }
};

bool isFunction(const std::string& name) {
    for (const char* alias : {"avg", "average", "int", "sech", "csch"})
        if (name == alias) return true;
    for (const FunctionInfo& f : functionList())
        if (name == f.name) return true;
    return false;
}

void collectRefs(const ExprNode& n, std::vector<std::string>& out) {
    if (n.kind == ExprNode::Ident) {
        bool isConst = n.text == "i" || n.text[0] == '$';
        for (const ConstantInfo& c : kConstants)
            if (n.text == c.name) isConst = true;
        if (!isConst && std::find(out.begin(), out.end(), n.text) == out.end()) out.push_back(n.text);
    }
    if (n.kind == ExprNode::Call && n.text == "col" && n.args.size() == 1) {
        const ExprNode& a = *n.args[0];
        std::string r = a.kind == ExprNode::Str ? a.text
                        : a.kind == ExprNode::Num ? "#" + std::to_string(std::lround(a.num)) : "";
        if (!r.empty() && std::find(out.begin(), out.end(), r) == out.end()) out.push_back(r);
        return;
    }
    // C(1), a cell of column C: a reference too, unless the name is a function's
    if (n.kind == ExprNode::Call && !isFunction(n.text) && std::find(out.begin(), out.end(), "@" + n.text) == out.end())
        out.push_back("@" + n.text);
    for (const auto& c : n.args) collectRefs(*c, out);
}

}  // namespace

// ============================================================ public


bool Expression::parse(const std::string& text, std::string& err) {
    text_ = text;
    root_.reset();
    std::vector<Token> toks;
    if (!lex(text, toks, err)) return false;
    try {
        Parser p(std::move(toks));
        root_ = p.parseAll();
    } catch (const EvalError& e) {
        err = e.what();
        return false;
    }
    return true;
}

namespace {
template <class T>
BasicValue<T> evaluateAs(const std::shared_ptr<ExprNode>& root, EvalContext& ctx) {
    if (!root) throw EvalError(loc("formula non valida"));
    BasicValue<T> v = Evaluator<T>(ctx).eval(*root);
    if (v.isString) throw EvalError(loc("il risultato è una stringa, non un numero"));
    return v;
}
}  // namespace

bool isFunctionName(const std::string& name) { return isFunction(name) || name == "col"; }

std::string rewriteNames(const std::string& formula, const std::function<std::string(const std::string&, NameUse)>& f) {
    std::vector<Token> t;
    std::string err;
    if (!lex(formula, t, err)) return formula;
    std::string out;
    size_t done = 0;
    for (size_t k = 0; k + 1 < t.size(); ++k) {
        const bool call = t[k + 1].kind == Token::LParen;
        NameUse use = call ? NameUse::Cell : NameUse::Bare;
        if (t[k].kind == Token::Str && k >= 2 && t[k - 1].kind == Token::LParen && t[k - 2].text == "col") use = NameUse::Text;
        else if (t[k].kind != Token::Ident || t[k].text == "i" || (call && isFunctionName(t[k].text))) continue;
        const std::string now = f(t[k].text, use);
        if (now == t[k].text) continue;
        const size_t quote = use == NameUse::Text ? 1 : 0;
        out += formula.substr(done, t[k].pos + quote - done) + now;
        done = t[k].end - quote;
    }
    return out + formula.substr(done);
}

Value Expression::evaluate(EvalContext& ctx) const { return evaluateAs<double>(root_, ctx); }
QuadValue Expression::evaluateQuad(EvalContext& ctx) const { return evaluateAs<Quad>(root_, ctx); }

bool Expression::usesRows() const {
    std::function<bool(const ExprNode&)> f = [&](const ExprNode& n) {
        if (n.kind == ExprNode::Ident && n.text == "i") return true;
        if (n.kind == ExprNode::Call && (n.text == "rnd" || n.text == "grnd" || n.text == "nrows")) return true;
        return std::any_of(n.args.begin(), n.args.end(), [&](const auto& a) { return f(*a); });
    };
    return root_ && f(*root_);
}

std::vector<std::string> Expression::references() const {
    std::vector<std::string> out;
    if (root_) collectRefs(*root_, out);
    return out;
}

const std::vector<ConstantInfo>& constantList() { return kConstants; }

const std::vector<FunctionInfo>& functionList() {
    // i18n: begin (texts translated where shown)
    static const std::vector<FunctionInfo> kList = {
        {"i", "i", "Righe", "indice di riga (1, 2, 3, …)"},
        {"col", "col(\"nome\") / col(n)", "Righe", "colonna per nome lungo o per posizione"},
        {"nrows", "nrows()", "Righe", "numero di righe del foglio"},
        {"rnd", "rnd()", "Righe", "numero casuale uniforme in [0,1) per riga"},
        {"grnd", "grnd()", "Righe", "numero casuale gaussiano (media 0, dev. std 1) per riga"},
        {"linspace", "linspace(a, b, n)", "Righe", "n valori equispaziati da a a b"},
        {"logspace", "logspace(a, b, n)", "Righe", "n valori da 10^a a 10^b in scala log"},
        {"seq", "seq(a, b, passo)", "Righe", "valori da a a b con passo dato"},
        {"abs", "abs(x)", "Matematica", "valore assoluto"},
        {"sqrt", "sqrt(x)", "Matematica", "radice quadrata (unità^½)"},
        {"sqr", "sqr(x)", "Matematica", "quadrato, come x^2"},
        {"cbrt", "cbrt(x)", "Matematica", "radice cubica"},
        {"pow", "pow(x, y)", "Matematica", "potenza, come x^y"},
        {"exp", "exp(x)", "Matematica", "esponenziale"},
        {"exp10", "exp10(x)", "Matematica", "10 elevato a x"},
        {"expm1", "expm1(x)", "Matematica", "exp(x) − 1, preciso per x piccolo"},
        {"ln", "ln(x)", "Matematica", "logaritmo naturale"},
        {"log", "log(x)", "Matematica", "logaritmo in base 10"},
        {"log10", "log10(x)", "Matematica", "logaritmo in base 10"},
        {"log2", "log2(x)", "Matematica", "logaritmo in base 2"},
        {"logn", "logn(x, b)", "Matematica", "logaritmo in base b"},
        {"log1p", "log1p(x)", "Matematica", "ln(1 + x), preciso per x piccolo"},
        {"round", "round(x, cifre)", "Matematica", "arrotonda"},
        {"signif", "signif(x, n)", "Matematica", "arrotonda a n cifre significative"},
        {"floor", "floor(x)", "Matematica", "parte intera inferiore"},
        {"ceil", "ceil(x)", "Matematica", "parte intera superiore"},
        {"trunc", "trunc(x)", "Matematica", "parte intera, verso lo zero (anche int)"},
        {"re", "re(z)", "Matematica", "parte reale di un numero complesso"},
        {"im", "im(z)", "Matematica", "parte immaginaria"},
        {"arg", "arg(z)", "Matematica", "fase in rad (il modulo è abs)"},
        {"conj", "conj(z)", "Matematica", "complesso coniugato"},
        {"frac", "frac(x)", "Matematica", "parte frazionaria"},
        {"sign", "sign(x)", "Matematica", "segno (-1, 0, 1)"},
        {"mod", "mod(x, y)", "Matematica", "resto della divisione"},
        {"clip", "clip(x, min, max)", "Matematica", "limita x fra min e max"},
        {"hypot", "hypot(x, y)", "Matematica", "√(x² + y²)"},
        {"fact", "fact(n)", "Matematica", "fattoriale n!"},
        {"comb", "comb(n, k)", "Matematica", "combinazioni di n elementi a k a k"},
        {"perm", "perm(n, k)", "Matematica", "disposizioni di n elementi a k a k"},
        {"gcd", "gcd(a, b)", "Matematica", "massimo comune divisore"},
        {"lcm", "lcm(a, b)", "Matematica", "minimo comune multiplo"},
        {"erf", "erf(x)", "Matematica", "funzione errore"},
        {"erfc", "erfc(x)", "Matematica", "funzione errore complementare"},
        {"gamma", "gamma(x)", "Matematica", "funzione gamma"},
        {"lgamma", "lgamma(x)", "Matematica", "logaritmo della funzione gamma"},
        {"logistic", "logistic(x)", "Matematica", "funzione logistica 1/(1 + e^−x)"},
        {"sin", "sin(x)", "Trigonometria", "seno (x in rad, o in ° se la colonna è in °)"},
        {"cos", "cos(x)", "Trigonometria", "coseno"},
        {"tan", "tan(x)", "Trigonometria", "tangente"},
        {"cot", "cot(x)", "Trigonometria", "cotangente"},
        {"sec", "sec(x)", "Trigonometria", "secante"},
        {"csc", "csc(x)", "Trigonometria", "cosecante"},
        {"asin", "asin(x)", "Trigonometria", "arcoseno in rad"},
        {"acos", "acos(x)", "Trigonometria", "arcocoseno in rad"},
        {"atan", "atan(x)", "Trigonometria", "arcotangente in rad"},
        {"acot", "acot(x)", "Trigonometria", "arcocotangente in rad"},
        {"atan2", "atan2(y, x)", "Trigonometria", "angolo di (x, y) in rad"},
        {"sind", "sind(x)", "Trigonometria", "seno di x in gradi (anche cosd, tand)"},
        {"cosd", "cosd(x)", "Trigonometria", "coseno di x in gradi"},
        {"tand", "tand(x)", "Trigonometria", "tangente di x in gradi"},
        {"asind", "asind(x)", "Trigonometria", "arcoseno in gradi (anche acosd, atand)"},
        {"acosd", "acosd(x)", "Trigonometria", "arcocoseno in gradi"},
        {"atand", "atand(x)", "Trigonometria", "arcotangente in gradi"},
        {"sinh", "sinh(x)", "Trigonometria", "seno iperbolico"},
        {"cosh", "cosh(x)", "Trigonometria", "coseno iperbolico"},
        {"tanh", "tanh(x)", "Trigonometria", "tangente iperbolica"},
        {"coth", "coth(x)", "Trigonometria", "cotangente iperbolica (anche sech, csch)"},
        {"asinh", "asinh(x)", "Trigonometria", "inversa del seno iperbolico"},
        {"acosh", "acosh(x)", "Trigonometria", "inversa del coseno iperbolico"},
        {"atanh", "atanh(x)", "Trigonometria", "inversa della tangente iperbolica"},
        {"degrees", "degrees(x)", "Trigonometria", "da radianti a gradi"},
        {"radians", "radians(x)", "Trigonometria", "da gradi a radianti"},
        {"sum", "sum(x)", "Statistica", "somma"},
        {"sumsq", "sumsq(x)", "Statistica", "somma dei quadrati"},
        {"prod", "prod(x)", "Statistica", "prodotto"},
        {"mean", "mean(x)", "Statistica", "media (anche avg, average)"},
        {"geomean", "geomean(x)", "Statistica", "media geometrica"},
        {"harmean", "harmean(x)", "Statistica", "media armonica"},
        {"median", "median(x)", "Statistica", "mediana"},
        {"mode", "mode(x)", "Statistica", "moda (il valore più frequente)"},
        {"std", "std(x)", "Statistica", "deviazione standard campionaria"},
        {"stdp", "stdp(x)", "Statistica", "deviazione standard della popolazione"},
        {"var", "var(x)", "Statistica", "varianza campionaria"},
        {"varp", "varp(x)", "Statistica", "varianza della popolazione"},
        {"sem", "sem(x)", "Statistica", "errore standard della media"},
        {"cv", "cv(x)", "Statistica", "coefficiente di variazione (%)"},
        {"min", "min(x) / min(x, y)", "Statistica", "minimo della colonna, o riga per riga"},
        {"max", "max(x) / max(x, y)", "Statistica", "massimo della colonna, o riga per riga"},
        {"range", "range(x)", "Statistica", "max − min"},
        {"iqr", "iqr(x)", "Statistica", "scarto interquartile"},
        {"mad", "mad(x)", "Statistica", "deviazione assoluta mediana"},
        {"rms", "rms(x)", "Statistica", "valore quadratico medio"},
        {"skew", "skew(x)", "Statistica", "asimmetria"},
        {"kurt", "kurt(x)", "Statistica", "curtosi (eccesso)"},
        {"count", "count(x)", "Statistica", "numero di valori non vuoti"},
        {"percentile", "percentile(x, p)", "Statistica", "percentile p (0–100)"},
        {"quantile", "quantile(x, q)", "Statistica", "quantile q (0–1)"},
        {"quartile", "quartile(x, k)", "Statistica", "quartile k (1, 2, 3)"},
        {"first", "first(x)", "Statistica", "primo valore"},
        {"last", "last(x)", "Statistica", "ultimo valore"},
        {"zscore", "zscore(x)", "Statistica", "valori standardizzati (x − media)/dev. std"},
        {"rank", "rank(x)", "Statistica", "posizione in ordine crescente"},
        {"deriv", "deriv(y, x)", "Analisi", "derivata dy/dx (differenze centrali)"},
        {"integ", "integ(y, x)", "Analisi", "integrale cumulativo (trapezi)"},
        {"trapz", "trapz(y, x)", "Analisi", "integrale totale (trapezi)"},
        {"diff", "diff(y)", "Analisi", "differenze tra righe successive"},
        {"cumsum", "cumsum(y)", "Analisi", "somma cumulativa"},
        {"cumprod", "cumprod(y)", "Analisi", "prodotto cumulativo"},
        {"cummean", "cummean(y)", "Analisi", "media cumulativa"},
        {"cummax", "cummax(y)", "Analisi", "massimo raggiunto finora"},
        {"cummin", "cummin(y)", "Analisi", "minimo raggiunto finora"},
        {"smooth", "smooth(y, n)", "Analisi", "media mobile su n punti"},
        {"interp", "interp(xn, x, y)", "Analisi", "interpolazione lineare di y(x) in xn"},
        {"norm", "norm(y)", "Analisi", "normalizza al massimo in modulo"},
        {"shift", "shift(y, k)", "Analisi", "sposta di k righe"},
        {"rev", "rev(y)", "Analisi", "ordine inverso"},
        {"sort", "sort(y)", "Analisi", "valori in ordine crescente"},
        {"if", "if(cond, a, b)", "Logica", "a dove cond è vera, altrimenti b"},
        {"isnan", "isnan(x)", "Logica", "1 dove la cella è vuota"},
        {"to", "to(x, \"unità\")", "Unità", "converte nell'unità indicata"},
    };
    // i18n: end
    return kList;
}

}  // namespace sing
