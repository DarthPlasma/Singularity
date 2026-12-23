// Worksheet view: Origin-like table with header rows (long name, unit,
// comment, formula) above the data.
#pragma once

#include <QAbstractTableModel>
#include <QTableView>
#include <QWidget>
#include <functional>
#include <utility>
#include <vector>

#include "app/Project.h"

class WorksheetModel : public QAbstractTableModel {
    Q_OBJECT
public:
    static constexpr int kMeta = 4;  // long name, unit, comment, F(x)=

    WorksheetModel(Project* p, quint64 sheetId, QObject* parent = nullptr);
    sing::Worksheet* sheet() const { return project_->sheet(id_); }
    quint64 sheetId() const { return id_; }

    int rowCount(const QModelIndex& = {}) const override;
    int columnCount(const QModelIndex& = {}) const override;
    QVariant data(const QModelIndex& idx, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& idx) const override;
    bool setData(const QModelIndex& idx, const QVariant& v, int role) override;

    void refresh();
    // The rows hidden by a filter are not in the model: the row of the sheet
    // of a row of the model.
    size_t dataRow(int modelRow) const;
    std::vector<size_t> visibleRows() const;  // those of the sheet, in order

private:
    Project* project_;
    quint64 id_;
    std::shared_ptr<const std::vector<bool>> filtered_;  // as when visible_ was made
    std::vector<size_t> visible_;
    size_t total_ = 0;
};

class FindBar;
class QLabel;
class QMenu;

class WorksheetWindow : public QWidget {
    Q_OBJECT
public:
    WorksheetWindow(Project* p, quint64 sheetId, QWidget* parent = nullptr);
    quint64 sheetId() const { return id_; }
    sing::Worksheet* sheet() const { return project_->sheet(id_); }
    QTableView* table() const { return view_; }

    // selected columns (indices), whole columns or the columns of the selected cells
    QList<int> selectedColumns() const;
    int currentColumn() const;
    bool isConstants() const { return project_->isConstants(id_); }
    std::vector<size_t> visibleRows() const { return model_->visibleRows(); }
    void edit(const std::function<void(sing::Worksheet&)>& f);  // a step to undo
    void selectColumn(int c);

    void copy();
    void paste();
    void clearSelection();
    // Selected cells left out of graphs, fits and statistics, or taken in again.
    void maskSelection(bool on);
    bool canMask(bool on) const;
    void fillWith(const QModelIndex& from);  // "Riempi con questo valore"
    bool canFillWith(const QModelIndex& from) const;
    void addColumn();
    void insertColumn();
    void deleteColumns();
    void setRole(sing::ColumnRole r);
    void columnProperties(int col = -1);
    void setColumnFormula(int col = -1);
    void convertUnits(int col = -1);
    void referenceElectrode(bool change);
    void setReference(const QList<int>& cols, const sing::Electrode& e, double pH, double kelvin, bool change);
    void fillRowNumbers();
    void deleteRows();
    void insertRow();
    void sortBy(bool ascending);
    void find();
    FindBar* findBar() const { return find_; }
    void filterColumn(int col = -1);
    void setFilter(int col, const std::optional<sing::Filter>& f);
    void clearFilters();
    void copyFiltered();
    void exportText();
    static bool writeText(const sing::Worksheet& w, const QString& path, QString* err);  // .csv: semicolons, else tabs

public:
    static constexpr int kInSpace = 100;  // asked with plotRequested, besides the styles

signals:
    void plotRequested(int style);  // SeriesStyle
    void statusMessage(const QString& text);
    void sheetRequested(quint64 id);

private:
    Project* project_;
    quint64 id_;
    WorksheetModel* model_;
    QTableView* view_;
    FindBar* find_;
    QWidget* filters_;  // which filters there are, under the table
    QLabel* filterText_;

    void headerMenu(const QPoint& pos);
    void referenceActions(QMenu& m);
    QList<int> potentialColumns(bool change) const;
    void hideMeta();  // the constants sheet has no rows of names, units, formulas
    std::vector<std::pair<int, size_t>> fillTargets(const QModelIndex& from) const;
    std::vector<std::pair<int, size_t>> maskTargets(bool on) const;
    void cellMenu(const QPoint& pos);
    void showFilters();
};
