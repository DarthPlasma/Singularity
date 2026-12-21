// Electrode kinetics: Tafel analysis and Butler-Volmer fit of polarisation
// curves. Potentials in V, currents in A (or A/cm², any consistent unit).
#pragma once

#include <limits>
#include <string>
#include <vector>

namespace sing::kin {

constexpr double kF = 96485.33212;  // C/mol
constexpr double kR = 8.314462618;  // J/(mol K)

struct TafelBranch {
    bool ok = false;
    double slope = 0;      // d log10|i| / dE  (1/V)
    double intercept = 0;  // log10|i| at E = 0
    double bVdec = 0;      // Tafel slope, V/decade (positive)
    double seB = 0;        // standard error of b
    double r2 = 0;
    double alpha = 0;      // transfer coefficient from b (with n and T)
    int n = 0;             // points used
    double eLo = 0, eHi = 0;
};

struct TafelResult {
    double eCorr = 0;      // V: intersection of the branches (or E at min |i| if one branch)
    double iCorr = 0;      // same unit as i
    double eZero = 0;      // E at the minimum of |i| in the data
    TafelBranch anodic, cathodic;
    std::string message;   // Italian notes
};

// Fits log10|i| vs E on the anodic window [eZero + a0, eZero + a1] and the
// cathodic window [eZero - c1, eZero - c0] (overpotentials in V, positive).
// nElectrons and temperature (K) give the transfer coefficients.
TafelResult tafel(const std::vector<double>& E, const std::vector<double>& i, double a0, double a1, double c0, double c1,
                  int nElectrons = 1, double temperatureK = 298.15);

struct BVOptions {
    int nElectrons = 1;
    double temperatureK = 298.15;
    bool fitEeq = true;     // otherwise eEq is fixed
    double eEq = std::numeric_limits<double>::quiet_NaN();  // start/fixed value; NaN = from the data
    double alphaA = 0.5, alphaC = 0.5;
    double i0 = 0;          // start; 0 = guess
    double window = 0;      // |E - Eeq| <= window (V); 0 = all points
};

struct BVResult {
    bool ok = false;
    double i0 = 0, alphaA = 0, alphaC = 0, eEq = 0;
    double seI0 = 0, seAlphaA = 0, seAlphaC = 0, seEEq = 0;  // NaN if fixed
    double rmsRel = 0;  // rms of the relative residuals
    int n = 0;
    std::string message;
};

// i(E) = i0 [exp(αa n F (E-Eeq)/RT) - exp(-αc n F (E-Eeq)/RT)]
double butlerVolmer(double E, double i0, double alphaA, double alphaC, double eEq, int n, double T);

BVResult fitButlerVolmer(const std::vector<double>& E, const std::vector<double>& i, const BVOptions& opt = {});

}  // namespace sing::kin
