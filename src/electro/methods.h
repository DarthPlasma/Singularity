// Koutecký-Levich, Mott-Schottky, double layer capacitance and Randles-Ševčík.
// SI units everywhere: V, A, m², m²/s, mol/m³, F, V/s; rotation in rpm.
#pragma once

#include <string>
#include <vector>

#include "stats/stats.h"

namespace sing::echem {

struct Curve {
    std::vector<double> E, i;
    double value = 0;  // rotation (rpm) or scan rate (V/s)
};

// The current of a curve at a potential, on the last sweep that crosses it in
// that direction (0: any). NaN: none does.
double currentAt(const Curve& c, double E, int direction = 0);

// ---- Koutecký-Levich: 1/j = 1/jk + 1/(B √ω), B = 0.62 n F D^(2/3) ν^(-1/6) C
struct Electrolyte {
    double D = 1.9e-9, nu = 1e-6, C = 1.2;  // O2 in 0.1 M KOH, 25 °C
};
struct KouteckyPoint {
    bool ok = false;
    double E = 0;
    double n = 0, seN = 0, jk = 0, seJk = 0, B = 0;  // jk in A/m², B in A/m² s^½
    stats::LinearFit line;                           // of 1/|j| against ω^(-½)
    std::vector<double> x, y;
};
std::vector<KouteckyPoint> koutecky(const std::vector<Curve>& curves, const std::vector<double>& potentials, const Electrolyte& e);

// ---- Mott-Schottky: 1/C² = 2/(ε ε0 e N) (±(E - Efb) - kT/e), C per area
struct MottSchottky {
    bool nType = true;
    double carriers = 0, seCarriers = 0;  // 1/m³
    double flatBand = 0, seFlatBand = 0;  // V
    stats::LinearFit line;
};
// Uses the points with lo <= E <= hi (lo == hi: all).
MottSchottky mottSchottky(const std::vector<double>& E, const std::vector<double>& c2inv, double lo, double hi, double epsilon, double kelvin);

// ---- Double layer: half the distance of the two sweeps against the scan rate
struct DoubleLayer {
    stats::LinearFit line;  // slope: the capacitance
    std::vector<double> rate, half;
};
DoubleLayer doubleLayer(const std::vector<Curve>& curves, double E);

// ---- Peaks against √v
struct PeakOptions {
    double baseLo = 0, baseHi = 0;  // the baseline: a line on the points of the sweep between them; equal: zero
    double lo = 0, hi = 0;          // where the peak is looked for; equal: everywhere
};
struct Peak {
    bool ok = false;
    double E = 0, i = 0, height = 0;  // height: from the baseline, with its sign
    std::string why;
};
Peak findPeak(const Curve& c, bool anodic, const PeakOptions& o);

struct Randles {
    stats::LinearFit line;   // |height| against √v
    double D = 0, seD = 0;
    double exponent = 0;     // of |height| against v: 0.5 diffusion, 1 species on the surface
};
// reversible: 0.4463 n F A C √(nFvD/RT); else 0.4958 n F A C √(α nF v D/RT).
Randles randles(const std::vector<double>& rate, const std::vector<double>& height, double n, double area, double conc, double kelvin,
                bool reversible = true, double alpha = 0.5);

}  // namespace sing::echem
