// Units and physical quantities.
//
// A Unit maps a value to SI:  si = value * factor + offset
// and carries the dimension (exponents of the 7 SI base quantities) plus the
// display terms the user typed (e.g. {"mV",1},{"s",-1}).
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/quad.h"

namespace sing {

constexpr int kBaseDims = 7;  // m, kg, s, A, K, mol, cd

struct Dim {
    std::array<double, kBaseDims> e{};

    bool isNone() const;
    bool operator==(const Dim& o) const;
    bool operator!=(const Dim& o) const { return !(*this == o); }
    Dim operator+(const Dim& o) const;
    Dim operator-(const Dim& o) const;
    Dim operator*(double k) const;
};

struct Unit {
    double factor = 1.0;
    double offset = 0.0;
    Dim dim;
    std::vector<std::pair<std::string, double>> terms;  // display terms

    // No unit at all (plain number): adapts to the other operand in sums.
    bool isPlain() const { return terms.empty() && factor == 1.0 && offset == 0.0 && dim.isNone(); }
    bool dimensionless() const { return dim.isNone(); }
    bool compatible(const Unit& o) const { return dim == o.dim; }

    std::string symbol() const;  // parseable form: "mV/s", "kg·m^2"
    std::string pretty() const;  // with superscripts: "cm⁻²"

    Unit operator*(const Unit& o) const;
    Unit operator/(const Unit& o) const;
    Unit pow(double k) const;

    double toSI(double v) const { return v * factor + offset; }
    double fromSI(double v) const { return (v - offset) / factor; }
};

struct UnitParse {
    bool ok = false;
    Unit unit;
    std::string error;
};

// Parses a unit string. "" , "-" , "1" , "a.u." give a plain unit.
UnitParse parseUnit(std::string_view text);

// Value conversion between compatible units: v_to = (v*f1 + o1 - o2) / f2.
double convertValue(double v, const Unit& from, const Unit& to);
Quad convertQuad(const Quad& v, const Unit& from, const Unit& to);
bool convertValues(std::vector<double>& v, const Unit& from, const Unit& to, std::string* err = nullptr);

// Best SI expression for a dimension ("V", "F", "kg·m^2·s^-3").
std::string siSymbol(const Dim& d);
// Italian quantity name ("Potenziale elettrico"), "" if unknown.
std::string quantityName(const Dim& d);
// Unit made only of SI base/derived symbols with factor 1.
Unit siUnit(const Dim& d);

// Formats an SI value with the best prefix for a simple unit symbol:
// formatWithPrefix(1.2e-6, "C") -> "1.2 µC".
std::string formatWithPrefix(double si, const std::string& symbol, int digits = 4);

// Known prefix list and unit list, for help windows.
std::vector<std::pair<std::string, double>> unitPrefixes();
std::vector<std::string> knownUnitSymbols();

}  // namespace sing
