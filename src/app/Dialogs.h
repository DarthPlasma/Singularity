// Dialogs: column properties and formula, text import, graph properties,
// function/unit reference.
#pragma once

#include <QDialog>

#include "app/GraphSpec.h"
#include "core/textio.h"
#include "core/worksheet.h"

class QLineEdit;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QSpinBox;
class QTableWidget;
class QCheckBox;
class QDoubleSpinBox;
class QListWidget;
class QTabWidget;
class Project;
class PlotWidget;
class QPushButton;

class ColumnDialog : public QDialog {
    Q_OBJECT
public:
    ColumnDialog(const sing::Worksheet& ws, int col, QWidget* parent, bool focusFormula = false);
    void apply(sing::Worksheet& ws) const;

protected:
    void accept() override;

private:
    const sing::Worksheet& ws_;
    int col_;
    QLineEdit *name_, *longName_, *unit_, *comment_;
    QComboBox *type_, *bits_;
    QLabel* numberInfo_;
    sing::Column::Fit loss_;  // what the chosen format does to the numbers
    size_t values_ = 0;
    bool formatChanged() const;
    void updateNumberInfo();
    QComboBox *role_, *kind_, *funcs_, *cols_, *consts_;
    QPlainTextEdit* formula_;
    QLabel *unitInfo_, *formulaInfo_;
    void updateUnitInfo();
    void updateFormulaInfo();
};

class ImportDialog : public QDialog {
    Q_OBJECT
public:
    explicit ImportDialog(const QString& path, QWidget* parent = nullptr);
    // Chosen columns only, rows restricted to the chosen range, names and
    // units as edited in the preview.
    sing::ImportResult result() const;
    std::vector<sing::ColumnRole> roles() const;  // one per column of result()
    QString path() const { return path_; }

protected:
    void accept() override;

private:
    QString path_, text_;
    sing::ImportResult parsed_;
    QComboBox *delim_, *decimal_;
    QSpinBox *skip_, *from_, *to_;
    QTableWidget* preview_;
    QLabel* info_;
    bool filling_ = false;

    // per parsed column
    struct ColState {
        bool use = true;
        sing::ColumnRole role = sing::ColumnRole::Y;
        QString name, unit;
    };
    std::vector<ColState> cols_;

    void reparse();
    void fillPreview();
    void updateLook();
    void updateInfo();
};

class GraphPropertiesDialog : public QDialog {
    Q_OBJECT
public:
    // plot: where the intervals shown now are read, may be null
    GraphPropertiesDialog(const GraphSpec& g, int layer, const Project* project, const PlotWidget* plot, QWidget* parent = nullptr);
    GraphSpec graph() const { return g_; }
    void addSeries();  // a column not drawn yet, to be changed with the fields

private:
    GraphSpec g_;
    const Project* project_;
    const PlotWidget* plot_;
    int layer_ = 0;
    int series_ = -1;
    bool loading_ = false;

    QComboBox* layerBox_;
    QLineEdit* title_;
    struct AxisW {
        QLineEdit* title;
        QCheckBox *autoR, *log, *rev;
        QLineEdit *min, *max, *step;
    } ax_[3];
    QCheckBox *equal_, *legend_, *grid_;
    QComboBox* units_;
    QListWidget* seriesList_;
    QLineEdit* sName_;
    QComboBox *sStyle_, *sSymbol_, *sPen_;
    QDoubleSpinBox *sWidth_, *sSize_;
    QSpinBox* sEvery_;
    void symbolFields();
    QCheckBox *sY2_, *sNeg_, *sLegend_;
    QPushButton* sColor_;
    QComboBox *sSheet_, *sX_, *sY_, *sErr_;
    QSpinBox *sFrom_, *sTo_;

    void fillColumns(quint64 sheet);  // of that sheet, in sX_, sY_ and sErr_
    QString seriesTitle(const SeriesSpec& s, int index) const;
    void showInList(int index);

    void loadLayer();
    void storeLayer();
    void loadSeries();
    void storeSeries();
};

class ReferenceDialog : public QDialog {
    Q_OBJECT
public:
    explicit ReferenceDialog(QWidget* parent = nullptr);
};
