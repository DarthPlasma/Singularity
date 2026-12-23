// Voltammetric peak integration window: scan selection, background scan,
// baseline anchors clicked on the graph, area/charge/peak metrics, results
// logged into a worksheet.
#pragma once

#include <QWidget>
#include <vector>

#include "volt/volt.h"

#include "app/AnalysisView.h"

class MainWindow;
class Project;
class PlotWidget;
class QComboBox;
class QLineEdit;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QCheckBox;
struct GraphSpec;

class VoltWindow : public QWidget, public AnalysisView {
    Q_OBJECT
public:
    VoltWindow(MainWindow* mw, quint64 sheetId = 0, QWidget* parent = nullptr);
    QString debugState() const;  // for Segnala: choices and last result, plain text
    ~VoltWindow() override;
    QJsonObject state() override;
    void restore(const QJsonObject& s) override;
    bool run(const std::function<bool(int, int)>& progress, QString* err) override;
    QVector<AnalysisResult> results() const override;
    QVector<QPair<QString, Picture*>> pictures() const override;
    void setSource(quint64 sheetId, int xCol = -1, int yCol = -1);
    void addAnchor(double x, double y);
    void setAnchorsX(const std::vector<double>& xs);
    void compute();

private:
    MainWindow* mw_;
    Project* project_;
    QComboBox *sheet_, *xCol_, *yCol_, *work_, *background_;
    QLineEdit *xUnit_, *yUnit_, *rateUnit_;
    QDoubleSpinBox* rate_;
    QRadioButton *linear_, *spline_;
    QPushButton* pick_;
    QCheckBox *showHeight_, *showFwhm_, *showAll_;
    QLabel *scanInfo_, *anchorInfo_, *result_;
    PlotWidget* plot_;
    GraphSpec* graph_;

    std::vector<double> x_, y_, xw_, yw_;
    std::vector<sing::volt::Scan> scans_;
    std::vector<double> ax_, ay_;
    bool haveResult_ = false;
    sing::volt::IntegrationResult res_;
    bool loading_ = false;
    quint64 logSheet_ = 0;
    int logCount_ = 0;

    void fillSheets();
    void fillColumns();
    void loadData();
    void applyScan();
    void redraw();
    bool factors(double& kx, double& ky, double& rate, QString* err);
    void logResult();
    bool calculate(QString* err);
};
