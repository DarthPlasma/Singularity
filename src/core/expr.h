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
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/units.h"

namespace sing {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

struct Value {
    std::vector<double> v;  // one element when scalar
    Unit unit;
    bool scalar = true;
    bool isString = false;
    std::string str;

    size_t size() const { return scalar ? 1 : v.size(); }
    double at(size_t i) const {
        if (scalar) return v.empty() ? kNaN : v[0];
        return i < v.size() ? v[i] : kNaN;
    }
    static Value number(double x, Unit u = {}) {
        Value r;
        r.v = {x};
        r.unit = std::move(u);
        return r;
    }
    static Value vector(std::vector<double> x, Unit u = {}) {
        Value r;
        r.v = std::move(x);
        r.unit = std::move(u);
        r.scalar = false;
        return r;
    }
};

struct EvalError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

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
    // Column names referenced (short/long names, or "#k" for col(k)).
    std::vector<std::string> references() const;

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

// Folds the factor of a unit that cancelled out into the numbers
// (V/mV -> plain number times 1000). Angles and percentages are kept.
void foldDimensionless(Value& v);

}  // namespace sing
