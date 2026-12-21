// Equivalent circuits for EIS (port of IMPeDANCE circuits.py).
//
// Syntax: series with '-', parallel with p(a,b,...), free nesting:
//   R0-p(R1,CPE1)   R0-p(R1-W1,CPE1)   R0-p(CPE1,R1-p(CPE2,R2))
// Element name = type prefix + free label; longest prefix wins (CPE1 is a CPE).
#pragma once

#include <complex>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace sing::eis {

using cd = std::complex<double>;

struct ElementType {
    std::string prefix;
    std::string description;
    std::vector<std::string> params;  // parameter suffixes ("" for single-parameter)
    std::vector<std::string> units;
    std::vector<double> defaults;
    std::vector<std::pair<double, double>> bounds;
    cd (*z)(const double* p, double w);
};

const std::vector<ElementType>& elementTypes();
const ElementType* elementTypeFor(const std::string& name);  // by longest prefix

struct Parameter {
    std::string name;
    double value = 0;
    double lower = 0, upper = 0;
    std::string unit;
    bool fixed = false;
    double stderr_ = -1;  // < 0: not available
};

struct CircuitError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Node {
    enum Kind { Element, Series, Parallel } kind = Element;
    std::string name;                  // element name
    const ElementType* type = nullptr;
    std::vector<int> paramIndex;
    std::vector<std::unique_ptr<Node>> children;
    std::string toString() const;
};

class Circuit {
public:
    explicit Circuit(const std::string& text);  // throws CircuitError
    Circuit(const Circuit& o);
    Circuit& operator=(const Circuit& o);

    const std::string& text() const { return text_; }
    std::vector<Parameter> parameters;
    const Node& root() const { return *root_; }
    std::vector<std::string> paramNames() const;
    std::vector<std::string> elementNames() const;

    cd impedance(double freq, const std::vector<double>& values) const;
    std::vector<cd> impedance(const std::vector<double>& freq, const std::vector<double>& values) const;
    std::vector<cd> impedance(const std::vector<double>& freq) const;  // current values

private:
    std::string text_;
    std::unique_ptr<Node> root_;
};

struct Preset {
    const char* name;
    const char* circuit;
};
const std::vector<Preset>& presets();

}  // namespace sing::eis
