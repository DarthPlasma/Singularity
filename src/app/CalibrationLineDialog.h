// The calibration line of a compound from its standards: concentration and
// signal of each, the line through them and, if asked, through zero.
#pragma once

#include <QDialog>

#include "app/GraphSpec.h"
#include "chrom/chrom.h"

class PlotWidget;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;
class QTableWidget;

class CalibrationLineDialog : public QDialog {
    Q_OBJECT
public:
    // c: for the kind of line and signal, and the internal standard
    CalibrationLineDialog(const sing::chrom::Calibration& c, const sing::chrom::Compound& k, QWidget* parent = nullptr);
    ~CalibrationLineDialog() override;
    // With its standards and the line through them; no standards: the line is as it was.
    const sing::chrom::Compound& compound() const { return k_; }
    void setCell(int row, int column, const QString& text);  // for the demo
    void accept() override;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    sing::chrom::Calibration c_;
    sing::chrom::Compound k_;
    GraphSpec* graph_;
    PlotWidget* plot_;
    QTableWidget* table_;
    QCheckBox* zero_;
    QComboBox *weight_, *noise_;
    QLineEdit* blank_;
    int inputs_;  // the columns written by the user; the deviation comes after
    QLabel* result_;
    bool loading_ = false;

    void addRows(int n);
    void paste();
    void refresh();
    // The standards written, with the line if there is one; "" or what is wrong.
    QString read(sing::chrom::Compound& k, sing::stats::LinearFit* fit) const;
};
