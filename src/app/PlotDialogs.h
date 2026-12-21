// Dialogs every graph of the app shares: image export (size, resolution,
// format) and the intervals of the axes.
#pragma once

#include <QDialog>

#include "app/GraphSpec.h"

class PlotWidget;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

class ExportDialog : public QDialog {
    Q_OBJECT
public:
    explicit ExportDialog(PlotWidget* plot, QWidget* parent = nullptr);

    QString suffix() const;  // png, jpg, svg, pdf
    QSizeF size() const;     // in 1/96 inch, the unit the graph is drawn in
    double dpi() const;
    QSize pixels() const;

    // Asks the options, then the file, and writes it.
    static void run(PlotWidget* plot, const QString& name, QWidget* parent);

private:
    PlotWidget* plot_;
    double width_, height_;  // in 1/96 inch, whatever the unit shown
    double ratio_;
    bool loading_ = false;
    QComboBox *format_, *unit_, *dpi_;
    QDoubleSpinBox *w_, *h_;
    QCheckBox* keep_;
    QLabel *info_, *preview_;

    double perUnit() const;  // 1/96 inch in the unit shown
    void showSize();
    void refresh();
};

// The intervals of X, Y and right Y of one layer.
class AxisRangeDialog : public QDialog {
    Q_OBJECT
public:
    AxisRangeDialog(PlotWidget* plot, int layer, QWidget* parent = nullptr);
    void accept() override;

private:
    PlotWidget* plot_;
    int layer_;
    struct Row {
        QCheckBox* automatic = nullptr;
        QLineEdit *from = nullptr, *to = nullptr;
    } rows_[3];
};
