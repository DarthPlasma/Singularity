// Peaks window, for X-ray diffraction, Raman, UV-Vis and any other spectrum:
// baseline, peaks searched or clicked, fit of all of them together. For
// diffraction also the lattice spacings and the size of the crystallites.
#pragma once

#include <QWidget>
#include <vector>

#include "app/AnalysisView.h"
#include "peaks/peaks.h"

class MainWindow;
class Project;
class PlotWidget;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class GraphWindow;
struct GraphSpec;

class PeaksWindow : public QWidget, public AnalysisView {
    Q_OBJECT
public:
    enum Technique { Generic, Diffraction, Raman, UvVis };

    PeaksWindow(MainWindow* mw, quint64 sheetId = 0, QWidget* parent = nullptr);
    ~PeaksWindow() override;
    QString debugState() const;
    QJsonObject state() override;
    void restore(const QJsonObject& s) override;
    bool run(const std::function<bool(int, int)>& progress, QString* err) override;
    QVector<AnalysisResult> results() const override;
    QVector<QPair<QString, Picture*>> pictures() const override;
    void setSource(quint64 sheetId, int xCol = -1, int yCol = -1);
    void setTechnique(Technique t);  // with its usual baseline and shape
    // The peaks found take the place of those there. False: none.
    bool search();
    void addPoint(double x);  // a click: a peak, or a point of the baseline
    void logResult();
    GraphWindow* curves();    // data, baseline, fit and peaks in a sheet with its graph

private:
    // What is read from a peak beside its shape.
    struct Extra {
        sing::peaks::Value d, size;  // angstrom, nm
        double energy = NAN;         // eV
    };

    MainWindow* mw_;
    Project* project_;
    QComboBox *technique_, *radiation_, *lines_, *sheet_, *xCol_, *yCol_, *baseline_, *shape_;
    QLineEdit *lo_, *hi_;
    QDoubleSpinBox *wavelength_, *scherrer_, *instrument_, *stiffness_, *share_;
    QCheckBox *down_, *shared_;
    QPushButton *pickBase_, *pickPeaks_;
    QGroupBox* xrayBox_;
    QFormLayout* baseForm_;
    QLabel *info_, *ratio_;
    QTableWidget* table_;
    PlotWidget* plot_;
    GraphSpec* graph_;

    std::vector<double> x_, y_;
    QString xUnit_, yUnit_, xTitle_, yTitle_;
    std::vector<double> starts_, points_;  // peaks and baseline as clicked
    std::vector<size_t> used_;             // the starts inside the interval
    sing::peaks::Fit fit_;
    std::vector<Extra> extras_;            // as fit_.peaks
    std::vector<double> base_, baseX_;     // to be drawn before there are peaks
    QString error_, warning_;
    bool loading_ = false;
    quint64 logSheet_ = 0;
    int logCount_ = 0, logKind_ = 0;

    Technique technique() const;
    sing::peaks::Options options() const;
    double wavelength() const;             // angstrom
    double toRad(bool* ok = nullptr) const;  // from the unit of x
    QString areaUnit(bool pretty) const;
    void fillSheets();
    void fillColumns();
    void loadData();
    void guessTechnique();
    void choicesShown();
    void compute(const std::function<bool()>& progress = {});
    void refresh();
    void fillTable();
    void selectionChanged();
    void redraw();
    void pickChanged();
    void removeSelected();
};
