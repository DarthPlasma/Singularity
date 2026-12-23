// Dialogs: column properties and formula, text import, graph properties,
// function/unit reference.
#pragma once

#include <QDialog>
#include <memory>
#include <optional>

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

// What was chosen for a file, to be used for others made in the same way.
struct ImportChoices {
    sing::ImportOptions options;
    bool workbook = false;  // an Excel file: which of its sheets
    QString sheet;
    int sheetIndex = 0, sheetCount = 1;
    bool allSheets = false;
    bool comma = false;     // the decimal separator that the file seemed to have
    int from = 1, to = 0;   // rows; to 0: until the last
    struct Col {
        bool use = true;
        sing::ColumnRole role = sing::ColumnRole::Y;
        std::optional<QString> name, unit;  // only if written by hand
        std::string found;                  // the unit in the file
    };
    std::vector<Col> columns;
};

struct ImportedFile {
    sing::ImportResult table;
    std::vector<sing::ColumnRole> roles;
    QString sheet;  // of a workbook that has many
    int sheetIndex = 0;
};

class Workbook;

class ImportDialog : public QDialog {
    Q_OBJECT
public:
    // others: files that come after this one; why: the reason to ask for it
    explicit ImportDialog(const QString& path, QWidget* parent = nullptr, int others = 0, const QString& why = {}, int sheet = -1);
    ~ImportDialog() override;
    ImportedFile imported() const;
    // Without showing it: sheet of a workbook, "." or ",", rows to skip; empty and 0: found by itself.
    bool choose(const QString& sheet, const QString& decimal, int skip, QString* err);
    ImportChoices choices() const;
    bool forAll() const;
    // The choices on another file; false if it is made in another way.
    // sheet: of a workbook, -1 the one with the chosen name.
    static bool apply(const QString& path, const ImportChoices& c, ImportedFile& out, QString* why, int sheet = -1);
    // Chosen columns only, rows restricted to the chosen range, names and
    // units as edited in the preview.
    sing::ImportResult result() const;
    std::vector<sing::ColumnRole> roles() const;  // one per column of result()
    QString path() const { return path_; }

protected:
    void accept() override;

private:
    QString path_, text_;
    std::shared_ptr<Workbook> book_;  // an Excel file, instead of text_
    QString bookError_;
    QComboBox* sheet_;
    QCheckBox* allSheets_;
    sing::ImportResult parsed_;
    QComboBox *delim_, *decimal_;
    QSpinBox *skip_, *from_, *to_;
    QTableWidget* preview_;
    QLabel* info_;
    QCheckBox* all_;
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
    QComboBox *sSheet_, *sX_, *sY_, *sErr_, *sErrX_, *sZ_;
    QSpinBox *sFrom_, *sTo_;

    void fillColumns(quint64 sheet);  // of that sheet, in the lists of the columns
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
