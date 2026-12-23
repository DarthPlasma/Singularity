#include "stats/stats.h"
#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "core/expr.h"
#include "core/linalg.h"
#include "core/lsq.h"

namespace sing::stats {

namespace {
const double NaN = std::numeric_limits<double>::quiet_NaN();

std::vector<double> clean(const std::vector<double>& v) {
    std::vector<double> o;
    for (double x : v)
        if (std::isfinite(x)) o.push_back(x);
    return o;
}

double quantileSorted(const std::vector<double>& s, double p) {
    if (s.empty()) return NaN;
    double pos = p * static_cast<double>(s.size() - 1);
    size_t lo = static_cast<size_t>(std::floor(pos));
    size_t hi = std::min(lo + 1, s.size() - 1);
    return s[lo] + (pos - static_cast<double>(lo)) * (s[hi] - s[lo]);
}

double meanOf(const std::vector<double>& v) {
    return v.empty() ? NaN : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}

double varOf(const std::vector<double>& v) {
    if (v.size() < 2) return NaN;
    double m = meanOf(v), s = 0;
    for (double x : v) s += (x - m) * (x - m);
    return s / static_cast<double>(v.size() - 1);
}

// pairs where both values are finite
void pairs(const std::vector<double>& x, const std::vector<double>& y, std::vector<double>& xo,
           std::vector<double>& yo, const std::vector<double>* w = nullptr, std::vector<double>* wo = nullptr) {
    xo.clear();
    yo.clear();
    if (wo) wo->clear();
    size_t n = std::min(x.size(), y.size());
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(x[i]) || !std::isfinite(y[i])) continue;
        double wi = 1.0;
        if (w) {
            wi = i < w->size() ? (*w)[i] : NaN;
            if (!std::isfinite(wi) || wi <= 0) continue;
        }
        xo.push_back(x[i]);
        yo.push_back(y[i]);
        if (wo) wo->push_back(wi);
    }
}

double betacf(double a, double b, double x) {
    const int maxIt = 300;
    const double eps = 3e-16, fpmin = 1e-300;
    double qab = a + b, qap = a + 1, qam = a - 1, c = 1, d = 1 - qab * x / qap;
    if (std::fabs(d) < fpmin) d = fpmin;
    d = 1 / d;
    double h = d;
    for (int m = 1; m <= maxIt; ++m) {
        int m2 = 2 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1 + aa * d;
        if (std::fabs(d) < fpmin) d = fpmin;
        c = 1 + aa / c;
        if (std::fabs(c) < fpmin) c = fpmin;
        d = 1 / d;
        h *= d * c;
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1 + aa * d;
        if (std::fabs(d) < fpmin) d = fpmin;
        c = 1 + aa / c;
        if (std::fabs(c) < fpmin) c = fpmin;
        d = 1 / d;
        double del = d * c;
        h *= del;
        if (std::fabs(del - 1) < eps) break;
    }
    return h;
}

std::vector<double> ranks(const std::vector<double>& v) {
    std::vector<size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return v[a] < v[b]; });
    std::vector<double> r(v.size());
    size_t i = 0;
    while (i < idx.size()) {
        size_t j = i;
        while (j + 1 < idx.size() && v[idx[j + 1]] == v[idx[i]]) ++j;
        double avg = 0.5 * static_cast<double>(i + j) + 1.0;
        for (size_t k = i; k <= j; ++k) r[idx[k]] = avg;
        i = j + 1;
    }
    return r;
}

}  // namespace

// ============================================================ distributions

double normalCdf(double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); }

double incompleteBeta(double a, double b, double x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    double bt = std::exp(std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) + a * std::log(x) + b * std::log1p(-x));
    if (x < (a + 1) / (a + b + 2)) return bt * betacf(a, b, x) / a;
    return 1 - bt * betacf(b, a, 1 - x) / b;
}

double incompleteGammaP(double a, double x) {
    if (x <= 0) return 0;
    if (x < a + 1) {
        double ap = a, sum = 1 / a, del = sum;
        for (int n = 0; n < 500; ++n) {
            ap += 1;
            del *= x / ap;
            sum += del;
            if (std::fabs(del) < std::fabs(sum) * 1e-16) break;
        }
        return sum * std::exp(-x + a * std::log(x) - std::lgamma(a));
    }
    double b = x + 1 - a, c = 1e300, d = 1 / b, h = d;
    for (int i = 1; i < 500; ++i) {
        double an = -i * (i - a);
        b += 2;
        d = an * d + b;
        if (std::fabs(d) < 1e-300) d = 1e-300;
        c = b + an / c;
        if (std::fabs(c) < 1e-300) c = 1e-300;
        d = 1 / d;
        double del = d * c;
        h *= del;
        if (std::fabs(del - 1) < 1e-16) break;
    }
    return 1 - std::exp(-x + a * std::log(x) - std::lgamma(a)) * h;
}

double studentTTwoSidedP(double t, double dof) {
    if (!std::isfinite(t)) return std::isnan(t) ? NaN : 0.0;
    return incompleteBeta(dof / 2, 0.5, dof / (dof + t * t));
}

double studentTCdf(double t, double dof) {
    double p = 0.5 * studentTTwoSidedP(t, dof);
    return t > 0 ? 1 - p : p;
}

double studentTQuantile(double p, double dof) {
    double lo = -1e4, hi = 1e4;
    for (int i = 0; i < 200; ++i) {
        double mid = 0.5 * (lo + hi);
        (studentTCdf(mid, dof) < p ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

double fSurvival(double F, double d1, double d2) {
    if (!(F > 0)) return 1.0;
    return incompleteBeta(d2 / 2, d1 / 2, d2 / (d2 + d1 * F));
}

double chi2Survival(double x, double dof) { return 1 - incompleteGammaP(dof / 2, x / 2); }

// ============================================================ descriptive

Descriptive describe(const std::vector<double>& v) {
    Descriptive d;
    std::vector<double> s = clean(v);
    d.n = static_cast<int>(s.size());
    d.missing = static_cast<int>(v.size()) - d.n;
    if (s.empty()) {
        d.mean = d.sd = d.sem = d.variance = d.min = d.q1 = d.median = d.q3 = d.max = d.range = d.iqr = NaN;
        d.skewness = d.kurtosis = d.cv = NaN;
        return d;
    }
    std::sort(s.begin(), s.end());
    d.sum = std::accumulate(s.begin(), s.end(), 0.0);
    d.mean = d.sum / d.n;
    d.variance = varOf(s);
    d.sd = std::sqrt(d.variance);
    d.sem = d.sd / std::sqrt(static_cast<double>(d.n));
    d.min = s.front();
    d.max = s.back();
    d.range = d.max - d.min;
    d.q1 = quantileSorted(s, 0.25);
    d.median = quantileSorted(s, 0.5);
    d.q3 = quantileSorted(s, 0.75);
    d.iqr = d.q3 - d.q1;
    d.cv = d.mean != 0 ? d.sd / std::fabs(d.mean) : NaN;
    if (d.n > 2 && d.sd > 0) {
        double m2 = 0, m3 = 0, m4 = 0;
        for (double x : s) {
            double e = x - d.mean;
            m2 += e * e;
            m3 += e * e * e;
            m4 += e * e * e * e;
        }
        double n = d.n;
        m2 /= n; m3 /= n; m4 /= n;
        double g1 = m3 / std::pow(m2, 1.5);
        d.skewness = g1 * std::sqrt(n * (n - 1)) / (n - 2);  // adjusted (as Excel / Origin)
        if (d.n > 3) {
            double g2 = m4 / (m2 * m2) - 3;
            d.kurtosis = (n - 1) / ((n - 2) * (n - 3)) * ((n + 1) * g2 + 6);
        } else {
            d.kurtosis = NaN;
        }
    } else {
        d.skewness = d.kurtosis = NaN;
    }
    return d;
}

Histogram histogram(const std::vector<double>& v, int bins) {
    Histogram h;
    std::vector<double> s = clean(v);
    if (s.empty()) return h;
    std::sort(s.begin(), s.end());
    double lo = s.front(), hi = s.back();
    if (bins <= 0) {
        double iqr = quantileSorted(s, 0.75) - quantileSorted(s, 0.25);
        if (iqr > 0 && hi > lo) {
            double width = 2 * iqr / std::cbrt(static_cast<double>(s.size()));
            bins = static_cast<int>(std::ceil((hi - lo) / width));
        } else {
            bins = static_cast<int>(std::ceil(std::log2(static_cast<double>(s.size())) + 1));
        }
        bins = std::clamp(bins, 1, 500);
    }
    if (hi == lo) { lo -= 0.5; hi += 0.5; }
    h.binWidth = (hi - lo) / bins;
    h.counts.assign(static_cast<size_t>(bins), 0.0);
    for (int k = 0; k <= bins; ++k) h.edges.push_back(lo + k * h.binWidth);
    for (int k = 0; k < bins; ++k) h.centers.push_back(lo + (k + 0.5) * h.binWidth);
    for (double x : s) {
        int k = static_cast<int>((x - lo) / h.binWidth);
        h.counts[static_cast<size_t>(std::clamp(k, 0, bins - 1))] += 1;
    }
    return h;
}

// ============================================================ regressions

LinearFit linearRegression(const std::vector<double>& x0, const std::vector<double>& y0,
                           const std::vector<double>* w0, bool throughOrigin) {
    std::vector<double> x, y, w;
    pairs(x0, y0, x, y, w0, &w);
    LinearFit f;
    f.throughOrigin = throughOrigin;
    f.n = static_cast<int>(x.size());
    int p = throughOrigin ? 1 : 2;
    if (f.n < p + (throughOrigin ? 0 : 0) || f.n < 2) throw std::invalid_argument(loc("Servono almeno 2 punti validi"));
    double sw = 0, swx = 0, swy = 0;
    for (int i = 0; i < f.n; ++i) {
        sw += w[i];
        swx += w[i] * x[i];
        swy += w[i] * y[i];
    }
    double xm = throughOrigin ? 0 : swx / sw, ym = throughOrigin ? 0 : swy / sw;
    double sxx = 0, sxy = 0, syy = 0;
    for (int i = 0; i < f.n; ++i) {
        sxx += w[i] * (x[i] - xm) * (x[i] - xm);
        sxy += w[i] * (x[i] - xm) * (y[i] - ym);
        syy += w[i] * (y[i] - ym) * (y[i] - ym);
    }
    if (sxx == 0) throw std::invalid_argument(loc("Tutti i valori di X sono uguali"));
    f.slope = sxy / sxx;
    f.intercept = ym - f.slope * xm;
    f.rss = 0;
    for (int i = 0; i < f.n; ++i) {
        double e = y[i] - (f.intercept + f.slope * x[i]);
        f.rss += w[i] * e * e;
    }
    f.xMean = xm;
    f.sxx = sxx;
    f.sw = sw;
    f.dof = f.n - p;
    double s2 = f.dof > 0 ? f.rss / f.dof : NaN;
    f.sigma = std::sqrt(s2);
    f.seSlope = std::sqrt(s2 / sxx);
    f.seIntercept = throughOrigin ? 0 : std::sqrt(s2 * (1.0 / sw + xm * xm / sxx));
    double sst = 0;
    if (throughOrigin) {
        for (int i = 0; i < f.n; ++i) sst += w[i] * y[i] * y[i];
    } else {
        sst = syy;
    }
    f.r2 = sst > 0 ? 1 - f.rss / sst : NaN;
    f.adjR2 = f.dof > 0 ? 1 - (1 - f.r2) * (f.n - (throughOrigin ? 0 : 1)) / f.dof : NaN;
    f.r = (f.slope >= 0 ? 1 : -1) * std::sqrt(std::max(f.r2, 0.0));
    f.pSlope = f.dof > 0 && f.seSlope > 0 ? studentTTwoSidedP(f.slope / f.seSlope, f.dof) : NaN;
    return f;
}

double LinearFit::seMean(double x) const {
    if (throughOrigin) return std::fabs(x) * seSlope;
    return sigma * std::sqrt(1 / sw + (x - xMean) * (x - xMean) / sxx);
}

double PolyFit::seMean(double x) const {
    std::vector<double> g(static_cast<size_t>(cov.rows));
    double pw = 1;
    for (double& v : g) v = pw, pw *= (x - centre) / scale;
    const std::vector<double> cg = cov * g;
    double s = 0;
    for (size_t k = 0; k < g.size(); ++k) s += g[k] * cg[k];
    return std::sqrt(std::max(s, 0.0));
}

double PolyFit::eval(double x) const {
    double s = 0;
    for (size_t k = coeffs.size(); k-- > 0;) s = s * x + coeffs[k];
    return s;
}

PolyFit polynomialRegression(const std::vector<double>& x0, const std::vector<double>& y0, int order,
                             const std::vector<double>* w0) {
    std::vector<double> x, y, w;
    pairs(x0, y0, x, y, w0, &w);
    PolyFit f;
    f.n = static_cast<int>(x.size());
    int p = order + 1;
    if (order < 1 || order > 12) throw std::invalid_argument(loc("Ordine del polinomio fra 1 e 12"));
    if (f.n <= p) throw std::invalid_argument(loc("Servono più punti che coefficienti"));
    // scale x for conditioning: u = (x - c)/s
    auto [mn, mx] = std::minmax_element(x.begin(), x.end());
    double c = 0.5 * (*mn + *mx), s = 0.5 * (*mx - *mn);
    if (s == 0) throw std::invalid_argument(loc("Tutti i valori di X sono uguali"));
    Mat A(f.n, p);
    std::vector<double> b(static_cast<size_t>(f.n));
    for (int i = 0; i < f.n; ++i) {
        double sw = std::sqrt(w[i]), u = (x[i] - c) / s, pw = 1;
        for (int k = 0; k < p; ++k) {
            A(i, k) = pw * sw;
            pw *= u;
        }
        b[static_cast<size_t>(i)] = y[i] * sw;
    }
    std::vector<double> cu = lstsq(A, b);
    f.dof = f.n - p;
    // residuals
    f.rss = 0;
    double ym = 0, swt = 0;
    for (int i = 0; i < f.n; ++i) { ym += w[i] * y[i]; swt += w[i]; }
    ym /= swt;
    double sst = 0;
    for (int i = 0; i < f.n; ++i) {
        double u = (x[i] - c) / s, pw = 1, yf = 0;
        for (int k = 0; k < p; ++k) { yf += cu[static_cast<size_t>(k)] * pw; pw *= u; }
        f.rss += w[i] * (y[i] - yf) * (y[i] - yf);
        sst += w[i] * (y[i] - ym) * (y[i] - ym);
    }
    double s2 = f.rss / f.dof;
    Mat cov = pinv(A.transposed() * A);
    // back to powers of x: x^k coefficients via binomial expansion of ((x-c)/s)^j
    Mat T(p, p);  // coeff_x[k] = sum_j T(k,j) * cu[j]
    for (int j = 0; j < p; ++j) {
        // ((x - c)/s)^j = s^-j * sum_k C(j,k) x^k (-c)^(j-k)
        double binom = 1;
        for (int k = 0; k <= j; ++k) {
            if (k > 0) binom = binom * (j - k + 1) / k;
            T(k, j) = binom * std::pow(-c, j - k) / std::pow(s, j);
        }
    }
    f.centre = c;
    f.scale = s;
    f.cov = cov;
    for (double& v : f.cov.a) v *= s2;
    f.coeffs.assign(static_cast<size_t>(p), 0.0);
    for (int k = 0; k < p; ++k)
        for (int j = 0; j < p; ++j) f.coeffs[static_cast<size_t>(k)] += T(k, j) * cu[static_cast<size_t>(j)];
    Mat covx = T * cov * T.transposed();
    f.se.resize(static_cast<size_t>(p));
    for (int k = 0; k < p; ++k) f.se[static_cast<size_t>(k)] = std::sqrt(std::max(covx(k, k) * s2, 0.0));
    f.r2 = sst > 0 ? 1 - f.rss / sst : NaN;
    f.adjR2 = 1 - (1 - f.r2) * (f.n - 1) / f.dof;
    return f;
}

// ====================================================== user nonlinear fit

namespace {

class FitContext : public EvalContext {
public:
    FitContext(const std::vector<std::string>& names, const std::vector<double>& vals, const std::vector<double>& x)
        : names_(names), vals_(vals), x_(x) {}
    size_t rows() const override { return x_.size(); }
    bool variable(const std::string& n, Value& out) override {
        if (n == "x") {
            out = Value::vector(x_);
            return true;
        }
        for (size_t k = 0; k < names_.size(); ++k)
            if (names_[k] == n) {
                out = Value::number(vals_[k]);
                return true;
            }
        return false;
    }

private:
    const std::vector<std::string>& names_;
    const std::vector<double>& vals_;
    const std::vector<double>& x_;
};

}  // namespace

std::vector<std::string> formulaParameters(const std::string& formula, std::string* err) {
    Expression e;
    std::string msg;
    if (!e.parse(formula, msg)) {
        if (err) *err = msg;
        return {};
    }
    std::vector<std::string> out;
    for (const std::string& r : e.references())
        if (r != "x" && r[0] != '#' && r[0] != '@') out.push_back(r);
    return out;
}

std::vector<double> evalUserFunction(const std::string& formula, const std::vector<std::string>& names,
                                     const std::vector<double>& values, const std::vector<double>& x) {
    Expression e;
    std::string err;
    if (!e.parse(formula, err)) throw std::invalid_argument(loc("Formula non valida: ") + err);
    FitContext ctx(names, values, x);
    try {
        Value v = e.evaluate(ctx);
        std::vector<double> y(x.size());
        for (size_t i = 0; i < x.size(); ++i) y[i] = v.at(i);
        return y;
    } catch (const EvalError& ex) {
        throw std::invalid_argument(ex.what());
    }
}

UserFitResult fitUserFunction(const std::string& formula, const std::vector<std::string>& names,
                              const std::vector<double>& init, const std::vector<double>& x0,
                              const std::vector<double>& y0, const std::vector<double>* w0,
                              const std::vector<bool>* fixed) {
    Expression e;
    std::string err;
    if (!e.parse(formula, err)) throw std::invalid_argument(loc("Formula non valida: ") + err);
    if (names.size() != init.size()) throw std::invalid_argument(loc("Numero di valori iniziali diverso dai parametri"));
    std::vector<double> x, y, w;
    pairs(x0, y0, x, y, w0, &w);
    std::vector<int> freeIdx;
    for (size_t k = 0; k < names.size(); ++k)
        if (!fixed || k >= fixed->size() || !(*fixed)[k]) freeIdx.push_back(static_cast<int>(k));
    if (freeIdx.empty()) throw std::invalid_argument(loc("Tutti i parametri sono fissati"));
    if (x.size() <= freeIdx.size()) throw std::invalid_argument(loc("Servono più punti che parametri liberi"));

    std::vector<double> sw(w.size());
    for (size_t i = 0; i < w.size(); ++i) sw[i] = std::sqrt(w[i]);
    std::vector<double> vals = init;
    std::vector<std::string> warnings;
    auto full = [&](const std::vector<double>& p) {
        std::vector<double> v = init;
        for (size_t j = 0; j < freeIdx.size(); ++j) v[static_cast<size_t>(freeIdx[j])] = p[j];
        return v;
    };
    // check once, so that syntax/name errors are reported instead of fitted
    {
        FitContext ctx(names, vals, x);
        try {
            e.evaluate(ctx);
        } catch (const EvalError& ex) {
            throw std::invalid_argument(ex.what());
        }
        warnings = ctx.warnings;
    }
    ResidualFn fn = [&](const std::vector<double>& p, std::vector<double>& r) {
        std::vector<double> v = full(p);
        FitContext ctx(names, v, x);
        r.assign(x.size(), 1e10);
        try {
            Value val = e.evaluate(ctx);
            for (size_t i = 0; i < x.size(); ++i) r[i] = (val.at(i) - y[i]) * sw[i];
        } catch (const EvalError&) {
        }
    };
    std::vector<double> p0, lo, hi;
    for (int k : freeIdx) {
        p0.push_back(init[static_cast<size_t>(k)]);
        lo.push_back(-HUGE_VAL);
        hi.push_back(HUGE_VAL);
    }
    LsqOptions opt;
    opt.maxNfev = 20000;
    LsqResult lr = leastSquares(fn, p0, lo, hi, opt);

    UserFitResult out;
    out.names = names;
    out.values = full(lr.x);
    out.n = static_cast<int>(x.size());
    out.dof = out.n - static_cast<int>(freeIdx.size());
    for (double r : lr.fun) out.chi2 += r * r;
    out.chi2Reduced = out.chi2 / std::max(out.dof, 1);
    double ym = 0, swt = 0;
    for (size_t i = 0; i < y.size(); ++i) { ym += w[i] * y[i]; swt += w[i]; }
    ym /= swt;
    double sst = 0;
    for (size_t i = 0; i < y.size(); ++i) sst += w[i] * (y[i] - ym) * (y[i] - ym);
    out.r2 = sst > 0 ? 1 - out.chi2 / sst : NaN;
    out.stderr_.assign(names.size(), NaN);
    Mat cov = pinv(lr.jac.transposed() * lr.jac);
    for (size_t j = 0; j < freeIdx.size(); ++j)
        out.stderr_[static_cast<size_t>(freeIdx[j])] =
            std::sqrt(std::max(cov(static_cast<int>(j), static_cast<int>(j)) * out.chi2Reduced, 0.0));
    out.cov = Mat(static_cast<int>(names.size()), static_cast<int>(names.size()));
    for (size_t a = 0; a < freeIdx.size(); ++a)
        for (size_t b = 0; b < freeIdx.size(); ++b)
            out.cov(freeIdx[a], freeIdx[b]) = cov(static_cast<int>(a), static_cast<int>(b)) * out.chi2Reduced;
    out.success = lr.success;
    out.message = lr.message;
    out.warnings = warnings;
    return out;
}

std::vector<double> seMean(const std::string& formula, const UserFitResult& r, const std::vector<double>& x) {
    const size_t n = r.names.size();
    std::vector<std::vector<double>> g(n);  // d y / d parameter
    for (size_t k = 0; k < n; ++k) {
        const double var = r.cov(static_cast<int>(k), static_cast<int>(k));
        if (!(var > 0)) continue;
        // a small part of its error, or of itself if the error is enormous
        double h = 1e-3 * std::sqrt(var);
        if (r.values[k] != 0) h = std::clamp(h, 1e-7 * std::fabs(r.values[k]), 1e-4 * std::fabs(r.values[k]));
        std::vector<double> a = r.values, b = r.values;
        a[k] -= h;
        b[k] += h;
        const auto ya = evalUserFunction(formula, r.names, a, x), yb = evalUserFunction(formula, r.names, b, x);
        g[k].resize(x.size());
        for (size_t i = 0; i < x.size(); ++i) g[k][i] = (yb[i] - ya[i]) / (2 * h);
    }
    std::vector<double> out(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        double s = 0;
        for (size_t a = 0; a < n; ++a)
            for (size_t b = 0; b < n; ++b)
                if (!g[a].empty() && !g[b].empty()) s += g[a][i] * r.cov(static_cast<int>(a), static_cast<int>(b)) * g[b][i];
        out[i] = std::sqrt(std::max(s, 0.0));
    }
    return out;
}

Criteria criteria(double rss, int n, int k) {
    Criteria c;
    // the variance is a parameter too; a perfect fit has no logarithm
    const double kk = k + 1, base = n * std::log(std::max(rss, 1e-300) / n);
    c.aic = base + 2 * kk;
    c.aicc = n - kk - 1 > 0 ? c.aic + 2 * kk * (kk + 1) / (n - kk - 1) : NaN;
    c.bic = base + kk * std::log(static_cast<double>(n));
    return c;
}

double fTestNested(double rssSimple, int kSimple, double rssFull, int kFull, int n, double* F) {
    const double d1 = kFull - kSimple, d2 = n - kFull;
    if (d1 <= 0 || d2 <= 0 || !(rssFull > 0)) return NaN;
    const double f = std::max(0.0, (rssSimple - rssFull) / d1) / (rssFull / d2);
    if (F) *F = f;
    return fSurvival(f, d1, d2);
}

GlobalFit fitGlobal(const std::string& formula, const std::vector<std::string>& names, const std::vector<std::vector<double>>& init,
                    const std::vector<bool>& shared, const std::vector<bool>& fixed, const std::vector<GlobalCurve>& given, bool evenly) {
    Expression e;
    std::string err;
    if (!e.parse(formula, err)) throw std::invalid_argument(loc("Formula non valida: ") + err);
    const size_t np = names.size(), nc = given.size();
    if (nc < 2) throw std::invalid_argument(loc("Servono almeno due curve."));
    if (init.size() != nc || shared.size() != np || fixed.size() != np) throw std::invalid_argument(loc("Numero di valori iniziali diverso dai parametri"));
    std::vector<GlobalCurve> curves(nc);
    std::vector<double> weight(nc, 1.0);
    size_t total = 0;
    for (size_t c = 0; c < nc; ++c) {
        std::vector<double> w;
        pairs(given[c].x, given[c].y, curves[c].x, curves[c].y, nullptr, &w);
        curves[c].p = given[c].p;
        if (curves[c].x.empty()) throw std::invalid_argument(loc("Una delle curve non ha punti."));
        total += curves[c].x.size();
        if (evenly) {
            const auto [lo, hi] = std::minmax_element(curves[c].y.begin(), curves[c].y.end());
            if (*hi > *lo) weight[c] = 1 / (*hi - *lo);
        }
    }
    // where each parameter of each curve is among the free ones
    std::vector<std::vector<int>> where(nc, std::vector<int>(np, -1));
    std::vector<double> p0;
    for (size_t k = 0; k < np; ++k) {
        if (fixed[k]) continue;
        for (size_t c = 0; c < nc; ++c) {
            if (shared[k] && c > 0) {
                where[c][k] = where[0][k];
                continue;
            }
            where[c][k] = static_cast<int>(p0.size());
            p0.push_back(init[c][k]);
        }
    }
    if (p0.empty()) throw std::invalid_argument(loc("Tutti i parametri sono fissati"));
    if (total <= p0.size()) throw std::invalid_argument(loc("Servono più punti che parametri liberi"));
    std::vector<std::string> known = names;
    known.push_back("p");
    auto valuesOf = [&](const std::vector<double>& p, size_t c) {
        std::vector<double> v = init[c];
        for (size_t k = 0; k < np; ++k)
            if (where[c][k] >= 0) v[k] = p[static_cast<size_t>(where[c][k])];
        v.push_back(curves[c].p);
        return v;
    };
    // the unweighted residuals of a curve; throws EvalError
    auto residuals = [&](const std::vector<double>& p, size_t c) {
        const std::vector<double> v = valuesOf(p, c);
        FitContext ctx(known, v, curves[c].x);
        const Value val = e.evaluate(ctx);
        std::vector<double> r(curves[c].x.size());
        for (size_t i = 0; i < r.size(); ++i) r[i] = val.at(i) - curves[c].y[i];
        return r;
    };
    try {
        for (size_t c = 0; c < nc; ++c) residuals(p0, c);
    } catch (const EvalError& ex) {
        throw std::invalid_argument(ex.what());
    }
    ResidualFn fn = [&](const std::vector<double>& p, std::vector<double>& r) {
        r.assign(total, 1e10);
        size_t at = 0;
        for (size_t c = 0; c < nc; ++c) {
            try {
                const std::vector<double> one = residuals(p, c);
                for (size_t i = 0; i < one.size(); ++i) r[at + i] = std::isfinite(one[i]) ? one[i] * weight[c] : 1e10;
            } catch (const EvalError&) {
            }
            at += curves[c].x.size();
        }
    };
    LsqOptions opt;
    opt.maxNfev = 20000;
    const LsqResult lr = leastSquares(fn, p0, std::vector<double>(p0.size(), -HUGE_VAL), std::vector<double>(p0.size(), HUGE_VAL), opt);
    GlobalFit out;
    out.names = names;
    out.n = static_cast<int>(total);
    out.freeCount = static_cast<int>(p0.size());
    out.dof = out.n - out.freeCount;
    for (double r : lr.fun) out.chi2 += r * r;
    out.chi2Reduced = out.chi2 / std::max(out.dof, 1);
    const Mat cov = pinv(lr.jac.transposed() * lr.jac);
    double sstAll = 0;
    for (size_t c = 0; c < nc; ++c) {
        std::vector<double> v = valuesOf(lr.x, c), se(np, NaN);
        v.pop_back();
        for (size_t k = 0; k < np; ++k)
            if (const int j = where[c][k]; j >= 0) se[k] = std::sqrt(std::max(cov(j, j) * out.chi2Reduced, 0.0));
        out.values.push_back(v);
        out.stderr_.push_back(se);
        double rss = 0, sst = 0;
        const double m = meanOf(curves[c].y);
        try {
            for (double r : residuals(lr.x, c)) rss += r * r;
        } catch (const EvalError&) {
            rss = NaN;
        }
        for (double y : curves[c].y) sst += (y - m) * (y - m);
        out.r2.push_back(sst > 0 ? 1 - rss / sst : NaN);
        sstAll += sst * weight[c] * weight[c];
    }
    out.r2All = sstAll > 0 ? 1 - out.chi2 / sstAll : NaN;
    out.success = lr.success;
    out.message = lr.message;
    return out;
}

const std::vector<FitPreset>& fitPresets() {
    using V = std::vector<double>;
    auto ext = [](const V& x, const V& y, double& xmin, double& xmax, double& ymin, double& ymax, double& xAtMax) {
        xmin = HUGE_VAL; xmax = -HUGE_VAL; ymin = HUGE_VAL; ymax = -HUGE_VAL; xAtMax = 0;
        for (size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
            if (!std::isfinite(x[i]) || !std::isfinite(y[i])) continue;
            xmin = std::min(xmin, x[i]); xmax = std::max(xmax, x[i]);
            ymin = std::min(ymin, y[i]);
            if (y[i] > ymax) { ymax = y[i]; xAtMax = x[i]; }
        }
    };
    // i18n: begin (texts translated where shown)
    static const std::vector<FitPreset> k = {
        {"Lineare", "a + b*x", "retta", [](const V& x, const V& y) {
             try { auto f = linearRegression(x, y); return V{f.intercept, f.slope}; } catch (...) { return V{0, 1}; }
         }},
        {"Esponenziale (decadimento)", "y0 + A*exp(-x/t)", "y0 + A·e^(−x/t)", [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             double first = y.empty() ? 1 : y.front(), last = y.empty() ? 0 : y.back();
             return V{last, first - last, (b - a) / 3};
         }},
        {"Esponenziale doppio", "y0 + A1*exp(-x/t1) + A2*exp(-x/t2)", "due costanti di tempo",
         [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             double first = y.empty() ? 1 : y.front(), last = y.empty() ? 0 : y.back();
             return V{last, (first - last) / 2, (b - a) / 10, (first - last) / 2, (b - a) / 2};
         }},
        {"Crescita esponenziale", "y0 + A*exp(x/t)", "y0 + A·e^(x/t)", [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             return V{c, (d - c) / 10, (b - a) / 3};
         }},
        {"Gaussiana", "y0 + A*exp(-(x-xc)^2/(2*w^2))", "picco gaussiano", [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             return V{c, d - c, xm, (b - a) / 10};
         }},
        {"Lorentziana", "y0 + A*w^2/((x-xc)^2 + w^2)", "picco lorentziano", [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             return V{c, d - c, (b - a) / 10, xm};
         }},
        {"Legge di potenza", "A*x^b", "A·x^b", [](const V&, const V&) { return V{1, 1}; }},
        {"Logaritmica", "a + b*ln(x)", "a + b·ln x", [](const V&, const V&) { return V{0, 1}; }},
        {"Sigmoide (Boltzmann)", "A2 + (A1-A2)/(1 + exp((x-x0)/dx))", "gradino morbido",
         [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             bool rising = !y.empty() && y.back() > y.front();
             return V{rising ? d : c, rising ? c : d, 0.5 * (a + b), (b - a) / 10};
         }},
        {"Hill / Michaelis-Menten", "Vmax*x^n/(K^n + x^n)", "saturazione", [ext](const V& x, const V& y) {
             double a, b, c, d, xm; ext(x, y, a, b, c, d, xm);
             return V{d, 1, 0.5 * (a + b)};
         }},
        {"Cottrell", "a/sqrt(x) + b", "i = a/√t + b", [](const V&, const V&) { return V{1, 0}; }},
        {"Arrhenius", "A*exp(-Ea/(8.314462618*x))", "k = A·e^(−Ea/RT), T in K", [](const V&, const V&) {
             return V{1e6, 5e4};
         }},
    };
    // i18n: end
    return k;
}

// ============================================================= smoothing

std::vector<double> movingAverage(const std::vector<double>& y, int window) {
    int n = static_cast<int>(y.size()), h = std::max(window, 1) / 2;
    std::vector<double> o(y.size(), NaN);
    for (int i = 0; i < n; ++i) {
        double s = 0;
        int c = 0;
        for (int k = std::max(0, i - h); k <= std::min(n - 1, i + h); ++k)
            if (std::isfinite(y[static_cast<size_t>(k)])) { s += y[static_cast<size_t>(k)]; ++c; }
        o[static_cast<size_t>(i)] = c ? s / c : NaN;
    }
    return o;
}

std::vector<double> savitzkyGolay(const std::vector<double>& y, int window, int order, int deriv) {
    int n = static_cast<int>(y.size());
    if (window % 2 == 0) ++window;
    window = std::min(window, n % 2 ? n : n - 1);
    if (window < 1) return y;
    order = std::min(order, window - 1);
    int h = window / 2;
    std::vector<double> o(y.size(), NaN);
    for (int i = 0; i < n; ++i) {
        int a = std::clamp(i - h, 0, n - window);
        Mat A(window, order + 1);
        std::vector<double> b(static_cast<size_t>(window));
        for (int r = 0; r < window; ++r) {
            double u = a + r - i, pw = 1;
            for (int k = 0; k <= order; ++k) { A(r, k) = pw; pw *= u; }
            b[static_cast<size_t>(r)] = y[static_cast<size_t>(a + r)];
        }
        std::vector<double> c = lstsq(A, b);
        double fact = 1;
        for (int k = 2; k <= deriv; ++k) fact *= k;
        o[static_cast<size_t>(i)] = deriv <= order ? c[static_cast<size_t>(deriv)] * fact : 0.0;
    }
    return o;
}

// ================================================================= tests

TTest tTestOneSample(const std::vector<double>& x0, double mu0) {
    std::vector<double> x = clean(x0);
    TTest t;
    t.kind = loc("t a un campione");
    t.n1 = static_cast<int>(x.size());
    if (t.n1 < 2) throw std::invalid_argument(loc("Servono almeno 2 valori"));
    t.mean1 = meanOf(x);
    t.mean2 = mu0;
    t.diff = t.mean1 - mu0;
    double se = std::sqrt(varOf(x) / t.n1);
    t.dof = t.n1 - 1;
    t.t = t.diff / se;
    t.p = studentTTwoSidedP(t.t, t.dof);
    double q = studentTQuantile(0.975, t.dof);
    t.ciLow = t.diff - q * se;
    t.ciHigh = t.diff + q * se;
    return t;
}

TTest tTestTwoSample(const std::vector<double>& x0, const std::vector<double>& y0, bool equalVariance) {
    std::vector<double> x = clean(x0), y = clean(y0);
    TTest t;
    t.kind = equalVariance ? loc("t a due campioni (varianze uguali)") : loc("t di Welch (varianze diverse)");
    t.n1 = static_cast<int>(x.size());
    t.n2 = static_cast<int>(y.size());
    if (t.n1 < 2 || t.n2 < 2) throw std::invalid_argument(loc("Servono almeno 2 valori per gruppo"));
    t.mean1 = meanOf(x);
    t.mean2 = meanOf(y);
    t.diff = t.mean1 - t.mean2;
    double v1 = varOf(x), v2 = varOf(y), se;
    if (equalVariance) {
        double sp = ((t.n1 - 1) * v1 + (t.n2 - 1) * v2) / (t.n1 + t.n2 - 2);
        se = std::sqrt(sp * (1.0 / t.n1 + 1.0 / t.n2));
        t.dof = t.n1 + t.n2 - 2;
    } else {
        double a = v1 / t.n1, b = v2 / t.n2;
        se = std::sqrt(a + b);
        t.dof = (a + b) * (a + b) / (a * a / (t.n1 - 1) + b * b / (t.n2 - 1));
    }
    t.t = t.diff / se;
    t.p = studentTTwoSidedP(t.t, t.dof);
    double q = studentTQuantile(0.975, t.dof);
    t.ciLow = t.diff - q * se;
    t.ciHigh = t.diff + q * se;
    return t;
}

TTest tTestPaired(const std::vector<double>& x0, const std::vector<double>& y0) {
    std::vector<double> x, y;
    pairs(x0, y0, x, y);
    std::vector<double> d(x.size());
    for (size_t i = 0; i < x.size(); ++i) d[i] = x[i] - y[i];
    TTest t = tTestOneSample(d, 0.0);
    t.kind = loc("t per dati appaiati");
    t.mean1 = meanOf(x);
    t.mean2 = meanOf(y);
    t.n2 = t.n1;
    return t;
}

Anova anovaOneWay(const std::vector<std::vector<double>>& groups0) {
    Anova a;
    std::vector<std::vector<double>> g;
    for (const auto& v : groups0) {
        auto c = clean(v);
        if (!c.empty()) g.push_back(c);
    }
    if (g.size() < 2) throw std::invalid_argument(loc("Servono almeno 2 gruppi con dati"));
    double total = 0;
    int N = 0;
    for (const auto& v : g) {
        a.means.push_back(meanOf(v));
        a.counts.push_back(static_cast<int>(v.size()));
        total += std::accumulate(v.begin(), v.end(), 0.0);
        N += static_cast<int>(v.size());
    }
    double gm = total / N;
    for (size_t k = 0; k < g.size(); ++k) {
        a.ssBetween += a.counts[k] * (a.means[k] - gm) * (a.means[k] - gm);
        for (double x : g[k]) a.ssWithin += (x - a.means[k]) * (x - a.means[k]);
    }
    a.dfBetween = static_cast<int>(g.size()) - 1;
    a.dfWithin = N - static_cast<int>(g.size());
    if (a.dfWithin <= 0) throw std::invalid_argument(loc("Troppo pochi dati nei gruppi"));
    a.msBetween = a.ssBetween / a.dfBetween;
    a.msWithin = a.ssWithin / a.dfWithin;
    a.F = a.msWithin > 0 ? a.msBetween / a.msWithin : HUGE_VAL;
    a.p = fSurvival(a.F, a.dfBetween, a.dfWithin);
    return a;
}

Correlation pearson(const std::vector<double>& x0, const std::vector<double>& y0) {
    std::vector<double> x, y;
    pairs(x0, y0, x, y);
    Correlation c;
    c.n = static_cast<int>(x.size());
    if (c.n < 3) throw std::invalid_argument(loc("Servono almeno 3 coppie di valori"));
    double mx = meanOf(x), my = meanOf(y), sxy = 0, sxx = 0, syy = 0;
    for (int i = 0; i < c.n; ++i) {
        sxy += (x[i] - mx) * (y[i] - my);
        sxx += (x[i] - mx) * (x[i] - mx);
        syy += (y[i] - my) * (y[i] - my);
    }
    c.r = sxy / std::sqrt(sxx * syy);
    double t = c.r * std::sqrt((c.n - 2) / std::max(1 - c.r * c.r, 1e-300));
    c.p = studentTTwoSidedP(t, c.n - 2);
    return c;
}

Correlation spearman(const std::vector<double>& x0, const std::vector<double>& y0) {
    std::vector<double> x, y;
    pairs(x0, y0, x, y);
    return pearson(ranks(x), ranks(y));
}

}  // namespace sing::stats
