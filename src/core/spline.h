// Cubic spline with scipy.interpolate.CubicSpline default boundary
// conditions (not-a-knot; 3 points -> parabola; 2 points -> straight line).
#pragma once

#include <vector>

namespace sing {

class CubicSpline {
public:
    // x strictly increasing, at least 2 points.
    bool build(const std::vector<double>& x, const std::vector<double>& y);
    double operator()(double xq) const;  // extrapolates with the end pieces
    std::vector<double> operator()(const std::vector<double>& xq) const;

private:
    std::vector<double> x_, c0_, c1_, c2_, c3_;
};

// numpy.interp: xp increasing, clamped at the ends.
double interpClamped(double x, const std::vector<double>& xp, const std::vector<double>& fp);

}  // namespace sing
