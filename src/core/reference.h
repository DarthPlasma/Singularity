// Reference electrodes of a column of potentials: what the values were measured
// against, and what they are written against now.
#pragma once

#include <string>
#include <vector>

#include "core/quad.h"

namespace sing {

struct Electrode {
    std::string id;    // "SHE", "RHE", ..., "custom"
    std::string name;  // as written after "vs"
    double e0 = 0;     // V against SHE; for RHE and DHE at pH 0

    bool followsPh() const { return id == "RHE" || id == "DHE"; }
    // V against SHE. The other electrodes keep the value given: they are not
    // corrected for the temperature.
    Quad potential(double pH, double kelvin) const;
};

const std::vector<Electrode>& electrodes();  // the known ones, at 25 °C
double nernstSlope(double kelvin);           // V per unit of pH: RT ln10 / F

// Kept by the column. The original values never change with a conversion, so
// going round many electrodes adds no error.
struct ReferenceState {
    Electrode measured, shown;
    double pH = 0;
    double kelvin = 298.15;
    std::vector<Quad> original;  // against measured, in the unit of the column
    double factor = 1;           // of that unit

    Quad shift() const { return measured.potential(pH, kelvin) - shown.potential(pH, kelvin); }  // V, to be added
};

}  // namespace sing
