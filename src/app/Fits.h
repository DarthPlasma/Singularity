// Beyond the single fit: the bands around its curve, many models on the same
// points, one model on many curves.
#pragma once

#include <QMap>

#include "app/Results.h"

class QMenu;

namespace analysis {

// Analisi › Fit › Bande: what is drawn around the curve of a fit.
enum class Bands { None, Confidence, Both };
Bands bands();
double bandLevel();  // 0.95
void bandMenu(QMenu* fit);

// How sure the curve of a fit is: its standard error at each x, the scatter of
// the points and the degrees of freedom.
struct Spread {
    std::function<std::vector<double>(const std::vector<double>&)> se;
    double sigma = 0;
    int dof = 0;
};
// The four edges as columns, on the x of the given column (Y after it).
// Gives the index of the first, -1 if there is nothing to add.
int addBands(sing::Worksheet* w, const std::vector<double>& x, const std::vector<double>& y, const Spread& s, const std::string& unit);
void drawBands(LayerSpec& L, const sing::Worksheet& w, int xCol, int first);

// Models: "lineare", "polinomio 3", the name of a ready one, or a formula with
// its start values: "a*exp(-x/t); a=1, t=10".
struct CompareChoices {
    quint64 sheet = 0;
    int y = -1;
    QStringList models;
};
Done compare(MainWindow& mw, const CompareChoices& c);
void compareAsking(MainWindow& mw);

struct GlobalChoices {
    QVector<CurveRef> curves;  // value: p in the formula
    QString formula;           // or the name of a ready model
    QMap<QString, double> init;
    QStringList shared, fixed;
    bool guess = false;   // of a ready model: start values from each curve
    bool evenly = false;  // curves of different size weigh the same
};
Done globalFit(MainWindow& mw, const GlobalChoices& c);
void globalFitAsking(MainWindow& mw);

}  // namespace analysis
