#include "core/extrema.h"

#include <algorithm>
#include <cmath>

namespace sing {

Extrema findExtrema(const std::vector<double>& y, double share) {
    Extrema out;
    const size_t none = y.size();
    size_t top = none, bottom = none;  // of the whole curve
    for (size_t i = 0; i < y.size(); ++i) {
        if (!std::isfinite(y[i])) continue;
        if (top == none || y[i] > y[top]) top = i;
        if (bottom == none || y[i] < y[bottom]) bottom = i;
    }
    if (top == none) return out;
    const double step = (y[top] - y[bottom]) * share;
    if (step > 0) {
        size_t hi = none, lo = none;  // since the last one found
        bool up = true, down = true;  // what may come next; both at the start
        for (size_t i = 0; i < y.size(); ++i) {
            if (!std::isfinite(y[i])) continue;
            if (hi == none || y[i] > y[hi]) hi = i;
            if (lo == none || y[i] < y[lo]) lo = i;
            if (up && y[i] <= y[hi] - step) {
                // at the start of the curve it is an end, not a maximum
                if (!down || hi > 0) out.maxima.push_back(hi);
                up = false;
                down = true;
                lo = i;
            } else if (down && y[i] >= y[lo] + step) {
                if (!up || lo > 0) out.minima.push_back(lo);
                down = false;
                up = true;
                hi = i;
            }
        }
    }
    auto add = [](std::vector<size_t>& v, size_t i) {
        const auto at = std::lower_bound(v.begin(), v.end(), i);
        if (at == v.end() || *at != i) v.insert(at, i);
    };
    add(out.maxima, top);
    add(out.minima, bottom);
    return out;
}

}  // namespace sing
