#include "peaks/peaks.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>

#include "core/i18n.h"
#include "core/lsq.h"
#include "core/spline.h"

namespace sing::peaks {

namespace {

constexpr double kPi = 3.14159265358979323846, kLn2 = 0.69314718055994530942;

double median(std::vector<double> v) {
    if (v.empty()) return 0;
    const auto mid = v.begin() + static_cast<long>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

// (W + k D'D) z = W y with D the second differences: symmetric, two bands.
std::vector<double> smoothed(const std::vector<double>& y, const std::vector<double>& w, double k) {
    const size_t n = y.size();
    std::vector<double> d(n), e(n), f(n), z(n);  // L D L': diagonal, first and second band of L
    for (size_t i = 0; i < n; ++i) {
        // rows of D that touch the sample i, with 1, -2, 1
        double a = 0, b = 0, c = 0;
        if (i + 2 < n) a += 1, b -= 2, c += 1;
        if (i >= 1 && i + 1 < n) a += 4, b -= 2;
        if (i >= 2) a += 1;
        double di = w[i] + k * a, ei = k * b, fi = k * c, zi = w[i] * y[i];
        if (i >= 1) {
            di -= d[i - 1] * e[i - 1] * e[i - 1];
            ei -= d[i - 1] * e[i - 1] * f[i - 1];
            zi -= e[i - 1] * z[i - 1];
        }
        if (i >= 2) {
            di -= d[i - 2] * f[i - 2] * f[i - 2];
            zi -= f[i - 2] * z[i - 2];
        }
        d[i] = di;
        e[i] = ei / di;
        f[i] = fi / di;
        z[i] = zi;
    }
    for (size_t i = 0; i < n; ++i) z[i] /= d[i];
    for (size_t i = n; i-- > 0;) {
        if (i + 1 < n) z[i] -= e[i] * z[i + 1];
        if (i + 2 < n) z[i] -= f[i] * z[i + 2];
    }
    return z;
}

// arPLS (Baek et al., Analyst 2015, 140, 250): the samples above the line by
// more than the noise under it lose their weight.
std::vector<double> automatic(const std::vector<double>& y, double stiffness) {
    const size_t n = y.size();
    const double length = std::clamp(stiffness, 0.005, 2.0) * static_cast<double>(n) / (2 * kPi);
    const double k = std::pow(length, 4);
    std::vector<double> w(n, 1.0), z;
    for (int turn = 0; turn < 60; ++turn) {
        z = smoothed(y, w, k);
        double sum = 0, sum2 = 0;
        size_t under = 0;
        for (size_t i = 0; i < n; ++i)
            if (const double d = y[i] - z[i]; d < 0) sum += d, sum2 += d * d, ++under;
        if (under < 2) break;
        const double m = sum / under, s = std::sqrt(std::max(0.0, sum2 / under - m * m));
        if (!(s > 0)) break;
        double change = 0, whole = 0;
        for (size_t i = 0; i < n; ++i) {
            const double t = 1 / (1 + std::exp(std::clamp(2 * (y[i] - z[i] - (2 * s - m)) / s, -500.0, 500.0)));
            change += (t - w[i]) * (t - w[i]);
            whole += w[i] * w[i];
            w[i] = t;
        }
        if (change < 1e-6 * whole) break;
    }
    return z;
}

std::vector<double> centred(const std::vector<double>& y, size_t half) {
    if (half == 0) return y;
    const long n = static_cast<long>(y.size()), h = static_cast<long>(half);
    std::vector<double> sum(y.size() + 1, 0), out(y.size());
    for (size_t i = 0; i < y.size(); ++i) sum[i + 1] = sum[i] + y[i];
    for (long i = 0; i < n; ++i) {
        const long side = std::min({h, i, n - 1 - i});
        out[static_cast<size_t>(i)] = (sum[static_cast<size_t>(i + side + 1)] - sum[static_cast<size_t>(i - side)]) / static_cast<double>(2 * side + 1);
    }
    return out;
}

struct Top {
    size_t at;
    double prominence, width;  // width in samples
};

// The tops of the curve, each with how much it rises over the valleys beside it.
std::vector<Top> tops(const std::vector<double>& y, double least) {
    std::vector<Top> out;
    const size_t n = y.size();
    for (size_t i = 1; i + 1 < n; ++i) {
        if (!(y[i] > y[i - 1] && y[i] >= y[i + 1]) || y[i] < least) continue;
        double left = y[i], right = y[i];
        for (size_t k = i; k-- > 0 && y[k] <= y[i];) left = std::min(left, y[k]);
        for (size_t k = i + 1; k < n && y[k] <= y[i]; ++k) right = std::min(right, y[k]);
        const double p = y[i] - std::max(left, right);
        if (p < least) continue;
        const double level = y[i] - p / 2;
        size_t a = i, b = i;
        while (a > 0 && y[a] > level) --a;
        while (b + 1 < n && y[b] > level) ++b;
        out.push_back({i, p, static_cast<double>(b - a)});
    }
    return out;
}

// The width at half height around a top, in units of x.
double widthAt(const Curve& c, const std::vector<double>& net, size_t top) {
    const double half = net[top] / 2;
    const size_t n = net.size();
    double side[2] = {NAN, NAN};
    for (size_t i = top; i-- > 0;)
        if (net[i] <= half) {
            side[0] = c.x[top] - c.x[i];
            break;
        }
    for (size_t i = top + 1; i < n; ++i)
        if (net[i] <= half) {
            side[1] = c.x[i] - c.x[top];
            break;
        }
    // a neighbour that overlaps makes one side longer: the other is the peak's
    const double s = std::fmin(side[0], side[1]);
    return std::isfinite(s) ? 2 * s : (c.x.back() - c.x.front()) / 10;
}

size_t nearest(const std::vector<double>& x, double v) {
    const size_t i = static_cast<size_t>(std::lower_bound(x.begin(), x.end(), v) - x.begin());
    if (i == 0) return 0;
    if (i >= x.size()) return x.size() - 1;
    return v - x[i - 1] <= x[i] - v ? i - 1 : i;
}

std::vector<double> through(const Curve& c, std::vector<double> at) {
    std::sort(at.begin(), at.end());
    std::vector<double> ax, ay;
    // the height of a point is the mean of the samples beside it: not the noise of one
    const long n = static_cast<long>(c.x.size()), side = std::clamp(n / 200, 0L, 10L);
    for (double v : at) {
        const long i = static_cast<long>(nearest(c.x, v)), s = std::min({side, i, n - 1 - i});
        const double x = c.x[static_cast<size_t>(i)];
        if (!ax.empty() && !(x > ax.back())) continue;
        double sum = 0;
        for (long k = i - s; k <= i + s; ++k) sum += c.y[static_cast<size_t>(k)];
        ax.push_back(x);
        ay.push_back(sum / static_cast<double>(2 * s + 1));
    }
    if (ax.size() < 2) throw std::invalid_argument(loc("Servono almeno 2 punti di baseline"));
    CubicSpline line;
    line.build(ax, ay);
    // straight beyond its ends: a spline would run away
    const double a = ax.front(), b = ax.back(), h = 1e-4 * (b - a);
    const double sa = (line(a + h) - line(a)) / h, sb = (line(b) - line(b - h)) / h;
    std::vector<double> out(c.x.size());
    for (size_t i = 0; i < out.size(); ++i) {
        const double v = c.x[i];
        out[i] = v < a ? line(a) + sa * (v - a) : v > b ? line(b) + sb * (v - b) : line(v);
    }
    return out;
}

Curve flipped(Curve c, bool flip) {
    if (flip)
        for (double& v : c.y) v = -v;
    return c;
}

void enough(const Curve& c) {
    if (c.x.size() < 5 || !(c.x.back() > c.x.front())) throw std::invalid_argument(loc("Pochi punti nell'intervallo selezionato"));
}

std::vector<double> baselineUp(const Curve& c, const Options& o) {
    if (o.baseline == Baseline::None) return std::vector<double>(c.x.size(), 0.0);
    if (o.baseline == Baseline::Points) return through(c, o.points);
    const double stiffness = o.baseline == Baseline::Line ? 1.0 : o.stiffness;
    // on at most 1500 means: enough for a line that bends slowly, and well conditioned
    const size_t n = c.x.size(), bin = (n + 1499) / 1500;
    if (bin <= 1) return automatic(c.y, stiffness);
    std::vector<double> x, y;
    for (size_t i = 0; i < n; i += bin) {
        const size_t e = std::min(n, i + bin);
        const double k = static_cast<double>(e - i);
        const double mx = std::accumulate(c.x.begin() + static_cast<long>(i), c.x.begin() + static_cast<long>(e), 0.0) / k;
        if (!x.empty() && !(mx > x.back())) continue;
        x.push_back(mx);
        y.push_back(std::accumulate(c.y.begin() + static_cast<long>(i), c.y.begin() + static_cast<long>(e), 0.0) / k);
    }
    CubicSpline s;
    if (!s.build(x, automatic(y, stiffness))) throw std::invalid_argument(loc("Pochi punti nell'intervallo selezionato"));
    return s(c.x);
}

}  // namespace

double Doublet::second(double x) const {
    const double s = std::sin(x * toRad / 2) * ratio;
    return s > 0 && s < 1 ? 2 * std::asin(s) / toRad : NAN;
}

double shape(double x, double w, double eta) {
    const double u = 2 * x / w, u2 = u * u;
    return eta / (1 + u2) + (eta < 1 ? (1 - eta) * std::exp(-kLn2 * u2) : 0);
}

double shapeArea(double w, double eta) { return w * (eta * kPi / 2 + (1 - eta) * std::sqrt(kPi / kLn2) / 2); }

Curve prepare(const std::vector<double>& x, const std::vector<double>& y, const Options& o) {
    std::vector<size_t> order;
    for (size_t i = 0; i < std::min(x.size(), y.size()); ++i)
        if (std::isfinite(x[i]) && std::isfinite(y[i]) && !(x[i] < o.lo) && !(x[i] > o.hi)) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return x[a] < x[b]; });
    Curve c;
    for (size_t i : order) {
        c.x.push_back(x[i]);
        c.y.push_back(y[i]);
    }
    return c;
}

std::vector<double> baseline(const Curve& c, const Options& o) {
    enough(c);
    std::vector<double> b = baselineUp(flipped(c, o.down), o);
    if (o.down)
        for (double& v : b) v = -v;
    return b;
}

double noise(const std::vector<double>& y) {
    std::vector<double> d;
    for (size_t i = 1; i + 1 < y.size(); ++i) d.push_back(std::fabs(y[i - 1] - 2 * y[i] + y[i + 1]));
    return 1.4826 * median(std::move(d)) / std::sqrt(6.0);
}

std::vector<double> find(const Curve& given, const Options& o, double share, int most) {
    enough(given);
    const Curve c = flipped(given, o.down);
    std::vector<double> net = baselineUp(c, o);
    for (size_t i = 0; i < net.size(); ++i) net[i] = c.y[i] - net[i];
    const double sd = noise(c.y);
    auto high = [&](const std::vector<double>& y) { return *std::max_element(y.begin(), y.end()); };
    std::vector<Top> t = tops(net, std::max(share * high(net), 6 * sd));
    // then on a smoother curve, for the peaks that the noise hides
    size_t half = 0;
    if (sd > 0) {
        std::vector<double> w;
        for (const Top& k : t) w.push_back(k.width);
        half = static_cast<size_t>(t.empty() ? static_cast<double>(net.size()) / 200 : median(w) / 6);
        const std::vector<double> soft = centred(net, half);
        t = tops(soft, std::max(share * high(soft), 6 * sd / std::sqrt(2.0 * static_cast<double>(half) + 1)));
        net = soft;
    }
    std::sort(t.begin(), t.end(), [](const Top& a, const Top& b) { return a.prominence > b.prominence; });
    std::vector<double> out;
    for (const Top& k : t) {
        const double x = c.x[k.at];
        // the second line of a higher peak is not a peak
        const bool companion = o.doublet && std::any_of(out.begin(), out.end(), [&](double first) {
            const double s = o.doublet->second(first), h = net[nearest(c.x, first)];
            return x > first && std::fabs(x - s) < 0.35 * (s - first) && net[k.at] < 1.5 * o.doublet->share * h;
        });
        if (!companion && static_cast<int>(out.size()) < most) out.push_back(x);
    }
    std::sort(out.begin(), out.end());
    return out;
}

namespace {

// c and base point up; the results are turned over at the end if o.down.
Fit fitOn(const Curve& c, std::vector<double> base, const std::vector<double>& starts, const Options& o, const std::function<bool()>& progress) {
    const size_t m = c.x.size(), count = starts.size();
    const double lo = c.x.front(), hi = c.x.back(), span = hi - lo;
    std::vector<double> net(m);
    for (size_t i = 0; i < m; ++i) net[i] = c.y[i] - base[i];
    const double top = *std::max_element(net.begin(), net.end());
    if (!(top > 0)) throw std::invalid_argument(loc("Nessun segnale sopra la linea di base"));
    const std::vector<double> soft = centred(net, noise(c.y) > 0.01 * top ? std::min<size_t>(3, m / 100) : 0);
    std::vector<double> steps;
    for (size_t i = 1; i < m; ++i) steps.push_back(c.x[i] - c.x[i - 1]);
    const double step = std::max(median(steps), span / static_cast<double>(m) / 10);

    // Everything is told in units near 1. For each peak: position from the
    // start in units of its width, height, width and shape; then the line.
    struct Start {
        double x, w;
    };
    std::vector<Start> from(count);
    const bool line = o.baseline == Baseline::Line, free = o.shape == Shape::PseudoVoigt;
    const size_t each = (o.sharedWidth ? 2 : 3) + (free ? 1 : 0), total = each * count + (o.sharedWidth ? 1 : 0) + (line ? 2 : 0);
    if (m <= total) throw std::invalid_argument(loc("Troppi picchi per i punti dell'intervallo"));
    const double fixedEta = o.shape == Shape::Lorentzian ? 1 : 0;
    std::vector<double> widths;
    for (size_t k = 0; k < count; ++k) {
        from[k].x = starts[k];
        from[k].w = std::clamp(widthAt(c, soft, nearest(c.x, starts[k])), 2 * step, span / 2);
        // two starts close to each other are two narrower peaks
        for (size_t j = 0; j < count; ++j)
            if (j != k && starts[j] != starts[k]) from[k].w = std::max(2 * step, std::min(from[k].w, 1.5 * std::fabs(starts[j] - starts[k])));
        widths.push_back(from[k].w);
    }
    const double common = median(widths);
    std::vector<double> p, low, high;
    auto add = [&](double v, double a, double b) {
        p.push_back(v);
        low.push_back(a);
        high.push_back(b);
    };
    for (size_t k = 0; k < count; ++k) {
        if (o.sharedWidth) from[k].w = common;
        const double w = from[k].w, reach = 2;
        add(0, std::max(-reach, (lo - from[k].x) / w), std::max(1e-9, std::min(reach, (hi - from[k].x) / w)));
        add(std::max(0.02, soft[nearest(c.x, from[k].x)] / top), 0, 20);
        if (!o.sharedWidth) add(1, 0.7 * step / w, span / w);
        if (free) add(0.5, 0, 1);
    }
    const size_t atWidth = p.size();
    if (o.sharedWidth) add(1, 0.7 * step / common, span / common);
    const size_t atLine = p.size();
    if (line) {
        add(base.front() / top, -HUGE_VAL, HUGE_VAL);
        add(base.back() / top, -HUGE_VAL, HUGE_VAL);
    }

    struct One {
        double x, h, w, eta;
        bool operator==(const One&) const = default;
    };
    auto peakOf = [&](const std::vector<double>& q, size_t k) {
        const double* v = q.data() + each * k;
        const double w = o.sharedWidth ? q[atWidth] * common : v[2] * from[k].w;
        return One{from[k].x + v[0] * from[k].w, v[1] * top, w, free ? v[each - 1] : fixedEta};
    };
    auto draw = [&](const One& a, std::vector<double>& y) {
        y.resize(m);
        const double second = o.doublet ? o.doublet->second(a.x) : NAN;
        for (size_t i = 0; i < m; ++i) y[i] = a.h * shape(c.x[i] - a.x, a.w, a.eta);
        if (std::isfinite(second))
            for (size_t i = 0; i < m; ++i) y[i] += a.h * o.doublet->share * shape(c.x[i] - second, a.w, a.eta);
    };
    // The derivatives change one peak at a time: the others are kept.
    std::vector<One> kept(count, One{0, 0, 0, 0});
    std::vector<std::vector<double>> drawn(count);
    std::vector<double> sum(m), one;
    bool ready = false;
    auto model = [&](const std::vector<double>& q, std::vector<double>& y) {
        std::vector<size_t> changed;
        for (size_t k = 0; k < count; ++k)
            if (!ready || !(peakOf(q, k) == kept[k])) changed.push_back(k);
        if (ready && changed.size() == 1 && count > 1) {
            draw(peakOf(q, changed[0]), one);
            const std::vector<double>& old = drawn[changed[0]];
            for (size_t i = 0; i < m; ++i) y[i] = sum[i] - old[i] + one[i];
        } else {
            for (size_t k : changed) draw(kept[k] = peakOf(q, k), drawn[k]);
            if (!changed.empty()) {
                std::fill(sum.begin(), sum.end(), 0.0);
                for (const auto& d : drawn)
                    for (size_t i = 0; i < m; ++i) sum[i] += d[i];
            }
            ready = true;
            y = sum;
        }
        if (line)
            for (size_t i = 0; i < m; ++i) {
                const double t = (c.x[i] - lo) / span;
                y[i] += top * (q[atLine] * (1 - t) + q[atLine + 1] * t);
            }
    };
    std::vector<double> y(m);
    auto residuals = [&](const std::vector<double>& q, std::vector<double>& r) {
        if (progress && !progress()) throw Stopped{};
        model(q, y);
        r.resize(m);
        for (size_t i = 0; i < m; ++i) r[i] = ((line ? c.y[i] : net[i]) - y[i]) / top;
    };
    LsqOptions lo2;
    lo2.maxNfev = static_cast<int>(120 * (total + 2));
    lo2.ftol = 1e-9;
    const LsqResult s = leastSquares(residuals, p, low, high, lo2);

    // covariance of the parameters that are not at a bound
    const double sse = 2 * s.cost, s2 = sse / static_cast<double>(m - total);
    std::vector<int> inside;
    for (size_t j = 0; j < total; ++j)
        if (s.x[j] > low[j] && s.x[j] < high[j]) inside.push_back(static_cast<int>(j));
    const int nf = static_cast<int>(inside.size());
    Mat cov(static_cast<int>(total), static_cast<int>(total)), H(nf, nf);
    for (int a = 0; a < nf; ++a)
        for (int b = a; b < nf; ++b) {
            double t = 0;
            for (int i = 0; i < static_cast<int>(m); ++i) t += s.jac(i, inside[static_cast<size_t>(a)]) * s.jac(i, inside[static_cast<size_t>(b)]);
            H(a, b) = H(b, a) = t;
        }
    std::vector<double> scale(static_cast<size_t>(nf));
    bool known = nf > 0;
    for (int a = 0; a < nf; ++a) {
        scale[static_cast<size_t>(a)] = std::sqrt(H(a, a));
        known = known && H(a, a) > 0;
    }
    if (known)
        for (int a = 0; a < nf; ++a)
            for (int b = 0; b < nf; ++b) H(a, b) /= scale[static_cast<size_t>(a)] * scale[static_cast<size_t>(b)];
    for (int a = 0; known && a < nf; ++a) {
        std::vector<double> e(static_cast<size_t>(nf), 0.0), v;
        e[static_cast<size_t>(a)] = 1;
        known = solveSPD(H, e, v);
        for (int b = 0; known && b < nf; ++b)
            cov(inside[static_cast<size_t>(b)], inside[static_cast<size_t>(a)]) = s2 * v[static_cast<size_t>(b)] / (scale[static_cast<size_t>(a)] * scale[static_cast<size_t>(b)]);
    }
    auto error = [&](size_t j) {
        const double v = cov(static_cast<int>(j), static_cast<int>(j));
        return known && v > 0 ? std::sqrt(v) : NAN;
    };

    Fit f;
    f.x = c.x;
    f.y = c.y;
    f.converged = s.success;
    if (line)
        for (size_t i = 0; i < m; ++i) {
            const double t = (c.x[i] - lo) / span;
            base[i] = top * (s.x[atLine] * (1 - t) + s.x[atLine + 1] * t);
        }
    f.fit = base;
    for (size_t k = 0; k < count; ++k) {
        const One a = peakOf(s.x, k);
        Peak q;
        q.x = a.x;
        q.height = a.h;
        q.fwhm = a.w;
        q.eta = a.eta;
        q.start = k;
        q.area = a.h * shapeArea(a.w, a.eta);
        const size_t j = each * k, jw = o.sharedWidth ? atWidth : j + 2;
        const double wUnit = o.sharedWidth ? common : from[k].w;
        q.seX = error(j) * from[k].w;
        q.seHeight = error(j + 1) * top;
        q.seFwhm = error(jw) * wUnit;
        // the area comes from height, width and shape, which are not independent
        std::vector<std::pair<size_t, double>> g = {{j + 1, top * shapeArea(a.w, a.eta)}, {jw, wUnit * a.h * shapeArea(1, a.eta)}};
        if (free) g.push_back({j + each - 1, a.h * (shapeArea(a.w, 1) - shapeArea(a.w, 0))});
        double v = 0;
        for (const auto& u : g)
            for (const auto& t : g) v += u.second * t.second * cov(static_cast<int>(u.first), static_cast<int>(t.first));
        q.seArea = known && v > 0 ? std::sqrt(v) : NAN;
        draw(a, q.y);
        for (size_t i = 0; i < m; ++i) f.fit[i] += q.y[i];
        f.peaks.push_back(std::move(q));
    }
    std::stable_sort(f.peaks.begin(), f.peaks.end(), [](const Peak& a, const Peak& b) { return a.x < b.x; });
    f.base = base;
    const double mean = std::accumulate(c.y.begin(), c.y.end(), 0.0) / static_cast<double>(m);
    double ss = 0, st = 0;
    for (size_t i = 0; i < m; ++i) {
        const double r = c.y[i] - f.fit[i];
        f.residual.push_back(r);
        ss += r * r;
        st += (c.y[i] - mean) * (c.y[i] - mean);
    }
    f.r2 = st > 0 ? 1 - ss / st : 1;
    f.sd = std::sqrt(ss / static_cast<double>(m - total));
    return f;
}

}  // namespace

Fit fit(const Curve& given, const std::vector<double>& starts, const Options& o, const std::function<bool()>& progress) {
    enough(given);
    if (starts.empty()) throw std::invalid_argument(loc("Nessun picco: cercali o cliccali sul grafico."));
    const double lo = given.x.front(), hi = given.x.back(), slack = 1e-9 * (hi - lo);
    for (double s : starts)
        if (!(s >= lo - slack && s <= hi + slack)) throw std::invalid_argument(loc("Un picco è fuori dall'intervallo dei dati"));
    const Curve c = flipped(given, o.down);
    Fit f = fitOn(c, baselineUp(c, o), starts, o, progress);
    // An automatic line climbs a little on the tails of the peaks: once these
    // are known it is found again without them.
    for (int turn = 0; o.baseline == Baseline::Auto && turn < 4; ++turn) {
        Curve rest = c;
        for (const Peak& p : f.peaks)
            for (size_t i = 0; i < rest.y.size(); ++i) rest.y[i] -= p.y[i];
        f = fitOn(c, baselineUp(rest, o), starts, o, progress);
    }
    if (o.down) {
        for (auto* v : {&f.y, &f.base, &f.fit, &f.residual})
            for (double& t : *v) t = -t;
        for (Peak& q : f.peaks) {
            q.height = -q.height;
            q.area = -q.area;
            for (double& t : q.y) t = -t;
        }
    }
    return f;
}

// ------------------------------------------------------- X-ray diffraction

const std::vector<Radiation>& radiations() {
    // Hölzer et al. 1997 (Cr, Fe, Co, Cu), Deslattes et al. 2003 (Mo, Ag)
    static const std::vector<Radiation> all = {{"Cu", 1.540593, 1.544427}, {"Co", 1.788996, 1.792835}, {"Mo", 0.709317, 0.713607},
                                               {"Cr", 2.289726, 2.293651}, {"Fe", 1.936041, 1.939973}, {"Ag", 0.559422, 0.563813}};
    return all;
}

Value spacing(double twoTheta, double se, double wavelength) {
    const double t = twoTheta / 2;
    if (!(t > 0 && t < kPi / 2 && wavelength > 0)) return {};
    const double d = wavelength / (2 * std::sin(t));
    return {d, d * se / 2 / std::tan(t)};
}

Value scherrer(double twoTheta, double fwhm, double seFwhm, double eta, double wavelength, double k, double instrument) {
    const double t = twoTheta / 2;
    if (!(t > 0 && t < kPi / 2 && wavelength > 0 && k > 0)) return {};
    const double b = instrument > 0 ? instrument : 0;
    if (!(fwhm > b)) return {};
    const double g = std::sqrt(fwhm * fwhm - b * b);
    const double own = eta * (fwhm - b) + (1 - eta) * g, slope = eta + (1 - eta) * fwhm / g;
    const double size = k * wavelength / (own * std::cos(t));
    return {size, size * slope * seFwhm / own};
}

}  // namespace sing::peaks
