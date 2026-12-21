#include "volt/volt.h"
#include "core/i18n.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "core/spline.h"

namespace sing::volt {

std::vector<Scan> detectScans(const std::vector<double>& x) {
    int n = static_cast<int>(x.size());
    if (n < 2) return n ? std::vector<Scan>{{1, 0, n - 1, true}} : std::vector<Scan>{};
    std::vector<int> sign(static_cast<size_t>(n - 1));
    int last = 0;
    for (int i = 0; i < n - 1; ++i) {
        double d = x[static_cast<size_t>(i + 1)] - x[static_cast<size_t>(i)];
        int s = (d > 0) - (d < 0);
        if (s == 0) s = last;
        else last = s;
        sign[static_cast<size_t>(i)] = s;
    }
    int fnz = 1;
    for (int s : sign)
        if (s != 0) { fnz = s; break; }
    for (int& s : sign)
        if (s == 0) s = fnz;
    std::vector<Scan> segs;
    int start = 0, cur = sign[0];
    for (int i = 1; i < n - 1; ++i)
        if (sign[static_cast<size_t>(i)] != cur) {
            segs.push_back({0, start, i, false});
            start = i;
            cur = sign[static_cast<size_t>(i)];
        }
    segs.push_back({0, start, n - 1, false});
    for (size_t k = 0; k < segs.size(); ++k) {
        segs[k].index = static_cast<int>(k + 1);
        segs[k].up = x[static_cast<size_t>(segs[k].end)] >= x[static_cast<size_t>(segs[k].start)];
    }
    return segs;
}

bool getScan(const std::vector<double>& x, const std::vector<double>& y, const std::vector<Scan>& scans, int work,
             int background, std::vector<double>& xw, std::vector<double>& yw, std::string* err) {
    if (work < 1 || work > static_cast<int>(scans.size())) {
        if (err) *err = loc("Scan di lavoro fuori intervallo");
        return false;
    }
    const Scan& s = scans[static_cast<size_t>(work - 1)];
    xw.assign(x.begin() + s.start, x.begin() + s.end + 1);
    yw.assign(y.begin() + s.start, y.begin() + s.end + 1);
    if (background >= 1 && background <= static_cast<int>(scans.size()) && background != work) {
        const Scan& b = scans[static_cast<size_t>(background - 1)];
        std::vector<std::pair<double, double>> pts;
        for (int i = b.start; i <= b.end; ++i) pts.push_back({x[static_cast<size_t>(i)], y[static_cast<size_t>(i)]});
        std::stable_sort(pts.begin(), pts.end(), [](auto& a, auto& c) { return a.first < c.first; });
        std::vector<double> xs, ys;
        for (auto& p : pts) { xs.push_back(p.first); ys.push_back(p.second); }
        for (size_t i = 0; i < xw.size(); ++i) yw[i] -= interpClamped(xw[i], xs, ys);
    }
    return true;
}

void snapAnchors(const std::vector<double>& xw, const std::vector<double>& yw, const std::vector<double>& anchorX,
                 std::vector<double>& ax, std::vector<double>& ay) {
    ax.clear();
    ay.clear();
    if (xw.empty()) return;
    auto [mn, mx] = std::minmax_element(xw.begin(), xw.end());
    double span = (*mx - *mn) != 0 ? (*mx - *mn) : 1.0;
    for (double bx : anchorX) {
        size_t j = 0;
        double best = std::numeric_limits<double>::infinity();
        for (size_t k = 0; k < xw.size(); ++k) {
            double d = std::fabs((xw[k] - bx) / span);
            if (d < best) { best = d; j = k; }
        }
        ax.push_back(xw[j]);
        ay.push_back(yw[j]);
    }
}

std::vector<double> baseline(BaselineKind kind, std::vector<double> ax, std::vector<double> ay,
                             const std::vector<double>& xq) {
    // sort by x and drop duplicate abscissae (numpy.unique keeps the first)
    std::vector<size_t> idx(ax.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return ax[a] < ax[b]; });
    std::vector<double> sx, sy;
    for (size_t k : idx) {
        if (!sx.empty() && sx.back() == ax[k]) continue;
        sx.push_back(ax[k]);
        sy.push_back(ay[k]);
    }
    std::vector<double> out(xq.size());
    if (sx.size() < 2) throw std::invalid_argument(loc("Baseline non calcolabile: servono almeno 2 punti distinti"));
    if (kind == BaselineKind::Linear || sx.size() == 2) {
        for (size_t i = 0; i < xq.size(); ++i) out[i] = interpClamped(xq[i], sx, sy);
        return out;
    }
    CubicSpline cs;
    if (!cs.build(sx, sy)) throw std::invalid_argument(loc("Baseline spline non calcolabile"));
    return cs(xq);
}

PeakMetrics peakMetrics(const std::vector<double>& x, const std::vector<double>& net) {
    PeakMetrics m;
    if (net.empty()) return m;
    size_t ip = 0;
    for (size_t i = 1; i < net.size(); ++i)
        if (std::fabs(net[i]) > std::fabs(net[ip])) ip = i;
    m.height = net[ip];
    m.xPeak = x[ip];
    m.half = m.height / 2.0;
    auto cross = [&](int step) -> std::optional<double> {
        long i = static_cast<long>(ip);
        long n = static_cast<long>(net.size());
        while (i + step >= 0 && i + step < n) {
            double a = net[static_cast<size_t>(i)], b = net[static_cast<size_t>(i + step)];
            if (a - m.half == 0) return x[static_cast<size_t>(i)];
            if ((a - m.half) * (b - m.half) < 0) {
                double t = (m.half - a) / (b - a);
                return x[static_cast<size_t>(i)] + t * (x[static_cast<size_t>(i + step)] - x[static_cast<size_t>(i)]);
            }
            i += step;
        }
        return std::nullopt;
    };
    m.xLeft = cross(-1);
    m.xRight = cross(+1);
    if (m.xLeft && m.xRight) m.fwhm = std::fabs(*m.xRight - *m.xLeft);
    return m;
}

IntegrationResult integrate(const std::vector<double>& xw, const std::vector<double>& yw, BaselineKind kind,
                            const std::vector<double>& anchorsX, const std::vector<double>& anchorsY,
                            double xFactorV, double yFactorA, double scanRateVs) {
    if (anchorsX.size() < 2) throw std::invalid_argument(loc("Servono almeno 2 punti di baseline"));
    if (kind == BaselineKind::Linear && anchorsX.size() != 2)
        throw std::invalid_argument(loc("La baseline lineare richiede 2 punti"));
    if (kind == BaselineKind::Spline && anchorsX.size() > 6)
        throw std::invalid_argument(loc("La baseline spline accetta al massimo 6 punti"));
    IntegrationResult r;
    r.anchorsX = anchorsX;
    r.anchorsY = anchorsY;
    r.xLo = *std::min_element(anchorsX.begin(), anchorsX.end());
    r.xHi = *std::max_element(anchorsX.begin(), anchorsX.end());
    std::vector<std::pair<double, double>> pts;
    for (size_t i = 0; i < xw.size(); ++i)
        if (xw[i] >= r.xLo && xw[i] <= r.xHi) pts.push_back({xw[i], yw[i]});
    if (pts.size() < 2) throw std::invalid_argument(loc("Pochi punti nell'intervallo selezionato"));
    std::stable_sort(pts.begin(), pts.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (auto& p : pts) {
        r.regionX.push_back(p.first);
        r.regionY.push_back(p.second);
    }
    r.baselineY = baseline(kind, anchorsX, anchorsY, r.regionX);
    r.netY.resize(r.regionX.size());
    for (size_t i = 0; i < r.regionX.size(); ++i) r.netY[i] = r.regionY[i] - r.baselineY[i];
    double a = 0;
    for (size_t i = 1; i < r.regionX.size(); ++i)
        a += 0.5 * (r.netY[i] + r.netY[i - 1]) * (r.regionX[i] - r.regionX[i - 1]);
    r.area = a;
    r.areaVA = a * xFactorV * yFactorA;
    r.chargeC = scanRateVs != 0 ? r.areaVA / scanRateVs : std::numeric_limits<double>::quiet_NaN();
    r.metrics = peakMetrics(r.regionX, r.netY);
    return r;
}

}  // namespace sing::volt
