#include "electro/methods.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "core/i18n.h"
#include "electro/kinetics.h"
#include "volt/volt.h"

namespace sing::echem {

namespace {
const double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;
constexpr double kE0 = 8.8541878128e-12, kQe = 1.602176634e-19, kKb = 1.380649e-23;

Curve finite(const Curve& c) {
    Curve o;
    o.value = c.value;
    for (size_t k = 0; k < std::min(c.E.size(), c.i.size()); ++k)
        if (std::isfinite(c.E[k]) && std::isfinite(c.i[k])) o.E.push_back(c.E[k]), o.i.push_back(c.i[k]);
    return o;
}
}  // namespace

double currentAt(const Curve& c0, double E, int direction) {
    const Curve c = finite(c0);
    double out = NaN;
    for (const volt::Scan& s : volt::detectScans(c.E)) {
        if (direction != 0 && s.up != (direction > 0)) continue;
        for (int k = std::max(s.start, 1); k <= s.end; ++k) {
            const size_t b = static_cast<size_t>(k), a = b - 1;
            const double d = c.E[b] - c.E[a];
            if ((c.E[a] - E) * (c.E[b] - E) > 0) continue;
            out = d == 0 ? c.i[b] : c.i[a] + (c.i[b] - c.i[a]) * (E - c.E[a]) / d;
            break;
        }
    }
    return out;
}

std::vector<KouteckyPoint> koutecky(const std::vector<Curve>& curves, const std::vector<double>& potentials, const Electrolyte& e) {
    if (!(e.D > 0 && e.nu > 0 && e.C > 0)) throw std::invalid_argument(loc("Diffusione, viscosità e concentrazione devono essere maggiori di zero."));
    if (curves.size() < 3) throw std::invalid_argument(loc("Servono almeno tre velocità di rotazione."));
    std::vector<KouteckyPoint> out;
    for (double E : potentials) {
        KouteckyPoint p;
        p.E = E;
        double sign = 0;
        for (const Curve& c : curves) {
            const double j = currentAt(c, E);
            if (!(c.value > 0) || !std::isfinite(j) || j == 0) continue;
            if (sign == 0) sign = j > 0 ? 1 : -1;
            if (j * sign <= 0) continue;  // near zero: noise
            p.x.push_back(1 / std::sqrt(2 * kPi * c.value / 60));
            p.y.push_back(1 / std::fabs(j));
        }
        if (p.x.size() >= 3) {
            try {
                p.line = stats::linearRegression(p.x, p.y);
                p.ok = p.line.slope > 0;
            } catch (const std::invalid_argument&) {
            }
        }
        if (p.ok) {
            const double perElectron = 0.62 * kin::kF * std::pow(e.D, 2.0 / 3) * std::pow(e.nu, -1.0 / 6) * e.C;
            p.B = 1 / p.line.slope;
            p.n = p.B / perElectron;
            p.seN = p.n * p.line.seSlope / p.line.slope;
            // through zero or below: the current is limited by transport alone
            p.jk = p.line.intercept > 0 ? sign / p.line.intercept : NaN;
            p.seJk = p.line.intercept > 0 ? p.line.seIntercept / (p.line.intercept * p.line.intercept) : NaN;
        }
        out.push_back(p);
    }
    return out;
}

MottSchottky mottSchottky(const std::vector<double>& E, const std::vector<double>& c2inv, double lo, double hi, double epsilon, double kelvin) {
    std::vector<double> x, y;
    for (size_t k = 0; k < std::min(E.size(), c2inv.size()); ++k)
        if (std::isfinite(E[k]) && std::isfinite(c2inv[k]) && (lo == hi || (E[k] >= lo && E[k] <= hi))) x.push_back(E[k]), y.push_back(c2inv[k]);
    if (x.size() < 3) throw std::invalid_argument(loc("Servono almeno tre punti nell'intervallo di potenziale scelto."));
    if (!(epsilon > 0 && kelvin > 0)) throw std::invalid_argument(loc("Costante dielettrica e temperatura devono essere maggiori di zero."));
    MottSchottky m;
    m.line = stats::linearRegression(x, y);
    if (m.line.slope == 0) throw std::invalid_argument(loc("La retta è orizzontale: non è un andamento di Mott-Schottky."));
    m.nType = m.line.slope > 0;
    m.carriers = 2 / (epsilon * kE0 * kQe * std::fabs(m.line.slope));
    m.seCarriers = m.carriers * m.line.seSlope / std::fabs(m.line.slope);
    const double cross = -m.line.intercept / m.line.slope, kTe = kKb * kelvin / kQe;
    m.flatBand = m.nType ? cross - kTe : cross + kTe;
    // of the crossing: slope and intercept vary together, so from the mean of x
    double ym = 0;
    for (double v : y) ym += v / y.size();
    const double b = std::fabs(m.line.slope);
    m.seFlatBand = std::sqrt(m.line.sigma * m.line.sigma / x.size() / (b * b) + std::pow(ym * m.line.seSlope / (b * b), 2));
    return m;
}

DoubleLayer doubleLayer(const std::vector<Curve>& curves, double E) {
    DoubleLayer d;
    for (const Curve& c : curves) {
        const double up = currentAt(c, E, 1), down = currentAt(c, E, -1);
        if (!(c.value > 0) || !std::isfinite(up) || !std::isfinite(down)) continue;
        d.rate.push_back(c.value);
        d.half.push_back(std::fabs(up - down) / 2);
    }
    if (d.rate.size() < 3) throw std::invalid_argument(loc("Servono almeno tre velocità di scansione con andata e ritorno che passano per il potenziale scelto."));
    d.line = stats::linearRegression(d.rate, d.half);
    return d;
}

Peak findPeak(const Curve& c0, bool anodic, const PeakOptions& o) {
    const Curve c = finite(c0);
    Peak p;
    const auto scans = volt::detectScans(c.E);
    auto span = [&](const volt::Scan& s) { return std::fabs(c.E[static_cast<size_t>(s.end)] - c.E[static_cast<size_t>(s.start)]); };
    auto covers = [&](const volt::Scan& s) {
        const double a = c.E[static_cast<size_t>(s.start)], b = c.E[static_cast<size_t>(s.end)];
        return o.lo == o.hi || (std::min(a, b) <= o.lo + 1e-3 && std::max(a, b) >= o.hi - 1e-3);
    };
    double longest = 0;
    for (const auto& s : scans)
        if (s.up == anodic && covers(s)) longest = std::max(longest, span(s));
    const volt::Scan* scan = nullptr;
    for (const auto& s : scans)
        if (s.up == anodic && covers(s) && span(s) >= 0.98 * longest) scan = &s;
    if (!scan) {
        p.why = loc("manca la scansione");
        return p;
    }
    double a = 0, b = 0;  // baseline a + b E
    if (o.baseLo != o.baseHi) {
        std::vector<double> x, y;
        for (int k = scan->start; k <= scan->end; ++k) {
            const double e = c.E[static_cast<size_t>(k)];
            if (e >= std::min(o.baseLo, o.baseHi) && e <= std::max(o.baseLo, o.baseHi)) x.push_back(e), y.push_back(c.i[static_cast<size_t>(k)]);
        }
        if (x.size() < 3) {
            p.why = loc("la linea di base ha meno di tre punti");
            return p;
        }
        const auto f = stats::linearRegression(x, y);
        a = f.intercept;
        b = f.slope;
    }
    const double sign = anodic ? 1 : -1;
    int best = -1, first = -1, last = -1;
    for (int k = scan->start; k <= scan->end; ++k) {
        const size_t j = static_cast<size_t>(k);
        if (o.lo != o.hi && (c.E[j] < o.lo || c.E[j] > o.hi)) continue;
        if (first < 0) first = k;
        last = k;
        const double h = c.i[j] - (a + b * c.E[j]);
        if (best < 0 || sign * h > sign * p.height) best = k, p.height = h, p.E = c.E[j], p.i = c.i[j];
    }
    // the largest value at an end is a current that goes on growing
    if (best < 0 || best <= first + 1 || best >= last - 1 || sign * p.height <= 0) {
        p.why = loc("nessun massimo dentro la scansione");
        return p;
    }
    p.ok = true;
    return p;
}

Randles randles(const std::vector<double>& rate, const std::vector<double>& height, double n, double area, double conc, double kelvin, bool reversible, double alpha) {
    if (!(n > 0 && area > 0 && conc > 0 && kelvin > 0)) throw std::invalid_argument(loc("Elettroni, area, concentrazione e temperatura devono essere maggiori di zero."));
    std::vector<double> x, y, lx, ly;
    for (size_t k = 0; k < std::min(rate.size(), height.size()); ++k)
        if (rate[k] > 0 && std::isfinite(height[k]) && height[k] != 0) {
            x.push_back(std::sqrt(rate[k]));
            y.push_back(std::fabs(height[k]));
            lx.push_back(std::log10(rate[k]));
            ly.push_back(std::log10(std::fabs(height[k])));
        }
    if (x.size() < 3) throw std::invalid_argument(loc("Servono almeno tre velocità di scansione con un picco."));
    Randles r;
    r.line = stats::linearRegression(x, y);
    r.exponent = stats::linearRegression(lx, ly).slope;
    const double k = (reversible ? 0.4463 : 0.4958 * std::sqrt(alpha)) * n * kin::kF * area * conc * std::sqrt(n * kin::kF / (kin::kR * kelvin));
    r.D = std::pow(r.line.slope / k, 2);
    r.seD = 2 * r.D * r.line.seSlope / std::fabs(r.line.slope);
    return r;
}

}  // namespace sing::echem
