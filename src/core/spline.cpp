#include "core/spline.h"

#include <algorithm>

#include "core/linalg.h"

namespace sing {

bool CubicSpline::build(const std::vector<double>& x, const std::vector<double>& y) {
    const size_t n = x.size();
    if (n < 2 || y.size() != n) return false;
    for (size_t i = 0; i + 1 < n; ++i)
        if (!(x[i + 1] > x[i])) return false;
    std::vector<double> dx(n - 1), sl(n - 1);
    for (size_t i = 0; i + 1 < n; ++i) {
        dx[i] = x[i + 1] - x[i];
        sl[i] = (y[i + 1] - y[i]) / dx[i];
    }
    std::vector<double> s;  // first derivatives at the knots
    if (n == 2) {
        s = {sl[0], sl[0]};
    } else if (n == 3) {
        Mat A(3, 3);
        A(0, 0) = 1; A(0, 1) = 1;
        A(1, 0) = dx[1]; A(1, 1) = 2 * (dx[0] + dx[1]); A(1, 2) = dx[0];
        A(2, 1) = 1; A(2, 2) = 1;
        std::vector<double> b = {2 * sl[0], 3 * (dx[0] * sl[1] + dx[1] * sl[0]), 2 * sl[1]};
        if (!solve(A, b, s)) return false;
    } else {
        int N = static_cast<int>(n);
        Mat A(N, N);
        std::vector<double> b(n, 0.0);
        for (int i = 1; i < N - 1; ++i) {
            A(i, i - 1) = dx[i];
            A(i, i) = 2 * (dx[i - 1] + dx[i]);
            A(i, i + 1) = dx[i - 1];
            b[i] = 3 * (dx[i] * sl[i - 1] + dx[i - 1] * sl[i]);
        }
        double d = x[2] - x[0];
        A(0, 0) = dx[1];
        A(0, 1) = d;
        b[0] = ((dx[0] + 2 * d) * dx[1] * sl[0] + dx[0] * dx[0] * sl[1]) / d;
        d = x[n - 1] - x[n - 3];
        A(N - 1, N - 1) = dx[n - 3];
        A(N - 1, N - 2) = d;
        b[n - 1] = (dx[n - 2] * dx[n - 2] * sl[n - 3] + (2 * d + dx[n - 2]) * dx[n - 3] * sl[n - 2]) / d;
        if (!solve(A, b, s)) return false;
    }
    x_ = x;
    c0_.assign(n - 1, 0); c1_.assign(n - 1, 0); c2_.assign(n - 1, 0); c3_.assign(n - 1, 0);
    for (size_t i = 0; i + 1 < n; ++i) {
        double t = (s[i] + s[i + 1] - 2 * sl[i]) / dx[i];
        c0_[i] = t / dx[i];
        c1_[i] = (sl[i] - s[i]) / dx[i] - t;
        c2_[i] = s[i];
        c3_[i] = y[i];
    }
    return true;
}

double CubicSpline::operator()(double xq) const {
    if (x_.size() < 2) return 0.0;
    size_t i = static_cast<size_t>(std::upper_bound(x_.begin(), x_.end(), xq) - x_.begin());
    i = i == 0 ? 0 : i - 1;
    i = std::min(i, x_.size() - 2);
    double h = xq - x_[i];
    return ((c0_[i] * h + c1_[i]) * h + c2_[i]) * h + c3_[i];
}

std::vector<double> CubicSpline::operator()(const std::vector<double>& xq) const {
    std::vector<double> o(xq.size());
    for (size_t k = 0; k < xq.size(); ++k) o[k] = (*this)(xq[k]);
    return o;
}

double interpClamped(double x, const std::vector<double>& xp, const std::vector<double>& fp) {
    if (xp.empty()) return 0.0;
    if (x <= xp.front()) return fp.front();
    if (x >= xp.back()) return fp.back();
    size_t j = static_cast<size_t>(std::upper_bound(xp.begin(), xp.end(), x) - xp.begin());
    double x0 = xp[j - 1], x1 = xp[j];
    double t = x1 != x0 ? (x - x0) / (x1 - x0) : 0.0;
    return fp[j - 1] + t * (fp[j] - fp[j - 1]);
}

}  // namespace sing
