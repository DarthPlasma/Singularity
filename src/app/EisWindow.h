// Impedance analysis window (IMPeDANCE): data from worksheet columns,
// graphic circuit editor, parameter table, CNLS fit, Lin-KK test, plots.
#pragma once

#include <QWidget>
#include <complex>
#include <memory>
#include <vector>

#include "eis/eisfit.h"

#include "app/AnalysisView.h"

class MainWindow;
class Project;
class PlotWidget;
class CircuitEditor;
class QComboBox;
class QLineEdit;
class QTableWidget;
class QSpinBox;
class QDoubleSpinBox;
class QLabel;
class QTabWidget;
struct GraphSpec;

class EisWindow : public QWidget, public AnalysisView {
    Q_OBJECT
public:
    EisWindow(MainWindow* mw, quint64 sheetId = 0, QWidget* parent = nullptr);
    QString debugState() const;  // for Segnala: choices and last result, plain text
    ~EisWindow() override;
    QJsonObject state() override;
    void restore(const QJsonObject& s) override;
    bool run(const std::function<bool(int, int)>& progress, QString* err) override;
    QVector<AnalysisResult> results() const override;
    QVector<QPair<QString, Picture*>> pictures() const override;

    void setSource(quint64 sheetId, int fCol = -1, int reCol = -1, int imCol = -1);
    void setCircuitText(const QString& t);
    void runFit();
    void runKK();
    void simulate();
    void guess();
    void exportToSheet();
    void showTab(int i);

private:
    MainWindow* mw_;
    Project* project_;
    QComboBox *sheet_, *fCol_, *reCol_, *imCol_, *sign_, *preset_, *weight_, *target_;
    QLineEdit* circuitText_;
    QLineEdit *simFrom_, *simTo_;  // frequency range (Hz) of a simulation without data
    CircuitEditor* editor_;
    QTableWidget* params_;
    QSpinBox* starts_;
    QDoubleSpinBox* spread_;
    QLabel *dataInfo_, *result_;
    QTabWidget* tabs_;
    PlotWidget *nyq_, *bode_, *res_, *kkPlot_;
    GraphSpec *gNyq_, *gBode_, *gRes_, *gKK_;

    std::vector<double> f_;
    std::vector<std::complex<double>> z_;
    std::unique_ptr<sing::eis::Circuit> circuit_;
    bool simulated_ = false;  // Simula pressed: draw the model even without data
    bool haveFit_ = false;
    sing::eis::FitResult fit_;
    bool haveKK_ = false;
    sing::eis::KKResult kk_;
    bool loading_ = false;

    QString dataKey() const;  // tells whether the data are those of a saved fit
    void fillSheets();
    void fillColumns();
    bool loadData(QString* err = nullptr);
    void parseCircuit(const QString& text);
    void fillParams();
    void readParams();
    void redraw();
    bool simRange(double& lo, double& hi) const;
    std::vector<double> simFrequencies(int perDecade) const;  // empty if the range is not valid
};
