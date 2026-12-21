// Formula language for column values and user fit functions.
//
//   A*2 + sin(B)        columns by short name
//   col("Potenziale")   column by long name (or col(3) by position)
//   i                   row index, 1-based
//   5[mV]               literal with unit
//   to(A, "mA")         unit conversion
//
// Values carry units; see docs/ARCHITECTURE.md for the rules.
#pragma once

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/cquad.h"
#include "core/units.h"

namespace sing {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// T is double, or Quad when a formula is calculated with 128-bit numbers.
template <class T>
struct BasicValue {
    std::vector<T> v;  // one element when scalar
    Unit unit;
    bool scalar = true;
    bool isString = false;
    std::string str;
    // The low halves of v when a sheet hands 128-bit numbers as doubles (else empty).
    std::vector<double> lo;
    // The complex numbers, where v is marked Mark::Complex; empty if there are none.
    std::vector<CQuad> cx;

    CQuad cat(size_t i) const {
        const size_t k = scalar ? 0 : i;
        if (markOf(at(i)) == Mark::Complex && k < cx.size()) return cx[k];
        return {Quad(at(i)), 0.0};
    }
    // Writes z: as a plain number when nothing but rounding is left of its imaginary part.
    void set(size_t i, const CQuad& z) {
        constexpr double eps = sizeof(T) > sizeof(double) ? 1e-29 : 1e-15;
        const double re = std::fabs(z.re.hi), im = std::fabs(z.im.hi);
        if (!isfinite(z.re) || !isfinite(z.im)) v[i] = T(marked(Mark::NotANumber));
        else if (im <= eps * re) v[i] = static_cast<T>(z.re);
        else {
            v[i] = T(marked(Mark::Complex));
            cx.resize(v.size());
            cx[i] = {re <= eps * im ? Quad(0.0) : z.re, z.im};
        }
    }

    size_t size() const { return scalar ? 1 : v.size(); }
    T at(size_t i) const {
        if (scalar) return v.empty() ? T(kNaN) : v[0];
        return i < v.size() ? v[i] : T(kNaN);
    }
    static BasicValue number(T x, Unit u = {}) {
        BasicValue r;
        r.v = {x};
        r.unit = std::move(u);
        return r;
    }
    static BasicValue vector(std::vector<T> x, Unit u = {}) {
        BasicValue r;
        r.v = std::move(x);
        r.unit = std::move(u);
        r.scalar = false;
        return r;
    }
};
using Value = BasicValue<double>;
using QuadValue = BasicValue<Quad>;

struct EvalError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Rewrites the names in a formula, leaving everything else as typed. f gets
// each name (constants with their $) and gives the one to write.
enum class NameUse { Bare, Cell, Text };  // A, A(1), col("A")
std::string rewriteNames(const std::string& formula, const std::function<std::string(const std::string&, NameUse)>& f);
bool isFunctionName(const std::string& name);

class EvalContext {
public:
    virtual ~EvalContext() = default;
    // Number of rows used by i, rnd() and other row generators.
    virtual size_t rows() const { return 0; }
    // Named variables (fit parameters, x of a fit function). Checked first.
    virtual bool variable(const std::string&, Value&) { return false; }
    // Worksheet columns by short or long name.
    virtual bool column(const std::string&, Value&) { return false; }
    // Worksheet column by 1-based position.
    virtual bool columnAt(int, Value&) { return false; }

    // The project's constants, written $name in a formula.
    virtual bool constant(const std::string&, Value&) { return false; }

    std::vector<std::string> warnings;
    std::mt19937_64 rng{20261221};

    void warn(const std::string& w);
};

struct ExprNode;

class Expression {
public:
    Expression() = default;
    explicit Expression(const std::string& text) { std::string e; parse(text, e); }

    bool parse(const std::string& text, std::string& err);
    bool valid() const { return root_ != nullptr; }
    const std::string& text() const { return text_; }

    // Throws EvalError.
    Value evaluate(EvalContext& ctx) const;
    // The same with 128-bit arithmetic all the way: literals, constants, functions.
    QuadValue evaluateQuad(EvalContext& ctx) const;
    // Column names referenced (short/long names, or "#k" for col(k)).
    // names; "#n" for col(n), "@name" for a cell, name(row)
    std::vector<std::string> references() const;
    // Uses the number of rows of the sheet: i, rnd(), grnd(), nrows().
    bool usesRows() const;

private:
    std::shared_ptr<ExprNode> root_;
    std::string text_;
};

struct FunctionInfo {
    const char* name;
    const char* signature;
    const char* category;
    const char* description;
};
const std::vector<FunctionInfo>& functionList();

struct ConstantInfo {
    const char* name;
    double value;
    const char* unit;
    const char* description;
};
const std::vector<ConstantInfo>& constantList();


}  // namespace sing
