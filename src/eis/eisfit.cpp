#include "eis/eisfit.h"
#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>

#include "core/linalg.h"
#include "core/lsq.h"

namespace sing::eis {

namespace {

const double kNaNd = std::numeric_limits<double>::quiet_NaN();

std::vector<double> residualsOf(const std::vector<cd>& zm, const std::vector<cd>& z, Target target,
                                const std::vector<double>& wr, const std::vector<double>& wi) {
    size_t n = z.size();
    std::vector<double> r;
    switch (target) {
    case Target::Complex:
        r.resize(2 * n);
        for (size_t i = 0; i < n; ++i) {
            r[i] = (zm[i].real() - z[i].real()) / wr[i];
            r[n + i] = (zm[i].imag() - z[i].imag()) / wi[i];
        }
        break;
    case Target::Real:
        r.resize(n);
        for (size_t i = 0; i < n; ++i) r[i] = (zm[i].real() - z[i].real()) / wr[i];
        break;
    case Target::Imag:
        r.resize(n);
        for (size_t i = 0; i < n; ++i) r[i] = (zm[i].imag() - z[i].imag()) / wi[i];
        break;
    case Target::Bode:
        r.resize(2 * n);
        for (size_t i = 0; i < n; ++i) {
            r[i] = std::log(std::abs(zm[i])) - std::log(std::abs(z[i]));
            double d = std::arg(zm[i]) - std::arg(z[i]);
            d = std::fmod(d + std::numbers::pi, 2 * std::numbers::pi);
            if (d < 0) d += 2 * std::numbers::pi;
            r[n + i] = d - std::numbers::pi;
        }
        break;
    }
    return r;
}

}  // namespace

FitResult fitCircuit(const Circuit& c, const std::vector<double>& freq, const std::vector<cd>& z,
                     const FitOptions& opt) {
    const auto& params = c.parameters;
    std::vector<double> all;
    std::vector<int> freeIdx;
    for (size_t k = 0; k < params.size(); ++k) {
        all.push_back(params[k].value);
        if (!params[k].fixed) freeIdx.push_back(static_cast<int>(k));
    }
    if (freeIdx.empty()) throw std::invalid_argument(loc("Tutti i parametri sono fissati: niente da ottimizzare"));
    for (const auto& p : params) {
        if (p.lower <= 0 || p.upper <= p.lower)
            throw std::invalid_argument(loc("Limiti non validi per ") + p.name + loc(": servono 0 < min < max"));
        if (!(p.lower <= p.value && p.value <= p.upper))
            throw std::invalid_argument(loc("Il valore iniziale di ") + p.name + loc(" è fuori dai limiti"));
    }
    if (freq.size() != z.size() || freq.size() < 2) throw std::invalid_argument(loc("Dati insufficienti per il fit"));

    size_t nf = freeIdx.size();
    std::vector<double> lo(nf), hi(nf), xUser(nf);
    for (size_t j = 0; j < nf; ++j) {
        const auto& p = params[static_cast<size_t>(freeIdx[j])];
        lo[j] = std::log10(p.lower);
        hi[j] = std::log10(p.upper);
        xUser[j] = std::clamp(std::log10(p.value), lo[j], hi[j]);
    }

    size_t n = z.size();
    std::vector<double> wr(n, 1.0), wi(n, 1.0);
    for (size_t i = 0; i < n; ++i) {
        if (opt.weighting == Weighting::Modulus) wr[i] = wi[i] = std::abs(z[i]);
        else if (opt.weighting == Weighting::Proportional) {
            wr[i] = std::fabs(z[i].real());
            wi[i] = std::fabs(z[i].imag());
        }
        if (wr[i] == 0) wr[i] = 1.0;
        if (wi[i] == 0) wi[i] = 1.0;
    }

    auto fullValues = [&](const std::vector<double>& x) {
        std::vector<double> v = all;
        for (size_t j = 0; j < nf; ++j) v[static_cast<size_t>(freeIdx[j])] = std::pow(10.0, x[j]);
        return v;
    };
    ResidualFn fn = [&](const std::vector<double>& x, std::vector<double>& r) {
        r = residualsOf(c.impedance(freq, fullValues(x)), z, opt.target, wr, wi);
    };

    std::mt19937_64 rng(opt.seed);
    std::uniform_real_distribution<double> uni(-opt.spread, opt.spread);
    int nStarts = std::max(opt.nStarts, 1);
    std::vector<std::vector<double>> starts = {xUser};
    for (int s = 1; s < nStarts; ++s) {
        std::vector<double> x0(nf);
        for (size_t j = 0; j < nf; ++j) x0[j] = std::clamp(xUser[j] + uni(rng), lo[j], hi[j]);
        starts.push_back(x0);
    }

    LsqOptions lo2;
    lo2.maxNfev = opt.maxNfev;
    bool have = false;
    LsqResult best;
    int bestI = 0;
    for (int s = 0; s < nStarts; ++s) {
        LsqResult r = leastSquares(fn, starts[static_cast<size_t>(s)], lo, hi, lo2);
        if (std::isfinite(r.cost) && (!have || r.cost < best.cost)) {
            best = r;
            bestI = s;
            have = true;
        }
        if (opt.progress && !opt.progress(s + 1, nStarts)) throw FitCancelled();
    }
    if (!have) throw std::invalid_argument(loc("Il fit non è riuscito da nessun punto di partenza"));

    FitResult out;
    out.values = fullValues(best.x);
    int nObs = static_cast<int>(best.fun.size());
    out.nFree = static_cast<int>(nf);
    out.nPoints = static_cast<int>(n);
    out.chi2 = 0;
    for (double v : best.fun) out.chi2 += v * v;
    int dof = std::max(nObs - out.nFree, 1);
    out.chi2Reduced = out.chi2 / dof;
    out.stderr_.assign(params.size(), kNaNd);
    const Mat& J = best.jac;
    Mat JtJ = J.transposed() * J;
    Mat cov = pinv(JtJ);
    for (size_t j = 0; j < nf; ++j) {
        double sl = std::sqrt(std::max(cov(static_cast<int>(j), static_cast<int>(j)) * out.chi2Reduced, 0.0));
        size_t k = static_cast<size_t>(freeIdx[j]);
        out.stderr_[k] = out.values[k] * std::log(10.0) * sl;
    }
    out.success = best.success;
    out.message = best.message;
    out.nStarts = nStarts;
    out.bestStart = bestI;
    return out;
}

void guessInitial(Circuit& c, const std::vector<double>& freq, const std::vector<cd>& z) {
    if (freq.empty()) return;
    std::vector<size_t> order(freq.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return freq[a] < freq[b]; });
    double rHf = std::max(z[order.back()].real(), 1e-3);
    double rLf = z[order.front()].real();
    double rTot = std::max(rLf - rHf, rHf);
    size_t ipk = 0;
    for (size_t i = 1; i < z.size(); ++i)
        if (z[i].imag() < z[ipk].imag()) ipk = i;
    double fPeak = freq[ipk];
    std::vector<Parameter*> resistors;
    for (auto& p : c.parameters)
        if (p.unit == "Ω" && !p.fixed) resistors.push_back(&p);
    for (size_t i = 0; i < resistors.size(); ++i)
        resistors[i]->value = i == 0 ? rHf : rTot / static_cast<double>(std::max<size_t>(resistors.size() - 1, 1));
    for (auto& p : c.parameters) {
        if (p.fixed) continue;
        if (p.unit == "F" || p.unit == "S·s^n") p.value = 1.0 / (2 * std::numbers::pi * fPeak * rTot);
        p.value = std::clamp(p.value, p.lower, p.upper);
        p.stderr_ = -1;
    }
}

// ================================================================ Lin-KK

double KKResult::maxResidualPct() const {
    double m = 0;
    for (double v : resReal) m = std::max(m, std::fabs(v));
    for (double v : resImag) m = std::max(m, std::fabs(v));
    return 100 * m;
}

double KKResult::rmsResidualPct() const {
    double s = 0;
    for (double v : resReal) s += v * v;
    for (double v : resImag) s += v * v;
    size_t n = resReal.size() + resImag.size();
    return n ? 100 * std::sqrt(s / static_cast<double>(n)) : 0.0;
}

double KKResult::noisePct() const {
    double s = 0;
    size_t n = 0;
    for (const auto* r : {&resReal, &resImag})
        for (size_t i = 1; i < r->size(); ++i) {
            double d = (*r)[i] - (*r)[i - 1];
            s += d * d;
            ++n;
        }
    return n ? 100 * std::sqrt(s / static_cast<double>(n) / 2.0) : 0.0;
}

double KKResult::systematicPct() const {
    double a = rmsResidualPct(), b = noisePct();
    return std::sqrt(std::max(a * a - b * b, 0.0));
}

double KKResult::trendRatio() const {
    double n = noisePct();
    return n == 0 ? std::numeric_limits<double>::infinity() : rmsResidualPct() / n;
}

std::pair<std::string, std::string> KKResult::verdict() const {
    if (rmsResidualPct() < kNegligiblePct) return {"ok", loc("residui trascurabili")};
    double r = trendRatio();
    if (r < kRatioOk) return {"ok", loc("residui compatibili con il solo rumore")};
    if (r < kRatioBad) return {"warn", loc("lieve andamento sistematico oltre il rumore")};
    return {"bad", loc("andamento sistematico evidente (deriva o non linearità)")};
}

std::pair<std::vector<double>, std::vector<double>> KKResult::trend(int window) const {
    auto ma = [&](const std::vector<double>& x) {
        int n = static_cast<int>(x.size()), pad = window / 2;
        std::vector<double> o(x.size());
        for (int i = 0; i < n; ++i) {
            double s = 0;
            for (int k = i - pad; k < i - pad + window; ++k) s += x[static_cast<size_t>(std::clamp(k, 0, n - 1))];
            o[static_cast<size_t>(i)] = 100 * s / window;
        }
        return o;
    };
    return {ma(resReal), ma(resImag)};
}

namespace {

KKResult fitM(const std::vector<double>& freq, const std::vector<cd>& z, int M, bool addL, bool addC) {
    size_t n = freq.size();
    double fmax = *std::max_element(freq.begin(), freq.end());
    double fmin = *std::min_element(freq.begin(), freq.end());
    double tmin = 1 / (2 * std::numbers::pi * fmax), tmax = 1 / (2 * std::numbers::pi * fmin);
    std::vector<double> tau;
    if (M == 1) tau = {tmin};
    else
        for (int k = 0; k < M; ++k)
            tau.push_back(std::pow(10.0, std::log10(tmin) + (std::log10(tmax) - std::log10(tmin)) * k / (M - 1)));
    int ncol = 1 + M + (addL ? 1 : 0) + (addC ? 1 : 0);
    std::vector<std::vector<cd>> A(n, std::vector<cd>(static_cast<size_t>(ncol)));
    for (size_t i = 0; i < n; ++i) {
        double w = 2 * std::numbers::pi * freq[i];
        int c = 0;
        A[i][c++] = 1.0;
        for (double t : tau) A[i][static_cast<size_t>(c++)] = 1.0 / (1.0 + cd(0, w * t));
        if (addL) A[i][static_cast<size_t>(c++)] = cd(0, w);
        if (addC) A[i][static_cast<size_t>(c++)] = cd(0, -1.0 / w);
    }
    int m = static_cast<int>(2 * n);
    Mat Ar(m, ncol);
    std::vector<double> br(static_cast<size_t>(m));
    for (size_t i = 0; i < n; ++i) {
        double wt = 1.0 / std::abs(z[i]);
        for (int c = 0; c < ncol; ++c) {
            Ar(static_cast<int>(i), c) = A[i][static_cast<size_t>(c)].real() * wt;
            Ar(static_cast<int>(n + i), c) = A[i][static_cast<size_t>(c)].imag() * wt;
        }
        br[i] = z[i].real() * wt;
        br[n + i] = z[i].imag() * wt;
    }
    std::vector<double> norm(static_cast<size_t>(ncol), 0.0);
    for (int c = 0; c < ncol; ++c) {
        double s = 0;
        for (int i = 0; i < m; ++i) s += Ar(i, c) * Ar(i, c);
        norm[static_cast<size_t>(c)] = s == 0 ? 1.0 : std::sqrt(s);
        for (int i = 0; i < m; ++i) Ar(i, c) /= norm[static_cast<size_t>(c)];
    }
    std::vector<double> sol = lstsq(Ar, br);
    KKResult r;
    r.M = M;
    r.tau = tau;
    r.coeffs.resize(static_cast<size_t>(ncol));
    for (int c = 0; c < ncol; ++c) r.coeffs[static_cast<size_t>(c)] = sol[static_cast<size_t>(c)] / norm[static_cast<size_t>(c)];
    r.zFit.resize(n);
    r.resReal.resize(n);
    r.resImag.resize(n);
    for (size_t i = 0; i < n; ++i) {
        cd s = 0;
        for (int c = 0; c < ncol; ++c) s += A[i][static_cast<size_t>(c)] * r.coeffs[static_cast<size_t>(c)];
        r.zFit[i] = s;
        double mod = std::abs(z[i]);
        r.resReal[i] = (z[i].real() - s.real()) / mod;
        r.resImag[i] = (z[i].imag() - s.imag()) / mod;
    }
    double pos = 0, neg = 0;
    for (int k = 1; k <= M; ++k) {
        double v = r.coeffs[static_cast<size_t>(k)];
        (v >= 0 ? pos : neg) += std::fabs(v);
    }
    r.mu = pos == 0 ? 1.0 : 1.0 - neg / pos;
    return r;
}

}  // namespace

KKResult linKK(const std::vector<double>& freq, const std::vector<cd>& z, double c, int M, int maxM, bool addL,
               bool addC) {
    if (freq.size() < 4 || freq.size() != z.size())
        throw std::invalid_argument(loc("Servono almeno 4 punti per il test Kramers-Kronig"));
    int nExtra = 1 + (addL ? 1 : 0) + (addC ? 1 : 0);
    if (maxM <= 0) maxM = std::max(1, std::min(static_cast<int>(freq.size()) - nExtra, 100));
    if (M > 0) return fitM(freq, z, M, addL, addC);
    std::vector<KKResult> results;
    double minRms = std::numeric_limits<double>::infinity();
    for (int m = 1; m <= maxM; ++m) {
        results.push_back(fitM(freq, z, m, addL, addC));
        minRms = std::min(minRms, results.back().rmsResidualPct());
    }
    double limit = 2 * minRms + 1e-2;
    for (const auto& r : results)
        if (r.mu <= c && r.rmsResidualPct() <= limit) return r;
    size_t bi = 0;
    for (size_t k = 1; k < results.size(); ++k)
        if (results[k].rmsResidualPct() < results[bi].rmsResidualPct()) bi = k;
    return results[bi];
}

}  // namespace sing::eis
