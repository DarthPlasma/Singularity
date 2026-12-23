#include "chrom/chrom.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "core/i18n.h"
#include "core/linalg.h"
#include "core/lsq.h"
#include "volt/volt.h"

namespace sing::chrom {

namespace {

constexpr double kSqrt2Pi = 2.5066282746310002;

// exp(z^2) erfc(z), z >= 0
double erfcx(double z) {
    if (z < 25) return std::exp(z * z) * std::erfc(z);
    const double u = 1 / (z * z);
    return (1 - u / 2 + 0.75 * u * u) / (z * 1.7724538509055160);
}

// Where y crosses the level going from the sample ip in one direction.
std::optional<double> crossing(const std::vector<double>& x, const std::vector<double>& y, size_t ip, int step, double level) {
    const double s = y[ip] < 0 ? -1 : 1;
    for (long i = static_cast<long>(ip); i + step >= 0 && i + step < static_cast<long>(y.size()); i += step) {
        const size_t a = static_cast<size_t>(i), b = static_cast<size_t>(i + step);
        const double ya = s * y[a] - s * level, yb = s * y[b] - s * level;
        if (ya >= 0 && yb < 0) return x[a] + (x[b] - x[a]) * ya / (ya - yb);
    }
    return std::nullopt;
}

// Time, height and shape of the peak drawn by x and net.
void shape(Peak& p, const std::vector<double>& x, const std::vector<double>& net) {
    size_t ip = 0;
    for (size_t i = 1; i < net.size(); ++i)
        if (std::fabs(net[i]) > std::fabs(net[ip])) ip = i;
    p.time = x[ip];
    p.height = net[ip];
    if (p.height == 0) return;
    if (ip > 0 && ip + 1 < net.size()) {
        // the top of the parabola through three samples
        const double x0 = x[ip - 1] - x[ip], x2 = x[ip + 1] - x[ip], d0 = net[ip - 1] - net[ip], d2 = net[ip + 1] - net[ip];
        const double den = x0 * x2 * (x0 - x2);
        const double a = (x2 * d0 - x0 * d2) / den, b = (x0 * x0 * d2 - x2 * x2 * d0) / den;
        if (a * p.height < 0) {
            const double t = std::clamp(-b / (2 * a), x0, x2);
            p.time += t;
            p.height += a * t * t + b * t;
        }
    }
    const auto l = crossing(x, net, ip, -1, p.height / 2), r = crossing(x, net, ip, 1, p.height / 2);
    if (l && r && *r > *l) {
        p.fwhm = *r - *l;
        p.plates = 5.54 * (p.time / *p.fwhm) * (p.time / *p.fwhm);
    }
    const auto l1 = crossing(x, net, ip, -1, p.height / 10), r1 = crossing(x, net, ip, 1, p.height / 10);
    if (l1 && r1 && p.time > *l1 && *r1 > p.time) p.asymmetry = (*r1 - p.time) / (p.time - *l1);
}

double trapezoid(const std::vector<double>& x, const std::vector<double>& y) {
    double a = 0;
    for (size_t i = 1; i < x.size(); ++i) a += 0.5 * (y[i] + y[i - 1]) * (x[i] - x[i - 1]);
    return a;
}

std::string num(double v) {
    char b[40];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}

}  // namespace

double emg(double t, double mu, double s, double tau) {
    const double u = (t - mu) / s, z = (s / tau - u) / std::sqrt(2.0);
    if (z < 0) return std::exp(0.5 * (s / tau) * (s / tau) - (t - mu) / tau) * std::erfc(z) / (2 * tau);
    return std::exp(-0.5 * u * u) * erfcx(z) / (2 * tau);
}

ZoneResult analyse(const std::vector<double>& x, const std::vector<double>& y, const Zone& z, Method method) {
    if (z.base.size() < 2) throw std::invalid_argument(loc("Servono almeno 2 punti di baseline"));
    std::vector<double> ax, ay;
    volt::snapAnchors(x, y, z.base, ax, ay);
    if (ax.size() < 2) throw std::invalid_argument(loc("Nessun dato"));
    const double lo = *std::min_element(ax.begin(), ax.end()), hi = *std::max_element(ax.begin(), ax.end());
    // The baseline runs under the whole peak: the noise of a single sample would
    // go into the area, so its height is the mean of the samples beside it, as
    // many on each side (a slope cancels out).
    for (size_t k = 0; k < ax.size(); ++k) {
        const double w = 0.01 * (hi - lo);
        const long i = std::lower_bound(x.begin(), x.end(), ax[k]) - x.begin(), n = static_cast<long>(x.size());
        double sum = ay[k];
        long side = 0;
        while (i - side - 1 >= 0 && i + side + 1 < n && ax[k] - x[static_cast<size_t>(i - side - 1)] <= w &&
               x[static_cast<size_t>(i + side + 1)] - ax[k] <= w) {
            ++side;
            sum += y[static_cast<size_t>(i - side)] + y[static_cast<size_t>(i + side)];
        }
        ay[k] = sum / static_cast<double>(2 * side + 1);
    }
    ZoneResult r;
    std::vector<double> signal;
    for (size_t i = 0; i < x.size(); ++i)
        if (x[i] >= lo && x[i] <= hi) {
            r.x.push_back(x[i]);
            signal.push_back(y[i]);
        }
    if (r.x.size() < 4 || !(hi > lo)) throw std::invalid_argument(loc("Pochi punti nell'intervallo selezionato"));
    r.base = volt::baseline(ax.size() > 2 ? volt::BaselineKind::Spline : volt::BaselineKind::Linear, ax, ay, r.x);
    const size_t n = r.x.size();
    std::vector<double> net(n);
    for (size_t i = 0; i < n; ++i) net[i] = signal[i] - r.base[i];

    // tops as samples of the zone; none given: the farthest from the baseline
    std::vector<size_t> tops;
    for (double t : z.tops) {
        if (t <= lo || t >= hi) continue;
        size_t k = 0;
        for (size_t i = 1; i < n; ++i)
            if (std::fabs(r.x[i] - t) < std::fabs(r.x[k] - t)) k = i;
        tops.push_back(k);
    }
    if (tops.empty()) {
        size_t k = 0;
        for (size_t i = 1; i < n; ++i)
            if (std::fabs(net[i]) > std::fabs(net[k])) k = i;
        tops.push_back(k);
    }
    std::sort(tops.begin(), tops.end());
    tops.erase(std::unique(tops.begin(), tops.end()), tops.end());

    if (method == Method::Integration) {
        // divided where the signal is lowest between two tops
        std::vector<size_t> cut{0};
        for (size_t k = 1; k < tops.size(); ++k) {
            const double s = net[tops[k - 1]] + net[tops[k]] < 0 ? -1 : 1;
            size_t v = tops[k - 1];
            for (size_t i = tops[k - 1]; i <= tops[k]; ++i)
                if (s * net[i] < s * net[v]) v = i;
            cut.push_back(v);
        }
        cut.push_back(n - 1);
        for (size_t k = 0; k + 1 < cut.size(); ++k) {
            const auto part = [&](const std::vector<double>& v) {
                return std::vector<double>(v.begin() + static_cast<long>(cut[k]), v.begin() + static_cast<long>(cut[k + 1]) + 1);
            };
            Peak p;
            p.x = part(r.x);
            p.y = part(signal);
            p.base = part(r.base);
            const std::vector<double> pn = part(net);
            if (p.x.size() < 3) throw std::invalid_argument(loc("Due cime sono troppo vicine per dividerle"));
            shape(p, p.x, pn);
            p.area = trapezoid(p.x, pn);
            r.peaks.push_back(std::move(p));
        }
        return r;
    }

    // Fit, with times in fractions of the zone and heights of its highest point.
    const bool tail = method == Method::Emg;
    const size_t np = tail ? 4 : 3, m = tops.size();
    if (n < np * m + 2) throw std::invalid_argument(loc("Troppo pochi punti per il fit di queste cime"));
    const double span = hi - lo;
    double top = 0;
    for (double v : net) top = std::max(top, std::fabs(v));
    if (top == 0) throw std::invalid_argument(loc("Tra i punti scelti non c'è nessun picco"));
    std::vector<double> u(n);
    for (size_t i = 0; i < n; ++i) u[i] = (r.x[i] - lo) / span;
    std::vector<double> p0, pl, ph;
    auto param = [&](double v, double a, double b) {
        p0.push_back(std::clamp(v, a, b));
        pl.push_back(a);
        ph.push_back(b);
    };
    for (size_t k = 0; k < m; ++k) {
        const double t = u[tops[k]], h = net[tops[k]] / top;
        const auto a = crossing(u, net, tops[k], -1, net[tops[k]] / 2), b = crossing(u, net, tops[k], 1, net[tops[k]] / 2);
        double w = 0.25;  // the nearer half width: the other may belong to a neighbour
        if (a) w = std::min(w, t - *a);
        if (b) w = std::min(w, *b - t);
        double room = 0.5;
        if (k > 0) room = std::min(room, t - u[tops[k - 1]]);
        if (k + 1 < m) room = std::min(room, u[tops[k + 1]] - t);
        const double s = std::clamp(std::min(w / 1.177, room / 2), 2e-3, 0.4);
        param(h * s * kSqrt2Pi, -5, 5);
        param(tail ? t - 0.3 * s : t, t - (tail ? 0.9 : 0.5) * room - (tail ? s : 0), t + 0.5 * room);
        param(tail ? 0.8 * s : s, 1e-4, 0.6);
        if (tail) param(0.5 * s, 1e-5, 1.5);
    }
    auto one = [&](const std::vector<double>& p, size_t k, double t) {
        const double* q = &p[k * np];
        if (tail) return q[0] * emg(t, q[1], q[2], q[3]);
        const double v = (t - q[1]) / q[2];
        return q[0] * std::exp(-0.5 * v * v) / (q[2] * kSqrt2Pi);
    };
    const LsqResult fit = leastSquares(
        [&](const std::vector<double>& p, std::vector<double>& res) {
            res.assign(n, 0.0);
            for (size_t i = 0; i < n; ++i) {
                double v = 0;
                for (size_t k = 0; k < m; ++k) v += one(p, k, u[i]);
                res[i] = v - net[i] / top;
            }
        },
        p0, pl, ph);
    double mean = 0, ss = 0;
    for (double v : net) mean += v / top / static_cast<double>(n);
    for (double v : net) ss += (v / top - mean) * (v / top - mean);
    r.r2 = ss > 0 ? 1 - 2 * fit.cost / ss : 0;
    if (!(r.r2 > 0.5))
        throw std::invalid_argument(loc("Il fit non riesce: sposta le cime o i punti della base, oppure usa l'integrazione"));
    const Mat cov = pinv(fit.jac.transposed() * fit.jac);
    const double s2 = 2 * fit.cost / static_cast<double>(n - np * m);
    r.fit = r.base;
    for (size_t k = 0; k < m; ++k) {
        const double* q = &fit.x[k * np];
        Peak p;
        // its own curve on a fine grid, beyond the zone too
        const double from = q[1] - 6 * q[2], to = q[1] + 6 * q[2] + (tail ? 12 * q[3] : 0);
        std::vector<double> gx, gy;
        for (int i = 0; i <= 4000; ++i) {
            const double t = from + (to - from) * i / 4000.0;
            gx.push_back(lo + t * span);
            gy.push_back(one(fit.x, k, t) * top);
        }
        shape(p, gx, gy);
        p.area = q[0] * top * span;
        const int j = static_cast<int>(k * np);
        p.seArea = std::sqrt(std::max(0.0, cov(j, j) * s2)) * top * span;
        p.x = r.x;
        p.base = r.base;
        p.y.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const double v = one(fit.x, k, u[i]) * top;
            p.y[i] = r.base[i] + v;
            r.fit[i] += v;
        }
        r.peaks.push_back(std::move(p));
    }
    std::sort(r.peaks.begin(), r.peaks.end(), [](const Peak& a, const Peak& b) { return a.time < b.time; });
    return r;
}

std::optional<double> resolution(const Peak& a, const Peak& b) {
    if (!a.fwhm || !b.fwhm) return std::nullopt;
    return 1.18 * std::fabs(b.time - a.time) / (*a.fwhm + *b.fwhm);
}

// ================================================================ calibration

std::string check(const Calibration& c, const Compound& k) {
    if (k.name.empty()) return loc("manca il nome del composto");
    if (!std::isfinite(k.time)) return loc("manca il tempo di ritenzione");
    const bool internal = !c.internal.empty(), itself = internal && k.name == c.internal;
    if (!itself) {
        if (!std::isfinite(k.slope)) return loc("manca la pendenza");
        if (k.slope == 0) return loc("la pendenza non può essere zero");
        if (!std::isfinite(k.intercept)) return loc("l'intercetta non è un numero");
    }
    if (internal) {
        if (c.internalIndex() < 0) return loc("lo standard interno non è fra i composti: ") + c.internal;
        if (!(c.internalConc > 0)) return loc("manca la concentrazione dello standard interno");
        if (!itself && std::any_of(k.standards.begin(), k.standards.end(), [](const Standard& s) { return !(s.isSignal > 0); }))
            return loc("la retta è senza standard interno: riaprila e scrivi il suo segnale");
    }
    if (k.concUnit.empty()) return loc("manca l'unità della concentrazione");
    if (const UnitParse u = parseUnit(k.concUnit); !u.ok) return loc("unità della concentrazione: ") + u.error;
    if (const UnitParse u = parseUnit(k.signalUnit); !u.ok) return loc("unità del segnale: ") + u.error;
    const UnitParse t = parseUnit(c.timeUnit);
    if (!t.ok || t.unit.dim != parseUnit("s").unit.dim) return loc("l'unità del tempo non è valida");
    if (std::isfinite(k.cMin) && std::isfinite(k.cMax) && k.cMin >= k.cMax) return loc("il minimo tarato deve essere minore del massimo");
    if (std::isfinite(k.molarMass) && k.molarMass <= 0) return loc("la massa molare deve essere maggiore di zero");
    return {};
}

int Calibration::internalIndex() const {
    for (size_t i = 0; i < compounds.size(); ++i)
        if (!internal.empty() && compounds[i].name == internal) return static_cast<int>(i);
    return -1;
}

// What the line is drawn on: concentration and signal, or their ratios to the
// internal standard.
static Standard onLine(const Calibration& c, const Standard& s) {
    if (c.internal.empty()) return s;
    const double conc = std::isfinite(s.isConc) ? s.isConc : c.internalConc;
    if (!(conc > 0)) throw std::invalid_argument(loc("Manca la concentrazione dello standard interno"));
    if (!(s.isSignal > 0)) throw std::invalid_argument(loc("Manca il segnale dello standard interno"));
    return {s.conc / conc, s.signal / s.isSignal};
}

std::string limitsProblem(const Compound& k, const stats::LinearFit& f) {
    if (k.noise == Noise::ByHand) return {};
    if (k.noise == Noise::Blank) return k.blankSd > 0 ? std::string() : loc("manca la deviazione standard del bianco");
    if (f.dof <= 0) return loc("servono più standard");
    if (k.noise == Noise::Intercept && k.throughZero) return loc("la retta per lo zero non ha errore dell'intercetta");
    if (k.noise == Noise::Residuals && k.weight != Weight::None) return loc("in una retta pesata i residui non sono uguali ovunque: usa l'errore dell'intercetta o il bianco");
    return {};
}

double backError(const Calibration& c, const Standard& s, const stats::LinearFit& f) {
    const Standard r = onLine(c, s);
    return (c.inverse ? f.slope * r.signal + f.intercept : (r.signal - f.intercept) / f.slope) / r.conc - 1;
}

stats::LinearFit fitLine(const Calibration& c, Compound& k) {
    std::vector<double> x, y, w;
    const double one = c.internal.empty() ? 1 : c.internalConc;  // from the line to a concentration
    if (!(one > 0)) throw std::invalid_argument(loc("Manca la concentrazione dello standard interno"));
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (const Standard& written : k.standards) {
        const Standard s = onLine(c, written);
        const bool byConc = k.weight == Weight::InvConc || k.weight == Weight::InvConc2, square = k.weight == Weight::InvConc2 || k.weight == Weight::InvSignal2;
        const double of = k.weight == Weight::None ? 1 : byConc ? s.conc : s.signal;
        if (!(of > 0))
            throw std::invalid_argument(byConc ? loc("Con questo peso non può esserci uno standard a concentrazione zero: toglilo o scegli un altro peso")
                                               : loc("Con questo peso non può esserci uno standard con segnale zero: toglilo o scegli un altro peso"));
        w.push_back(1 / (square ? of * of : of));
        x.push_back(c.inverse ? s.signal : s.conc);
        y.push_back(c.inverse ? s.conc : s.signal);
        lo = std::min(lo, s.conc);
        hi = std::max(hi, s.conc);
    }
    stats::LinearFit f;
    if (k.throughZero && x.size() == 1) {
        if (x[0] == 0) throw std::invalid_argument(loc("Per una retta forzata per lo zero serve un punto diverso da zero"));
        f.slope = y[0] / x[0];
        f.n = 1;
        f.throughOrigin = true;
        f.r2 = kNone;
    } else {
        f = stats::linearRegression(x, y, k.weight == Weight::None ? nullptr : &w, k.throughZero);
    }
    if (!std::isfinite(f.slope) || f.slope == 0) throw std::invalid_argument(loc("La retta è orizzontale: il segnale non cambia con la concentrazione"));
    k.slope = f.slope;
    k.intercept = f.intercept;
    k.seSlope = f.dof > 0 ? f.seSlope : 0;
    k.seIntercept = f.dof > 0 ? f.seIntercept : 0;
    k.cMin = one * (lo < hi ? lo : std::min(0.0, lo));
    k.cMax = one * (lo < hi ? hi : std::max(0.0, hi));
    if (k.noise != Noise::ByHand) {
        k.lod = k.loq = kNone;
        if (limitsProblem(k, f).empty()) {
            const double s = k.noise == Noise::Residuals ? f.sigma : k.noise == Noise::Intercept ? f.seIntercept : k.blankSd;
            // the inverse line has concentrations on Y already
            const double conc = c.inverse ? (k.noise == Noise::Blank ? s * std::fabs(f.slope) : s) : s / std::fabs(f.slope);
            k.lod = 3.3 * conc * one;
            k.loq = 10 * conc * one;
        }
    }
    return f;
}

std::string lineText(const Calibration& c, const Compound& k) {
    const UnitParse s = parseUnit(k.signalUnit), q = parseUnit(k.concUnit);
    if (!s.ok || !q.ok) return {};
    if (!c.internal.empty()) {
        if (k.name == c.internal) return loc("standard interno (IS): ") + num(c.internalConc) + " " + q.unit.pretty();
        const std::string a = c.height ? loc("Altezza") : loc("Area"), S = a + "/" + a + " IS", C = "C/C IS";
        std::string t = (c.inverse ? C : S) + " = " + num(k.slope) + " · " + (c.inverse ? S : C);
        if (k.intercept != 0) t += (k.intercept < 0 ? " − " : " + ") + num(std::fabs(k.intercept));
        return t;
    }
    const std::string signal = c.height ? loc("Altezza") : loc("Area");
    // written as a ratio: units that cancel (mV/V) must still be seen
    const std::string su = k.signalUnit.empty() ? loc("[segnale]") : s.unit.pretty(), cu = q.unit.pretty();
    const std::string from = c.inverse ? su : cu, to = c.inverse ? cu : su;
    std::string t = (c.inverse ? "C" : signal) + " = " + num(k.slope) + " (" + to + ")/(" + from + ") · " + (c.inverse ? signal : "C");
    if (k.intercept != 0) t += (k.intercept < 0 ? " − " : " + ") + num(std::fabs(k.intercept)) + " " + to;
    return t;
}

std::vector<Quantity> quantify(const std::vector<Peak>& peaks, const Unit& timeUnit, const Unit& signalUnit, const Calibration& c,
                               const std::vector<int>& chosen, double internalConc) {
    std::vector<Quantity> out(peaks.size());
    const UnitParse ct = parseUnit(c.timeUnit);
    const bool sameTime = timeUnit.isPlain() || !ct.ok || !timeUnit.compatible(ct.unit);
    std::vector<bool> used(c.compounds.size(), false);
    for (size_t i = 0; i < peaks.size(); ++i)
        if (i < chosen.size() && chosen[i] >= 0 && chosen[i] < static_cast<int>(c.compounds.size())) {
            out[i].compound = chosen[i];
            used[static_cast<size_t>(chosen[i])] = true;
        }
    // the nearest pair first
    struct Pair {
        double d;
        size_t peak, compound;
    };
    std::vector<Pair> pairs;
    for (size_t i = 0; i < peaks.size(); ++i) {
        if (i < chosen.size() && chosen[i] != kAuto) continue;
        const double t = sameTime ? peaks[i].time : convertValue(peaks[i].time, timeUnit, ct.unit);
        for (size_t k = 0; k < c.compounds.size(); ++k) {
            const double d = std::fabs(t - c.compounds[k].time), tol = c.compounds[k].tolerance();
            if (!used[k] && d <= tol * (1 + 1e-9)) pairs.push_back({tol > 0 ? d / tol : 0, i, k});
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.d < b.d; });
    for (const Pair& p : pairs)
        if (out[p.peak].compound < 0 && !used[p.compound]) {
            out[p.peak].compound = static_cast<int>(p.compound);
            used[p.compound] = true;
        }

    const Unit given = c.height ? signalUnit : signalUnit * timeUnit;
    // the signal of a peak in the unit of its line; "" or what is wrong
    auto signal = [&](const Peak& p, const Compound& k, double& s, double& se) -> std::string {
        s = c.height ? p.height : p.area;
        se = c.height ? 0 : p.seArea;
        if (!k.signalUnit.empty()) {
            const Unit want = parseUnit(k.signalUnit).unit;
            if (!given.compatible(want))
                return (c.height ? loc("altezza in ") : loc("area in ")) + (given.isPlain() ? loc("numeri senza unità") : given.pretty()) +
                          loc(", taratura in ") + want.pretty();
            s = convertValue(s, given, want);
            se *= given.factor / want.factor;
        }
        return {};
    };

    const bool internal = !c.internal.empty();
    const int is = c.internalIndex();
    const double isConc = std::isnan(internalConc) ? c.internalConc : internalConc;
    double isSignal = kNone, seIs = 0;
    std::string isError;
    if (internal && is >= 0) {
        isError = loc("nel campione manca il picco dello standard interno: ") + c.internal;
        for (size_t i = 0; i < peaks.size(); ++i)
            if (out[i].compound == is) isError = signal(peaks[i], c.compounds[static_cast<size_t>(is)], isSignal, seIs);
        if (isError.empty() && !(isSignal > 0)) isError = loc("il segnale dello standard interno non è maggiore di zero");
        if (!(isConc > 0)) isError = loc("la concentrazione dello standard interno non è valida");
    }
    for (size_t i = 0; i < peaks.size(); ++i) {
        Quantity& q = out[i];
        if (q.compound < 0) continue;
        const Compound& k = c.compounds[static_cast<size_t>(q.compound)];
        q.error = check(c, k);
        if (q.error.empty()) q.error = isError;
        if (!q.error.empty()) continue;
        if (q.compound == is) {
            q.internal = true;
            q.conc = isConc;
            continue;
        }
        double s = 0, se = 0;
        q.error = signal(peaks[i], k, s, se);
        if (!q.error.empty()) continue;
        if (internal) {
            se = std::hypot(se, s * seIs / isSignal) / isSignal;
            s /= isSignal;
        }
        if (c.inverse) {
            q.conc = k.slope * s + k.intercept;
            q.seConc = std::sqrt(std::pow(k.slope * se, 2) + std::pow(s * k.seSlope, 2) + std::pow(k.seIntercept, 2));
        } else {
            q.conc = (s - k.intercept) / k.slope;
            q.seConc = std::sqrt(se * se + std::pow(k.seIntercept, 2) + std::pow(q.conc * k.seSlope, 2)) / std::fabs(k.slope);
        }
        double asTaken = q.conc;  // as the calibration was made
        if (internal) {
            asTaken *= c.internalConc;
            q.conc *= isConc;
            q.seConc *= isConc;
        }
        q.outside = (std::isfinite(k.cMin) && asTaken < k.cMin) || (std::isfinite(k.cMax) && asTaken > k.cMax) || q.conc < 0;
        if (asTaken < k.lod) q.level = Quantity::BelowLod;
        else if (asTaken < k.loq) q.level = Quantity::BelowLoq;
    }
    return out;
}

std::vector<double> moleFractions(const std::vector<Quantity>& q, const Calibration& c, Technique technique, std::string* err) {
    std::vector<double> none(q.size(), kNone), v = none;
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return none;
    };
    const Dim molL = parseUnit("mol/L").unit.dim, gL = parseUnit("g/L").unit.dim, molKg = parseUnit("mol/kg").unit.dim,
              mol = parseUnit("mol").unit.dim, g = parseUnit("g").unit.dim, litre = parseUnit("L").unit.dim;
    int group = -1;
    double sum = 0;
    for (size_t i = 0; i < q.size(); ++i) {
        if (q[i].compound < 0 || q[i].internal || !std::isfinite(q[i].conc)) continue;
        const Compound& k = c.compounds[static_cast<size_t>(q[i].compound)];
        const Unit u = parseUnit(k.concUnit).unit;
        int own;
        bool moles;
        if (u.dim.isNone()) own = 0, moles = technique == Technique::Gas;
        else if (u.dim == molL || u.dim == gL) own = 1, moles = u.dim == molL;
        else if (u.dim == molKg) own = 2, moles = true;
        else if (u.dim == mol || u.dim == g) own = 3, moles = u.dim == mol;
        else if (u.dim == litre && technique == Technique::Gas) own = 4, moles = true;  // ideal gases
        else return fail(loc("frazioni non calcolabili da concentrazioni in ") + u.pretty());
        if (group >= 0 && own != group) return fail(loc("frazioni non calcolabili: le concentrazioni sono di grandezze diverse"));
        group = own;
        double a = std::max(0.0, u.toSI(q[i].conc));  // mol or kg, on the same basis for all
        if (!moles) {
            if (!(k.molarMass > 0)) return fail(loc("per le frazioni molari manca la massa molare di ") + k.name);
            a /= k.molarMass * 1e-3;
        }
        v[i] = a;
        sum += a;
    }
    if (!(sum > 0)) return none;
    for (double& a : v) a /= sum;
    return v;
}

std::vector<double> volumeFractions(const std::vector<Quantity>& q, const Calibration& c, double injected, std::string* err) {
    std::vector<double> none(q.size(), kNone), v = none;
    const Dim litre = parseUnit("L").unit.dim;
    double sum = 0;
    for (size_t i = 0; i < q.size(); ++i) {
        if (q[i].compound < 0 || q[i].internal || !std::isfinite(q[i].conc)) continue;
        const Compound& k = c.compounds[static_cast<size_t>(q[i].compound)];
        const Unit u = parseUnit(k.concUnit).unit;
        if (u.dim != litre) {
            if (err) *err = loc("la taratura non è in volume (per esempio µL): ") + k.name;
            return none;
        }
        v[i] = std::max(0.0, u.toSI(q[i].conc));
        sum += v[i];
    }
    const double whole = std::isfinite(injected) ? injected : sum;
    if (!(whole > 0)) return none;
    for (double& a : v) a /= whole;
    return v;
}

}  // namespace sing::chrom
