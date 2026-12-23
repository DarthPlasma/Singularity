// Dialogs every graph of the app shares: image export (size, resolution,
// format) and the intervals of the axes.
#pragma once

#include <functional>
#include <QDialog>

#include "app/GraphSpec.h"

class PlotWidget;
class Picture;
class QFormLayout;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class ExportDialog : public QDialog {
    Q_OBJECT
public:
    explicit ExportDialog(Picture* plot, QWidget* parent = nullptr);

    QString suffix() const;  // png, jpg, svg, pdf
    QSizeF size() const;     // in 1/96 inch, the unit the graph is drawn in
    double dpi() const;
    QSize pixels() const;

    // Asks the options, then the file, and writes it.
    static void run(Picture* plot, const QString& name, QWidget* parent);

private:
    Picture* plot_;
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
        QLineEdit *from = nullptr, *to = nullptr, *step = nullptr;
        QLineEdit *cutFrom = nullptr, *cutTo = nullptr;
        QSpinBox* share = nullptr;
    } rows_[3];
};

// The choice of a font: family, size, bold and italic, in the rows of a form.
struct FontRow {
    QComboBox* family = nullptr;
    QDoubleSpinBox* size = nullptr;
    QCheckBox *bold = nullptr, *italic = nullptr;

    // automatic: what the first family of the list, the empty one, is called
    void build(QFormLayout* form, const TextStyle& now, double usual, const QString& automatic, const std::function<void()>& changed);
    TextStyle style() const;  // size 0 when it is the usual one

private:
    double usual_ = 0;
};

// The fonts of an axis: its numbers and, apart, its title. Shown on the graph
// while they are chosen; Annulla puts back what was there.
class AxisStyleDialog : public QDialog {
    Q_OBJECT
public:
    AxisStyleDialog(PlotWidget* plot, int layer, int axis, QWidget* parent = nullptr);  // axis: 0 X, 1 Y, 2 right Y
    void reject() override;

private:
    PlotWidget* plot_;
    int layer_, axis_;
    AxisSpec before_[3];
    QLineEdit* title_;
    QCheckBox* all_;
    FontRow rows_[2];  // numbers, title

    void apply();
};

// The font of the legend, shown on the graph in the same way.
class LegendStyleDialog : public QDialog {
    Q_OBJECT
public:
    LegendStyleDialog(PlotWidget* plot, int layer, QWidget* parent = nullptr);
    void reject() override;

private:
    PlotWidget* plot_;
    int layer_;
    TextStyle before_;
    FontRow row_;

    void preview(const TextStyle& t);
};

// Width and height of a graph in cm, tied together or not.
class GraphSizeDialog : public QDialog {
    Q_OBJECT
public:
    GraphSizeDialog(QSizeF size, bool keepRatio, QWidget* parent = nullptr);  // in 1/96 inch
    QSizeF size() const;
    bool keepRatio() const;

private:
    QDoubleSpinBox *w_, *h_;
    QCheckBox* keep_;
    double ratio_;
    bool loading_ = false;
};

// A text or an arrow, shown on the graph while it is changed. A new one goes
// away with Annulla.
class AnnotationDialog : public QDialog {
    Q_OBJECT
public:
    AnnotationDialog(PlotWidget* plot, int layer, int index, const AnnotationSpec& start, QWidget* parent = nullptr);
    void reject() override;
    void accept() override;

private:
    PlotWidget* plot_;
    int layer_, index_;
    bool new_;
    AnnotationSpec before_, now_;
    QPlainTextEdit* text_;
    QComboBox *arrow_, *where_;
    QDoubleSpinBox* width_;
    QCheckBox* frame_;
    QPushButton* color_;
    FontRow font_;

    void change();
    void show(const AnnotationSpec* a);  // null: none
};

// The part a box shows, and what is drawn with it.
class InsetDialog : public QDialog {
    Q_OBJECT
public:
    InsetDialog(PlotWidget* plot, int layer, int index, QWidget* parent = nullptr);
    void accept() override;

private:
    PlotWidget* plot_;
    int layer_, index_;
    QLineEdit* ends_[4];
    QSpinBox *width_, *height_;
    QCheckBox *region_, *links_, *numbers_;
};

// How a graph in space is looked at, and what it looks like.
class SpaceDialog : public QDialog {
    Q_OBJECT
public:
    SpaceDialog(PlotWidget* plot, int layer, QWidget* parent = nullptr);
    void reject() override;

private:
    PlotWidget* plot_;
    int layer_;
    SpaceSpec before_;
    QDoubleSpinBox *azimuth_, *elevation_, *zoom_, *depth_, *height_;
    QComboBox *colour_, *surface_;
    QSpinBox* lines_;
    QCheckBox *light_, *floor_, *curtain_, *apart_, *walls_;

    void preview(const SpaceSpec& s);
    SpaceSpec chosen() const;
};

class ColorScaleDialog : public QDialog {
    Q_OBJECT
public:
    ColorScaleDialog(PlotWidget* plot, int layer, QWidget* parent = nullptr);
    void reject() override;
    void accept() override;

private:
    PlotWidget* plot_;
    int layer_;
    ColorScaleSpec before_;
    QComboBox* map_;
    QCheckBox *reversed_, *log_, *auto_, *bar_, *smooth_;
    QLineEdit *min_, *max_, *title_;
    QSpinBox* contours_;

    void preview(const ColorScaleSpec& c);
    ColorScaleSpec chosen(QString* why = nullptr) const;
};
