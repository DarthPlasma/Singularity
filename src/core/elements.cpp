#include "core/elements.h"

#include <algorithm>
#include <cstdlib>

#include "core/i18n.h"

namespace sing {

namespace {
using K = ElementKind;
using S = ElementState;
// Abridged standard atomic weights (IUPAC 2021); mass number of the
// longest-lived isotope where there is no standard value.
// i18n: begin (names translated where shown)
const std::vector<Element> kElements = {
    {1, "H", "Idrogeno", 1.008, false, K::NonMetal, S::Gas},
    {2, "He", "Elio", 4.0026, false, K::NobleGas, S::Gas},
    {3, "Li", "Litio", 6.94, false, K::Alkali, S::Solid},
    {4, "Be", "Berillio", 9.0122, false, K::AlkalineEarth, S::Solid},
    {5, "B", "Boro", 10.81, false, K::Metalloid, S::Solid},
    {6, "C", "Carbonio", 12.011, false, K::NonMetal, S::Solid},
    {7, "N", "Azoto", 14.007, false, K::NonMetal, S::Gas},
    {8, "O", "Ossigeno", 15.999, false, K::NonMetal, S::Gas},
    {9, "F", "Fluoro", 18.998, false, K::Halogen, S::Gas},
    {10, "Ne", "Neon", 20.180, false, K::NobleGas, S::Gas},
    {11, "Na", "Sodio", 22.990, false, K::Alkali, S::Solid},
    {12, "Mg", "Magnesio", 24.305, false, K::AlkalineEarth, S::Solid},
    {13, "Al", "Alluminio", 26.982, false, K::PostTransition, S::Solid},
    {14, "Si", "Silicio", 28.085, false, K::Metalloid, S::Solid},
    {15, "P", "Fosforo", 30.974, false, K::NonMetal, S::Solid},
    {16, "S", "Zolfo", 32.06, false, K::NonMetal, S::Solid},
    {17, "Cl", "Cloro", 35.45, false, K::Halogen, S::Gas},
    {18, "Ar", "Argon", 39.95, false, K::NobleGas, S::Gas},
    {19, "K", "Potassio", 39.098, false, K::Alkali, S::Solid},
    {20, "Ca", "Calcio", 40.078, false, K::AlkalineEarth, S::Solid},
    {21, "Sc", "Scandio", 44.956, false, K::Transition, S::Solid},
    {22, "Ti", "Titanio", 47.867, false, K::Transition, S::Solid},
    {23, "V", "Vanadio", 50.942, false, K::Transition, S::Solid},
    {24, "Cr", "Cromo", 51.996, false, K::Transition, S::Solid},
    {25, "Mn", "Manganese", 54.938, false, K::Transition, S::Solid},
    {26, "Fe", "Ferro", 55.845, false, K::Transition, S::Solid},
    {27, "Co", "Cobalto", 58.933, false, K::Transition, S::Solid},
    {28, "Ni", "Nichel", 58.693, false, K::Transition, S::Solid},
    {29, "Cu", "Rame", 63.546, false, K::Transition, S::Solid},
    {30, "Zn", "Zinco", 65.38, false, K::Transition, S::Solid},
    {31, "Ga", "Gallio", 69.723, false, K::PostTransition, S::Solid},
    {32, "Ge", "Germanio", 72.630, false, K::Metalloid, S::Solid},
    {33, "As", "Arsenico", 74.922, false, K::Metalloid, S::Solid},
    {34, "Se", "Selenio", 78.971, false, K::NonMetal, S::Solid},
    {35, "Br", "Bromo", 79.904, false, K::Halogen, S::Liquid},
    {36, "Kr", "Kripton", 83.798, false, K::NobleGas, S::Gas},
    {37, "Rb", "Rubidio", 85.468, false, K::Alkali, S::Solid},
    {38, "Sr", "Stronzio", 87.62, false, K::AlkalineEarth, S::Solid},
    {39, "Y", "Ittrio", 88.906, false, K::Transition, S::Solid},
    {40, "Zr", "Zirconio", 91.224, false, K::Transition, S::Solid},
    {41, "Nb", "Niobio", 92.906, false, K::Transition, S::Solid},
    {42, "Mo", "Molibdeno", 95.95, false, K::Transition, S::Solid},
    {43, "Tc", "Tecnezio", 97, true, K::Transition, S::Solid},
    {44, "Ru", "Rutenio", 101.07, false, K::Transition, S::Solid},
    {45, "Rh", "Rodio", 102.91, false, K::Transition, S::Solid},
    {46, "Pd", "Palladio", 106.42, false, K::Transition, S::Solid},
    {47, "Ag", "Argento", 107.87, false, K::Transition, S::Solid},
    {48, "Cd", "Cadmio", 112.41, false, K::Transition, S::Solid},
    {49, "In", "Indio", 114.82, false, K::PostTransition, S::Solid},
    {50, "Sn", "Stagno", 118.71, false, K::PostTransition, S::Solid},
    {51, "Sb", "Antimonio", 121.76, false, K::Metalloid, S::Solid},
    {52, "Te", "Tellurio", 127.60, false, K::Metalloid, S::Solid},
    {53, "I", "Iodio", 126.90, false, K::Halogen, S::Solid},
    {54, "Xe", "Xeno", 131.29, false, K::NobleGas, S::Gas},
    {55, "Cs", "Cesio", 132.91, false, K::Alkali, S::Solid},
    {56, "Ba", "Bario", 137.33, false, K::AlkalineEarth, S::Solid},
    {57, "La", "Lantanio", 138.91, false, K::Lanthanide, S::Solid},
    {58, "Ce", "Cerio", 140.12, false, K::Lanthanide, S::Solid},
    {59, "Pr", "Praseodimio", 140.91, false, K::Lanthanide, S::Solid},
    {60, "Nd", "Neodimio", 144.24, false, K::Lanthanide, S::Solid},
    {61, "Pm", "Promezio", 145, true, K::Lanthanide, S::Solid},
    {62, "Sm", "Samario", 150.36, false, K::Lanthanide, S::Solid},
    {63, "Eu", "Europio", 151.96, false, K::Lanthanide, S::Solid},
    {64, "Gd", "Gadolinio", 157.25, false, K::Lanthanide, S::Solid},
    {65, "Tb", "Terbio", 158.93, false, K::Lanthanide, S::Solid},
    {66, "Dy", "Disprosio", 162.50, false, K::Lanthanide, S::Solid},
    {67, "Ho", "Olmio", 164.93, false, K::Lanthanide, S::Solid},
    {68, "Er", "Erbio", 167.26, false, K::Lanthanide, S::Solid},
    {69, "Tm", "Tulio", 168.93, false, K::Lanthanide, S::Solid},
    {70, "Yb", "Itterbio", 173.05, false, K::Lanthanide, S::Solid},
    {71, "Lu", "Lutezio", 174.97, false, K::Lanthanide, S::Solid},
    {72, "Hf", "Afnio", 178.49, false, K::Transition, S::Solid},
    {73, "Ta", "Tantalio", 180.95, false, K::Transition, S::Solid},
    {74, "W", "Tungsteno", 183.84, false, K::Transition, S::Solid},
    {75, "Re", "Renio", 186.21, false, K::Transition, S::Solid},
    {76, "Os", "Osmio", 190.23, false, K::Transition, S::Solid},
    {77, "Ir", "Iridio", 192.22, false, K::Transition, S::Solid},
    {78, "Pt", "Platino", 195.08, false, K::Transition, S::Solid},
    {79, "Au", "Oro", 196.97, false, K::Transition, S::Solid},
    {80, "Hg", "Mercurio", 200.59, false, K::Transition, S::Liquid},
    {81, "Tl", "Tallio", 204.38, false, K::PostTransition, S::Solid},
    {82, "Pb", "Piombo", 207.2, false, K::PostTransition, S::Solid},
    {83, "Bi", "Bismuto", 208.98, false, K::PostTransition, S::Solid},
    {84, "Po", "Polonio", 209, true, K::PostTransition, S::Solid},
    {85, "At", "Astato", 210, true, K::Halogen, S::Solid},
    {86, "Rn", "Radon", 222, true, K::NobleGas, S::Gas},
    {87, "Fr", "Francio", 223, true, K::Alkali, S::Solid},
    {88, "Ra", "Radio", 226, true, K::AlkalineEarth, S::Solid},
    {89, "Ac", "Attinio", 227, true, K::Actinide, S::Solid},
    {90, "Th", "Torio", 232.04, false, K::Actinide, S::Solid},
    {91, "Pa", "Protoattinio", 231.04, false, K::Actinide, S::Solid},
    {92, "U", "Uranio", 238.03, false, K::Actinide, S::Solid},
    {93, "Np", "Nettunio", 237, true, K::Actinide, S::Solid},
    {94, "Pu", "Plutonio", 244, true, K::Actinide, S::Solid},
    {95, "Am", "Americio", 243, true, K::Actinide, S::Solid},
    {96, "Cm", "Curio", 247, true, K::Actinide, S::Solid},
    {97, "Bk", "Berkelio", 247, true, K::Actinide, S::Solid},
    {98, "Cf", "Californio", 251, true, K::Actinide, S::Solid},
    {99, "Es", "Einsteinio", 252, true, K::Actinide, S::Solid},
    {100, "Fm", "Fermio", 257, true, K::Actinide, S::Unknown},
    {101, "Md", "Mendelevio", 258, true, K::Actinide, S::Unknown},
    {102, "No", "Nobelio", 259, true, K::Actinide, S::Unknown},
    {103, "Lr", "Laurenzio", 262, true, K::Actinide, S::Unknown},
    {104, "Rf", "Rutherfordio", 267, true, K::Transition, S::Unknown},
    {105, "Db", "Dubnio", 268, true, K::Transition, S::Unknown},
    {106, "Sg", "Seaborgio", 269, true, K::Transition, S::Unknown},
    {107, "Bh", "Bohrio", 270, true, K::Transition, S::Unknown},
    {108, "Hs", "Hassio", 269, true, K::Transition, S::Unknown},
    {109, "Mt", "Meitnerio", 278, true, K::Unknown, S::Unknown},
    {110, "Ds", "Darmstadtio", 281, true, K::Unknown, S::Unknown},
    {111, "Rg", "Roentgenio", 282, true, K::Unknown, S::Unknown},
    {112, "Cn", "Copernicio", 285, true, K::Unknown, S::Unknown},
    {113, "Nh", "Nihonio", 286, true, K::Unknown, S::Unknown},
    {114, "Fl", "Flerovio", 289, true, K::Unknown, S::Unknown},
    {115, "Mc", "Moscovio", 290, true, K::Unknown, S::Unknown},
    {116, "Lv", "Livermorio", 293, true, K::Unknown, S::Unknown},
    {117, "Ts", "Tennesso", 294, true, K::Unknown, S::Unknown},
    {118, "Og", "Oganesson", 294, true, K::Unknown, S::Unknown},
};
// i18n: end
}  // namespace

const std::vector<Element>& elements() { return kElements; }

int Element::period() const {
    const int ends[] = {2, 10, 18, 36, 54, 86, 118};
    int p = 0;
    while (z > ends[p]) ++p;
    return p + 1;
}

int Element::group() const {
    if (kind == ElementKind::Lanthanide || kind == ElementKind::Actinide) return 0;
    if (z == 1) return 1;
    const int ends[] = {2, 10, 18, 36, 54, 86, 118};
    const int p = period(), left = ends[p - 1] - z;  // to the noble gas
    if (left < 6 || (p >= 4 && left < 15)) return 18 - left;
    return z - ends[p - 2];
}

const char* kindName(ElementKind k) {
    // i18n: begin
    static const char* const names[] = {"Metalli alcalini", "Metalli alcalino-terrosi", "Metalli di transizione", "Metalli del blocco p", "Semimetalli",
                                        "Non metalli", "Alogeni", "Gas nobili", "Lantanidi", "Attinidi", "Proprietà ignote"};
    // i18n: end
    return names[static_cast<int>(k)];
}

const char* stateName(ElementState s) {
    // i18n: begin
    static const char* const names[] = {"Solido", "Liquido", "Gassoso", "Stato ignoto"};
    // i18n: end
    return names[static_cast<int>(s)];
}

namespace {

// Subscripts and superscripts as plain characters, the dots of hydrates as one.
std::string plainFormula(std::string f) {
    auto all = [&f](const std::string& a, const std::string& b) {
        for (size_t at = 0; (at = f.find(a, at)) != std::string::npos; at += b.size()) f.replace(at, a.size(), b);
    };
    static const char* const low[] = {"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉"};
    static const char* const high[] = {"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"};
    for (int d = 0; d < 10; ++d) {
        all(low[d], std::string(1, static_cast<char>('0' + d)));
        all(high[d], "^" + std::string(1, static_cast<char>('0' + d)));
    }
    for (const char* dot : {"·", "•", "∙", "⋅", "*"}) all(dot, "~");
    all("⁺", "+");
    all("⁻", "-");
    all("−", "-");
    all(" ", "");
    all("^+", "+");
    all("^-", "-");
    // ²⁻ and ¹⁰⁻ are read one digit at a time
    for (size_t k = 0; k + 2 < f.size(); ++k)
        while (k + 2 < f.size() && f[k] == '^' && f[k + 1] >= '0' && f[k + 1] <= '9') {
            size_t e = k + 1;
            while (e < f.size() && f[e] >= '0' && f[e] <= '9') ++e;
            if (e >= f.size() || f[e] != '^') break;
            f.erase(e, 1);
        }
    return f;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Where the charge starts, f.size() if there is none: ^2-, +, 4- after a bracket.
size_t chargeStart(const std::string& f) {
    if (const size_t up = f.find('^'); up != std::string::npos) {
        size_t k = up + 1;
        while (k < f.size() && (isDigit(f[k]) || f[k] == '+' || f[k] == '-')) ++k;
        return k == f.size() && k > up + 1 ? up : f.size();
    }
    size_t end = f.size();
    while (end && (f[end - 1] == '+' || f[end - 1] == '-')) --end;
    if (end == f.size()) return end;
    size_t k = end;
    while (k && isDigit(f[k - 1])) --k;
    return k && k < end && f[k - 1] == ']' ? k : end;
}

// The end of the number at `at`. The dot is a decimal in Li0.5CoO2, not in CuSO4.5H2O.
size_t numberEnd(const std::string& f, size_t at) {
    size_t end = at;
    while (end < f.size() && isDigit(f[end])) ++end;
    if (end == at || end + 1 >= f.size() || f[end] != '.' || !isDigit(f[end + 1])) return end;
    size_t e = end + 1;
    while (e < f.size() && isDigit(f[e])) ++e;
    return f.substr(e, 3) == "H2O" && f.substr(at, end - at) != "0" ? end : e;
}

struct FormulaReader {
    const std::string& f;
    size_t at = 0;
    std::string error;
    using Parts = std::vector<MolarMass::Part>;

    static void add(Parts& to, int z, double n) {
        for (auto& p : to)
            if (p.z == z) {
                p.count += n;
                return;
            }
        to.push_back({z, n});
    }
    // 1 when there is none
    double number() {
        const size_t end = numberEnd(f, at);
        if (end == at) return 1;
        const double n = std::atof(f.substr(at, end - at).c_str());
        at = end;
        return n;
    }

    // up to the closing bracket, a dot or the end
    Parts group(char close) {
        Parts out;
        while (at < f.size() && error.empty()) {
            const char c = f[at];
            if (c == '(' || c == '[' || c == '{') {
                ++at;
                const char want = c == '(' ? ')' : c == '[' ? ']' : '}';
                const Parts in = group(want);
                if (!error.empty()) return out;
                if (at >= f.size() || f[at] != want) {
                    error = loc("manca la parentesi chiusa");
                    return out;
                }
                ++at;
                const double n = number();
                for (const auto& p : in) add(out, p.z, p.count * n);
            } else if (c == ')' || c == ']' || c == '}') {
                if (c != close) error = loc("una parentesi chiusa di troppo");
                return out;
            } else if (c == '~' || c == '.') {
                if (close) error = loc("manca la parentesi chiusa");
                return out;
            } else if (c >= 'A' && c <= 'Z') {
                // two letters first: Co is cobalt, CO is carbon and oxygen
                size_t len = at + 1 < f.size() && f[at + 1] >= 'a' && f[at + 1] <= 'z' ? 2 : 1;
                const std::string s = f.substr(at, len);
                const auto& all = elements();
                const auto e = std::find_if(all.begin(), all.end(), [&](const Element& x) { return s == x.symbol; });
                if (e == all.end()) {
                    error = loc("elemento sconosciuto: ") + s;
                    return out;
                }
                at += len;
                add(out, e->z, number());
            } else {
                size_t end = at + 1;
                while (end < f.size() && (static_cast<unsigned char>(f[end]) & 0xC0) == 0x80) ++end;
                error = loc("non si capisce «") + f.substr(at, end - at) + loc("»: gli elementi iniziano con la maiuscola");
                return out;
            }
        }
        return out;
    }
};

}  // namespace

MolarMass molarMass(const std::string& formula) {
    MolarMass out;
    std::string f = plainFormula(formula);
    f.resize(chargeStart(f));
    FormulaReader r{f, 0, {}};
    while (r.error.empty()) {
        const double n = r.number();  // 5 of CuSO4·5H2O, 2 of 2H2O
        const size_t from = r.at;
        const auto part = r.group(0);
        if (!r.error.empty()) break;
        if (r.at == from) {
            r.error = loc("scrivi una formula, per esempio H2SO4");
            break;
        }
        for (const auto& p : part) FormulaReader::add(out.parts, p.z, p.count * n);
        if (r.at >= f.size()) break;
        ++r.at;  // the dot
    }
    if (!r.error.empty()) {
        out.parts.clear();
        out.error = r.error;
        return out;
    }
    for (const auto& p : out.parts) {
        const Element& e = elements()[static_cast<size_t>(p.z - 1)];
        out.mass += e.mass * p.count;
        out.uncertain = out.uncertain || e.massNumber;
    }
    out.ok = true;
    return out;
}

std::string molarMassName(const std::string& formula) {
    const std::string f = plainFormula(formula);
    const size_t end = std::min(chargeStart(f), f.size());
    std::string out = "M";
    for (size_t k = 0; k < end; ++k) {
        const char c = f[k];
        if (isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) out += c;
        else if (c != ' ' && out.size() > 1 && out.back() != '_') out += '_';
    }
    while (out.back() == '_') out.pop_back();
    return out;
}

std::string prettyFormula(const std::string& formula) {
    static const char* const low[] = {"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉"};
    static const char* const high[] = {"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"};
    const std::string f = plainFormula(formula);
    const size_t charge = chargeStart(f);
    std::string out;
    for (size_t k = 0; k < charge;) {
        const char c = f[k], before = k ? f[k - 1] : ' ';
        if (isDigit(c)) {
            const size_t end = std::min(numberEnd(f, k), charge);
            const bool sub = (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') || before == ')' || before == ']' || before == '}';
            for (; k < end; ++k) out += sub && isDigit(f[k]) ? std::string(low[f[k] - '0']) : std::string(1, f[k]);
            continue;
        }
        out += c == '~' || (c == '.' && k + 1 < charge) ? std::string("·") : std::string(1, c);
        ++k;
    }
    for (size_t k = charge; k < f.size(); ++k)
        out += isDigit(f[k]) ? high[f[k] - '0'] : f[k] == '+' ? "⁺" : f[k] == '-' ? "⁻" : "";
    return out;
}

}  // namespace sing
