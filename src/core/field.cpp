#include "core/field.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>

namespace sing {
namespace {

constexpr double kNo = std::numeric_limits<double>::quiet_NaN();

// The different values, those equal but for the rounding taken as one.
std::vector<double> distinct(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    std::vector<double> out;
    if (v.empty()) return out;
    const double tiny = 1e-9 * (v.back() - v.front());
    for (double a : v)
        if (out.empty() || a - out.back() > tiny) out.push_back(a);
    return out;
}

size_t closest(const std::vector<double>& v, double a) {
    const size_t k = static_cast<size_t>(std::lower_bound(v.begin(), v.end(), a) - v.begin());
    if (k == 0) return 0;
    if (k == v.size()) return k - 1;
    return a - v[k - 1] <= v[k] - a ? k - 1 : k;
}

}  // namespace

double Field::at(double px, double py) const {
    if (empty() || !(px >= x.front() && px <= x.back() && py >= y.front() && py <= y.back())) return kNo;
    const size_t i = std::min(static_cast<size_t>(std::upper_bound(x.begin(), x.end(), px) - x.begin()), x.size() - 1) - 1;
    const size_t j = std::min(static_cast<size_t>(std::upper_bound(y.begin(), y.end(), py) - y.begin()), y.size() - 1) - 1;
    const double u = (px - x[i]) / (x[i + 1] - x[i]), v = (py - y[j]) / (y[j + 1] - y[j]);
    // a missing corner counts only if it has a part
    double sum = 0;
    const double w[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
    const double c[4] = {cell(i, j), cell(i + 1, j), cell(i, j + 1), cell(i + 1, j + 1)};
    for (int k = 0; k < 4; ++k)
        if (w[k] > 0) sum += w[k] * c[k];
    return sum;
}

double Field::nearest(double px, double py) const {
    if (empty() || !std::isfinite(px) || !std::isfinite(py)) return kNo;
    const size_t i = closest(x, px), j = closest(y, py);
    if ((i == 0 && px < x[0] - (x[1] - x[0]) / 2) || (j == 0 && py < y[0] - (y[1] - y[0]) / 2)) return kNo;
    const size_t a = x.size() - 1, b = y.size() - 1;
    if ((i == a && px > x[a] + (x[a] - x[a - 1]) / 2) || (j == b && py > y[b] + (y[b] - y[b - 1]) / 2)) return kNo;
    return cell(i, j);
}

std::vector<double> cellEdges(const std::vector<double>& c) {
    std::vector<double> e;
    if (c.size() < 2) return e;
    e.push_back(c[0] - (c[1] - c[0]) / 2);
    for (size_t k = 1; k < c.size(); ++k) e.push_back((c[k - 1] + c[k]) / 2);
    e.push_back(c.back() + (c.back() - c[c.size() - 2]) / 2);
    return e;
}

// Points taken from left to right (Bourke): a triangle whose circle is all
// behind is finished, and is not looked at again.
std::vector<std::array<int, 3>> triangulate(const std::vector<double>& xs, const std::vector<double>& ys) {
    std::vector<std::array<int, 3>> out;
    const int n = static_cast<int>(std::min(xs.size(), ys.size()));
    if (n < 3) return out;
    const auto [x0, x1] = std::minmax_element(xs.begin(), xs.begin() + n);
    const auto [y0, y1] = std::minmax_element(ys.begin(), ys.begin() + n);
    if (!(*x1 > *x0) || !(*y1 > *y0)) return out;
    struct P {
        double x, y;
    };
    std::vector<P> p;
    for (int k = 0; k < n; ++k) {
        // points of a grid lie four by four on a circle: a push too small to be
        // seen makes the choice between their two diagonals the same everywhere
        const double jx = std::fmod((k + 1) * 0.6180339887498949, 1.0) - 0.5, jy = std::fmod((k + 1) * 0.7548776662466927, 1.0) - 0.5;
        p.push_back({(xs[static_cast<size_t>(k)] - *x0) / (*x1 - *x0) + 1e-7 * jx, (ys[static_cast<size_t>(k)] - *y0) / (*y1 - *y0) + 1e-7 * jy});
    }
    // far enough to leave the thin triangles along the edge in place
    p.push_back({-2e4, -2e4});
    p.push_back({0.5, 4e4});
    p.push_back({2e4, -2e4});
    struct T {
        std::array<int, 3> v;
        double cx, cy, r2;
    };
    auto circle = [&](int a, int b, int c) {
        const P &A = p[static_cast<size_t>(a)], &B = p[static_cast<size_t>(b)], &C = p[static_cast<size_t>(c)];
        const double bx = B.x - A.x, by = B.y - A.y, cx = C.x - A.x, cy = C.y - A.y, d = 2 * (bx * cy - by * cx);
        const double b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
        const double ux = d != 0 ? (cy * b2 - by * c2) / d : 1e30, uy = d != 0 ? (bx * c2 - cx * b2) / d : 1e30;
        return T{{a, b, c}, A.x + ux, A.y + uy, ux * ux + uy * uy};
    };
    std::vector<int> order(static_cast<size_t>(n));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return p[static_cast<size_t>(a)].x < p[static_cast<size_t>(b)].x; });
    std::vector<T> open{circle(n, n + 1, n + 2)}, closed;
    std::vector<std::pair<int, int>> edges;
    for (int k : order) {
        const P q = p[static_cast<size_t>(k)];
        edges.clear();
        for (size_t i = open.size(); i-- > 0;) {
            const double dx = q.x - open[i].cx, dy = q.y - open[i].cy;
            const bool done = dx > 0 && dx * dx > open[i].r2;
            if (!done && dx * dx + dy * dy > open[i].r2) continue;
            if (done) closed.push_back(open[i]);
            else
                for (int e = 0; e < 3; ++e) {
                    const int a = open[i].v[static_cast<size_t>(e)], b = open[i].v[static_cast<size_t>((e + 1) % 3)];
                    edges.emplace_back(std::min(a, b), std::max(a, b));
                }
            open[i] = open.back();
            open.pop_back();
        }
        std::sort(edges.begin(), edges.end());
        for (size_t e = 0; e < edges.size(); ++e) {
            if (e + 1 < edges.size() && edges[e] == edges[e + 1]) {  // between two of those taken away
                while (e + 1 < edges.size() && edges[e] == edges[e + 1]) ++e;
                continue;
            }
            open.push_back(circle(edges[e].first, edges[e].second, k));
        }
    }
    closed.insert(closed.end(), open.begin(), open.end());
    for (const T& t : closed)
        if (std::all_of(t.v.begin(), t.v.end(), [n](int v) { return v < n; })) out.push_back(t.v);
    return out;
}

Field makeField(const std::vector<double>& xs, const std::vector<double>& ys, const std::vector<double>& zs, int size) {
    Field f;
    std::vector<double> x, y, z;
    for (size_t k = 0; k < std::min({xs.size(), ys.size(), zs.size()}); ++k)
        if (std::isfinite(xs[k]) && std::isfinite(ys[k])) x.push_back(xs[k]), y.push_back(ys[k]), z.push_back(zs[k]);
    f.x = distinct(x);
    f.y = distinct(y);
    if (f.empty()) return f;
    // on a grid most crossings of the values have their point
    if (static_cast<double>(x.size()) >= 0.5 * static_cast<double>(f.x.size()) * static_cast<double>(f.y.size())) {
        std::vector<int> count(f.x.size() * f.y.size(), 0);
        f.z.assign(count.size(), 0);
        for (size_t k = 0; k < x.size(); ++k) {
            if (!std::isfinite(z[k])) continue;
            const size_t at = closest(f.y, y[k]) * f.x.size() + closest(f.x, x[k]);
            f.z[at] += z[k];
            ++count[at];
        }
        for (size_t k = 0; k < count.size(); ++k) f.z[k] = count[k] ? f.z[k] / count[k] : kNo;
        return f;
    }

    // one point for each place, without those that have no value
    std::map<std::pair<double, double>, std::pair<double, int>> places;
    for (size_t k = 0; k < x.size(); ++k)
        if (std::isfinite(z[k])) {
            auto& p = places[{x[k], y[k]}];
            p.first += z[k];
            ++p.second;
        }
    x.clear(), y.clear(), z.clear();
    for (const auto& p : places) x.push_back(p.first.first), y.push_back(p.first.second), z.push_back(p.second.first / p.second.second);
    const double xa = f.x.front(), xb = f.x.back(), ya = f.y.front(), yb = f.y.back();
    f.regular = false;
    f.x.clear(), f.y.clear();
    const int n = std::max(2, size);
    for (int k = 0; k <= n; ++k) {
        f.x.push_back(k == n ? xb : xa + (xb - xa) * k / n);
        f.y.push_back(k == n ? yb : ya + (yb - ya) * k / n);
    }
    f.z.assign(f.x.size() * f.y.size(), kNo);
    const double dx = (xb - xa) / n, dy = (yb - ya) / n;
    for (const auto& t : triangulate(x, y)) {
        const size_t a = static_cast<size_t>(t[0]), b = static_cast<size_t>(t[1]), c = static_cast<size_t>(t[2]);
        const double area = (x[b] - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (y[b] - y[a]);
        if (std::fabs(area) <= 1e-9 * (xb - xa) * (yb - ya)) continue;  // a needle
        auto from = [](double lo, double step, double start) { return static_cast<int>(std::ceil((lo - start) / step - 1e-9)); };
        auto to = [](double hi, double step, double start) { return static_cast<int>(std::floor((hi - start) / step + 1e-9)); };
        const int i0 = std::max(0, from(std::min({x[a], x[b], x[c]}), dx, xa)), i1 = std::min(n, to(std::max({x[a], x[b], x[c]}), dx, xa));
        const int j0 = std::max(0, from(std::min({y[a], y[b], y[c]}), dy, ya)), j1 = std::min(n, to(std::max({y[a], y[b], y[c]}), dy, ya));
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const double px = f.x[static_cast<size_t>(i)], py = f.y[static_cast<size_t>(j)];
                const double u = ((px - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (py - y[a])) / area;
                const double v = ((x[b] - x[a]) * (py - y[a]) - (px - x[a]) * (y[b] - y[a])) / area;
                if (u < -1e-7 || v < -1e-7 || u + v > 1 + 1e-7) continue;
                f.z[static_cast<size_t>(j) * f.x.size() + static_cast<size_t>(i)] = z[a] + u * (z[b] - z[a]) + v * (z[c] - z[a]);
            }
    }
    return f;
}

std::vector<Segment> contour(const Field& f, double level) {
    std::vector<Segment> out;
    if (f.empty()) return out;
    for (size_t j = 0; j + 1 < f.y.size(); ++j)
        for (size_t i = 0; i + 1 < f.x.size(); ++i) {
            // the corners around, and where the level passes between two of them
            const double cx[4] = {f.x[i], f.x[i + 1], f.x[i + 1], f.x[i]}, cy[4] = {f.y[j], f.y[j], f.y[j + 1], f.y[j + 1]};
            const double c[4] = {f.cell(i, j), f.cell(i + 1, j), f.cell(i + 1, j + 1), f.cell(i, j + 1)};
            if (!std::isfinite(c[0] + c[1] + c[2] + c[3])) continue;
            double x[4], y[4];
            int n = 0;
            for (int k = 0; k < 4; ++k) {
                const int m = (k + 1) % 4;
                if ((c[k] >= level) == (c[m] >= level)) continue;
                const double t = (level - c[k]) / (c[m] - c[k]);
                x[n] = cx[k] + t * (cx[m] - cx[k]);
                y[n++] = cy[k] + t * (cy[m] - cy[k]);
            }
            if (n == 2) out.push_back({x[0], y[0], x[1], y[1]});
            if (n == 4) {  // a saddle: its centre says which corners go together
                const bool same = ((c[0] + c[1] + c[2] + c[3]) / 4 >= level) == (c[0] >= level);
                const int a = same ? 1 : 3, b = same ? 3 : 1;
                out.push_back({x[0], y[0], x[a], y[a]});
                out.push_back({x[2], y[2], x[b], y[b]});
            }
        }
    return out;
}

std::vector<double> roundLevels(double lo, double hi, int n) {
    std::vector<double> out;
    if (!(hi > lo) || n < 1) return out;
    const double raw = (hi - lo) / (n + 1), e = std::pow(10.0, std::floor(std::log10(raw))), m = raw / e;
    const double step = (m < 1.5 ? 1 : m < 2.25 ? 2 : m < 3.5 ? 2.5 : m < 7.5 ? 5 : 10) * e;
    for (double k = std::floor(lo / step + 1e-9) + 1; k * step < hi - 1e-9 * step && out.size() < 200; ++k) out.push_back(k * step);
    return out;
}

}  // namespace sing
