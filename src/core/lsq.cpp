#include "core/lsq.h"
#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sing {

namespace {

double dot(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (size_t i = 0; i < a.size(); ++i) s += a[i] * b[i];
    return s;
}

void sanitize(std::vector<double>& r) {
    for (double& v : r)
        if (!std::isfinite(v)) v = std::isnan(v) ? 1e10 : (v > 0 ? 1e10 : -1e10);
}

}  // namespace

LsqResult leastSquares(const ResidualFn& f, std::vector<double> x, const std::vector<double>& lo,
                       const std::vector<double>& hi, const LsqOptions& opt) {
    const int n = static_cast<int>(x.size());
    const double eps = std::numeric_limits<double>::epsilon();
    LsqResult res;
    for (int j = 0; j < n; ++j) x[j] = std::clamp(x[j], lo[j], hi[j]);

    auto eval = [&](const std::vector<double>& xx, std::vector<double>& r) {
        f(xx, r);
        sanitize(r);
        ++res.nfev;
    };

    std::vector<double> r;
    eval(x, r);
    const int m = static_cast<int>(r.size());
    double cost = 0.5 * dot(r, r);

    auto jacobian = [&](const std::vector<double>& xx, const std::vector<double>& r0) {
        Mat J(m, n);
        std::vector<double> xp = xx, rp;
        for (int j = 0; j < n; ++j) {
            double h = std::sqrt(eps) * std::max(1.0, std::fabs(xx[j]));
            if (xx[j] + h > hi[j]) h = -h;  // step back from the upper bound
            xp[j] = xx[j] + h;
            eval(xp, rp);
            for (int i = 0; i < m; ++i) J(i, j) = (rp[i] - r0[i]) / h;
            xp[j] = xx[j];
        }
        return J;
    };

    Mat J = jacobian(x, r);
    std::vector<double> scale(n, 0.0);  // x_scale = "jac": running max of column norms
    double lambda = -1, nu = 2;
    res.message = loc("raggiunto il numero massimo di valutazioni");

    while (res.nfev < opt.maxNfev) {
        // gradient and normal matrix
        std::vector<double> g(n, 0.0);
        Mat H(n, n);
        for (int j = 0; j < n; ++j) {
            double cn = 0;
            for (int i = 0; i < m; ++i) {
                g[j] += J(i, j) * r[i];
                cn += J(i, j) * J(i, j);
            }
            scale[j] = std::max(scale[j], std::sqrt(cn));
            if (scale[j] == 0.0) scale[j] = 1.0;
        }
        for (int a = 0; a < n; ++a)
            for (int b = a; b < n; ++b) {
                double s = 0;
                for (int i = 0; i < m; ++i) s += J(i, a) * J(i, b);
                H(a, b) = H(b, a) = s;
            }
        // active set: at a bound with the descent direction pointing outside
        std::vector<int> freeIdx;
        double gmax = 0;
        for (int j = 0; j < n; ++j) {
            bool atLo = x[j] <= lo[j] && g[j] > 0;
            bool atHi = x[j] >= hi[j] && g[j] < 0;
            if (atLo || atHi) continue;
            freeIdx.push_back(j);
            gmax = std::max(gmax, std::fabs(g[j]));
        }
        if (freeIdx.empty() || gmax < opt.gtol) {
            res.success = true;
            res.message = loc("gradiente sotto la tolleranza");
            break;
        }
        if (lambda < 0) {
            double dmax = 0;
            for (int j : freeIdx) dmax = std::max(dmax, H(j, j) / (scale[j] * scale[j]));
            lambda = 1e-3 * (dmax > 0 ? dmax : 1.0);
        }

        bool accepted = false;
        bool stop = false;
        while (!accepted && res.nfev < opt.maxNfev) {
            int nf = static_cast<int>(freeIdx.size());
            Mat A(nf, nf);
            std::vector<double> rhs(nf), d;
            for (int a = 0; a < nf; ++a) {
                int ja = freeIdx[a];
                for (int b = 0; b < nf; ++b) A(a, b) = H(ja, freeIdx[b]);
                A(a, a) += lambda * scale[ja] * scale[ja];
                rhs[a] = -g[ja];
            }
            if (!solveSPD(A, rhs, d)) {
                lambda *= nu;
                nu *= 2;
                if (lambda > 1e20) { stop = true; res.message = loc("sistema singolare"); break; }
                continue;
            }
            std::vector<double> xn = x;
            for (int a = 0; a < nf; ++a) {
                int ja = freeIdx[a];
                xn[ja] = std::clamp(x[ja] + d[a], lo[ja], hi[ja]);
            }
            std::vector<double> step(n);
            for (int j = 0; j < n; ++j) step[j] = xn[j] - x[j];
            // predicted reduction with the projected step
            std::vector<double> Hs(n, 0.0);
            for (int a = 0; a < n; ++a)
                for (int b = 0; b < n; ++b) Hs[a] += H(a, b) * step[b];
            double pred = -(dot(g, step) + 0.5 * dot(step, Hs));
            double snorm = std::sqrt(dot(step, step)), xnorm = std::sqrt(dot(x, x));
            if (snorm <= opt.xtol * (opt.xtol + xnorm)) {
                res.success = true;
                res.message = loc("passo sotto la tolleranza");
                stop = true;
                break;
            }
            std::vector<double> rn;
            eval(xn, rn);
            double costN = 0.5 * dot(rn, rn);
            double actual = cost - costN;
            double rho = pred > 0 ? actual / pred : -1.0;
            if (actual > 0 && rho > 1e-4) {
                accepted = true;
                bool ftolHit = actual < opt.ftol * cost && rho > 0.25;
                x = xn;
                r = rn;
                cost = costN;
                double t = 2 * rho - 1;
                lambda *= std::max(1.0 / 3.0, 1.0 - t * t * t);
                nu = 2;
                if (ftolHit) {
                    res.success = true;
                    res.message = loc("variazione del costo sotto la tolleranza");
                    stop = true;
                }
                J = jacobian(x, r);
            } else {
                lambda *= nu;
                nu *= 2;
                if (lambda > 1e20) {
                    res.success = true;
                    res.message = loc("nessun passo migliorativo");
                    stop = true;
                    break;
                }
            }
        }
        if (stop) break;
    }
    res.x = x;
    res.fun = r;
    res.jac = J;
    res.cost = cost;
    return res;
}

}  // namespace sing
