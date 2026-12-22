#include "core/reference.h"

#include "core/units.h"

namespace sing {

double nernstSlope(double kelvin) { return 8.314462618 * kelvin * 2.302585092994045684 / 96485.33212; }

Quad Electrode::potential(double pH, double kelvin) const {
    const Quad e = quadFactor(e0);
    return followsPh() ? e - Quad(nernstSlope(kelvin) * pH) : e;
}

const std::vector<Electrode>& electrodes() {
    static const std::vector<Electrode> list = {
        {"SHE", "SHE", 0},
        {"RHE", "RHE", 0},
        {"DHE", "DHE", 0},
        {"AgAgClSat", "Ag/AgCl (sat. KCl)", 0.197},
        {"AgAgCl3M", "Ag/AgCl (3 M KCl)", 0.210},
        {"SCE", "SCE", 0.241},
        {"HgHgO", "Hg/HgO (1 M NaOH)", 0.140},
        {"MSE", "Hg/Hg₂SO₄ (sat. K₂SO₄)", 0.640},
    };
    return list;
}

}  // namespace sing
