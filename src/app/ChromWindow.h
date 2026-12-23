// Chromatography window: peaks delimited by points clicked on the graph, as in
// voltammetry; compounds recognised by retention time; concentrations from the
// calibration lines, mole fractions on their sum, or volumes of gas injected.
#pragma once

#include <QDialog>
#include <QWidget>
#include <vector>

#include "app/AnalysisView.h"
#include "chrom/chrom.h"

class MainWindow;
class Project;
class PlotWidget;
class QFormLayout;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QTableWidget;
struct GraphSpec;

// The first question of a new analysis: GC or LC, concentrations, fractions or volumes.
class ChromStartDialog : public QDialog {
    Q_OBJECT
public:
    explicit ChromStartDialog(QWidget* parent = nullptr);
    sing::chrom::Technique technique() const;
    sing::chrom::Output output() const;
    void accept() override;

private:
    QRadioButton *gas_, *liquid_, *conc_, *frac_, *vol_;
};

class ChromWindow : public QWidget, public AnalysisView {
    Q_OBJECT
public:
    ChromWindow(MainWindow* mw, quint64 sheetId = 0, QWidget* parent = nullptr);
    ~ChromWindow() override;
    QString debugState() const;
    QJsonObject state() override;
    void restore(const QJsonObject& s) override;
    bool run(const std::function<bool(int, int)>& progress, QString* err) override;
    QVector<AnalysisResult> results() const override;
    QVector<QPair<QString, Picture*>> pictures() const override;
    void setSource(quint64 sheetId, int xCol = -1, int yCol = -1);
    void setMode(sing::chrom::Technique t, sing::chrom::Output o);
    void setInjected(const QString& value, const QString& unit);  // volume injected; empty: unknown
    void setMethod(sing::chrom::Method m);
    void setCalibration(quint64 id);
    void addPoint(double x);  // a click: a point of the baseline or a top
    void addZone(const std::vector<double>& base, const std::vector<double>& tops = {});
    void logResult();

private:
    // A peak of the table: one of those of a zone.
    struct Row {
        size_t zone;
        size_t index;
        sing::chrom::Peak peak;
        sing::chrom::Quantity q;
        double fraction;
    };
    struct ZoneState {
        sing::chrom::Zone zone;
        std::vector<QString> chosen;  // for each peak: "" automatic, "-" none, or a compound
        sing::chrom::ZoneResult result;
        QString error;
    };

    MainWindow* mw_;
    Project* project_;
    QComboBox *technique_, *mode_, *sheet_, *xCol_, *yCol_, *method_, *calibration_;
    QLineEdit *xUnit_, *yUnit_, *injected_, *injectedUnit_, *internalConc_;
    QFormLayout* kindForm_;
    QRadioButton *linear_, *spline_;
    QPushButton *pick_, *pickTops_, *closeZone_;
    QLabel *info_, *points_;
    QTableWidget* table_;
    PlotWidget* plot_;
    GraphSpec* graph_;

    std::vector<double> x_, y_;
    std::vector<double> pending_;  // points of the peak being delimited
    std::vector<ZoneState> zones_;
    std::vector<Row> rows_;
    QString fractionError_;
    bool loading_ = false;
    quint64 logSheet_ = 0;
    int logCount_ = 0;
    bool logVolumes_ = false;  // the columns of that sheet are for volumes

    void fillSheets();
    void fillColumns();
    void fillCalibrations();
    void loadData();
    bool covered(const ZoneState& z) const;  // its points are inside the data
    void computeZone(ZoneState& z);
    void computeAll();
    void refresh();  // compounds, table and graph
    void redraw();
    void fillTable();
    void pickChanged();
    void finishZone();
    void removeSelected();
    QString compoundName(const Row& r) const;
    QString areaUnit() const;
    sing::chrom::Output output() const;
    double injected(QString* err = nullptr) const;  // m^3, NaN when not written
};
