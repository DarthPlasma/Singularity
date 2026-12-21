// Bounded nonlinear least squares (Levenberg-Marquardt with an active set).
// Minimises 0.5 * sum r_i(x)^2 with lo <= x <= hi.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/linalg.h"

namespace sing {

struct LsqOptions {
    int maxNfev = 5000;
    double ftol = 1e-8;
    double xtol = 1e-8;
    double gtol = 1e-8;
};

struct LsqResult {
    std::vector<double> x;
    std::vector<double> fun;  // residuals at x
    Mat jac;                  // Jacobian at x
    double cost = 0;          // 0.5 * |fun|^2
    int nfev = 0;
    bool success = false;
    std::string message;
};

using ResidualFn = std::function<void(const std::vector<double>& x, std::vector<double>& r)>;

LsqResult leastSquares(const ResidualFn& f, std::vector<double> x0, const std::vector<double>& lo,
                       const std::vector<double>& hi, const LsqOptions& opt = {});

}  // namespace sing
