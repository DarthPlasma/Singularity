#include "electro/kinetics.h"
#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/linalg.h"
#include "core/lsq.h"
#include "stats/stats.h"

namespace sing::kin {

namespace {
const double NaN = std::numeric_limits<double>::quiet_NaN();

size_t argMinAbs(const std::vector<double>& E, const std::vector<double>& i) {
    size_t k = 0;
    double best = std::numeric_limits<double>::infinity();
    for (size_t j = 0; j < i.size() && j < E.size(); ++j)
        if (std::isfinite(i[j]) && std::isfinite(E[j]) && std::fabs(i[j]) < best) {
            best = std::fabs(i[j]);
            k = j;
        }
    return k;
}

TafelBranch fitBranch(const std::vector<double>& E, const std::vector<double>& i, double lo, double hi, bool anodic, int n,
                      double T) {
    TafelBranch b;
    b.eLo = lo;
    b.eHi = hi;
    std::vector<double> x, y;
    for (size_t j = 0; j < E.size() && j < i.size(); ++j) {
        if (!(E[j] >= lo && E[j] <= hi) || !std::isfinite(i[j]) || i[j] == 0) continue;
        x.push_back(E[j]);
        y.push_back(std::log10(std::fabs(i[j])));
    }
    b.n = static_cast<int>(x.size());
    if (b.n < 3) return b;
    stats::LinearFit lf = stats::linearRegression(x, y);
    if (lf.slope == 0 || !std::isfinite(lf.slope)) return b;
    b.slope = lf.slope;
    b.intercept = lf.intercept;
    b.bVdec = std::fabs(1.0 / lf.slope);
    b.seB = lf.seSlope / (lf.slope * lf.slope);
    b.r2 = lf.r2;
    // b = 2.303 RT / (alpha n F)
    b.alpha = std::log(10.0) * kR * T / (b.bVdec * n * kF);
    // the sign must match the branch: anodic log|i| grows with E
    b.ok = anodic ? lf.slope > 0 : lf.slope < 0;
    return b;
}
}  // namespace

TafelResult tafel(const std::vector<double>& E, const std::vector<double>& i, double a0, double a1, double c0, double c1,
                  int n, double T) {
    TafelResult r;
    if (E.size() < 3 || E.size() != i.size()) {
        r.message = loc("Servono almeno 3 punti con potenziale e corrente.");
        return r;
    }
    size_t k = argMinAbs(E, i);
    r.eZero = E[k];
    r.anodic = fitBranch(E, i, r.eZero + std::min(a0, a1), r.eZero + std::max(a0, a1), true, n, T);
    r.cathodic = fitBranch(E, i, r.eZero - std::max(c0, c1), r.eZero - std::min(c0, c1), false, n, T);
    const TafelBranch &A = r.anodic, &C = r.cathodic;
    if (A.ok && C.ok) {
        // intersection of the two lines
        r.eCorr = (C.intercept - A.intercept) / (A.slope - C.slope);
        r.iCorr = std::pow(10.0, A.intercept + A.slope * r.eCorr);
    } else if (A.ok || C.ok) {
        const TafelBranch& B = A.ok ? A : C;
        r.eCorr = r.eZero;
        r.iCorr = std::pow(10.0, B.intercept + B.slope * r.eZero);
        r.message = std::string(loc("Un solo ramo utilizzabile (")) + (A.ok ? "anodico" : "catodico") +
                    loc("): i_corr estrapolata al potenziale di corrente minima.");
    } else {
        r.message = loc("Nessun ramo lineare nelle finestre scelte: allarga o sposta gli intervalli.");
    }
    for (const TafelBranch* b : {&A, &C})
        if (b->ok && b->r2 < 0.98) {
            r.message += (r.message.empty() ? "" : " ") + std::string(loc("Un ramo è poco lineare (R² < 0,98): ")) +
                         loc("restringi la finestra alla parte rettilinea.");
            break;
        }
    return r;
}

double butlerVolmer(double E, double i0, double aa, double ac, double eEq, int n, double T) {
    double f = n * kF / (kR * T);
    double eta = E - eEq;
    return i0 * (std::exp(aa * f * eta) - std::exp(-ac * f * eta));
}

BVResult fitButlerVolmer(const std::vector<double>& E, const std::vector<double>& i, const BVOptions& opt) {
    BVResult out;
    std::vector<double> e, c;
    size_t k0 = argMinAbs(E, i);
    double eStart = std::isfinite(opt.eEq) ? opt.eEq : (E.empty() ? 0 : E[k0]);
    for (size_t j = 0; j < E.size() && j < i.size(); ++j) {
        if (!std::isfinite(E[j]) || !std::isfinite(i[j])) continue;
        if (opt.window > 0 && std::fabs(E[j] - eStart) > opt.window) continue;
        e.push_back(E[j]);
        c.push_back(i[j]);
    }
    out.n = static_cast<int>(e.size());
    int nFree = opt.fitEeq ? 4 : 3;
    if (out.n <= nFree) {
        out.message = loc("Troppi pochi punti per il fit di Butler-Volmer.");
        return out;
    }
    double imax = 0;
    for (double v : c) imax = std::max(imax, std::fabs(v));
    // relative weighting: the small currents near Eeq count as much as the large ones
    double floor = 1e-3 * imax;
    double i0 = opt.i0 > 0 ? opt.i0 : std::max(floor * 1e-3, 0.05 * imax * 1e-2);
    if (opt.i0 <= 0) {
        // guess from a quick Tafel on the outer 30% of the range
        double span = 0;
        for (double v : e) span = std::max(span, std::fabs(v - eStart));
        TafelResult t = tafel(e, c, 0.4 * span, span, 0.4 * span, span, opt.nElectrons, opt.temperatureK);
        if (t.iCorr > 0 && std::isfinite(t.iCorr)) i0 = t.iCorr;
    }
    int n = opt.nElectrons;
    double T = opt.temperatureK;
    // x = [log10 i0, aa, ac, eEq]
    std::vector<double> x0 = {std::log10(i0), opt.alphaA, opt.alphaC, eStart};
    std::vector<double> lo = {std::log10(imax) - 15, 0.01, 0.01, eStart - 1};
    std::vector<double> hi = {std::log10(imax) + 3, 3.0, 3.0, eStart + 1};
    if (!opt.fitEeq) {
        x0.pop_back();
        lo.pop_back();
        hi.pop_back();
    }
    auto model = [&](const std::vector<double>& x, double Ej) {
        double ee = opt.fitEeq ? x[3] : eStart;
        return butlerVolmer(Ej, std::pow(10.0, x[0]), x[1], x[2], ee, n, T);
    };
    ResidualFn f = [&](const std::vector<double>& x, std::vector<double>& r) {
        r.resize(e.size());
        for (size_t j = 0; j < e.size(); ++j) {
            double m = model(x, e[j]);
            r[j] = (m - c[j]) / std::max(std::fabs(c[j]), floor);
            if (!std::isfinite(r[j])) r[j] = 1e10;
        }
    };
    LsqResult best;
    bool have = false;
    // a few starts on the transfer coefficients: the problem has shallow valleys
    for (double a : {opt.alphaA, 0.3, 0.7}) {
        std::vector<double> s = x0;
        s[1] = a;
        s[2] = 1.0 - a > 0.05 ? (a == opt.alphaA ? opt.alphaC : 1.0 - a) : opt.alphaC;
        LsqResult lr = leastSquares(f, s, lo, hi);
        if (!have || lr.cost < best.cost) {
            best = lr;
            have = true;
        }
    }
    out.i0 = std::pow(10.0, best.x[0]);
    out.alphaA = best.x[1];
    out.alphaC = best.x[2];
    out.eEq = opt.fitEeq ? best.x[3] : eStart;
    double ss = 0;
    for (double r : best.fun) ss += r * r;
    out.rmsRel = std::sqrt(ss / best.fun.size());
    int dof = out.n - nFree;
    Mat cov = pinv(best.jac.transposed() * best.jac);
    double s2 = 2 * best.cost / std::max(dof, 1);
    auto se = [&](int k) { return std::sqrt(std::max(0.0, cov(k, k) * s2)); };
    out.seI0 = out.i0 * std::log(10.0) * se(0);
    out.seAlphaA = se(1);
    out.seAlphaC = se(2);
    out.seEEq = opt.fitEeq ? se(3) : NaN;
    out.ok = best.success || best.cost < 1e-6;
    out.message = best.message;
    return out;
}

}  // namespace sing::kin
