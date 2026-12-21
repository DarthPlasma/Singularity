#include "core/expr.h"
#include "core/i18n.h"
#include "core/ascii.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <functional>
#include <numbers>
#include <numeric>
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
    std::vector<std::shared_ptr<ExprNode>> args;
};
using NodeP = std::shared_ptr<ExprNode>;

namespace {

// ================================================================= lexer

struct Token {
    enum Kind { End, Num, Str, Ident, Op, LParen, RParen, Comma, UnitLit } kind = End;
    std::string text;
    double num = 0;
    size_t pos = 0;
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
            i = j;
        } else if (sing::ascii::isAlpha(c) || c == '_' || c >= 0x80) {
            size_t j = i;
            while (j < s.size()) {
                unsigned char d = static_cast<unsigned char>(s[j]);
                if (sing::ascii::isAlnum(d) || d == '_' || d >= 0x80) ++j;
                else break;
            }
            t.kind = Token::Ident;
            t.text = s.substr(i, j - i);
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

// ============================================================ helpers

bool keepDimensionless(const Unit& u) {
    if (u.terms.size() != 1 || std::fabs(u.terms[0].second - 1.0) > 1e-12) return false;
    const std::string& s = u.terms[0].first;
    return s == "°" || s == "%" || s == "rad" || s == "ppm" || s == "sr";
}

// numbers of a dimensionless value in SI (deg -> rad, % -> fraction)
std::vector<double> plainNumbers(const Value& a, EvalContext& ctx, const char* fn) {
    std::vector<double> out = a.v;
    if (a.unit.dimensionless()) {
        if (a.unit.factor != 1.0)
            for (double& x : out) x *= a.unit.factor;
    } else {
        ctx.warn(std::string(fn) + loc("() applicata a una grandezza con unità (") + a.unit.pretty() +
                 loc("): uso i numeri così come sono"));
    }
    return out;
}

Value sameShape(const Value& a, std::vector<double> v, Unit u = {}) {
    Value r;
    r.v = std::move(v);
    r.unit = std::move(u);
    r.scalar = a.scalar;
    return r;
}

// b expressed in a's unit, for sums and comparisons. Returns the common unit.
Unit commonUnit(const Value& a, Value& b, const std::string& what) {
    if (b.unit.isPlain()) return a.unit;
    if (a.unit.isPlain()) return b.unit;
    if (!a.unit.compatible(b.unit))
        throw EvalError(std::string(loc("unità incompatibili in ")) + what + ": " + a.unit.pretty() + " e " +
                        b.unit.pretty());
    for (double& x : b.v) x = convertValue(x, b.unit, a.unit);
    b.unit = a.unit;
    return a.unit;
}

Value elementwise(const Value& a, const Value& b, const std::function<double(double, double)>& f, Unit u) {
    Value r;
    r.unit = std::move(u);
    r.scalar = a.scalar && b.scalar;
    size_t n = r.scalar ? 1 : std::max(a.scalar ? 0 : a.v.size(), b.scalar ? 0 : b.v.size());
    r.v.resize(n);
    for (size_t i = 0; i < n; ++i) r.v[i] = f(a.at(i), b.at(i));
    return r;
}

std::vector<double> finite(const std::vector<double>& v) {
    std::vector<double> o;
    o.reserve(v.size());
    for (double x : v)
        if (!std::isnan(x)) o.push_back(x);
    return o;
}

double percentile(std::vector<double> v, double p) {
    v = finite(v);
    if (v.empty()) return kNaN;
    std::sort(v.begin(), v.end());
    double pos = std::clamp(p, 0.0, 100.0) / 100.0 * static_cast<double>(v.size() - 1);
    size_t lo = static_cast<size_t>(std::floor(pos));
    size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (pos - static_cast<double>(lo)) * (v[hi] - v[lo]);
}

double scalarOf(const Value& v, const char* fn) {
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
std::vector<double> xOrIndex(const std::vector<Value>& a, size_t xi, size_t n, Unit& xu) {
    if (a.size() > xi) {
        xu = a[xi].unit;
        std::vector<double> x(n);
        for (size_t i = 0; i < n; ++i) x[i] = a[xi].at(i);
        return x;
    }
    xu = Unit{};
    std::vector<double> x(n);
    for (size_t i = 0; i < n; ++i) x[i] = static_cast<double>(i + 1);
    return x;
}

// ============================================================ evaluator

class Evaluator {
public:
    explicit Evaluator(EvalContext& c) : ctx(c) {}
    EvalContext& ctx;

    Value eval(const ExprNode& n) {
        switch (n.kind) {
        case ExprNode::Num: {
            Value v = Value::number(n.num);
            if (!n.unitText.empty()) {
                UnitParse up = parseUnit(n.unitText);
                if (!up.ok) throw EvalError(loc("unità non valida [") + n.unitText + "]: " + up.error);
                v.unit = up.unit;
            }
            return v;
        }
        case ExprNode::Str: {
            Value v;
            v.isString = true;
            v.str = n.text;
            return v;
        }
        case ExprNode::Ident:
            return ident(n.text);
        case ExprNode::Unary: {
            Value a = eval(*n.args[0]);
            noString(a);
            if (n.text == "-") {
                for (double& x : a.v) x = -x;
                return a;
            }
            for (double& x : a.v) x = (x == 0.0) ? 1.0 : 0.0;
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
    static void noString(const Value& v) {
        if (v.isString) throw EvalError(loc("una stringa non può essere usata come numero"));
    }

    Value ident(const std::string& name) {
        Value v;
        if (ctx.variable(name, v)) return v;
        if (name == "i") {
            std::vector<double> idx(ctx.rows());
            for (size_t k = 0; k < idx.size(); ++k) idx[k] = static_cast<double>(k + 1);
            return Value::vector(std::move(idx));
        }
        if (ctx.column(name, v)) return v;
        for (const ConstantInfo& c : kConstants)
            if (name == c.name) {
                Value r = Value::number(c.value);
                if (*c.unit) r.unit = parseUnit(c.unit).unit;
                return r;
            }
        throw EvalError(loc("nome sconosciuto '") + name + "'");
    }

    Value binary(const std::string& op, Value a, Value b) {
        noString(a);
        noString(b);
        if (op == "+" || op == "-") {
            Unit u = commonUnit(a, b, op == "+" ? loc("una somma") : loc("una differenza"));
            if (op == "+") return elementwise(a, b, [](double x, double y) { return x + y; }, u);
            return elementwise(a, b, [](double x, double y) { return x - y; }, u);
        }
        if (op == "*") {
            Value r = elementwise(a, b, [](double x, double y) { return x * y; }, a.unit * b.unit);
            foldDimensionless(r);
            return r;
        }
        if (op == "/") {
            Value r = elementwise(a, b, [](double x, double y) { return x / y; }, a.unit / b.unit);
            foldDimensionless(r);
            return r;
        }
        if (op == "^") {
            std::vector<double> e = plainNumbers(b, ctx, "^");
            b.v = e;
            Unit u;
            if (!a.unit.isPlain()) {
                if (!b.scalar) throw EvalError(loc("l'esponente di una grandezza con unità deve essere un numero singolo"));
                u = a.unit.pow(b.at(0));
            }
            Value r = elementwise(a, b, [](double x, double y) { return std::pow(x, y); }, u);
            foldDimensionless(r);
            return r;
        }
        if (op == "&&" || op == "||") {
            bool isAnd = op == "&&";
            return elementwise(a, b, [isAnd](double x, double y) {
                if (std::isnan(x) || std::isnan(y)) return kNaN;
                bool r = isAnd ? (x != 0 && y != 0) : (x != 0 || y != 0);
                return r ? 1.0 : 0.0;
            }, Unit{});
        }
        commonUnit(a, b, loc("un confronto"));
        std::function<bool(double, double)> f;
        if (op == "<") f = [](double x, double y) { return x < y; };
        else if (op == ">") f = [](double x, double y) { return x > y; };
        else if (op == "<=") f = [](double x, double y) { return x <= y; };
        else if (op == ">=") f = [](double x, double y) { return x >= y; };
        else if (op == "==") f = [](double x, double y) { return x == y; };
        else f = [](double x, double y) { return x != y; };
        return elementwise(a, b, [f](double x, double y) {
            if (std::isnan(x) || std::isnan(y)) return kNaN;
            return f(x, y) ? 1.0 : 0.0;
        }, Unit{});
    }

    Value call(const ExprNode& n) {
        const std::string& fn = n.text;
        // col() takes a string or position before evaluation of names
        if (fn == "col") {
            requireArgs(fn, n.args.size(), 1, 1);
            Value a = eval(*n.args[0]);
            Value v;
            if (a.isString) {
                if (ctx.column(a.str, v)) return v;
                throw EvalError(loc("colonna sconosciuta \"") + a.str + "\"");
            }
            int k = static_cast<int>(std::lround(scalarOf(a, "col")));
            if (ctx.columnAt(k, v)) return v;
            throw EvalError("colonna " + std::to_string(k) + " inesistente");
        }
        std::vector<Value> a;
        for (const auto& arg : n.args) a.push_back(eval(*arg));
        if (fn != "to")
            for (const Value& v : a) noString(v);
        return function(fn, a);
    }

    Value math1(const std::string& fn, const std::vector<Value>& a, double (*f)(double)) {
        requireArgs(fn, a.size(), 1, 1);
        std::vector<double> x = plainNumbers(a[0], ctx, fn.c_str());
        for (double& v : x) v = f(v);
        return sameShape(a[0], std::move(x));
    }

    Value function(const std::string& fn, std::vector<Value>& a) {
        using F1 = double (*)(double);
        static const std::unordered_map<std::string, F1> kMath = {
            {"exp", [](double x) { return std::exp(x); }},   {"ln", [](double x) { return std::log(x); }},
            {"log", [](double x) { return std::log10(x); }}, {"log10", [](double x) { return std::log10(x); }},
            {"log2", [](double x) { return std::log2(x); }}, {"sin", [](double x) { return std::sin(x); }},
            {"cos", [](double x) { return std::cos(x); }},   {"tan", [](double x) { return std::tan(x); }},
            {"asin", [](double x) { return std::asin(x); }}, {"acos", [](double x) { return std::acos(x); }},
            {"atan", [](double x) { return std::atan(x); }}, {"sinh", [](double x) { return std::sinh(x); }},
            {"cosh", [](double x) { return std::cosh(x); }}, {"tanh", [](double x) { return std::tanh(x); }},
            {"asinh", [](double x) { return std::asinh(x); }}, {"acosh", [](double x) { return std::acosh(x); }},
            {"atanh", [](double x) { return std::atanh(x); }}, {"erf", [](double x) { return std::erf(x); }},
            {"erfc", [](double x) { return std::erfc(x); }}, {"gamma", [](double x) { return std::tgamma(x); }},
            {"lgamma", [](double x) { return std::lgamma(x); }},
            {"degrees", [](double x) { return x * 180.0 / std::numbers::pi; }},
            {"radians", [](double x) { return x * std::numbers::pi / 180.0; }},
            {"exp10", [](double x) { return std::pow(10.0, x); }}, {"log1p", [](double x) { return std::log1p(x); }},
            {"expm1", [](double x) { return std::expm1(x); }},
            {"cot", [](double x) { return 1.0 / std::tan(x); }}, {"sec", [](double x) { return 1.0 / std::cos(x); }},
            {"csc", [](double x) { return 1.0 / std::sin(x); }},
            {"acot", [](double x) { return std::numbers::pi / 2 - std::atan(x); }},
            {"coth", [](double x) { return 1.0 / std::tanh(x); }}, {"sech", [](double x) { return 1.0 / std::cosh(x); }},
            {"csch", [](double x) { return 1.0 / std::sinh(x); }},
            {"sind", [](double x) { return std::sin(x * std::numbers::pi / 180.0); }},
            {"cosd", [](double x) { return std::cos(x * std::numbers::pi / 180.0); }},
            {"tand", [](double x) { return std::tan(x * std::numbers::pi / 180.0); }},
            {"asind", [](double x) { return std::asin(x) * 180.0 / std::numbers::pi; }},
            {"acosd", [](double x) { return std::acos(x) * 180.0 / std::numbers::pi; }},
            {"atand", [](double x) { return std::atan(x) * 180.0 / std::numbers::pi; }},
            {"fact", [](double x) { return x < 0 || x != std::floor(x) ? kNaN : std::tgamma(x + 1); }},
            {"logistic", [](double x) { return 1.0 / (1.0 + std::exp(-x)); }},
        };
        if (auto it = kMath.find(fn); it != kMath.end()) return math1(fn, a, it->second);

        // ---- unit-preserving row functions
        if (fn == "trunc" || fn == "int" || fn == "frac") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> x = a[0].v;
            for (double& v : x) v = fn == "frac" ? v - std::trunc(v) : std::trunc(v);
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "sqr") {
            requireArgs(fn, a.size(), 1, 1);
            return binary("^", a[0], Value::number(2));
        }
        if (fn == "signif") {
            requireArgs(fn, a.size(), 2, 2);
            int d = static_cast<int>(std::lround(scalarOf(a[1], "signif")));
            std::vector<double> x = a[0].v;
            for (double& v : x)
                if (std::isfinite(v) && v != 0 && d > 0) {
                    double m = std::pow(10.0, d - 1 - static_cast<int>(std::floor(std::log10(std::fabs(v)))));
                    v = std::round(v * m) / m;
                }
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "clip") {
            requireArgs(fn, a.size(), 3, 3);
            Unit u = commonUnit(a[0], a[1], "clip()");
            commonUnit(a[0], a[2], "clip()");
            Value r = a[0];
            r.unit = u;
            for (size_t i = 0; i < r.v.size(); ++i) {
                double lo = a[1].at(i), hi = a[2].at(i), v = r.v[i];
                if (!std::isnan(v)) r.v[i] = std::min(std::max(v, lo), hi);
            }
            return r;
        }
        if (fn == "comb" || fn == "perm" || fn == "logn" || fn == "gcd" || fn == "lcm") {
            requireArgs(fn, a.size(), 2, 2);
            std::vector<double> x = plainNumbers(a[0], ctx, fn.c_str()), y = plainNumbers(a[1], ctx, fn.c_str());
            Value px = sameShape(a[0], std::move(x)), py = sameShape(a[1], std::move(y));
            px.unit = Unit{};
            py.unit = Unit{};
            if (fn == "logn") return elementwise(px, py, [](double v, double b) { return std::log(v) / std::log(b); }, Unit{});
            if (fn == "gcd" || fn == "lcm") {
                bool g = fn == "gcd";
                return elementwise(px, py, [g](double p, double q) {
                    if (std::isnan(p) || std::isnan(q) || p != std::floor(p) || q != std::floor(q)) return kNaN;
                    long long m = std::llabs(std::llround(p)), n = std::llabs(std::llround(q));
                    long long d = std::gcd(m, n);
                    return g ? static_cast<double>(d) : (d ? static_cast<double>(m / d * n) : 0.0);
                }, Unit{});
            }
            bool c = fn == "comb";
            return elementwise(px, py, [c](double n, double k) {
                if (std::isnan(n) || std::isnan(k) || k < 0 || k > n || n != std::floor(n) || k != std::floor(k)) return kNaN;
                double r = std::lgamma(n + 1) - std::lgamma(n - k + 1) - (c ? std::lgamma(k + 1) : 0.0);
                return std::round(std::exp(r));
            }, Unit{});
        }
        if (fn == "abs" || fn == "floor" || fn == "ceil" || fn == "sign") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> x = a[0].v;
            for (double& v : x) {
                if (fn == "abs") v = std::fabs(v);
                else if (fn == "floor") v = std::floor(v);
                else if (fn == "ceil") v = std::ceil(v);
                else v = std::isnan(v) ? kNaN : (v > 0) - (v < 0);
            }
            return sameShape(a[0], std::move(x), fn == "sign" ? Unit{} : a[0].unit);
        }
        if (fn == "round") {
            requireArgs(fn, a.size(), 1, 2);
            double d = a.size() > 1 ? scalarOf(a[1], "round") : 0.0;
            double m = std::pow(10.0, d);
            std::vector<double> x = a[0].v;
            for (double& v : x) v = std::round(v * m) / m;
            return sameShape(a[0], std::move(x), a[0].unit);
        }
        if (fn == "sqrt" || fn == "cbrt") {
            requireArgs(fn, a.size(), 1, 1);
            double k = fn == "sqrt" ? 0.5 : 1.0 / 3.0;
            std::vector<double> x = a[0].v;
            for (double& v : x) v = fn == "sqrt" ? std::sqrt(v) : std::cbrt(v);
            Value r = sameShape(a[0], std::move(x), a[0].unit.isPlain() ? Unit{} : a[0].unit.pow(k));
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
            if (fn == "atan2") return elementwise(a[0], a[1], [](double y, double x) { return std::atan2(y, x); }, Unit{});
            if (fn == "hypot") return elementwise(a[0], a[1], [](double y, double x) { return std::hypot(y, x); }, u);
            return elementwise(a[0], a[1], [](double y, double x) { return std::fmod(y, x); }, u);
        }
        if (fn == "if") {
            requireArgs(fn, a.size(), 3, 3);
            Unit u = commonUnit(a[1], a[2], "if()");
            Value r;
            r.unit = u;
            r.scalar = a[0].scalar && a[1].scalar && a[2].scalar;
            size_t n = r.scalar ? 1 : std::max({a[0].scalar ? 0 : a[0].v.size(), a[1].scalar ? 0 : a[1].v.size(),
                                                a[2].scalar ? 0 : a[2].v.size()});
            r.v.resize(n);
            for (size_t i = 0; i < n; ++i) {
                double c = a[0].at(i);
                r.v[i] = std::isnan(c) ? kNaN : (c != 0 ? a[1].at(i) : a[2].at(i));
            }
            return r;
        }
        if (fn == "isnan") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> x = a[0].v;
            for (double& v : x) v = std::isnan(v) ? 1.0 : 0.0;
            return sameShape(a[0], std::move(x));
        }
        if ((fn == "min" || fn == "max") && a.size() == 2) {
            Unit u = commonUnit(a[0], a[1], fn.c_str());
            bool mx = fn == "max";
            return elementwise(a[0], a[1], [mx](double x, double y) {
                if (std::isnan(x)) return y;
                if (std::isnan(y)) return x;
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
            return Value::number(percentile(a[0].v, scalarOf(a[1], "percentile")), a[0].unit);
        }
        if (fn == "quantile") {
            requireArgs(fn, a.size(), 2, 2);
            return Value::number(percentile(a[0].v, 100.0 * scalarOf(a[1], "quantile")), a[0].unit);
        }
        if (fn == "quartile") {
            requireArgs(fn, a.size(), 2, 2);
            return Value::number(percentile(a[0].v, 25.0 * scalarOf(a[1], "quartile")), a[0].unit);
        }

        // ---- cumulative and whole-column transforms
        if (fn == "cumprod" || fn == "cummax" || fn == "cummin" || fn == "cummean") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> o = fn == "cumprod" ? plainNumbers(a[0], ctx, "cumprod") : a[0].v;
            double acc = fn == "cumprod" ? 1.0 : kNaN, s = 0;
            int n = 0;
            for (double& x : o) {
                if (std::isnan(x)) continue;
                if (fn == "cumprod") acc *= x;
                else if (fn == "cummax") acc = std::isnan(acc) ? x : std::max(acc, x);
                else if (fn == "cummin") acc = std::isnan(acc) ? x : std::min(acc, x);
                else { s += x; acc = s / ++n; }
                x = acc;
            }
            return Value::vector(std::move(o), fn == "cumprod" ? Unit{} : a[0].unit);
        }
        if (fn == "zscore" || fn == "rank") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> v = finite(a[0].v), o = a[0].v;
            if (fn == "zscore") {
                double n = static_cast<double>(v.size()), m = n ? std::accumulate(v.begin(), v.end(), 0.0) / n : kNaN, ss = 0;
                for (double x : v) ss += (x - m) * (x - m);
                double sd = v.size() > 1 ? std::sqrt(ss / (n - 1)) : kNaN;
                for (double& x : o) x = std::isnan(x) ? kNaN : (x - m) / sd;
            } else {  // 1 = smallest; ties get the mean rank
                std::sort(v.begin(), v.end());
                for (double& x : o) {
                    if (std::isnan(x)) continue;
                    auto lo = std::lower_bound(v.begin(), v.end(), x), hi = std::upper_bound(v.begin(), v.end(), x);
                    x = 0.5 * static_cast<double>((lo - v.begin()) + (hi - v.begin()) + 1);
                }
            }
            return Value::vector(std::move(o), Unit{});
        }

        // ---- vector functions
        if (fn == "diff") {
            requireArgs(fn, a.size(), 1, 1);
            const auto& v = a[0].v;
            std::vector<double> o;
            for (size_t i = 0; i + 1 < v.size(); ++i) o.push_back(v[i + 1] - v[i]);
            return Value::vector(std::move(o), a[0].unit);
        }
        if (fn == "cumsum") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> o = a[0].v;
            double s = 0;
            for (double& x : o) {
                if (!std::isnan(x)) s += x;
                x = std::isnan(x) ? kNaN : s;
            }
            return Value::vector(std::move(o), a[0].unit);
        }
        if (fn == "deriv") {
            requireArgs(fn, a.size(), 1, 2);
            size_t n = a[0].v.size();
            Unit xu;
            std::vector<double> x = xOrIndex(a, 1, n, xu);
            const auto& y = a[0].v;
            std::vector<double> d(n, kNaN);
            if (n >= 2) {
                d[0] = (y[1] - y[0]) / (x[1] - x[0]);
                d[n - 1] = (y[n - 1] - y[n - 2]) / (x[n - 1] - x[n - 2]);
                for (size_t i = 1; i + 1 < n; ++i) {
                    double h1 = x[i] - x[i - 1], h2 = x[i + 1] - x[i];
                    d[i] = -h2 / (h1 * (h1 + h2)) * y[i - 1] + (h2 - h1) / (h1 * h2) * y[i] +
                           h1 / (h2 * (h1 + h2)) * y[i + 1];
                }
            }
            Value r = Value::vector(std::move(d), a[0].unit / xu);
            foldDimensionless(r);
            return r;
        }
        if (fn == "integ" || fn == "trapz") {
            requireArgs(fn, a.size(), 1, 2);
            size_t n = a[0].v.size();
            Unit xu;
            std::vector<double> x = xOrIndex(a, 1, n, xu);
            const auto& y = a[0].v;
            std::vector<double> c(n, kNaN);
            double s = 0;
            if (n) c[0] = 0;
            for (size_t i = 1; i < n; ++i) {
                double seg = 0.5 * (y[i] + y[i - 1]) * (x[i] - x[i - 1]);
                if (!std::isnan(seg)) s += seg;
                c[i] = s;
            }
            Unit u = a[0].unit * xu;
            Value r = fn == "trapz" ? Value::number(s, u) : Value::vector(std::move(c), u);
            foldDimensionless(r);
            return r;
        }
        if (fn == "smooth") {
            requireArgs(fn, a.size(), 2, 2);
            int w = static_cast<int>(std::lround(scalarOf(a[1], "smooth")));
            if (w < 1) throw EvalError(loc("smooth(): la finestra deve essere almeno 1"));
            const auto& y = a[0].v;
            int n = static_cast<int>(y.size()), h = w / 2;
            std::vector<double> o(y.size(), kNaN);
            for (int i = 0; i < n; ++i) {
                double s = 0;
                int c = 0;
                for (int k = std::max(0, i - h); k <= std::min(n - 1, i + h); ++k)
                    if (!std::isnan(y[k])) { s += y[k]; ++c; }
                o[i] = c ? s / c : kNaN;
            }
            return Value::vector(std::move(o), a[0].unit);
        }
        if (fn == "interp") {
            requireArgs(fn, a.size(), 3, 3);
            Value xn = a[0];
            commonUnit(a[1], xn, "interp()");
            std::vector<std::pair<double, double>> pts;
            for (size_t i = 0; i < std::min(a[1].v.size(), a[2].v.size()); ++i)
                if (!std::isnan(a[1].v[i]) && !std::isnan(a[2].v[i])) pts.push_back({a[1].v[i], a[2].v[i]});
            std::sort(pts.begin(), pts.end());
            std::vector<double> o(xn.v.size(), kNaN);
            for (size_t i = 0; i < xn.v.size(); ++i) {
                double q = xn.v[i];
                if (pts.size() < 2 || std::isnan(q) || q < pts.front().first || q > pts.back().first) continue;
                auto it = std::lower_bound(pts.begin(), pts.end(), std::make_pair(q, -HUGE_VAL));
                if (it == pts.begin()) { o[i] = it->second; continue; }
                auto lo = it - 1;
                double t = (it->first == lo->first) ? 0.0 : (q - lo->first) / (it->first - lo->first);
                o[i] = lo->second + t * (it->second - lo->second);
            }
            return sameShape(xn, std::move(o), a[2].unit);
        }
        if (fn == "rev" || fn == "sort") {
            requireArgs(fn, a.size(), 1, 1);
            std::vector<double> o = a[0].v;
            if (fn == "rev") std::reverse(o.begin(), o.end());
            else std::stable_sort(o.begin(), o.end(), [](double x, double y) {
                if (std::isnan(y)) return !std::isnan(x);
                return x < y;
            });
            return sameShape(a[0], std::move(o), a[0].unit);
        }
        if (fn == "shift") {
            requireArgs(fn, a.size(), 2, 2);
            long k = std::lround(scalarOf(a[1], "shift"));
            const auto& y = a[0].v;
            long n = static_cast<long>(y.size());
            std::vector<double> o(y.size(), kNaN);
            for (long i = 0; i < n; ++i)
                if (i - k >= 0 && i - k < n) o[i] = y[i - k];
            return Value::vector(std::move(o), a[0].unit);
        }
        if (fn == "norm") {
            requireArgs(fn, a.size(), 1, 1);
            double m = 0;
            for (double x : a[0].v)
                if (!std::isnan(x)) m = std::max(m, std::fabs(x));
            std::vector<double> o = a[0].v;
            for (double& x : o) x = m > 0 ? x / m : kNaN;
            return sameShape(a[0], std::move(o));
        }
        if (fn == "linspace" || fn == "logspace") {
            requireArgs(fn, a.size(), 3, 3);
            Value b = a[1];
            Unit u = fn == "linspace" ? commonUnit(a[0], b, "linspace()") : Unit{};
            double x0 = scalarOf(a[0], fn.c_str()), x1 = scalarOf(b, fn.c_str());
            long n = std::lround(scalarOf(a[2], fn.c_str()));
            if (n < 1 || n > 10000000) throw EvalError(fn + loc("(): numero di punti non valido"));
            std::vector<double> o(static_cast<size_t>(n));
            for (long i = 0; i < n; ++i) {
                double t = n == 1 ? 0.0 : static_cast<double>(i) / static_cast<double>(n - 1);
                double v = x0 + t * (x1 - x0);
                o[static_cast<size_t>(i)] = fn == "logspace" ? std::pow(10.0, v) : v;
            }
            return Value::vector(std::move(o), u);
        }
        if (fn == "seq") {
            requireArgs(fn, a.size(), 2, 3);
            Value b = a[1];
            Unit u = commonUnit(a[0], b, "seq()");
            double x0 = scalarOf(a[0], "seq"), x1 = scalarOf(b, "seq");
            double st = 1.0;
            if (a.size() > 2) {
                Value s = a[2];
                commonUnit(a[0], s, "seq()");
                st = scalarOf(s, "seq");
            }
            if (st == 0 || (x1 - x0) / st < 0) throw EvalError(loc("seq(): passo non valido"));
            double cnt = std::floor((x1 - x0) / st + 1e-9) + 1;
            if (cnt > 1e7) throw EvalError(loc("seq(): troppi punti"));
            std::vector<double> o(static_cast<size_t>(cnt));
            for (size_t i = 0; i < o.size(); ++i) o[i] = x0 + st * static_cast<double>(i);
            return Value::vector(std::move(o), u);
        }
        if (fn == "rnd" || fn == "grnd") {
            requireArgs(fn, a.size(), 0, 0);
            std::vector<double> o(ctx.rows());
            std::uniform_real_distribution<double> uni(0.0, 1.0);
            std::normal_distribution<double> nor(0.0, 1.0);
            for (double& x : o) x = fn == "rnd" ? uni(ctx.rng) : nor(ctx.rng);
            return Value::vector(std::move(o));
        }
        if (fn == "nrows") {
            requireArgs(fn, a.size(), 0, 0);
            return Value::number(static_cast<double>(ctx.rows()));
        }
        if (fn == "to") {
            requireArgs(fn, a.size(), 2, 2);
            if (!a[1].isString) throw EvalError(loc("to(): il secondo argomento è un'unità tra virgolette, es. to(A, \"mA\")"));
            noString(a[0]);
            UnitParse up = parseUnit(a[1].str);
            if (!up.ok) throw EvalError(loc("to(): unità non valida \"") + a[1].str + "\": " + up.error);
            Value r = a[0];
            if (r.unit.isPlain()) { r.unit = up.unit; return r; }
            if (!r.unit.compatible(up.unit))
                throw EvalError("to(): " + r.unit.pretty() + loc(" non si converte in ") + up.unit.pretty());
            for (double& x : r.v) x = convertValue(x, r.unit, up.unit);
            r.unit = up.unit;
            return r;
        }
        throw EvalError(loc("funzione sconosciuta '") + fn + "'");
    }

    Value aggregate(const std::string& fn, const std::vector<Value>& a) {
        requireArgs(fn, a.size(), 1, 1);
        std::vector<double> v = finite(a[0].v);
        const Unit& u = a[0].unit;
        size_t n = v.size();
        auto mean = [&] { return n ? std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(n) : kNaN; };
        auto var = [&] {
            if (n < 2) return kNaN;
            double m = mean(), s = 0;
            for (double x : v) s += (x - m) * (x - m);
            return s / static_cast<double>(n - 1);
        };
        auto sqUnit = [&](double x) {
            Value r = Value::number(x, u.pow(2));
            foldDimensionless(r);
            return r;
        };
        auto moment = [&](int k) {  // central moment / std^k (population)
            double m = mean(), m2 = 0, mk = 0;
            for (double x : v) {
                m2 += (x - m) * (x - m);
                mk += std::pow(x - m, k);
            }
            m2 /= static_cast<double>(n);
            mk /= static_cast<double>(n);
            return mk / std::pow(m2, k / 2.0);
        };
        if (fn == "sum") return Value::number(std::accumulate(v.begin(), v.end(), 0.0), u);
        if (fn == "mean" || fn == "avg" || fn == "average") return Value::number(mean(), u);
        if (fn == "sumsq") {
            double s = 0;
            for (double x : v) s += x * x;
            return sqUnit(s);
        }
        if (fn == "stdp" || fn == "varp") {
            double m = mean(), s = 0;
            for (double x : v) s += (x - m) * (x - m);
            double vp = n ? s / static_cast<double>(n) : kNaN;
            return fn == "stdp" ? Value::number(std::sqrt(vp), u) : sqUnit(vp);
        }
        if (fn == "prod") {
            double p = 1;
            for (double x : v) p *= x;
            Value r = Value::number(p, u.isPlain() ? Unit{} : u.pow(static_cast<double>(n)));
            foldDimensionless(r);
            return r;
        }
        if (fn == "geomean" || fn == "harmean") {
            double s = 0;
            for (double x : v) {
                if (x <= 0) return Value::number(kNaN, u);
                s += fn == "geomean" ? std::log(x) : 1.0 / x;
            }
            double r = !n ? kNaN : fn == "geomean" ? std::exp(s / static_cast<double>(n)) : static_cast<double>(n) / s;
            return Value::number(r, u);
        }
        if (fn == "mode") {  // the most frequent value (the smallest of equals)
            std::vector<double> w = v;
            std::sort(w.begin(), w.end());
            double best = kNaN;
            size_t bestN = 0;
            for (size_t i = 0; i < w.size();) {
                size_t j = i;
                while (j < w.size() && w[j] == w[i]) ++j;
                if (j - i > bestN) { bestN = j - i; best = w[i]; }
                i = j;
            }
            return Value::number(best, u);
        }
        if (fn == "skew") return Value::number(n > 2 ? moment(3) : kNaN);
        if (fn == "kurt") return Value::number(n > 3 ? moment(4) - 3.0 : kNaN);
        if (fn == "iqr") return Value::number(percentile(v, 75) - percentile(v, 25), u);
        if (fn == "mad") {
            double med = percentile(v, 50);
            std::vector<double> d;
            for (double x : v) d.push_back(std::fabs(x - med));
            return Value::number(percentile(d, 50), u);
        }
        if (fn == "cv") return Value::number(100.0 * std::sqrt(var()) / mean());
        if (fn == "median") return Value::number(percentile(v, 50), u);
        if (fn == "std") return Value::number(std::sqrt(var()), u);
        if (fn == "sem") return Value::number(n ? std::sqrt(var() / static_cast<double>(n)) : kNaN, u);
        if (fn == "var") {
            Value r = Value::number(var(), u.pow(2));
            foldDimensionless(r);
            return r;
        }
        if (fn == "count") return Value::number(static_cast<double>(n));
        if (n == 0) return Value::number(kNaN, u);
        if (fn == "min") return Value::number(*std::min_element(v.begin(), v.end()), u);
        if (fn == "max") return Value::number(*std::max_element(v.begin(), v.end()), u);
        if (fn == "range") return Value::number(*std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()), u);
        if (fn == "first") return Value::number(v.front(), u);
        if (fn == "last") return Value::number(v.back(), u);
        double s = 0;
        for (double x : v) s += x * x;
        return Value::number(std::sqrt(s / static_cast<double>(n)), u);  // rms
    }
};

void collectRefs(const ExprNode& n, std::vector<std::string>& out) {
    if (n.kind == ExprNode::Ident) {
        bool isConst = n.text == "i";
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
    for (const auto& c : n.args) collectRefs(*c, out);
}

}  // namespace

// ============================================================ public

void foldDimensionless(Value& v) {
    if (!v.unit.dimensionless() || v.unit.isPlain() || keepDimensionless(v.unit)) return;
    if (v.unit.factor != 1.0)
        for (double& x : v.v) x *= v.unit.factor;
    v.unit = Unit{};
}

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

Value Expression::evaluate(EvalContext& ctx) const {
    if (!root_) throw EvalError(loc("formula non valida"));
    Evaluator ev(ctx);
    Value v = ev.eval(*root_);
    if (v.isString) throw EvalError(loc("il risultato è una stringa, non un numero"));
    return v;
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
