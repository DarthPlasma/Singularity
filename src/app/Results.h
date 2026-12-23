// What the analyses share: results written in sheets, graphs and the log, and
// the choice of columns and curves.
#pragma once

#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QTreeWidget>
#include <functional>
#include <initializer_list>
#include <limits>
#include <tuple>
#include <vector>

#include "app/AnalysisView.h"
#include "app/Project.h"

class GraphWindow;
class MainWindow;
class QDialogButtonBox;
class QFormLayout;

namespace analysis {

QString num(double v, int p = 5);
sing::Column& addCol(sing::Worksheet* w, sing::ColumnRole role, const QString& name, const std::string& unit, const std::vector<double>& data);
sing::Column& addText(sing::Worksheet* w, const QString& name, const QStringList& t);
void finish(MainWindow& mw, sing::Worksheet* w);  // recalculated and shown
QString table(const QList<QStringList>& rows);
// graph with series bound to columns: X, Y and style of each
GraphWindow* graphOf(MainWindow& mw, sing::Worksheet* w, const QString& title, const QList<std::tuple<int, int, SeriesStyle>>& series, bool logY = false);

// Changes the first layer of a graph just made, then moves its legend to the
// corner with the fewest points under it.
void redrawn(MainWindow& mw, GraphWindow* g, const std::function<void(LayerSpec&)>& change);

// What an analysis leaves: for the log and for who asked for it from outside.
struct Done {
    QVector<quint64> sheets, graphs;
    QVector<AnalysisResult> values;
    QStringList notes;
    Done& add(const QString& name, const QString& unit, double value, double error = std::numeric_limits<double>::quiet_NaN());
};
void report(MainWindow& mw, const QString& title, const Done& d);

// The value in SI; a column without a unit is taken as being in the given one.
double toSI(const sing::Column& c, double v, const char* unit);
bool isA(const sing::Column& c, std::initializer_list<const char*> units);  // the dimensions of one of them

QDoubleSpinBox* number(double lo, double hi, double v, int decimals, const QString& suffix = {});
// OK and Annulla; run may throw: its message is shown and the dialog stays.
QDialogButtonBox* finishForm(QDialog* d, QFormLayout* f, const std::function<void()>& run);
// The numeric columns, data: their index; the first likely one is chosen.
QComboBox* columnBox(const sing::Worksheet& w, const std::function<bool(const sing::Column&)>& likely, bool optional = false);

struct CurveRef {
    quint64 sheet = 0;
    int x = -1, y = -1;
    double value = 0;
    QString name;
};
void points(const Project& p, const CurveRef& r, std::vector<double>& x, std::vector<double>& y);  // without those left out

// Names for the curves: with their sheet where two are the same, the sheet
// alone where all are.
QStringList labelsOf(const Project& p, const QVector<CurveRef>& curves);

// The same analysis on many curves: a row for each. Where it failed the values
// are NaN and why says the reason; why may also be a remark on a good one.
struct Row {
    QString why;
    QVector<AnalysisResult> values;
};
// A sheet with the rows, the log, and the same numbers in d.
sing::Worksheet* rowsTable(MainWindow& mw, const QString& sheet, const QString& title, const QVector<CurveRef>& curves, const std::vector<Row>& rows, Done& d);
// Points and model of many curves, two series for each, in colours that go together.
void colourPairs(LayerSpec& L);

// The curves of the project to be ticked, with a number for each if it has a
// title (scan rate, rotation...), found in the names when it can be.
class CurveTable : public QTreeWidget {
    Q_OBJECT
public:
    CurveTable(MainWindow& mw, const QString& value, const std::function<bool(const sing::Column& x, const sing::Column& y)>& fits = {});
    QVector<CurveRef> curves(bool needValue) const;  // throws if a number is missing

signals:
    void changed();

private:
    Project* p_;
    QVector<CurveRef> refs_;
    void guess();
};

}  // namespace analysis
