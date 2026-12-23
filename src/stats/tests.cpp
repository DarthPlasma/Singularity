#include "stats/tests.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

#include "core/i18n.h"

namespace sing::stats {
namespace {
const double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;

std::vector<double> kept(const std::vector<double>& v) {
    std::vector<double> o;
    for (double x : v)
        if (std::isfinite(x)) o.push_back(x);
    return o;
}

Groups cleaned(const Groups& g, size_t least) {
    Groups o;
    for (const auto& v : g) {
        o.push_back(kept(v));
        if (o.back().size() < least) throw std::invalid_argument(least > 1 ? loc("Ogni gruppo deve avere almeno due valori.") : loc("Un gruppo è vuoto."));
    }
    if (o.size() < 2) throw std::invalid_argument(loc("Servono almeno due gruppi."));
    return o;
}

double mean(const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size()); }

double squares(const std::vector<double>& v) {
    const double m = mean(v);
    double s = 0;
    for (double x : v) s += (x - m) * (x - m);
    return s;
}

double variance(const std::vector<double>& v) { return squares(v) / static_cast<double>(v.size() - 1); }

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

// Ranks from 1, the mean one for equal values; ties: sum of t^3 - t.
std::vector<double> ranks(const std::vector<double>& v, double* ties = nullptr) {
    std::vector<size_t> order(v.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return v[a] < v[b]; });
    std::vector<double> r(v.size());
    double t = 0;
    for (size_t i = 0; i < order.size();) {
        size_t j = i;
        while (j < order.size() && v[order[j]] == v[order[i]]) ++j;
        for (size_t k = i; k < j; ++k) r[order[k]] = (static_cast<double>(i + j) + 1) / 2;
        const double n = static_cast<double>(j - i);
        t += n * n * n - n;
        i = j;
    }
    if (ties) *ties = t;
    return r;
}

// Gauss-Legendre with 16 points on each of the panels.
template <class F>
double integral(F f, double lo, double hi, int panels) {
    static const std::array<double, 8> x = {0.0950125098376374, 0.2816035507792589, 0.4580167776572274, 0.6178762444026438, 0.7554044083550030, 0.8656312023878318, 0.9445750230732326, 0.9894009349916499};
    static const std::array<double, 8> w = {0.1894506104550685, 0.1826034150449236, 0.1691565193950025, 0.1495959888165767, 0.1246289712555339, 0.0951585116824928, 0.0622535239386479, 0.0271524594117541};
    const double h = (hi - lo) / panels / 2;
    double s = 0;
    for (int k = 0; k < panels; ++k) {
        const double c = lo + (2 * k + 1) * h;
        for (size_t i = 0; i < 8; ++i) s += w[i] * (f(c - h * x[i]) + f(c + h * x[i]));
    }
    return s * h;
}

// P(range of k standard normals < w)
double rangeCdf(double w, int k) {
    if (w <= 0) return 0;
    const double s = integral([&](double z) { return std::exp(-z * z / 2) * std::pow(normalCdf(z) - normalCdf(z - w), k - 1); }, -8.5, 8.5, 6);
    return std::min(1.0, k * s / std::sqrt(2 * kPi));
}

double clampP(double p) { return std::min(1.0, std::max(0.0, p)); }

// Eigenvalues, ascending, and vectors (in the columns of z) of a symmetric
// matrix of which the lower half is read: Householder, then implicit QL.
void symmetricEigen(Mat& z, std::vector<double>& d) {
    const int n = z.rows;
    d.assign(static_cast<size_t>(n), 0.0);
    std::vector<double> e(static_cast<size_t>(n), 0.0);
    auto D = [&d](int i) -> double& { return d[static_cast<size_t>(i)]; };
    auto E = [&e](int i) -> double& { return e[static_cast<size_t>(i)]; };
    for (int i = n - 1; i > 0; --i) {
        const int l = i - 1;
        double h = 0, scale = 0;
        for (int k = 0; k <= l; ++k) scale += std::fabs(z(i, k));
        if (l == 0 || scale == 0) {
            E(i) = z(i, l);
        } else {
            for (int k = 0; k <= l; ++k) z(i, k) /= scale, h += z(i, k) * z(i, k);
            double f = z(i, l);
            const double g = f >= 0 ? -std::sqrt(h) : std::sqrt(h);
            E(i) = scale * g;
            h -= f * g;
            z(i, l) = f - g;
            f = 0;
            for (int j = 0; j <= l; ++j) {
                z(j, i) = z(i, j) / h;
                double s = 0;
                for (int k = 0; k <= j; ++k) s += z(j, k) * z(i, k);
                for (int k = j + 1; k <= l; ++k) s += z(k, j) * z(i, k);
                E(j) = s / h;
                f += E(j) * z(i, j);
            }
            const double hh = f / (h + h);
            for (int j = 0; j <= l; ++j) {
                const double u = z(i, j), v = E(j) - hh * u;
                E(j) = v;
                for (int k = 0; k <= j; ++k) z(j, k) -= u * E(k) + v * z(i, k);
            }
        }
        D(i) = h;
    }
    for (int i = 0; i < n; ++i) {
        if (D(i) != 0) {
            for (int j = 0; j < i; ++j) {
                double g = 0;
                for (int k = 0; k < i; ++k) g += z(i, k) * z(k, j);
                for (int k = 0; k < i; ++k) z(k, j) -= g * z(k, i);
            }
        }
        D(i) = z(i, i);
        z(i, i) = 1;
        for (int j = 0; j < i; ++j) z(j, i) = z(i, j) = 0;
    }
    for (int i = 1; i < n; ++i) E(i - 1) = E(i);
    E(n - 1) = 0;
    for (int l = 0; l < n; ++l)
        for (int turn = 0; turn < 60; ++turn) {
            int m = l;
            for (; m < n - 1; ++m)
                if (const double dd = std::fabs(D(m)) + std::fabs(D(m + 1)); std::fabs(E(m)) <= 1e-16 * dd) break;
            if (m == l) break;
            double g = (D(l + 1) - D(l)) / (2 * E(l)), r = std::hypot(g, 1.0);
            g = D(m) - D(l) + E(l) / (g + std::copysign(r, g));
            double s = 1, c = 1, p = 0;
            int i = m - 1;
            for (; i >= l; --i) {
                double f = s * E(i);
                const double b = c * E(i);
                r = std::hypot(f, g);
                E(i + 1) = r;
                if (r == 0) {
                    D(i + 1) -= p;
                    E(m) = 0;
                    break;
                }
                s = f / r;
                c = g / r;
                g = D(i + 1) - p;
                r = (D(i) - g) * s + 2 * c * b;
                p = s * r;
                D(i + 1) = g + p;
                g = c * r - b;
                for (int k = 0; k < n; ++k) {
                    f = z(k, i + 1);
                    z(k, i + 1) = s * z(k, i) + c * f;
                    z(k, i) = c * z(k, i) - s * f;
                }
            }
            if (r == 0 && i >= l) continue;
            D(l) -= p;
            E(l) = g;
            E(m) = 0;
        }
    std::vector<int> order(static_cast<size_t>(n));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return D(a) < D(b); });
    const Mat was = z;
    const auto values = d;
    for (int c = 0; c < n; ++c) {
        D(c) = values[static_cast<size_t>(order[static_cast<size_t>(c)])];
        for (int k = 0; k < n; ++k) z(k, c) = was(k, order[static_cast<size_t>(c)]);
    }
}

double poly(std::initializer_list<double> c, double x) {
    double s = 0, t = 1;
    for (double k : c) s += k * t, t *= x;
    return s;
}
}  // namespace

// ------------------------------------------------------------ distributions

double normalQuantile(double p) {
    if (!(p > 0 && p < 1)) return p == 0 ? -HUGE_VAL : p == 1 ? HUGE_VAL : kNaN;
    if (p > 0.5) return -normalQuantile(1 - p);
    double x;  // Acklam, then two steps of Halley
    if (p < 0.02425) {
        const double q = std::sqrt(-2 * std::log(p));
        x = poly({2.938163982698783, 4.374664141464968, -2.549732539343734, -2.400758277161838, -0.3223964580411365, -0.007784894002430293}, q) /
            poly({1, 3.754408661907416, 2.445134137142996, 0.3224671290700398, 0.007784695709041462}, q);
    } else {
        const double q = p - 0.5, r = q * q;
        x = q * poly({2.506628277459239, -30.66479806614716, 138.3577518672690, -275.9285104469687, 220.9460984245205, -39.69683028665376}, r) /
            poly({1, -13.28068155288572, 66.80131188771972, -155.6989798598866, 161.5858368580409, -54.47609879822406}, r);
    }
    for (int k = 0; k < 2; ++k) {
        const double u = (normalCdf(x) - p) * std::sqrt(2 * kPi) * std::exp(x * x / 2);
        x -= u / (1 + x * u / 2);
    }
    return x;
}

double studentizedRangeSurvival(double q, int k, double dof) {
    if (!std::isfinite(q) || k < 2 || dof < 1) return std::isinf(q) && q > 0 ? 0 : kNaN;
    if (q <= 0) return 1;
    if (dof > 25000) return clampP(1 - rangeCdf(q, k));
    // over the distribution of the standard deviation
    const double c = std::log(2.0) + dof / 2 * std::log(dof / 2) - std::lgamma(dof / 2), wide = 9 / std::sqrt(2 * dof);
    const double s = integral([&](double t) { return t <= 0 ? 0 : std::exp(c + (dof - 1) * std::log(t) - dof * t * t / 2) * (1 - rangeCdf(q * t, k)); }, std::max(0.0, 1 - wide), 1 + wide, 6);
    return clampP(s);
}

double studentizedRangeQuantile(double p, int k, double dof) {
    double lo = 0, hi = 4;
    while (studentizedRangeSurvival(hi, k, dof) > 1 - p && hi < 1e6) lo = hi, hi *= 2;
    // false position; the end that stays too long counts for half (Illinois)
    double fl = studentizedRangeSurvival(lo, k, dof) - (1 - p), fh = studentizedRangeSurvival(hi, k, dof) - (1 - p), m = hi;
    int side = 0;
    for (int i = 0; i < 60 && hi - lo > 1e-10 * hi; ++i) {
        const double before = m;
        m = (lo * fh - hi * fl) / (fh - fl);
        const double f = studentizedRangeSurvival(m, k, dof) - (1 - p);
        if (f == 0 || std::fabs(m - before) < 1e-10 * m) break;
        if (f > 0) {
            lo = m, fl = f;
            if (side == 1) fh /= 2;
            side = 1;
        } else {
            hi = m, fh = f;
            if (side == -1) fl /= 2;
            side = -1;
        }
    }
    return m;
}

// ------------------------------------------------------------------ groups

Test levene(const Groups& raw) {
    Groups g = cleaned(raw, 2);
    for (auto& v : g) {
        const double m = median(v);
        for (double& x : v) x = std::fabs(x - m);
    }
    const Anova a = anovaOneWay(g);
    return {a.F, double(a.dfBetween), double(a.dfWithin), a.p};
}

Test welchAnova(const Groups& raw) {
    const Groups g = cleaned(raw, 2);
    const double k = static_cast<double>(g.size());
    double W = 0, m = 0;
    std::vector<double> w;
    for (const auto& v : g) {
        const double s = variance(v);
        if (!(s > 0)) throw std::invalid_argument(loc("In un gruppo i valori sono tutti uguali: il test non si può fare."));
        w.push_back(static_cast<double>(v.size()) / s);
        W += w.back();
        m += w.back() * mean(v);
    }
    m /= W;
    double num = 0, l = 0;
    for (size_t i = 0; i < g.size(); ++i) {
        num += w[i] * std::pow(mean(g[i]) - m, 2);
        l += std::pow(1 - w[i] / W, 2) / static_cast<double>(g[i].size() - 1);
    }
    const double F = num / (k - 1) / (1 + 2 * (k - 2) / (k * k - 1) * l), df2 = (k * k - 1) / (3 * l);
    return {F, k - 1, df2, fSurvival(F, k - 1, df2)};
}

Test kruskalWallis(const Groups& raw) {
    const Groups g = cleaned(raw, 1);
    std::vector<double> all;
    for (const auto& v : g) all.insert(all.end(), v.begin(), v.end());
    double ties;
    const auto r = ranks(all, &ties);
    const double N = static_cast<double>(all.size());
    double h = 0;
    size_t at = 0;
    for (const auto& v : g) {
        const double s = std::accumulate(r.begin() + static_cast<long>(at), r.begin() + static_cast<long>(at + v.size()), 0.0);
        h += s * s / static_cast<double>(v.size());
        at += v.size();
    }
    const double c = 1 - ties / (N * N * N - N);
    if (!(c > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    h = (12 / (N * (N + 1)) * h - 3 * (N + 1)) / c;
    const double df = static_cast<double>(g.size()) - 1;
    return {h, df, 0, chi2Survival(h, df)};
}

Test friedman(const Groups& g) {
    const size_t k = g.size();
    if (k < 3) throw std::invalid_argument(loc("Il test di Friedman richiede almeno tre colonne."));
    size_t rows = g[0].size();
    for (const auto& v : g) rows = std::min(rows, v.size());
    std::vector<double> sum(k, 0.0);
    double ties = 0, n = 0;
    for (size_t i = 0; i < rows; ++i) {
        std::vector<double> row;
        for (const auto& v : g) row.push_back(v[i]);
        if (std::any_of(row.begin(), row.end(), [](double x) { return !std::isfinite(x); })) continue;
        double t;
        const auto r = ranks(row, &t);
        for (size_t j = 0; j < k; ++j) sum[j] += r[j];
        ties += t;
        n += 1;
    }
    if (n < 2) throw std::invalid_argument(loc("Servono almeno due righe complete."));
    const double K = static_cast<double>(k), c = 1 - ties / (n * K * (K * K - 1));
    if (!(c > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    double s = 0;
    for (double x : sum) s += x * x;
    const double q = (12 / (n * K * (K + 1)) * s - 3 * n * (K + 1)) / c;
    return {q, K - 1, n, chi2Survival(q, K - 1)};
}

RankTest mannWhitney(const std::vector<double>& x0, const std::vector<double>& y0) {
    const Groups g = cleaned({x0, y0}, 1);
    const auto &x = g[0], &y = g[1];
    std::vector<double> all = x;
    all.insert(all.end(), y.begin(), y.end());
    double ties;
    const auto r = ranks(all, &ties);
    const double n1 = static_cast<double>(x.size()), n2 = static_cast<double>(y.size()), N = n1 + n2;
    RankTest t;
    t.n1 = static_cast<int>(x.size());
    t.n2 = static_cast<int>(y.size());
    t.statistic = std::accumulate(r.begin(), r.begin() + t.n1, 0.0) - n1 * (n1 + 1) / 2;
    const double top = std::max(t.statistic, n1 * n2 - t.statistic), mid = n1 * n2 / 2;
    const double sd = std::sqrt(n1 * n2 / 12 * (N + 1 - ties / (N * (N - 1))));
    if (!(sd > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    t.z = (t.statistic - mid - (t.statistic > mid ? 0.5 : t.statistic < mid ? -0.5 : 0)) / sd;
    t.exact = ties == 0 && t.n1 < 50 && t.n2 < 50;
    if (t.exact) {
        // how many ways to each U: coefficients of the Gaussian binomial
        const size_t size = x.size() * y.size();
        std::vector<double> ways(size + 1, 0.0);
        ways[0] = 1;
        for (size_t i = 1; i <= x.size(); ++i) {
            const size_t up = y.size() + i;
            for (size_t u = size + 1; u-- > up;) ways[u] -= ways[u - up];
            for (size_t u = i; u <= size; ++u) ways[u] += ways[u - i];
        }
        const double total = std::accumulate(ways.begin(), ways.end(), 0.0);
        // the small tail, by symmetry
        const size_t last = static_cast<size_t>(std::lround(n1 * n2 - top));
        t.p = clampP(2 * std::accumulate(ways.begin(), ways.begin() + static_cast<long>(last) + 1, 0.0) / total);
    } else {
        t.p = clampP(std::erfc(std::fabs(t.z) / std::sqrt(2.0)));
    }
    t.shift = kNaN;
    if (n1 * n2 <= 4e6) {
        std::vector<double> d;
        for (double a : x)
            for (double b : y) d.push_back(a - b);
        t.shift = median(std::move(d));
    }
    return t;
}

RankTest wilcoxonPaired(const std::vector<double>& x, const std::vector<double>& y) {
    std::vector<double> d, size;
    int pairs = 0;
    for (size_t i = 0; i < std::min(x.size(), y.size()); ++i) {
        if (!std::isfinite(x[i]) || !std::isfinite(y[i])) continue;
        ++pairs;
        if (x[i] != y[i]) d.push_back(x[i] - y[i]), size.push_back(std::fabs(d.back()));
    }
    if (pairs < 2) throw std::invalid_argument(loc("Servono almeno due righe complete."));
    // 5.3 - 5.0 and 10.1 - 9.8 are equal: the last digits are only rounding
    double large = 0;
    for (size_t i = 0; i < std::min(x.size(), y.size()); ++i)
        if (std::isfinite(x[i]) && std::isfinite(y[i])) large = std::max({large, std::fabs(x[i]), std::fabs(y[i])});
    for (double& v : size) v = std::round(v / (large * 1e-12));
    if (d.empty()) throw std::invalid_argument(loc("Le due colonne sono uguali."));
    double ties;
    const auto r = ranks(size, &ties);
    const double n = static_cast<double>(d.size()), all = n * (n + 1) / 2;
    double plus = 0;
    for (size_t i = 0; i < d.size(); ++i)
        if (d[i] > 0) plus += r[i];
    RankTest t;
    t.n1 = pairs;
    t.n2 = static_cast<int>(d.size());
    t.statistic = std::min(plus, all - plus);
    const double sd = std::sqrt(n * (n + 1) * (2 * n + 1) / 24 - ties / 48);
    t.z = (plus - all / 2 - (plus > all / 2 ? 0.5 : plus < all / 2 ? -0.5 : 0)) / sd;
    t.exact = ties == 0 && t.n2 == pairs && t.n2 < 50;
    if (t.exact) {
        std::vector<double> ways(static_cast<size_t>(all) + 1, 0.0);
        ways[0] = 1;
        for (size_t k = 1; k <= d.size(); ++k)
            for (size_t s = ways.size(); s-- > k;) ways[s] += ways[s - k];
        t.p = clampP(2 * std::accumulate(ways.begin(), ways.begin() + std::lround(t.statistic) + 1, 0.0) / std::pow(2.0, n));
    } else {
        t.p = clampP(std::erfc(std::fabs(t.z) / std::sqrt(2.0)));
    }
    t.shift = kNaN;
    if (n <= 2500) {  // of the means two by two
        std::vector<double> w;
        for (size_t i = 0; i < d.size(); ++i)
            for (size_t j = i; j < d.size(); ++j) w.push_back((d[i] + d[j]) / 2);
        t.shift = median(std::move(w));
    }
    return t;
}

// -------------------------------------------------------------- two by two

std::vector<Pair> compareAll(const Groups& raw, PostHoc how, double alpha) {
    const Groups g = cleaned(raw, how == PostHoc::Dunn ? 1 : 2);
    const int k = static_cast<int>(g.size());
    const double many = k * (k - 1) / 2.0;
    std::vector<double> centre;
    double ss = 0, N = 0;
    for (const auto& v : g) {
        centre.push_back(mean(v));
        ss += squares(v);
        N += static_cast<double>(v.size());
    }
    const double dof = N - k, ms = dof > 0 ? ss / dof : 0;
    double spread = 0;  // of a rank
    if (how == PostHoc::Dunn) {
        std::vector<double> all;
        for (const auto& v : g) all.insert(all.end(), v.begin(), v.end());
        double ties;
        const auto r = ranks(all, &ties);
        size_t at = 0;
        for (int i = 0; i < k; ++i) {
            const size_t n = g[static_cast<size_t>(i)].size();
            centre[static_cast<size_t>(i)] = std::accumulate(r.begin() + static_cast<long>(at), r.begin() + static_cast<long>(at + n), 0.0) / static_cast<double>(n);
            at += n;
        }
        spread = N * (N + 1) / 12 - ties / (12 * (N - 1));
        if (!(spread > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    } else if (!(ss > 0)) {
        throw std::invalid_argument(loc("In ogni gruppo i valori sono tutti uguali: il test non si può fare."));
    }
    const double tukey = how == PostHoc::Tukey ? studentizedRangeQuantile(1 - alpha, k, dof) : 0;
    const double bonferroni = how == PostHoc::Bonferroni ? studentTQuantile(1 - alpha / 2 / many, dof) : 0;
    std::vector<Pair> out;
    for (int i = 0; i < k; ++i)
        for (int j = i + 1; j < k; ++j) {
            const auto &a = g[static_cast<size_t>(i)], &b = g[static_cast<size_t>(j)];
            const double na = static_cast<double>(a.size()), nb = static_cast<double>(b.size());
            Pair p{i, j, centre[static_cast<size_t>(i)] - centre[static_cast<size_t>(j)], kNaN, kNaN, 1};
            double half = kNaN;
            if (how == PostHoc::Dunn) {
                p.p = std::erfc(std::fabs(p.diff) / std::sqrt(spread * (1 / na + 1 / nb)) / std::sqrt(2.0));
            } else if (how == PostHoc::GamesHowell) {
                const double va = variance(a) / na, vb = variance(b) / nb, se = std::sqrt((va + vb) / 2);
                if (se > 0) {
                    const double nu = (va + vb) * (va + vb) / (va * va / (na - 1) + vb * vb / (nb - 1));
                    p.p = studentizedRangeSurvival(std::fabs(p.diff) / se, k, nu);
                    half = studentizedRangeQuantile(1 - alpha, k, nu) * se;
                } else {
                    p.p = p.diff == 0 ? 1 : 0;
                }
            } else {
                const double se = std::sqrt(ms * (1 / na + 1 / nb)), t = std::fabs(p.diff) / se;
                if (how == PostHoc::Tukey) p.p = studentizedRangeSurvival(t * std::sqrt(2.0), k, dof), half = tukey * se / std::sqrt(2.0);
                else p.p = studentTTwoSidedP(t, dof);
                if (how == PostHoc::Bonferroni) p.p = clampP(p.p * many), half = bonferroni * se;
            }
            p.low = p.diff - half;
            p.high = p.diff + half;
            out.push_back(p);
        }
    if (how == PostHoc::Holm || how == PostHoc::Dunn) {
        std::vector<size_t> order(out.size());
        std::iota(order.begin(), order.end(), size_t(0));
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return out[a].p < out[b].p; });
        double worst = 0;
        for (size_t i = 0; i < order.size(); ++i) {
            worst = std::max(worst, clampP(out[order[i]].p * (many - static_cast<double>(i))));
            out[order[i]].p = worst;
        }
    }
    return out;
}

std::vector<std::string> letters(const std::vector<double>& centre, const std::vector<Pair>& pairs, double alpha) {
    std::vector<std::set<int>> sets(1);
    for (size_t i = 0; i < centre.size(); ++i) sets[0].insert(static_cast<int>(i));
    for (const Pair& p : pairs) {
        if (!(p.p < alpha)) continue;
        std::vector<std::set<int>> next;
        for (const auto& s : sets) {
            if (!s.count(p.a) || !s.count(p.b)) {
                next.push_back(s);
                continue;
            }
            for (int out : {p.a, p.b}) {
                auto t = s;
                t.erase(out);
                next.push_back(t);
            }
        }
        // those inside another say nothing more
        sets.clear();
        for (size_t i = 0; i < next.size(); ++i) {
            bool inside = false;
            for (size_t j = 0; j < next.size() && !inside; ++j)
                inside = i != j && std::includes(next[j].begin(), next[j].end(), next[i].begin(), next[i].end()) && (next[i] != next[j] || j < i);
            if (!inside) sets.push_back(next[i]);
        }
    }
    std::vector<int> order(centre.size()), place(centre.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return centre[static_cast<size_t>(a)] > centre[static_cast<size_t>(b)]; });
    for (size_t i = 0; i < order.size(); ++i) place[static_cast<size_t>(order[i])] = static_cast<int>(i);
    auto key = [&](const std::set<int>& s) {
        std::vector<int> k;
        for (int i : s) k.push_back(place[static_cast<size_t>(i)]);
        std::sort(k.begin(), k.end());
        return k;
    };
    std::sort(sets.begin(), sets.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    std::vector<std::string> out(centre.size());
    for (size_t k = 0; k < sets.size(); ++k)
        for (int i : sets[k]) out[static_cast<size_t>(i)] += k < 26 ? std::string(1, static_cast<char>('a' + k)) : "(" + std::to_string(k + 1) + ")";
    return out;
}

// ------------------------------------------------------------- two factors

TwoWay anovaTwoWay(const std::vector<double>& y0, const std::vector<int>& a0, const std::vector<int>& b0, bool interaction) {
    std::vector<double> y;
    std::vector<int> a, b;
    for (size_t i = 0; i < y0.size(); ++i)
        if (std::isfinite(y0[i]) && a0[i] >= 0 && b0[i] >= 0) y.push_back(y0[i]), a.push_back(a0[i]), b.push_back(b0[i]);
    const int na = a.empty() ? 0 : *std::max_element(a.begin(), a.end()) + 1, nb = b.empty() ? 0 : *std::max_element(b.begin(), b.end()) + 1, n = static_cast<int>(y.size());
    if (na < 2 || nb < 2) throw std::invalid_argument(loc("Ogni fattore deve avere almeno due livelli."));
    TwoWay t;
    t.n = n;
    t.interaction = interaction;
    t.mean.assign(static_cast<size_t>(na), std::vector<double>(static_cast<size_t>(nb), kNaN));
    t.sd = t.mean;
    t.count.assign(static_cast<size_t>(na), std::vector<int>(static_cast<size_t>(nb), 0));
    std::vector<Groups> cell(static_cast<size_t>(na), Groups(static_cast<size_t>(nb)));
    for (size_t i = 0; i < y.size(); ++i) cell[static_cast<size_t>(a[i])][static_cast<size_t>(b[i])].push_back(y[i]);
    t.balanced = true;
    for (size_t i = 0; i < cell.size(); ++i) {
        size_t here = 0;
        for (size_t j = 0; j < cell[i].size(); ++j) {
            const auto& v = cell[i][j];
            here += v.size();
            t.count[i][j] = static_cast<int>(v.size());
            t.balanced = t.balanced && v.size() == cell[0][0].size();
            if (!v.empty()) t.mean[i][j] = mean(v);
            if (v.size() > 1) t.sd[i][j] = std::sqrt(variance(v));
            if (interaction && v.empty()) throw std::invalid_argument(loc("Manca una combinazione dei due fattori: togli la spunta all'interazione."));
        }
        if (!here) throw std::invalid_argument(loc("Un livello di un fattore non ha valori."));
    }
    // columns that sum to zero over the levels of each factor
    auto code = [](int level, int k, int levels) { return level == k ? 1.0 : level == levels - 1 ? -1.0 : 0.0; };
    const double centre = mean(y);
    std::vector<double> from;
    for (double v : y) from.push_back(v - centre);
    auto rss = [&](bool useA, bool useB, bool useAB, int* rank) {
        const int ka = na - 1, kb = nb - 1, cols = 1 + (useA ? ka : 0) + (useB ? kb : 0) + (useAB ? ka * kb : 0);
        // the same cell gives the same row: one row for each, weighed by its size
        Mat X(na * nb, cols);
        std::vector<double> z(static_cast<size_t>(na * nb), 0.0);
        double inside = 0;
        for (int i = 0; i < na; ++i)
            for (int j = 0; j < nb; ++j) {
                const auto& v = cell[static_cast<size_t>(i)][static_cast<size_t>(j)];
                const double w = std::sqrt(static_cast<double>(v.size()));
                const int row = i * nb + j;
                if (v.empty()) continue;
                inside += squares(v);
                z[static_cast<size_t>(row)] = w * (mean(v) - centre);
                int c = 0;
                X(row, c++) = w;
                for (int k = 0; useA && k < ka; ++k) X(row, c++) = w * code(i, k, na);
                for (int k = 0; useB && k < kb; ++k) X(row, c++) = w * code(j, k, nb);
                for (int k = 0; useAB && k < ka; ++k)
                    for (int l = 0; l < kb; ++l) X(row, c++) = w * code(i, k, na) * code(j, l, nb);
            }
        const auto beta = lstsq(X, z, 1e-10, rank);
        const auto fit = X * beta;
        for (size_t k = 0; k < z.size(); ++k) inside += (z[k] - fit[k]) * (z[k] - fit[k]);
        return inside;
    };
    int rank = 0;
    const double full = rss(true, true, interaction, &rank);
    if (rank < 1 + (na - 1) + (nb - 1) + (interaction ? (na - 1) * (nb - 1) : 0)) throw std::invalid_argument(loc("Con queste combinazioni i due fattori non si possono separare."));
    t.error.ss = full;
    t.error.df = n - rank;
    if (t.error.df < 1)
        throw std::invalid_argument(interaction ? loc("Con un solo valore per combinazione l'interazione non si può stimare: togli la spunta.") : loc("Ci sono troppo pochi valori."));
    t.error.ms = full / t.error.df;
    for (double v : from) t.ssTotal += v * v;
    auto effect = [&](double without, int df) {
        Effect e;
        e.ss = std::max(0.0, without - full);
        e.df = df;
        e.ms = e.ss / df;
        e.F = e.ms / t.error.ms;
        e.p = t.error.ms > 0 ? fSurvival(e.F, df, t.error.df) : 0;
        e.eta2 = e.ss / (e.ss + full);
        return e;
    };
    if (!(full > 0)) throw std::invalid_argument(loc("In ogni gruppo i valori sono tutti uguali: il test non si può fare."));
    t.a = effect(rss(false, true, interaction, nullptr), na - 1);
    t.b = effect(rss(true, false, interaction, nullptr), nb - 1);
    if (interaction) t.ab = effect(rss(true, true, false, nullptr), (na - 1) * (nb - 1));
    return t;
}

// --------------------------------------------------------------- normality

Test shapiroWilk(const std::vector<double>& raw) {
    // Royston 1995, AS R94
    std::vector<double> x = kept(raw);
    const int n = static_cast<int>(x.size());
    if (n < 3) throw std::invalid_argument(loc("Servono almeno tre valori."));
    if (n > 5000) return {kNaN, 0, 0, kNaN};
    std::sort(x.begin(), x.end());
    const double ss = squares(x);
    if (!(x.back() > x.front()) || !(ss > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    const int half = n / 2;
    std::vector<double> a(static_cast<size_t>(half));
    if (n == 3) {
        a[0] = std::sqrt(0.5);
    } else {
        std::vector<double> m;
        double sum = 0;
        for (int i = 1; i <= half; ++i) {
            m.push_back(normalQuantile((i - 0.375) / (n + 0.25)));
            sum += 2 * m.back() * m.back();
        }
        const double root = std::sqrt(sum), r = 1 / std::sqrt(static_cast<double>(n));
        a[0] = poly({0, 0.221157, -0.147981, -2.07119, 4.434685, -2.706056}, r) - m[0] / root;
        int first = 1;
        double fac;
        if (n > 5) {
            a[1] = poly({0, 0.042981, -0.293762, -1.752461, 5.682633, -3.582633}, r) - m[1] / root;
            fac = std::sqrt((sum - 2 * m[0] * m[0] - 2 * m[1] * m[1]) / (1 - 2 * a[0] * a[0] - 2 * a[1] * a[1]));
            first = 2;
        } else {
            fac = std::sqrt((sum - 2 * m[0] * m[0]) / (1 - 2 * a[0] * a[0]));
        }
        for (int i = first; i < half; ++i) a[static_cast<size_t>(i)] = -m[static_cast<size_t>(i)] / fac;
    }
    double s = 0;
    for (int i = 0; i < half; ++i) s += a[static_cast<size_t>(i)] * (x[static_cast<size_t>(n - 1 - i)] - x[static_cast<size_t>(i)]);
    const double W = std::min(1.0, s * s / ss);
    double p;
    if (n == 3) {
        p = clampP(6 / kPi * (std::asin(std::sqrt(W)) - std::asin(std::sqrt(0.75))));
    } else {
        const double N = n, l = std::log(N);
        double y = std::log(1 - W), mu, sd;
        if (n <= 11) {
            const double g = -2.273 + 0.459 * N;
            if (y >= g) return {W, 0, 0, 0};
            y = -std::log(g - y);
            mu = poly({0.544, -0.39978, 0.025054, -6.714e-4}, N);
            sd = std::exp(poly({1.3822, -0.77857, 0.062767, -0.0020322}, N));
        } else {
            mu = poly({-1.5861, -0.31082, -0.083751, 0.0038915}, l);
            sd = std::exp(poly({-0.4803, -0.082676, 0.0030302}, l));
        }
        p = 0.5 * std::erfc((y - mu) / sd / std::sqrt(2.0));
    }
    return {W, 0, 0, p};
}

Test andersonDarling(const std::vector<double>& raw) {
    std::vector<double> x = kept(raw);
    const size_t n = x.size();
    if (n < 8) return {kNaN, 0, 0, kNaN};  // the probability is not known below
    std::sort(x.begin(), x.end());
    const double m = mean(x), sd = std::sqrt(variance(x)), N = static_cast<double>(n);
    if (!(sd > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    double s = 0;
    for (size_t i = 0; i < n; ++i) {
        const double lo = 0.5 * std::erfc(-(x[i] - m) / sd / std::sqrt(2.0)), hi = 0.5 * std::erfc((x[n - 1 - i] - m) / sd / std::sqrt(2.0));
        s += (2 * static_cast<double>(i) + 1) * (std::log(std::max(lo, 1e-300)) + std::log(std::max(hi, 1e-300)));
    }
    const double A = -N - s / N, z = A * (1 + 0.75 / N + 2.25 / (N * N));
    const double p = z >= 0.6    ? std::exp(1.2937 - 5.709 * z + 0.0186 * z * z)
                     : z >= 0.34 ? std::exp(0.9177 - 4.279 * z - 1.38 * z * z)
                     : z >= 0.2  ? 1 - std::exp(-8.318 + 42.796 * z - 59.938 * z * z)
                                 : 1 - std::exp(-13.436 + 101.14 * z - 223.73 * z * z);
    return {A, 0, 0, z > 13 ? 0 : clampP(p)};  // beyond, the formula turns up again
}

QQ qqNormal(const std::vector<double>& raw) {
    QQ q;
    q.value = kept(raw);
    const double n = static_cast<double>(q.value.size());
    if (n < 3) throw std::invalid_argument(loc("Servono almeno tre valori."));
    std::sort(q.value.begin(), q.value.end());
    q.mean = mean(q.value);
    q.sd = std::sqrt(variance(q.value));
    for (size_t i = 0; i < q.value.size(); ++i) q.expected.push_back(normalQuantile((static_cast<double>(i) + 1 - 0.375) / (n + 0.25)));
    return q;
}

// ---------------------------------------------------- principal components

Pca pca(const Mat& data, bool standard, int components) {
    const int n = data.rows, m = data.cols;
    if (n < 3 || m < 2) throw std::invalid_argument(loc("Servono almeno tre righe complete e due colonne."));
    Pca r;
    Mat X = data;
    double total = 0;
    for (int j = 0; j < m; ++j) {
        double c = 0, s = 0;
        for (int i = 0; i < n; ++i) c += data(i, j) / n;
        for (int i = 0; i < n; ++i) s += (data(i, j) - c) * (data(i, j) - c);
        s = std::sqrt(s / (n - 1));
        if (standard && !(s > 1e-14 * std::fabs(c))) throw std::invalid_argument(loc("Una colonna è costante: toglila, o non dividere per la deviazione standard."));
        r.mean.push_back(c);
        r.scale.push_back(standard ? s : 1);
        for (int i = 0; i < n; ++i) {
            X(i, j) = (data(i, j) - c) / r.scale.back();
            total += X(i, j) * X(i, j) / (n - 1);
        }
    }
    if (!(total > 0)) throw std::invalid_argument(loc("I valori sono tutti uguali."));
    // from the products of the shorter side with itself: the rows may be many
    const bool wide = m > n;
    const int side = std::min(n, m), along = std::max(n, m);
    Mat P(side, side);
    std::vector<double> line(static_cast<size_t>(side));
    for (int i = 0; i < along; ++i) {
        for (int a = 0; a < side; ++a) line[static_cast<size_t>(a)] = wide ? X(a, i) : X(i, a);
        for (int a = 0; a < side; ++a) {
            double* row = &P(a, 0);
            const double v = line[static_cast<size_t>(a)], *with = line.data();
            for (int b = 0; b <= a; ++b) row[b] += v * with[b];
        }
    }
    std::vector<double> square;
    symmetricEigen(P, square);  // ascending; the vectors are the columns of P
    int most = 0;  // those that are only rounding say nothing
    while (most < std::min(n - 1, m) && square[static_cast<size_t>(side - 1 - most)] > 1e-13 * square.back()) ++most;
    double sum = 0;
    int enough = 0;
    for (int c = 0; c < most; ++c) {
        r.eigenvalue.push_back(square[static_cast<size_t>(side - 1 - c)] / (n - 1));
        r.share.push_back(r.eigenvalue.back() / total);
        if (sum < 0.95 || c < 2) enough = c + 1;
        sum += r.share.back();
    }
    const int k = components > 0 ? std::min(components, most) : components < 0 ? enough : most;
    r.scores = Mat(n, k);
    r.loadings = Mat(m, k);
    for (int c = 0; c < k; ++c) {
        const double s = std::sqrt(square[static_cast<size_t>(side - 1 - c)]);
        std::vector<double> unit(static_cast<size_t>(side)), other(static_cast<size_t>(along), 0.0);
        for (int a = 0; a < side; ++a) unit[static_cast<size_t>(a)] = P(a, side - 1 - c);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < m; ++j) other[static_cast<size_t>(wide ? j : i)] += X(i, j) * unit[static_cast<size_t>(wide ? i : j)] / s;
        const std::vector<double>&left = wide ? unit : other, &right = wide ? other : unit;
        int big = 0;
        for (int j = 0; j < m; ++j)
            if (std::fabs(right[static_cast<size_t>(j)]) > std::fabs(right[static_cast<size_t>(big)]) * (1 + 1e-9)) big = j;
        const double sign = right[static_cast<size_t>(big)] < 0 ? -1 : 1;
        for (int j = 0; j < m; ++j) r.loadings(j, c) = sign * right[static_cast<size_t>(j)];
        for (int i = 0; i < n; ++i) r.scores(i, c) = sign * s * left[static_cast<size_t>(i)];
    }
    return r;
}

}  // namespace sing::stats
