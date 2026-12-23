#include "app/ColorMap.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/Lang.h"

namespace colormap {
namespace {
// evenly spaced; between two of them the colour is in proportion
const std::vector<std::vector<QRgb>>& stops() {
    static const std::vector<std::vector<QRgb>> all = {
        {0x440154, 0x482878, 0x3e4a89, 0x31688e, 0x26828e, 0x1f9e89, 0x35b779, 0x6dcd59, 0xb4de2c, 0xfde725},
        {0x000004, 0x1b0c41, 0x4a0c6b, 0x781c6d, 0xa52c60, 0xcf4446, 0xed6925, 0xfb9b06, 0xf7d13d, 0xfcffa4},
        {0x3b4cc0, 0x8db0fe, 0xdddddd, 0xf49a7b, 0xb40426},
        {0x30123b, 0x4662d7, 0x36aaf9, 0x1ae4b6, 0x72fe5e, 0xc7ef34, 0xfaba39, 0xf66b19, 0xcb2a04, 0x7a0403},
        {0x000000, 0xffffff},
    };
    return all;
}
}  // namespace

QStringList names() { return {"Viridis", "Inferno", tx("Blu – rosso"), tx("Arcobaleno"), tx("Grigi")}; }

QRgb color(int map, double t, bool reversed) {
    const auto& s = stops()[static_cast<size_t>(std::clamp<int>(map, 0, static_cast<int>(stops().size()) - 1))];
    t = std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 0;
    if (reversed) t = 1 - t;
    const double at = t * static_cast<double>(s.size() - 1);
    const size_t k = std::min(static_cast<size_t>(at), s.size() - 2);
    const double u = at - static_cast<double>(k);
    auto mix = [u](int a, int b) { return static_cast<int>(std::lround(a + u * (b - a))); };
    return qRgb(mix(qRed(s[k]), qRed(s[k + 1])), mix(qGreen(s[k]), qGreen(s[k + 1])), mix(qBlue(s[k]), qBlue(s[k + 1])));
}

QVector<QRgb> table(int map, bool reversed, int n) {
    QVector<QRgb> t(n);
    for (int k = 0; k < n; ++k) t[k] = color(map, static_cast<double>(k) / (n - 1), reversed);
    return t;
}

}  // namespace colormap
