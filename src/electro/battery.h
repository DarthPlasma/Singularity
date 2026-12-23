// Galvanostatic cycling of a cell: capacities, efficiencies and energies of
// each cycle, and the incremental capacity dQ/dV. SI units: s, A, V, C, J.
#pragma once

#include <limits>
#include <vector>

namespace sing::battery {

struct Options {
    double rest = 0;              // |i| below this is a rest; 0: 0.5 % of the largest
    bool chargePositive = true;   // the sign of a charging current
    int reference = 1;            // the cycle whose discharge capacity is 100 % of retention
    bool halfCell = false;        // an anode against lithium: it gives back its charge on charging, efficiency Qc/Qd
};

// A charge or a discharge. Its points may have rests between them; the charge
// is counted only while the current flows.
struct Half {
    bool charge = true;
    int cycle = 0;
    std::vector<double> q, v;  // charge from its start (C), potential
    std::vector<size_t> row;   // of the data
    double energy = 0, time = 0;
    double capacity() const { return q.empty() ? 0 : q.back(); }
    double meanV() const { return capacity() > 0 ? energy / capacity() : std::numeric_limits<double>::quiet_NaN(); }
};

struct Cycle {
    int number = 0;
    double qCharge = 0, qDischarge = 0;  // NaN: there is none
    double eCharge = 0, eDischarge = 0;
    double coulombic = 0, energetic = 0;  // fractions
    double vCharge = 0, vDischarge = 0;   // means, energy over charge
    double retention = 0;
};

struct Result {
    std::vector<Half> halves;
    std::vector<Cycle> cycles;
    double rest = 0;  // the threshold used
};

// v may be empty (no energies); cycle may be empty: then a cycle starts every
// time the current goes back to the direction of the first half.
// Throws std::invalid_argument with an Italian message.
Result analyse(const std::vector<double>& t, const std::vector<double>& i, const std::vector<double>& v, const std::vector<double>& cycle,
               const Options& o = {});

// |dQ|/|dV| of a half cycle on potentials step apart: the charge that passes
// between two of them over their distance, so that plateaus and noise do not
// divide by zero and the area is the capacity. smooth: points of a moving average.
struct Differential {
    std::vector<double> v, dqdv;
};
Differential differential(const Half& h, double step, int smooth = 1);

}  // namespace sing::battery
