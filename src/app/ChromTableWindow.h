// Chromatography without the chromatogram: areas (or heights) typed or pasted,
// from programs that export only those; concentrations, volumes and
// percentages from the calibration lines, sample by sample.
#pragma once

#include <QWidget>
#include <vector>

#include "app/AnalysisView.h"
#include "chrom/chrom.h"

class MainWindow;
class Project;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QTableWidget;

class ChromTableWindow : public QWidget, public AnalysisView {
    Q_OBJECT
public:
    explicit ChromTableWindow(MainWindow* mw, QWidget* parent = nullptr);
    QJsonObject state() override;
    void restore(const QJsonObject& s) override;
    QString debugState() const;

    enum Column { Sample, Name, Signal, Time, Conc, Err, Frac, Columns };
    void setCalibration(quint64 id);  // and the result that suits its units
    void setMode(sing::chrom::Technique t, sing::chrom::Output o);
    void setInjected(const QString& value, const QString& unit);
    void setCell(int row, int column, const QString& text);
    void paste(const QString& text, int row, int column);
    void addCompounds();   // a row for each one of the calibration
    quint64 resultsToSheet();  // a new sheet each time; 0: nothing to write

    // A row with a value, and what comes out of it.
    struct Row {
        int row;
        QString sample, compound;  // the name in the calibration, "" none
        double time, signal, fraction;
        sing::chrom::Quantity q;
        QString unit;  // of the concentration
    };
    const std::vector<Row>& rows() const { return rows_; }

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    MainWindow* mw_;
    Project* project_;
    QComboBox *calibration_, *technique_, *mode_;
    QLineEdit *signalUnit_, *timeUnit_, *injected_, *injectedUnit_, *internalConc_;
    QFormLayout* form_;
    QLabel* info_;
    QTableWidget* table_;
    std::vector<Row> rows_;
    bool loading_ = false;

    sing::chrom::Output output() const;
    const sing::chrom::Calibration* calibration() const;
    QString text(int row, int column) const;
    void fillCalibrations();
    void addRows(int n);
    void copy() const;
    void refresh();
};
