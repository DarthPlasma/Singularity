// Local maxima and minima of a curve, for the cursors of the graphs.
#pragma once

#include <cstddef>
#include <vector>

namespace sing {

struct Extrema {
    std::vector<size_t> maxima, minima;  // positions in y, increasing
};

// A maximum counts when the curve falls by at least `share` of its whole
// height before rising above it (the same, upside down, for a minimum): noise
// smaller than that is ignored. The highest and the lowest points are always
// there, even at the ends. Values that are not finite are skipped.
Extrema findExtrema(const std::vector<double>& y, double share = 0.03);

}  // namespace sing
