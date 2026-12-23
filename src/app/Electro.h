// Electrochemistry on columns of the sheets: cycling of batteries, ohmic drop,
// Koutecký-Levich, Mott-Schottky, double layer, Randles-Ševčík. Each has its
// window (…Asking) and the calculation itself, that throws an Italian message.
#pragma once

#include "app/Results.h"
#include "electro/battery.h"
#include "electro/kinetics.h"
#include "electro/methods.h"

namespace analysis {

struct BatteryChoices {
    quint64 sheet = 0;
    int t = -1, i = -1, v = -1, cycle = -1;  // columns; v and cycle may be missing
    double mass = 0;                         // g of active material, 0: capacities not divided
    sing::battery::Options options;          // rest in the unit of the column
    QString curves;                          // cycles drawn: "1, 2, 5-7, ultimo"
    double step = 5;                         // mV, for dQ/dV; 0: none
    int smooth = 1;
};
Done battery(MainWindow& mw, const BatteryChoices& c);
void batteryAsking(MainWindow& mw);
QVector<int> cycleList(const QString& text, const std::vector<sing::battery::Cycle>& cycles);

struct OhmicChoices {
    quint64 sheet = 0;
    int i = -1;  // the current; its X is the potential
    double ohm = 0, percent = 85;
    double area = 0;  // cm², for a current density
};
Done ohmicDrop(MainWindow& mw, const OhmicChoices& c);
void ohmicDropAsking(MainWindow& mw);

struct KouteckyChoices {
    QVector<CurveRef> curves;  // value: rpm
    std::vector<double> potentials;
    double area = 0;  // cm², for currents
    sing::echem::Electrolyte electrolyte;
};
Done koutecky(MainWindow& mw, const KouteckyChoices& c);
void kouteckyAsking(MainWindow& mw);

struct MottChoices {
    quint64 sheet = 0;
    int e = -1, y = -1;
    bool impedance = false;  // y is Z'', at this frequency
    double hz = 1000;
    double area = 0;  // cm², if y is not per area
    double epsilon = 10, celsius = 25;
    double lo = 0, hi = 0;  // V; equal: all the points
};
Done mottSchottky(MainWindow& mw, const MottChoices& c);
void mottSchottkyAsking(MainWindow& mw);

struct LayerChoices {
    QVector<CurveRef> curves;  // value: mV/s
    double E = 0;              // V
    double specific = 40;      // µF/cm²
    double area = 0;           // cm², geometric; 0: unknown
};
Done doubleLayer(MainWindow& mw, const LayerChoices& c);
void doubleLayerAsking(MainWindow& mw);

struct RandlesChoices {
    QVector<CurveRef> curves;  // value: mV/s
    double n = 1, area = 1;    // cm²
    double conc = 1;           // mmol/L
    double celsius = 25, alpha = 0.5;
    bool reversible = true;
    sing::echem::PeakOptions anodic, cathodic;
};
Done randles(MainWindow& mw, const RandlesChoices& c);
void randlesAsking(MainWindow& mw);

// Polarisation curves, a row of the table for each.
struct TafelChoices {
    double a0 = 50, a1 = 150, c0 = 50, c1 = 150;  // mV from the least current
    int n = 1;
    double celsius = 25;
};
struct ButlerChoices {
    int n = 1;
    double celsius = 25;
    bool fitEeq = true;
    double eEq = 0;     // V, when not from the fit
    double window = 0;  // mV, 0: all the points
    double alphaA = 0.5, alphaC = 0.5;
};
Done seriesTafel(MainWindow& mw, const QVector<CurveRef>& curves, const TafelChoices& c);
void seriesTafelAsking(MainWindow& mw);
Done seriesButler(MainWindow& mw, const QVector<CurveRef>& curves, const ButlerChoices& c);
void seriesButlerAsking(MainWindow& mw);
// Those of the last window, of one curve or of many: the next starts from them.
TafelChoices& lastTafel();
ButlerChoices& lastButler();

}  // namespace analysis
