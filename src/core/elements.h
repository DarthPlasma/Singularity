// The chemical elements: numbers, standard atomic weights, kind and state.
#pragma once

#include <string>
#include <vector>

namespace sing {

enum class ElementKind { Alkali, AlkalineEarth, Transition, PostTransition, Metalloid, NonMetal, Halogen, NobleGas, Lanthanide, Actinide, Unknown };
enum class ElementState { Solid, Liquid, Gas, Unknown };  // at 25 °C and 1 bar

struct Element {
    int z;
    const char* symbol;
    const char* name;  // Italian
    double mass;       // g/mol; of the longest-lived isotope when massNumber
    bool massNumber;   // no stable isotopes: shown in brackets
    ElementKind kind;
    ElementState state;
    int group() const;   // 1..18, 0 for lanthanides and actinides
    int period() const;  // 1..7
};

const std::vector<Element>& elements();  // by atomic number, 118
const char* kindName(ElementKind k);     // Italian
const char* stateName(ElementState s);

// Molar mass of a formula, summing the atomic weights: H2SO4, Ca(OH)2,
// [Fe(CN)6]4-, CuSO4·5H2O (also with . or *). Subscript digits are read too;
// the charge does not count.
struct MolarMass {
    bool ok = false;
    std::string error;
    double mass = 0;       // g/mol
    bool uncertain = false;  // has an element with no standard weight
    struct Part {
        int z;
        double count;
    };
    std::vector<Part> parts;  // in the order they are written
};
MolarMass molarMass(const std::string& formula);

// The name of its constant: H2SO4 -> MH2SO4, Ca(OH)2 -> MCa_OH_2. Names have only
// letters, digits and _; the charge is left out, the mass is the same.
std::string molarMassName(const std::string& formula);

// The formula as it is printed: H2SO4 -> H₂SO₄, SO4^2- -> SO₄²⁻, CuSO4.5H2O ->
// CuSO₄·5H₂O. Also of an unfinished one, to be used while it is typed.
std::string prettyFormula(const std::string& formula);

}  // namespace sing
