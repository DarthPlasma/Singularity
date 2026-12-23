// Peaks of a spectrum or of a diffractogram: baseline, search, simultaneous fit
// of peaks that overlap, and what X-ray diffraction reads from them.
#pragma once

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace sing::peaks {

enum class Baseline {
    None,
    Line,    // straight, fitted together with the peaks
    Points,  // through given abscissas: 2 straight, more a spline
    Auto,    // asymmetrically reweighted smoothing: follows the signal under the peaks
};
enum class Shape { Gaussian, Lorentzian, PseudoVoigt };

// The second line of an X-ray tube without a monochromator: each peak has a
// companion, of the same width, where Bragg's law puts it.
struct Doublet {
    double ratio = 1;    // wavelength of the second line on that of the first
    double toRad = 1;    // from the unit of x (2 theta) to radians
    double share = 0.5;  // height on that of the first
    double second(double x) const;  // where the companion of a peak in x is; NaN: nowhere
};

struct Options {
    Baseline baseline = Baseline::Auto;
    std::vector<double> points;   // abscissas, for Points
    double stiffness = 0.25;      // for Auto: bends narrower than this share of the interval are peaks
    Shape shape = Shape::PseudoVoigt;
    bool sharedWidth = false;     // the same for all the peaks
    bool down = false;            // the peaks point down (transmittance)
    double lo = NAN, hi = NAN;    // the part of the data used; NaN: all
    std::optional<Doublet> doublet;
};

// The samples used, by increasing x.
struct Curve {
    std::vector<double> x, y;
};
Curve prepare(const std::vector<double>& x, const std::vector<double>& y, const Options& o);

// On the x of the curve. For Line, which is known only after the fit, a stiff
// automatic one. Throws std::invalid_argument with a message for the user.
std::vector<double> baseline(const Curve& c, const Options& o);

// Standard deviation of the noise, from the second differences.
double noise(const std::vector<double>& y);

// Tops higher than their surroundings by `share` of the highest one and well
// above the noise. By increasing x, at most `most` (the highest).
std::vector<double> find(const Curve& c, const Options& o, double share = 0.03, int most = 40);

struct Peak {
    double x = 0, height = 0, fwhm = 0, area = 0;  // above the baseline; negative if it points down
    double seX = NAN, seHeight = NAN, seFwhm = NAN, seArea = NAN;
    double eta = 0;          // Lorentzian share of the shape
    size_t start = 0;        // which of the starts it came from
    std::vector<double> y;   // the peak alone on the x of the fit, without baseline
};

struct Fit {
    std::vector<Peak> peaks;  // by increasing x
    std::vector<double> x, y, base, fit, residual;
    double r2 = 1, sd = 0;    // sd of the residuals
    bool converged = true;
};

// starts: near the tops. Throws std::invalid_argument with a message for the
// user, and Stopped when progress returns false.
struct Stopped {};
Fit fit(const Curve& c, const std::vector<double>& starts, const Options& o, const std::function<bool()>& progress = {});

// A peak of height 1 in 0 with that width at half height.
double shape(double x, double fwhm, double eta);
double shapeArea(double fwhm, double eta);

// ------------------------------------------------------- X-ray diffraction

struct Radiation {
    const char* name;
    double a1, a2;  // K-alpha 1 and 2, angstrom
    double mean() const { return (2 * a1 + a2) / 3; }
};
const std::vector<Radiation>& radiations();

struct Value {
    double v = NAN, se = NAN;
};
// From 2 theta in radians, in the unit of the wavelength.
Value spacing(double twoTheta, double seTwoTheta, double wavelength);
// Size of the crystallites (Scherrer), in the unit of the wavelength; angles in
// radians. The width of the instrument is taken away from the measured one: in
// quadrature for a Gaussian, by difference for a Lorentzian, in proportion for
// what is between. NaN when the instrument is as wide as the peak.
Value scherrer(double twoTheta, double fwhm, double seFwhm, double eta, double wavelength, double k, double instrument);

}  // namespace sing::peaks
