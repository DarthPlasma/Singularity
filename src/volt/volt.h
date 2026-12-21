// Voltammetric peak integration (port of voltammetria_integrazione.py).
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace sing::volt {

struct Scan {
    int index = 0;     // 1-based
    int start = 0;     // first sample (inclusive)
    int end = 0;       // last sample (inclusive)
    bool up = true;    // potential increasing
};

// Monotonic sweeps, one per change of direction; flat stretches keep the
// previous direction.
std::vector<Scan> detectScans(const std::vector<double>& x);

// Work scan (1-based), optionally minus a background scan interpolated on its
// potentials (numpy.interp, clamped).
bool getScan(const std::vector<double>& x, const std::vector<double>& y, const std::vector<Scan>& scans, int work,
             int background, std::vector<double>& xw, std::vector<double>& yw, std::string* err = nullptr);

enum class BaselineKind { Linear, Spline };

struct PeakMetrics {
    double height = 0;  // signed, in y units
    double xPeak = 0;
    std::optional<double> fwhm, xLeft, xRight;
    double half = 0;
};

struct IntegrationResult {
    double area = 0;    // in x_unit * y_unit (V·A after the SI factors)
    double areaVA = 0;  // V·A
    double chargeC = 0; // C
    double xLo = 0, xHi = 0;
    std::vector<double> anchorsX, anchorsY;
    PeakMetrics metrics;
    std::vector<double> regionX, regionY, baselineY, netY;
};

// Snaps each anchor abscissa to the nearest sample of the scan (normalised by
// the scan span), like the click on the graph does.
void snapAnchors(const std::vector<double>& xw, const std::vector<double>& yw, const std::vector<double>& anchorX,
                 std::vector<double>& ax, std::vector<double>& ay);

// Baseline through the anchors (already on the curve), evaluated at xq.
// Linear: 2 points (or 2 distinct). Spline: 3..6 points, not-a-knot.
std::vector<double> baseline(BaselineKind kind, std::vector<double> ax, std::vector<double> ay,
                             const std::vector<double>& xq);

PeakMetrics peakMetrics(const std::vector<double>& x, const std::vector<double>& net);

// xFactorV / yFactorA convert the data units to V and A; scanRateVs in V/s.
// Throws std::invalid_argument with an Italian message.
IntegrationResult integrate(const std::vector<double>& xw, const std::vector<double>& yw, BaselineKind kind,
                            const std::vector<double>& anchorsX, const std::vector<double>& anchorsY,
                            double xFactorV, double yFactorA, double scanRateVs);

}  // namespace sing::volt
