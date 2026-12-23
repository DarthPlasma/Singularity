// A quantity over a plane, for the colour maps: from triplets x, y, z to a
// grid, its value anywhere and its contour lines.
#pragma once

#include <array>
#include <vector>

namespace sing {

struct Field {
    std::vector<double> x, y;  // increasing
    std::vector<double> z;     // x.size() * y.size(), a row for each y; NaN where there is nothing
    bool regular = true;       // the points were on a grid already
    bool empty() const { return x.size() < 2 || y.size() < 2; }
    double cell(size_t ix, size_t iy) const { return z[iy * x.size() + ix]; }
    // Between the four points around; NaN outside or beside a missing one.
    double at(double px, double py) const;
    // Of the nearest point; the cells reach half way to the next ones.
    double nearest(double px, double py) const;
};

// Points on a grid, with holes or not, stay as they are (repeated ones: their
// mean). Scattered ones are joined in triangles, and a grid of `size` steps a
// side is read on these: outside them there is nothing.
Field makeField(const std::vector<double>& x, const std::vector<double>& y, const std::vector<double>& z, int size = 150);

// Where the cells of a coordinate begin and end: one more than its points.
std::vector<double> cellEdges(const std::vector<double>& centres);

// Delaunay: three indices of points for each triangle.
std::vector<std::array<int, 3>> triangulate(const std::vector<double>& x, const std::vector<double>& y);

struct Segment {
    double x0, y0, x1, y1;
};
std::vector<Segment> contour(const Field& f, double level);

// Round values inside lo..hi, about n of them.
std::vector<double> roundLevels(double lo, double hi, int n);

}  // namespace sing
