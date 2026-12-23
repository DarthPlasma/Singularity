// Chromatography: peaks delimited by points of the baseline, overlapped peaks
// divided at the valley or fitted, calibration lines, concentrations and
// fractions of the compounds.
#pragma once

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "core/units.h"
#include "stats/stats.h"

namespace sing::chrom {

constexpr double kNone = NAN;

// ------------------------------------------------------------------ peaks

enum class Method { Integration, Gaussian, Emg };  // Emg: a Gaussian with an exponential tail

// What is delimited on the graph: a baseline and, when peaks overlap, their tops.
struct Zone {
    std::vector<double> base;  // times of the baseline points: 2 straight, 3 to 6 spline
    std::vector<double> tops;  // none: one peak, the whole zone
};

struct Peak {
    double time = 0, area = 0, height = 0;    // height and area above the baseline, signed
    double seArea = 0;                        // from the fit, 0 when integrated
    std::optional<double> fwhm, asymmetry;    // asymmetry b/a at 10 % of the height
    std::optional<double> plates;             // 5.54 (t / fwhm)^2
    std::vector<double> x, y, base;           // to draw it: signal and baseline under it
};

struct ZoneResult {
    std::vector<Peak> peaks;  // by time
    std::vector<double> x, base, fit;  // fit: baseline + all the peaks, empty when integrated
    double r2 = 1;
};

// x increasing. Throws std::invalid_argument with a message for the user.
ZoneResult analyse(const std::vector<double>& x, const std::vector<double>& y, const Zone& z, Method m);

// 1.18 (t2 - t1) / (w1 + w2), with the widths at half height.
std::optional<double> resolution(const Peak& a, const Peak& b);

// Exponentially modified Gaussian of unit area.
double emg(double t, double mu, double sigma, double tau);

// ------------------------------------------------------------ calibration

struct Standard {
    double conc, signal;  // in the units of the compound
    // with an internal standard: its signal and, when not the usual one, its
    // concentration, in the units of that compound
    double isSignal = kNone, isConc = kNone;
    bool operator==(const Standard& o) const {
        auto same = [](double a, double b) { return a == b || (a != a && b != b); };
        return conc == o.conc && signal == o.signal && same(isSignal, o.isSignal) && same(isConc, o.isConc);
    }
};

// How much each standard counts in the line.
enum class Weight { None, InvConc, InvConc2, InvSignal, InvSignal2 };
// Where the noise of the limits comes from: LOD = 3.3 s/m, LOQ = 10 s/m (ICH Q2).
// ByHand: the limits are not computed.
enum class Noise { Residuals, Intercept, Blank, ByHand };

struct Compound {
    std::string name;
    double time = kNone, window = kNone;  // retention time and tolerance; no window: 2 % of the time
    double slope = kNone, intercept = 0, seSlope = 0, seIntercept = 0;
    std::string signalUnit, concUnit;     // signalUnit empty: the one of the chromatogram
    double cMin = kNone, cMax = kNone;    // calibrated interval
    double molarMass = kNone;             // g/mol, to go from mass to moles
    std::vector<Standard> standards;      // what the line was computed from; none: written by hand
    bool throughZero = false;
    Weight weight = Weight::None;
    Noise noise = Noise::Residuals;
    double blankSd = kNone;               // of the signal of the blank, or of its ratio to the internal standard
    double lod = kNone, loq = kNone;      // as concentrations

    double tolerance() const { return window > 0 ? window : 0.02 * std::fabs(time); }
};

struct Calibration {
    std::string timeUnit = "min";
    bool height = false;    // the lines are for the height of the peak, not its area
    bool inverse = false;   // C = m S + q instead of S = m C + q
    // Internal standard: a compound added in a known amount. The lines are then
    // of S/S(IS) against C/C(IS), and cMin, cMax, lod and loq are for internalConc.
    std::string internal;        // its name; "" none
    double internalConc = kNone;  // in its unit
    std::vector<Compound> compounds;

    int internalIndex() const;  // -1 none, or not among the compounds
};

// "" when the compound can be used.
std::string check(const Calibration& c, const Compound& k);
// The least squares line through the standards of k, in the form c asks: writes
// slope, intercept, their errors and the calibrated interval. One standard is
// enough through zero. Throws std::invalid_argument with a message for the user.
stats::LinearFit fitLine(const Calibration& c, Compound& k);
// Why fitLine gave no limits for k; "" when there is nothing to say.
std::string limitsProblem(const Compound& k, const stats::LinearFit& f);
// What the line gives back for a standard, against what it is: 0.02 is 2 % more.
double backError(const Calibration& c, const Standard& s, const stats::LinearFit& f);
// The line with its units: "Area = 2.5 mV·min/ppm · C + 0.1 mV·min".
std::string lineText(const Calibration& c, const Compound& k);

struct Quantity {
    int compound = -1;           // none
    double conc = kNone, seConc = 0;  // in the unit of the compound
    bool outside = false;        // of the calibrated interval
    bool internal = false;       // the internal standard: its concentration is given
    enum Level { Quantified, BelowLoq, BelowLod } level = Quantified;
    std::string error;           // why there is no concentration
};

constexpr int kAuto = -1, kNobody = -2;
// chosen: for each peak kAuto (by retention time), kNobody or a compound.
// Each compound goes to one peak only, the nearest.
// internalConc: of the internal standard in this sample; NaN: the calibration's.
std::vector<Quantity> quantify(const std::vector<Peak>& peaks, const Unit& timeUnit, const Unit& signalUnit,
                               const Calibration& c, const std::vector<int>& chosen, double internalConc = kNone);

enum class Technique { Gas, Liquid };  // gas chromatography, LC
// Mole fractions (0..1) on the sum of the compounds quantified; NaN for the
// other peaks. Concentrations in % and ppm are molar in GC, of mass in LC;
// volumes of gas at the same conditions count as moles (GC only). The internal
// standard does not count.
std::vector<double> moleFractions(const std::vector<Quantity>& q, const Calibration& c, Technique technique,
                                  std::string* err = nullptr);

// What the calibration lines give: concentrations, mole fractions on their
// sum, or volumes (lines in uL against area, as for gas injections).
enum class Output { Concentrations, MoleFractions, Volumes };
// Volume fractions (0..1) of the volume injected (m^3), or of the sum of the
// compounds when it is not given.
std::vector<double> volumeFractions(const std::vector<Quantity>& q, const Calibration& c, double injected = kNone,
                                    std::string* err = nullptr);

}  // namespace sing::chrom
