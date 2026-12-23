// Three dimensions on a flat picture: a box seen from a direction, and a
// picture that knows how near each of its points is, to hide what is behind.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sing {

struct P3 {
    double x = 0, y = 0, z = 0;
};

// The box holds the axes from 0 to 1 along each side; no perspective, so that
// parallel lines stay parallel and lengths can be compared.
struct Camera {
    P3 size{1, 1, 0.7};                      // of the sides
    double azimuth = -35, elevation = 28;    // degrees; 0, 0: X to the right, Z up, Y away
    double scale = 100;                      // of a side of 1, on the picture
    double cx = 0, cy = 0;                   // where the middle of the box is

    // x to the right, y down, z towards who looks (in units of the picture)
    P3 project(const P3& unit) const;
    P3 unproject(double px, double py, double nearness) const;
    // A direction of the box as it is seen, of the same length.
    P3 turned(const P3& v) const;
    double halfWidth() const { return std::hypot(size.x, size.y) / 2; }  // for a scale of 1, whatever the azimuth
    double halfHeight() const;                                          // at this elevation
};

// The part of a segment inside the box, false if none.
bool clipToBox(P3& a, P3& b);

class DepthPicture {
public:
    // The part left, top, width, height of the picture, `density` points a unit.
    DepthPicture() = default;
    DepthPicture(double left, double top, double width, double height, double density);

    struct Vertex {
        P3 at;         // projected
        P3 unit;       // in the box: outside there is nothing
        double value = 0, light = 1;
    };
    // shade(value, light) gives the colour, 0: nothing there
    template <typename Shade>
    void triangle(const Vertex& a, const Vertex& b, const Vertex& c, Shade&& shade) {
        const double ax = (a.at.x - left_) * k_, ay = (a.at.y - top_) * k_, bx = (b.at.x - left_) * k_, by = (b.at.y - top_) * k_;
        const double qx = (c.at.x - left_) * k_, qy = (c.at.y - top_) * k_;
        const double area = (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
        if (!(std::fabs(area) > 1e-9)) return;
        const int x0 = std::max(0, static_cast<int>(std::ceil(std::min({ax, bx, qx}) - 0.5))), x1 = std::min(w_ - 1, static_cast<int>(std::floor(std::max({ax, bx, qx}) - 0.5)));
        const int y0 = std::max(0, static_cast<int>(std::ceil(std::min({ay, by, qy}) - 0.5))), y1 = std::min(h_ - 1, static_cast<int>(std::floor(std::max({ay, by, qy}) - 0.5)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double px = x + 0.5, py = y + 0.5;
                const double u = ((bx - px) * (qy - py) - (by - py) * (qx - px)) / area, v = ((qx - px) * (ay - py) - (qy - py) * (ax - px)) / area, w = 1 - u - v;
                if (u < -1e-9 || v < -1e-9 || w < -1e-9) continue;
                auto mix = [&](double p, double q, double r) { return u * p + v * q + w * r; };
                const float d = static_cast<float>(mix(a.at.z, b.at.z, c.at.z));
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x);
                if (!(d > depth_[i])) continue;
                auto out = [](double t) { return t < -1e-6 || t > 1 + 1e-6; };
                if (out(mix(a.unit.x, b.unit.x, c.unit.x)) || out(mix(a.unit.y, b.unit.y, c.unit.y)) || out(mix(a.unit.z, b.unit.z, c.unit.z))) continue;
                const uint32_t rgb = shade(mix(a.value, b.value, c.value), mix(a.light, b.light, c.light));
                if (!rgb) continue;
                depth_[i] = d;
                rgb_[i] = rgb;
                drawn_ = true;
            }
    }

    // Seen, when it is at least as near as what is drawn there. `slack` is for
    // what lies on a surface: a line of its mesh is not hidden by it.
    bool visible(const P3& at, double slack) const;
    // How near what is drawn there is; false where there is nothing.
    bool nearness(double px, double py, double& z) const;

    bool drawn() const { return drawn_; }
    int width() const { return w_; }
    int height() const { return h_; }
    double density() const { return k_; }
    const std::vector<uint32_t>& colours() const { return rgb_; }

private:
    double left_ = 0, top_ = 0, k_ = 1;
    int w_ = 0, h_ = 0;
    bool drawn_ = false;
    std::vector<float> depth_;
    std::vector<uint32_t> rgb_;  // 0xAARRGGBB, 0 where there is nothing
};

}  // namespace sing
