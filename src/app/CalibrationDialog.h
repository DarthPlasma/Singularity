// The calibrations of the project: for each compound its retention time and
// its line, with the units. They can be saved to a file for other projects.
#pragma once

#include <QDialog>
#include <vector>

#include "app/Project.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;
class QPushButton;

class CalibrationDialog : public QDialog {
    Q_OBJECT
public:
    // selected: the calibration shown first; none in the project: a new one.
    CalibrationDialog(Project* p, quint64 selected, QWidget* parent = nullptr);
    quint64 selected() const;
    void setCell(int row, int column, const QString& text);  // for the demo
    void accept() override;

    enum Column { Name, Time, Window, Slope, SlopeErr, Intercept, InterceptErr, SignalUnit, ConcUnit, Min, Max, MolarMass, Line, Standards, Columns };
    void editLine(int row);  // its standards, in a window

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    Project* project_;
    std::vector<CalibrationSpec> list_;
    int current_ = -1;
    bool loading_ = false;
    QComboBox *which_, *signal_, *form_;
    QLineEdit* timeUnit_;
    QTableWidget* table_;
    QLabel* formula_;
    std::vector<QPushButton*> needOne_;

    void fillList();
    void showCalibration(int index);
    void store();  // the table into list_[current_]
    sing::chrom::Compound compoundAt(int row, QString* err) const;
    bool emptyRow(int row) const;
    void addRows(int n);
    void refreshLines();
    void paste();
    void setStandards(int row, const sing::chrom::Compound& k);
    void writeLine(int row, const sing::chrom::Compound& k);
    QString freeName(const QString& base) const;
};
