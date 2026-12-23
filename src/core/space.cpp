#include "core/space.h"

#include <limits>

namespace sing {

namespace {
constexpr double kDegree = 0.017453292519943295;
constexpr float kNothing = -std::numeric_limits<float>::infinity();
}  // namespace

P3 Camera::turned(const P3& v) const {
    const double a = azimuth * kDegree, e = elevation * kDegree;
    const double x = v.x * std::cos(a) - v.y * std::sin(a), away = v.x * std::sin(a) + v.y * std::cos(a);
    return {x, -(v.z * std::cos(e) + away * std::sin(e)), v.z * std::sin(e) - away * std::cos(e)};
}

P3 Camera::project(const P3& u) const {
    const P3 t = turned({(u.x - 0.5) * size.x, (u.y - 0.5) * size.y, (u.z - 0.5) * size.z});
    return {cx + t.x * scale, cy + t.y * scale, t.z * scale};
}

P3 Camera::unproject(double px, double py, double nearness) const {
    const double a = azimuth * kDegree, e = elevation * kDegree;
    const double x = (px - cx) / scale, up = -(py - cy) / scale, n = nearness / scale;
    const double z = up * std::cos(e) + n * std::sin(e), away = up * std::sin(e) - n * std::cos(e);
    return {(x * std::cos(a) + away * std::sin(a)) / size.x + 0.5, (away * std::cos(a) - x * std::sin(a)) / size.y + 0.5, z / size.z + 0.5};
}

double Camera::halfHeight() const {
    const double e = elevation * kDegree;
    return size.z / 2 * std::cos(e) + halfWidth() * std::fabs(std::sin(e));
}

bool clipToBox(P3& a, P3& b) {
    double from = 0, to = 1;
    const P3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const double starts[3] = {a.x, a.y, a.z}, steps[3] = {d.x, d.y, d.z};
    for (int k = 0; k < 3; ++k) {
        const double p = starts[k], q = steps[k];
        if (!std::isfinite(p) || !std::isfinite(q)) return false;
        if (std::fabs(q) < 1e-15) {
            if (p < -1e-9 || p > 1 + 1e-9) return false;
            continue;
        }
        const double u = -p / q, v = (1 - p) / q;
        from = std::max(from, std::min(u, v));
        to = std::min(to, std::max(u, v));
    }
    if (from > to) return false;
    const P3 s = a;
    a = {s.x + d.x * from, s.y + d.y * from, s.z + d.z * from};
    b = {s.x + d.x * to, s.y + d.y * to, s.z + d.z * to};
    return true;
}

DepthPicture::DepthPicture(double left, double top, double width, double height, double density)
    : left_(left), top_(top), k_(density), w_(std::max(1, static_cast<int>(std::ceil(width * density)))), h_(std::max(1, static_cast<int>(std::ceil(height * density)))) {
    depth_.assign(static_cast<size_t>(w_) * static_cast<size_t>(h_), kNothing);
    rgb_.assign(depth_.size(), 0);
}

bool DepthPicture::visible(const P3& at, double slack) const {
    if (!drawn_) return true;
    const int x = static_cast<int>(std::floor((at.x - left_) * k_)), y = static_cast<int>(std::floor((at.y - top_) * k_));
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return true;
    // the farthest of the points around: a steep surface changes much in one of them
    float around = std::numeric_limits<float>::infinity();
    for (int j = std::max(0, y - 1); j <= std::min(h_ - 1, y + 1); ++j)
        for (int i = std::max(0, x - 1); i <= std::min(w_ - 1, x + 1); ++i) around = std::min(around, depth_[static_cast<size_t>(j) * static_cast<size_t>(w_) + static_cast<size_t>(i)]);
    return at.z + slack >= around;
}

bool DepthPicture::nearness(double px, double py, double& z) const {
    const int x = static_cast<int>(std::floor((px - left_) * k_)), y = static_cast<int>(std::floor((py - top_) * k_));
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return false;
    const float d = depth_[static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x)];
    z = d;
    return d != kNothing;
}

}  // namespace sing
