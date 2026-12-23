#include "electro/battery.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

#include "core/i18n.h"
#include "stats/stats.h"

namespace sing::battery {

namespace {
const double NaN = std::numeric_limits<double>::quiet_NaN();
double ratio(double a, double b) { return b > 0 ? a / b : NaN; }
}  // namespace

Result analyse(const std::vector<double>& t, const std::vector<double>& i, const std::vector<double>& v, const std::vector<double>& cycle, const Options& o) {
    const bool haveV = !v.empty(), haveCycle = !cycle.empty();
    std::vector<size_t> rows;
    double top = 0;
    for (size_t k = 0; k < std::min(t.size(), i.size()); ++k) {
        if (!std::isfinite(t[k]) || !std::isfinite(i[k]) || (haveV && (k >= v.size() || !std::isfinite(v[k]))) ||
            (haveCycle && (k >= cycle.size() || !std::isfinite(cycle[k]))))
            continue;
        if (!rows.empty() && t[k] < t[rows.back()])
            throw std::invalid_argument(loc("Il tempo torna indietro: serve il tempo totale della prova, non quello del passo."));
        rows.push_back(k);
        top = std::max(top, std::fabs(i[k]));
    }
    if (rows.size() < 4 || top == 0) throw std::invalid_argument(loc("Servono tempo e corrente di almeno una carica o una scarica."));
    Result r;
    r.rest = o.rest > 0 ? o.rest : 0.005 * top;

    // stretches of the same direction
    std::vector<Half> all;
    size_t last = 0;  // the point before, if the current was flowing
    bool flowing = false;
    for (size_t k : rows) {
        if (std::fabs(i[k]) < r.rest) {
            flowing = false;
            continue;
        }
        const bool charge = (i[k] > 0) == o.chargePositive;
        const int c = haveCycle ? static_cast<int>(std::lround(cycle[k])) : 0;
        if (all.empty() || all.back().charge != charge || all.back().cycle != c) {
            all.emplace_back();
            all.back().charge = charge;
            all.back().cycle = c;
            flowing = false;
        }
        Half& h = all.back();
        double q = h.capacity();
        if (flowing) {
            const double dt = t[k] - t[last], dq = 0.5 * (std::fabs(i[k]) + std::fabs(i[last])) * dt;
            q += dq;
            h.time += dt;
            if (haveV) h.energy += dq * 0.5 * (v[k] + v[last]);
        }
        h.q.push_back(q);
        h.v.push_back(haveV ? v[k] : NaN);
        h.row.push_back(k);
        last = k;
        flowing = true;
    }
    // joins the second to the first
    auto join = [](Half& a, const Half& b) {
        const double q0 = a.capacity();
        for (size_t k = 0; k < b.q.size(); ++k) {
            a.q.push_back(q0 + b.q[k]);
            a.v.push_back(b.v[k]);
            a.row.push_back(b.row[k]);
        }
        a.energy += b.energy;
        a.time += b.time;
    };
    if (haveCycle) {
        // in a cycle all the charges are one, and all the discharges
        std::vector<Half> one;
        for (const Half& h : all) {
            auto same = std::find_if(one.begin(), one.end(), [&](const Half& x) { return x.cycle == h.cycle && x.charge == h.charge; });
            if (same == one.end()) one.push_back(h);
            else join(*same, h);
        }
        all = one;
    } else {
        // spikes at the change of a step are not a half cycle
        double largest = 0;
        for (const Half& h : all) largest = std::max(largest, h.capacity());
        std::vector<Half> one;
        for (const Half& h : all) {
            if (h.capacity() < 0.005 * largest) continue;
            if (!one.empty() && one.back().charge == h.charge) join(one.back(), h);
            else one.push_back(h);
        }
        all = one;
        int n = 0;
        for (Half& h : all) {
            if (h.charge == all.front().charge) ++n;
            h.cycle = n;
        }
    }
    all.erase(std::remove_if(all.begin(), all.end(), [](const Half& h) { return h.capacity() <= 0; }), all.end());
    if (all.empty()) throw std::invalid_argument(loc("Servono tempo e corrente di almeno una carica o una scarica."));
    if (!haveV)
        for (Half& h : all) h.energy = NaN;
    r.halves = all;

    std::map<int, Cycle> cycles;
    for (const Half& h : all) {
        auto [it, fresh] = cycles.try_emplace(h.cycle);
        Cycle& c = it->second;
        if (fresh) {
            c.number = h.cycle;
            c.qCharge = c.qDischarge = c.eCharge = c.eDischarge = c.vCharge = c.vDischarge = NaN;
        }
        (h.charge ? c.qCharge : c.qDischarge) = h.capacity();
        (h.charge ? c.eCharge : c.eDischarge) = h.energy;
        (h.charge ? c.vCharge : c.vDischarge) = h.meanV();
    }
    const auto useful = [&](const Cycle& c) { return o.halfCell ? c.qCharge : c.qDischarge; };
    const auto ref = cycles.find(o.reference);
    const double q0 = useful(ref == cycles.end() ? cycles.begin()->second : ref->second);
    for (auto& entry : cycles) {
        Cycle& c = entry.second;
        c.coulombic = o.halfCell ? ratio(c.qCharge, c.qDischarge) : ratio(c.qDischarge, c.qCharge);
        c.energetic = o.halfCell ? NaN : ratio(c.eDischarge, c.eCharge);
        c.retention = ratio(useful(c), q0);
        r.cycles.push_back(c);
    }
    return r;
}

Differential differential(const Half& h, double step, int smooth) {
    Differential d;
    double lo = HUGE_VAL, hi = -HUGE_VAL;
    for (double v : h.v)
        if (std::isfinite(v)) lo = std::min(lo, v), hi = std::max(hi, v);
    if (!(step > 0) || !(hi > lo) || (hi - lo) / step > 200000) return d;
    const double first = std::floor(lo / step);
    const size_t n = static_cast<size_t>(std::floor(hi / step) - first) + 1;
    std::vector<double> bin(n, 0.0);
    auto at = [&](double v) { return std::clamp(v / step - first, 0.0, static_cast<double>(n)); };
    for (size_t k = 1; k < h.q.size(); ++k) {
        const double dq = h.q[k] - h.q[k - 1];
        if (dq <= 0) continue;
        double a = at(h.v[k - 1]), b = at(h.v[k]);
        if (a > b) std::swap(a, b);
        const size_t ka = std::min(static_cast<size_t>(a), n - 1), kb = std::min(static_cast<size_t>(b), n - 1);
        if (ka == kb) {
            bin[ka] += dq;
            continue;
        }
        for (size_t j = ka; j <= kb; ++j)  // the charge spread evenly between the two potentials
            bin[j] += dq * (std::min(b, static_cast<double>(j + 1)) - std::max(a, static_cast<double>(j))) / (b - a);
    }
    for (size_t j = 0; j < n; ++j) {
        d.v.push_back((first + static_cast<double>(j) + 0.5) * step);
        d.dqdv.push_back(bin[j] / step);
    }
    if (smooth > 1) d.dqdv = stats::movingAverage(d.dqdv, smooth);
    return d;
}

}  // namespace sing::battery
