// CNLS fit of equivalent circuits and Lin-KK validity test
// (ports of IMPeDANCE fitting.py and kramers_kronig.py).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "eis/circuit.h"
#include "core/i18n.h"

namespace sing::eis {

enum class Weighting { Modulus, Proportional, Unit };
enum class Target { Complex, Bode, Real, Imag };

struct FitOptions {
    Weighting weighting = Weighting::Modulus;
    Target target = Target::Complex;
    int nStarts = 1;
    double spread = 2.0;   // ± decades of the random starts
    unsigned seed = 0;
    int maxNfev = 5000;
    // progress(i, n) after each start; return false to cancel (throws FitCancelled)
    std::function<bool(int, int)> progress;
};

struct FitResult {
    std::vector<double> values;  // in the order of circuit.parameters (fixed included)
    std::vector<double> stderr_; // NaN for fixed or non-identifiable parameters
    double chi2 = 0, chi2Reduced = 0;
    int nPoints = 0, nFree = 0;
    bool success = false;
    std::string message;
    int nStarts = 1, bestStart = 0;  // bestStart 0 = user's initial values
};

struct FitCancelled : std::runtime_error {
    FitCancelled() : std::runtime_error(loc("Fit interrotto")) {}
};

// Throws std::invalid_argument with an Italian message on bad input.
FitResult fitCircuit(const Circuit& c, const std::vector<double>& freq, const std::vector<cd>& z,
                     const FitOptions& opt = {});

// Rough start values: series R, total R, capacitance from the -Z'' peak.
void guessInitial(Circuit& c, const std::vector<double>& freq, const std::vector<cd>& z);

// ---------------------------------------------------------------- Lin-KK

constexpr double kRatioOk = 1.5;
constexpr double kRatioBad = 2.5;
constexpr double kNegligiblePct = 0.1;

struct KKResult {
    int M = 0;
    double mu = 0;
    std::vector<double> tau, coeffs;  // coeffs = [R0, R1..RM, (L), (1/C)]
    std::vector<cd> zFit;
    std::vector<double> resReal, resImag;  // (Z - Zfit)/|Z|

    double maxResidualPct() const;
    double rmsResidualPct() const;
    double noisePct() const;
    double systematicPct() const;
    double trendRatio() const;
    // verdict: "ok" | "warn" | "bad", with an Italian description
    std::pair<std::string, std::string> verdict() const;
    // moving average of the residuals in %, (re, im)
    std::pair<std::vector<double>, std::vector<double>> trend(int window = 5) const;
};

// M <= 0 chooses M automatically.
KKResult linKK(const std::vector<double>& freq, const std::vector<cd>& z, double c = 0.85, int M = 0, int maxM = 0,
               bool addL = true, bool addC = true);

}  // namespace sing::eis
