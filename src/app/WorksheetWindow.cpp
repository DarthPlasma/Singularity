#include "app/Lang.h"
#include "app/Theme.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QHeaderView>
#include <QPainter>
#include <QInputDialog>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

#include "app/Dialogs.h"
#include "app/ElectrodeDialog.h"
#include "app/FindBar.h"
#include "app/TableDialogs.h"
#include "core/expr.h"
#include "core/textio.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

namespace {

// With the decimal point, as files want it; full: every digit of the number.
QString cellNumber(const Column& c, size_t row, bool full) {
    const double v = c.value(row);
    if (std::isinf(v)) return v > 0 ? "∞" : "−∞";
    return qs(c.numberText(row, full));
}

// "1,5", "3+4i", "∞" in a cell of numbers
bool writeNumber(Column& c, size_t row, QString t) {
    t = t.trimmed();
    if (t.isEmpty()) return false;
    if (t.contains(',') && !t.contains('.')) t.replace(',', '.');
    if (c.setNumberText(row, ss(t))) return true;
    if (t == "∞" || t == "−∞") {
        c.setValue(row, t == "∞" ? HUGE_VAL : -HUGE_VAL);
        return true;
    }
    bool ok = false;
    const double v = t.toDouble(&ok);  // inf, nan
    if (ok) c.setValue(row, v);
    return ok;
}

// A cell of the constants sheet: a number, or a calculation such as "c_R*$T0"
bool writeConstant(Column& c, size_t row, QString t) {
    t = t.trimmed();
    if (t.startsWith('=')) t = t.mid(1).trimmed();
    if (t.isEmpty()) return false;
    c.setCellFormula(row, "");
    if (writeNumber(c, row, t)) return true;
    // 2,5*$area: a decimal comma, unless it may separate two arguments
    static const QRegularExpression comma("(\\d),(\\d)");
    if (!t.contains('(')) t.replace(comma, "\\1.\\2");
    c.setCellFormula(row, ss(t));
    return true;
}

const QColor kMetaBg(236, 241, 248);
const QColor kErrBg(253, 222, 222);
const QColor kFormulaBg(255, 250, 230);
const QColor kNotNumberBg(255, 205, 140);  // NaN, division by zero, infinite
const QColor kComplexBg(205, 240, 205);
const QColor kMaskedBg(232, 232, 232);  // left out of graphs and analyses

}  // namespace

// ================================================================= model

WorksheetModel::WorksheetModel(Project* p, quint64 id, QObject* parent)
    : QAbstractTableModel(parent), project_(p), id_(id) {}

int WorksheetModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid() || !sheet()) return 0;
    return kMeta + std::max<int>(static_cast<int>(sheet()->rowCount() - sheet()->filteredRows()) + 30, 60);
}

size_t WorksheetModel::dataRow(int modelRow) const {
    const size_t k = static_cast<size_t>(modelRow - kMeta);
    if (!filtered_) return k;
    return k < visible_.size() ? visible_[k] : total_ + (k - visible_.size());
}

std::vector<size_t> WorksheetModel::visibleRows() const {
    if (filtered_) return visible_;
    std::vector<size_t> all(sheet() ? sheet()->rowCount() : 0);
    std::iota(all.begin(), all.end(), size_t{0});
    return all;
}

int WorksheetModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid() || !sheet()) return 0;
    return static_cast<int>(sheet()->columns.size());
}

QVariant WorksheetModel::data(const QModelIndex& idx, int role) const {
    Worksheet* w = sheet();
    if (!w || !idx.isValid() || idx.column() >= static_cast<int>(w->columns.size())) return {};
    const Column& c = w->columns[static_cast<size_t>(idx.column())];
    int r = idx.row();
    if (r < kMeta) {
        sing::UnitParse up = c.parsedUnit();
        if (role == Qt::DisplayRole || role == Qt::EditRole) {
            switch (r) {
            case 0: return qs(c.longName);
            case 1:
                if (role == Qt::DisplayRole && up.ok) return qs(up.unit.pretty() + (c.reference ? " vs " + c.reference->shown.name : ""));
                return qs(c.unit);
            case 2: return qs(c.comment);
            case 3: return qs(c.formula);
            }
        }
        if (role == Qt::BackgroundRole) {
            if (r == 1 && !up.ok) return theme::tint(kErrBg);
            if (r == 3 && !c.formulaError.empty()) return theme::tint(kErrBg);
            return theme::tint(kMetaBg);
        }
        if (role == Qt::ToolTipRole) {
            if (r == 1) {
                if (!up.ok) return tx("Unità non riconosciuta: ") + qs(up.error);
                if (c.unit.empty()) return tx("Nessuna unità (numero puro)");
                QString q = qs(sing::quantityName(up.unit.dim));
                QString si = qs(sing::siSymbol(up.unit.dim));
                QString t = q.isEmpty() ? QString(tx("Unità")) : q;
                if (!si.isEmpty() && up.unit.factor != 1.0)
                    t += QString("\n1 %1 = %2 %3").arg(qs(up.unit.pretty())).arg(up.unit.factor, 0, 'g', 10).arg(si);
                if (c.reference) {
                    t += "\n" + QString(tx("Misurato contro %1")).arg(qs(c.reference->measured.name));
                    if (c.reference->measured.followsPh() || c.reference->shown.followsPh())
                        t += QString(tx(", pH %1, %2 °C")).arg(c.reference->pH).arg(c.reference->kelvin - 273.15, 0, 'g', 6);
                }
                if (!c.formula.empty()) t += c.unitAuto ? tx("\nUnità calcolata dalla formula") : tx("\nUnità fissata: il risultato viene convertito");
                return t;
            }
            if (r == 3) {
                if (!c.formulaError.empty()) return tx("Errore: ") + qs(c.formulaError);
                QStringList wl;
                for (const auto& x : c.formulaWarnings) wl << qs(x);
                if (!wl.isEmpty()) return tx("Avvisi:\n") + wl.join("\n");
                return tx("Formula della colonna (es. A*2, integ(B, A), to(C, \"mA\"))");
            }
        }
        if (role == Qt::FontRole && r == 3) {
            QFont f = QApplication::font();
            f.setItalic(true);
            return f;
        }
        if (role == Qt::ForegroundRole && r == 3 && !c.formulaWarnings.empty()) return theme::tint(QColor(170, 90, 0));
        return {};
    }
    size_t row = dataRow(r);
    if (project_->isConstants(id_) && row < project_->constants().size()) {
        const sing::UserConstant& k = project_->constants()[row];
        if (idx.column() == 1 && !k.formula.empty()) {
            if (role == Qt::EditRole || (role == Qt::DisplayRole && !k.error.empty())) return qs(k.formula);
            if (role == Qt::ToolTipRole && k.error.empty()) return "= " + qs(k.formula);
        }
        if (idx.column() == 2 && k.unitAuto && k.error.empty()) {
            if (role == Qt::DisplayRole) return qs(sing::parseUnit(k.unit).unit.pretty());
            if (role == Qt::ForegroundRole) return theme::tint(QColor(120, 120, 120));
            if (role == Qt::ToolTipRole) return tx("Unità calcolata: scrivine un'altra dello stesso tipo per convertire");
        }
    }
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        if (c.kind == ColumnKind::Text) return qs(c.textAt(row));
        return prefs::inSheet(cellNumber(c, row, role == Qt::EditRole));
    }
    if (role == Qt::TextAlignmentRole)
        return c.kind == ColumnKind::Text ? QVariant(Qt::AlignLeft | Qt::AlignVCenter) : QVariant(Qt::AlignRight | Qt::AlignVCenter);
    if (c.kind == ColumnKind::Number && c.isMasked(row)) {
        if (role == Qt::BackgroundRole) return theme::tint(kMaskedBg);
        if (role == Qt::ForegroundRole) return theme::tint(QColor(150, 150, 150));
        if (role == Qt::ToolTipRole) return tx("Escluso da grafici, fit e statistiche. Le formule lo usano ancora.");
        if (role == Qt::FontRole) {
            QFont f = QApplication::font();
            f.setStrikeOut(true);
            return f;
        }
    }
    if (c.kind == ColumnKind::Number && (role == Qt::BackgroundRole || role == Qt::ToolTipRole)) {
        const double v = c.value(row);
        const sing::Mark m = sing::markOf(v);
        if (m == sing::Mark::Complex)
            return role == Qt::BackgroundRole ? QVariant(theme::tint(kComplexBg))
                                              : QVariant(prefs::inSheet(cellNumber(c, row, true)) + "\n" + tx("Numero complesso: i grafici lo saltano"));
        if (m != sing::Mark::None || std::isinf(v)) {
            if (role == Qt::BackgroundRole) return theme::tint(kNotNumberBg);
            return m == sing::Mark::DivZero ? tx("Divisione per zero: i grafici la saltano")
                   : std::isinf(v)          ? tx("Valore infinito: i grafici lo saltano")
                                            : tx("Risultato non definito (NaN): i grafici lo saltano");
        }
    }
    if (role == Qt::ToolTipRole && c.kind == ColumnKind::Number && c.bits > 64 && row < c.data.size())
        return prefs::inSheet(cellNumber(c, row, true));  // the cell shows ten digits
    if (role == Qt::BackgroundRole && !c.formula.empty()) return theme::tint(kFormulaBg);
    if (project_->isConstants(id_) && row < project_->constants().size()) {
        const sing::UserConstant& k = project_->constants()[row];
        if (role == Qt::BackgroundRole && k.badColumn == idx.column()) return theme::tint(kErrBg);
        if (role == Qt::ToolTipRole) {
            if (!k.error.empty()) return qs(k.error);
            if (!k.name.empty()) return tx("Nelle formule: ") + "$" + qs(k.name);
        }
    }
    return {};
}

namespace {
// The macOS style draws no line between the headers and the cells: this one does.
class EdgeHeader : public QHeaderView {
public:
    using QHeaderView::QHeaderView;

protected:
    void paintEvent(QPaintEvent* e) override {
        QHeaderView::paintEvent(e);
        QPainter p(viewport());
        p.setPen(QPen(theme::dark() ? QColor(95, 95, 99) : QColor(150, 150, 150), 1));
        const QRect r = viewport()->rect();
        if (orientation() == Qt::Vertical) p.drawLine(r.topRight(), r.bottomRight());
        else p.drawLine(r.bottomLeft(), r.bottomRight());
    }
};
}  // namespace

QVariant WorksheetModel::headerData(int section, Qt::Orientation o, int role) const {
    Worksheet* w = sheet();
    if (!w) return {};
    if (o == Qt::Horizontal) {
        if (section >= static_cast<int>(w->columns.size())) return {};
        if (project_->isConstants(id_)) {
            const QString kHeads[] = {tx("Nome"), tx("Valore"), tx("Unità")};
            return role == Qt::DisplayRole && section < 3 ? QVariant(kHeads[section]) : QVariant();
        }
        const Column& c = w->columns[static_cast<size_t>(section)];
        if (role == Qt::DisplayRole) return QString("%1(%2)").arg(qs(c.name), sing::roleTag(c.role)) + (c.filter ? " ▼" : "");
        if (role == Qt::ToolTipRole) {
            QString t = qs(c.displayName()) + " — " + tx(sing::roleName(c.role));
            if (c.kind == ColumnKind::Text) t += " (testo)";
            else t += "\n" + qs(sing::formatName(c.type, c.bits));
            if (c.filter) t += "\n" + tx("Filtro: ") + prefs::inSheet(qs(sing::filterText(c)));
            return t;
        }
        return {};
    }
    if (role == Qt::DisplayRole) {
        const QString kNames[] = {tx("Nome lungo"), tx("Unità"), tx("Commento"), "F(x)="};
        if (section < kMeta) return kNames[section];
        return static_cast<int>(dataRow(section)) + 1;
    }
    if (role == Qt::ForegroundRole && section >= kMeta && filtered_) return theme::tint(QColor(20, 90, 180));  // some are missing
    if (role == Qt::BackgroundRole && section < kMeta) return theme::tint(kMetaBg);
    return {};
}

Qt::ItemFlags WorksheetModel::flags(const QModelIndex& idx) const {
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    Worksheet* w = sheet();
    if (!w || !idx.isValid() || idx.column() >= static_cast<int>(w->columns.size())) return f;
    const Column& c = w->columns[static_cast<size_t>(idx.column())];
    if (idx.row() >= kMeta && !c.formula.empty()) return f;
    return f | Qt::ItemIsEditable;
}

bool WorksheetModel::setData(const QModelIndex& idx, const QVariant& v, int role) {
    if (role != Qt::EditRole || !idx.isValid()) return false;
    Worksheet* w = sheet();
    if (!w || idx.column() >= static_cast<int>(w->columns.size())) return false;
    QString text = v.toString();
    project_->beginEdit(id_);
    Column& c = w->columns[static_cast<size_t>(idx.column())];
    int r = idx.row();
    if (r < kMeta) {
        switch (r) {
        case 0: c.longName = ss(text.trimmed()); break;
        case 1:
            c.unit = ss(text.trimmed());
            c.unitAuto = c.unit.empty();
            break;
        case 2: c.comment = ss(text); break;
        case 3:
            c.formula = ss(text.trimmed());
            if (c.formula.empty()) c.formulaError.clear();
            c.unitAuto = c.unit.empty() || c.unitAuto;
            break;
        }
    } else {
        size_t row = dataRow(r);
        if (c.kind == ColumnKind::Text) {
            c.setText(row, ss(text));
        } else {
            if (project_->isConstants(id_) ? writeConstant(c, row, text) : writeNumber(c, row, text)) {}
            else if (text.trimmed().isEmpty()) c.clearCell(row);
            else {
                // a word in a numeric column: turn the column into text if it is empty
                if (c.data.empty()) {
                    c.kind = ColumnKind::Text;
                    c.setText(row, ss(text));
                } else {
                    project_->undo(id_);
                    return false;
                }
            }
        }
        c.trim();
    }
    project_->endEdit(id_);
    return true;
}

void WorksheetModel::refresh() {
    beginResetModel();
    const Worksheet* w = sheet();
    filtered_ = w && !w->columns.empty() ? w->columns[0].filtered : nullptr;
    visible_.clear();
    total_ = w ? w->rowCount() : 0;
    if (filtered_)
        for (size_t r = 0; r < total_; ++r)
            if (r >= filtered_->size() || !(*filtered_)[r]) visible_.push_back(r);
    endResetModel();
}

// ================================================================ window

WorksheetWindow::WorksheetWindow(Project* p, quint64 id, QWidget* parent)
    : QWidget(parent), project_(p), id_(id) {
    model_ = new WorksheetModel(p, id, this);
    model_->refresh();
    view_ = new QTableView(this);
    view_->setModel(model_);
    view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view_->setAlternatingRowColors(false);
    // a header of our own loses the defaults QTableView gives to its headers
    for (Qt::Orientation o : {Qt::Horizontal, Qt::Vertical}) {
        auto* h = new EdgeHeader(o, view_);
        h->setSectionsClickable(true);
        h->setHighlightSections(true);
        if (o == Qt::Horizontal) view_->setHorizontalHeader(h);
        else view_->setVerticalHeader(h);
    }
    view_->setTextElideMode(Qt::ElideMiddle);  // the exponent of a number stays in sight
    view_->horizontalHeader()->setDefaultSectionSize(110);
    view_->verticalHeader()->setMinimumSectionSize(18);  // the style's minimum is above 22 on macOS
    view_->verticalHeader()->setDefaultSectionSize(22);
    view_->verticalHeader()->setMinimumWidth(82);
    view_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                           QAbstractItemView::AnyKeyPressed);
    view_->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->verticalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view_->horizontalHeader(), &QWidget::customContextMenuRequested, this, &WorksheetWindow::headerMenu);
    connect(view_, &QWidget::customContextMenuRequested, this, &WorksheetWindow::cellMenu);
    connect(view_->verticalHeader(), &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMenu m(this);
        m.addAction(tx("Inserisci riga"), this, &WorksheetWindow::insertRow);
        m.addAction(tx("Elimina righe selezionate"), this, &WorksheetWindow::deleteRows);
        m.exec(view_->verticalHeader()->mapToGlobal(pos));
    });
    connect(view_->horizontalHeader(), &QHeaderView::sectionDoubleClicked, this,
            [this](int c) { columnProperties(c); });
    connect(p, &Project::sheetChanged, this, [this](quint64 sid) {
        if (sid != id_) return;
        QModelIndex cur = view_->currentIndex();
        model_->refresh();
        hideMeta();
        showFilters();
        if (cur.isValid()) view_->setCurrentIndex(model_->index(cur.row(), cur.column()));
    });

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(view_);
    filters_ = new QWidget;
    filters_->setStyleSheet("background:#e6effb");
    filterText_ = new QLabel;
    filterText_->setWordWrap(true);
    auto* copyRows = new QPushButton(tx("Copia in un foglio nuovo"));
    auto* noFilter = new QPushButton(tx("Togli i filtri"));
    connect(copyRows, &QPushButton::clicked, this, &WorksheetWindow::copyFiltered);
    connect(noFilter, &QPushButton::clicked, this, &WorksheetWindow::clearFilters);
    auto* fl = new QHBoxLayout(filters_);
    fl->setContentsMargins(8, 3, 8, 3);
    fl->addWidget(filterText_, 1);
    fl->addWidget(copyRows);
    fl->addWidget(noFilter);
    lay->addWidget(filters_);
    find_ = new FindBar(this);
    lay->addWidget(find_);
    showFilters();

    if (project_->isConstants(id_)) {
        hideMeta();
        view_->horizontalHeader()->resizeSection(0, 170);
        view_->setCurrentIndex(model_->index(WorksheetModel::kMeta, 0));
    }

    // keyboard shortcuts local to the table
    auto add = [this](const QKeySequence& k, auto fn) {
        auto* a = new QAction(this);
        a->setShortcut(k);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
    };
    add(QKeySequence::Copy, [this] { copy(); });
    add(QKeySequence::Paste, [this] { paste(); });
    add(QKeySequence::Delete, [this] { clearSelection(); });
    add(QKeySequence(Qt::Key_Backspace), [this] { clearSelection(); });
}

void WorksheetWindow::hideMeta() {
    if (!project_->isConstants(id_)) return;
    for (int r = 0; r < WorksheetModel::kMeta; ++r) view_->setRowHidden(r, true);
}

void WorksheetWindow::edit(const std::function<void(Worksheet&)>& f) {
    Worksheet* w = sheet();
    if (!w) return;
    project_->beginEdit(id_);
    f(*w);
    for (Column& c : w->columns) c.trim();
    project_->endEdit(id_);
}

QList<int> WorksheetWindow::selectedColumns() const {
    std::set<int> s;
    for (const QModelIndex& i : view_->selectionModel()->selectedColumns()) s.insert(i.column());
    if (s.empty())
        for (const QModelIndex& i : view_->selectionModel()->selectedIndexes()) s.insert(i.column());
    if (s.empty() && view_->currentIndex().isValid()) s.insert(view_->currentIndex().column());
    QList<int> out(s.begin(), s.end());
    return out;
}

int WorksheetWindow::currentColumn() const {
    QList<int> c = selectedColumns();
    return c.isEmpty() ? -1 : c.first();
}

void WorksheetWindow::selectColumn(int c) { view_->selectColumn(c); }

void WorksheetWindow::copy() {
    QModelIndexList sel = view_->selectionModel()->selectedIndexes();
    if (sel.isEmpty()) return;
    int r0 = INT_MAX, r1 = -1, c0 = INT_MAX, c1 = -1;
    for (const auto& i : sel) {
        r0 = std::min(r0, i.row()); r1 = std::max(r1, i.row());
        c0 = std::min(c0, i.column()); c1 = std::max(c1, i.column());
    }
    Worksheet* w = sheet();
    if (w) r1 = std::min(r1, WorksheetModel::kMeta + static_cast<int>(model_->visibleRows().size()) - 1);
    QString out;
    for (int r = r0; r <= r1; ++r) {
        QStringList cells;
        for (int c = c0; c <= c1; ++c) cells << model_->data(model_->index(r, c), Qt::EditRole).toString();
        out += cells.join('\t') + '\n';
    }
    QApplication::clipboard()->setText(out);
}

void WorksheetWindow::paste() {
    QString text = QApplication::clipboard()->text();
    if (text.isEmpty()) return;
    QStringList lines = text.split('\n');
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    if (lines.isEmpty()) return;
    QString delim = lines.first().contains('\t') ? "\t" : (lines.first().contains(';') ? ";" : "\t");
    QModelIndex cur = view_->currentIndex();
    int r0 = cur.isValid() ? cur.row() : WorksheetModel::kMeta;
    int c0 = cur.isValid() ? cur.column() : 0;
    edit([&](Worksheet& w) {
        int firstData = 0;
        // header line above numbers pasted on the first data row: names and units
        auto isNumericLine = [&](const QString& l) {
            for (const QString& cell : l.split(delim)) {
                Column probe;
                if (!cell.trimmed().isEmpty() && !writeNumber(probe, 0, cell)) return false;
            }
            return true;
        };
        if (r0 == WorksheetModel::kMeta && lines.size() > 1 && !isNumericLine(lines[0]) && isNumericLine(lines[1])) {
            QStringList cells = lines[0].split(delim);
            for (int k = 0; k < cells.size(); ++k) {
                while (c0 + k >= static_cast<int>(w.columns.size())) w.addColumn();
                Column& c = w.columns[static_cast<size_t>(c0 + k)];
                std::string n, u;
                sing::splitNameUnit(ss(cells[k].trimmed()), n, u);
                c.longName = n;
                if (!u.empty()) { c.unit = u; c.unitAuto = false; }
            }
            firstData = 1;
        }
        for (int li = firstData; li < lines.size(); ++li) {
            QStringList cells = lines[li].split(delim);
            int r = r0 + li - firstData;
            for (int k = 0; k < cells.size(); ++k) {
                while (c0 + k >= static_cast<int>(w.columns.size())) w.addColumn();
                Column& c = w.columns[static_cast<size_t>(c0 + k)];
                QString cell = cells[k];
                if (cell.endsWith('\r')) cell.chop(1);
                if (r < WorksheetModel::kMeta) {
                    if (r == 0) c.longName = ss(cell.trimmed());
                    else if (r == 1) { c.unit = ss(cell.trimmed()); c.unitAuto = c.unit.empty(); }
                    else if (r == 2) c.comment = ss(cell);
                    else c.formula = ss(cell.trimmed());
                    continue;
                }
                if (!c.formula.empty()) continue;
                size_t row = model_->dataRow(r);
                if (c.kind == ColumnKind::Text) { c.setText(row, ss(cell)); continue; }
                if (project_->isConstants(id_) ? writeConstant(c, row, cell) : writeNumber(c, row, cell)) continue;
                if (cell.trimmed().isEmpty()) c.setValue(row, sing::kNaN), c.clearCell(row);
                else if (c.data.empty() || std::all_of(c.data.begin(), c.data.end(), [](double x) { return std::isnan(x); })) {
                    c.kind = ColumnKind::Text;
                    c.data.clear();
                    c.lo.clear();
                    c.setText(row, ss(cell));
                } else c.setValue(row, sing::kNaN);
            }
        }
    });
}

void WorksheetWindow::clearSelection() {
    QModelIndexList sel = view_->selectionModel()->selectedIndexes();
    if (sel.isEmpty()) return;
    edit([&](Worksheet& w) {
        for (const QModelIndex& i : sel) {
            if (i.column() >= static_cast<int>(w.columns.size())) continue;
            Column& c = w.columns[static_cast<size_t>(i.column())];
            int r = i.row();
            if (r < WorksheetModel::kMeta) {
                if (r == 0) c.longName.clear();
                else if (r == 1) { c.unit.clear(); c.unitAuto = true; }
                else if (r == 2) c.comment.clear();
                else c.formula.clear();
                continue;
            }
            if (!c.formula.empty()) continue;
            size_t row = model_->dataRow(r);
            c.clearCell(row);
        }
    });
}

// Selected cells with a number, that are not yet as wanted.
std::vector<std::pair<int, size_t>> WorksheetWindow::maskTargets(bool on) const {
    std::vector<std::pair<int, size_t>> out;
    const Worksheet* w = sheet();
    if (!w || project_->isConstants(id_)) return out;
    for (const QModelIndex& i : view_->selectionModel()->selectedIndexes()) {
        if (i.row() < WorksheetModel::kMeta || i.column() >= static_cast<int>(w->columns.size())) continue;
        const Column& c = w->columns[static_cast<size_t>(i.column())];
        const size_t row = model_->dataRow(i.row());
        if (c.kind == ColumnKind::Number && c.isMasked(row) != on && (!on || std::isfinite(c.value(row)))) out.push_back({i.column(), row});
    }
    return out;
}

bool WorksheetWindow::canMask(bool on) const { return !maskTargets(on).empty(); }

void WorksheetWindow::maskSelection(bool on) {
    const auto cells = maskTargets(on);
    if (cells.empty()) return;
    edit([&](Worksheet& w) {
        for (const auto& [c, row] : cells) w.columns[static_cast<size_t>(c)].setMasked(row, on);
    });
    emit statusMessage(QString(on ? tx("%1 celle escluse da grafici, fit e statistiche.") : tx("%1 celle incluse di nuovo.")).arg(cells.size()));
}

// The cells "Riempi con questo valore" writes: the selected ones if they are
// more than one, else those below the cell, down to the last row of the sheet.
std::vector<std::pair<int, size_t>> WorksheetWindow::fillTargets(const QModelIndex& from) const {
    std::vector<std::pair<int, size_t>> out;
    Worksheet* w = sheet();
    if (!w || !from.isValid() || from.row() < WorksheetModel::kMeta) return out;
    const size_t rows = w->rowCount();
    auto add = [&](int c, size_t r) {
        if (c >= static_cast<int>(w->columns.size()) || !w->columns[static_cast<size_t>(c)].formula.empty()) return;
        if (c != from.column() || r != model_->dataRow(from.row())) out.push_back({c, r});
    };
    const QItemSelectionModel* s = view_->selectionModel();
    const QModelIndexList sel = s->selectedIndexes();
    if (sel.size() > 1 && s->isSelected(from)) {
        std::set<int> whole;  // a whole column: only as far as the sheet has rows
        for (const QModelIndex& i : s->selectedColumns()) whole.insert(i.column());
        for (const QModelIndex& i : sel) {
            if (i.row() < WorksheetModel::kMeta) continue;
            const size_t r = model_->dataRow(i.row());
            if (r < rows || !whole.count(i.column())) add(i.column(), r);
        }
    } else {
        for (size_t r = model_->dataRow(from.row()) + 1; r < rows; ++r)
            if (!w->columns[0].isFiltered(r)) add(from.column(), r);
    }
    return out;
}

bool WorksheetWindow::canFillWith(const QModelIndex& from) const {
    return from.isValid() && !from.data(Qt::DisplayRole).toString().isEmpty() && !fillTargets(from).empty();
}

void WorksheetWindow::fillWith(const QModelIndex& from) {
    if (!canFillWith(from)) return;
    const auto cells = fillTargets(from);
    const size_t row = model_->dataRow(from.row());
    size_t written = 0;
    edit([&](Worksheet& w) {
        const Column src = w.columns[static_cast<size_t>(from.column())];
        const bool text = src.kind == ColumnKind::Text;
        const std::string t = text ? src.text[row] : src.numberText(row, true);
        for (const auto& [c, r] : cells) {
            Column& col = w.columns[static_cast<size_t>(c)];
            if (col.kind == ColumnKind::Text) col.setText(r, t);
            else if (!text) col.copyCell(r, src, row);
            else if (!writeNumber(col, r, qs(t))) continue;  // words do not go in a column of numbers
            ++written;
        }
    });
    emit statusMessage(QString(tx("%1 celle riempite con %2.")).arg(written).arg(from.data(Qt::DisplayRole).toString()));
}

void WorksheetWindow::addColumn() {
    edit([](Worksheet& w) { w.addColumn(); });
    view_->selectColumn(model_->columnCount() - 1);
}

void WorksheetWindow::insertColumn() {
    int c = std::max(0, currentColumn());
    edit([c](Worksheet& w) { w.insertColumn(c); });
    view_->selectColumn(c);
}

void WorksheetWindow::deleteColumns() {
    QList<int> cols = selectedColumns();
    if (cols.isEmpty()) return;
    edit([&](Worksheet& w) {
        for (int k = cols.size() - 1; k >= 0; --k)
            if (cols[k] < static_cast<int>(w.columns.size())) w.columns.erase(w.columns.begin() + cols[k]);
    });
}

void WorksheetWindow::setRole(ColumnRole r) {
    QList<int> cols = selectedColumns();
    edit([&](Worksheet& w) {
        for (int c : cols)
            if (c < static_cast<int>(w.columns.size())) w.columns[static_cast<size_t>(c)].role = r;
    });
}

void WorksheetWindow::columnProperties(int col) {
    if (project_->isConstants(id_)) return;
    if (col < 0) col = currentColumn();
    Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return;
    ColumnDialog dlg(*w, col, this);
    if (dlg.exec() != QDialog::Accepted) return;
    edit([&](Worksheet& ws) { dlg.apply(ws); });
    emit statusMessage(qs(w->columns[static_cast<size_t>(col)].formulaError));
}

void WorksheetWindow::setColumnFormula(int col) {
    if (project_->isConstants(id_)) return;
    if (col < 0) col = currentColumn();
    Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return;
    ColumnDialog dlg(*w, col, this, true);
    if (dlg.exec() != QDialog::Accepted) return;
    edit([&](Worksheet& ws) { dlg.apply(ws); });
}

void WorksheetWindow::convertUnits(int col) {
    if (project_->isConstants(id_)) return;
    if (col < 0) col = currentColumn();
    Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return;
    Column& c = w->columns[static_cast<size_t>(col)];
    sing::UnitParse from = c.parsedUnit();
    if (!from.ok || c.unit.empty()) {
        QMessageBox::information(this, tx("Converti unità"),
                                 tx("La colonna non ha un'unità riconosciuta: scrivila nella riga «Unità» prima di convertire."));
        return;
    }
    bool ok = false;
    QString target = QInputDialog::getText(this, tx("Converti unità"),
                                           QString(tx("Converti %1 da %2 in:")).arg(qs(c.displayName()), qs(from.unit.pretty())),
                                           QLineEdit::Normal, qs(c.unit), &ok);
    if (!ok || target.trimmed().isEmpty()) return;
    sing::UnitParse to = sing::parseUnit(ss(target));
    if (!to.ok) {
        QMessageBox::warning(this, tx("Converti unità"), tx("Unità non valida: ") + qs(to.error));
        return;
    }
    if (!to.unit.compatible(from.unit)) {
        QMessageBox::warning(this, tx("Converti unità"),
                             QString(tx("%1 e %2 non sono la stessa grandezza.")).arg(qs(from.unit.pretty()), qs(to.unit.pretty())));
        return;
    }
    edit([&](Worksheet& ws) {
        Column& cc = ws.columns[static_cast<size_t>(col)];
        if (cc.formula.empty()) cc.convert(from.unit, to.unit);
        cc.unit = ss(target.trimmed());
        cc.unitAuto = false;
    });
}

// The selected columns the electrodes are for. Changing: those measured in the
// same way as the current one, since pH and temperature are asked once.
QList<int> WorksheetWindow::potentialColumns(bool change) const {
    QList<int> out;
    Worksheet* w = sheet();
    if (!w || project_->isConstants(id_)) return out;
    const sing::ReferenceState* like = nullptr;
    QList<int> cols = selectedColumns();
    if (const int k = cols.indexOf(currentColumn()); k > 0) cols.move(k, 0);
    for (int c : cols) {
        if (c < 0 || c >= static_cast<int>(w->columns.size())) continue;
        const Column& col = w->columns[static_cast<size_t>(c)];
        if (!col.isPotential()) continue;
        if (change) {
            if (!col.reference) continue;
            const sing::ReferenceState& r = *col.reference;
            if (!like) like = &r;
            else if (r.measured.name != like->measured.name || r.measured.e0 != like->measured.e0 || r.pH != like->pH || r.kelvin != like->kelvin) continue;
        }
        out << c;
    }
    return out;
}

void WorksheetWindow::referenceActions(QMenu& m) {
    const QList<int> choose = potentialColumns(false), change = potentialColumns(true);
    if (choose.isEmpty()) return;  // not potentials
    m.addAction(tx("Scegli elettrodo di riferimento…"), this, [this] { referenceElectrode(false); });
    m.addAction(tx("Cambia elettrodo di riferimento…"), this, [this] { referenceElectrode(true); })->setEnabled(!change.isEmpty());
}

void WorksheetWindow::referenceElectrode(bool change) {
    const QList<int> cols = potentialColumns(change);
    if (cols.isEmpty()) return;
    ElectrodeDialog dlg(sheet()->columns[static_cast<size_t>(cols[0])], static_cast<int>(cols.size()), change, this);
    if (dlg.exec() != QDialog::Accepted) return;
    setReference(cols, dlg.electrode(), dlg.pH(), dlg.kelvin(), change);
}

void WorksheetWindow::setReference(const QList<int>& cols, const sing::Electrode& e, double pH, double kelvin, bool change) {
    edit([&](Worksheet& ws) {
        for (int c : cols) {
            Column& col = ws.columns[static_cast<size_t>(c)];
            if (change) col.changeReference(e, pH, kelvin);
            else col.chooseReference(e, pH, kelvin);
        }
    });
    emit statusMessage(QString(change ? tx("Potenziali convertiti: ora sono contro %1.") : tx("Potenziali misurati contro %1.")).arg(qs(e.name)));
}

void WorksheetWindow::fillRowNumbers() {
    QList<int> cols = selectedColumns();
    edit([&](Worksheet& w) {
        size_t n = std::max<size_t>(w.rowCount(), 1);
        for (int c : cols) {
            Column& col = w.columns[static_cast<size_t>(c)];
            col.formula.clear();
            col.kind = ColumnKind::Number;
            col.data.resize(n);
            col.lo.clear();
            for (size_t i = 0; i < n; ++i) col.data[i] = static_cast<double>(i + 1);
        }
    });
}

void WorksheetWindow::deleteRows() {
    std::set<int> rows;
    for (const QModelIndex& i : view_->selectionModel()->selectedIndexes())
        if (i.row() >= WorksheetModel::kMeta) rows.insert(static_cast<int>(model_->dataRow(i.row())));
    if (rows.empty()) return;
    edit([&](Worksheet& w) {
        for (Column& c : w.columns) {
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
                if (c.formula.empty()) c.eraseRow(static_cast<size_t>(*it));
                else c.eraseMaskRow(static_cast<size_t>(*it));
            }
        }
    });
}

void WorksheetWindow::insertRow() {
    QModelIndex cur = view_->currentIndex();
    if (!cur.isValid() || cur.row() < WorksheetModel::kMeta) return;
    size_t r = model_->dataRow(cur.row());
    edit([&](Worksheet& w) {
        for (Column& c : w.columns) {
            if (c.formula.empty()) c.insertRow(r);
            else c.insertMaskRow(r);
        }
    });
}

void WorksheetWindow::sortBy(bool ascending) {
    int key = currentColumn();
    Worksheet* w = sheet();
    if (!w || key < 0) return;
    edit([&](Worksheet& ws) {
        const Column& k = ws.columns[static_cast<size_t>(key)];
        size_t n = ws.rowCount();
        std::vector<size_t> idx(n);
        for (size_t i = 0; i < n; ++i) idx[i] = i;
        std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
            if (k.kind == ColumnKind::Text) return ascending ? k.textAt(a) < k.textAt(b) : k.textAt(a) > k.textAt(b);
            const sing::Quad x = k.quad(a), y = k.quad(b);
            if (isnan(x)) return false;
            if (isnan(y)) return true;
            return ascending ? x < y : x > y;
        });
        for (Column& c : ws.columns) {
            if (!c.masked.empty()) {
                std::set<size_t> now;
                for (size_t i = 0; i < n; ++i)
                    if (c.isMasked(idx[i])) now.insert(i);
                c.masked = std::move(now);
            }
            if (!c.formula.empty()) continue;
            if (c.kind == ColumnKind::Text) {
                std::vector<std::string> t(n);
                for (size_t i = 0; i < n; ++i) t[i] = c.textAt(idx[i]);
                c.text = t;
            } else {
                Column d = c;
                for (size_t i = 0; i < n; ++i) d.copyCell(i, c, idx[i]);
                c.data = d.data;
                c.lo = d.lo;
                c.cx = d.cx;
                if (c.reference) {
                    std::vector<sing::Quad> o(n, sing::Quad(sing::kNaN));
                    for (size_t i = 0; i < n; ++i)
                        if (idx[i] < c.reference->original.size()) o[i] = c.reference->original[idx[i]];
                    c.reference->original = o;
                }
            }
        }
    });
}

void WorksheetWindow::find() { find_->open(); }

void WorksheetWindow::filterColumn(int col) {
    if (isConstants()) return;
    if (col < 0) col = currentColumn();
    const Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return emit statusMessage(tx("Seleziona prima una colonna."));
    FilterDialog d(*w, col, this);
    if (d.exec() == QDialog::Accepted) setFilter(col, d.filter());
}

void WorksheetWindow::setFilter(int col, const std::optional<sing::Filter>& f) {
    edit([&](Worksheet& w) { w.columns[static_cast<size_t>(col)].filter = f; });
}

void WorksheetWindow::clearFilters() {
    if (!sheet() || !sheet()->hasFilter()) return;
    edit([](Worksheet& w) {
        for (Column& c : w.columns) c.filter.reset();
    });
}

void WorksheetWindow::copyFiltered() {
    if (!sheet() || !sheet()->hasFilter()) return emit statusMessage(tx("Il foglio non ha filtri."));
    emit sheetRequested(tables::copyVisible(project_, id_));
}

void WorksheetWindow::showFilters() {
    const Worksheet* w = sheet();
    filters_->setVisible(w && w->hasFilter());
    if (!w || !w->hasFilter()) return;
    QStringList all;
    for (const Column& c : w->columns)
        if (c.filter) all << qs(c.displayName()) + " " + prefs::inSheet(qs(sing::filterText(c)));
    const size_t n = w->rowCount();
    filterText_->setText(QString(tx("Righe mostrate: %1 di %2")).arg(n - w->filteredRows()).arg(n) + " · " + all.join("; ").toHtmlEscaped());
}

void WorksheetWindow::exportText() {
    Worksheet* w = sheet();
    if (!w) return;
    QString path = QFileDialog::getSaveFileName(this, tx("Esporta foglio"), qs(w->name) + ".txt",
                                                tx("Testo con tabulazioni (*.txt);;CSV con punto e virgola (*.csv)"));
    if (path.isEmpty()) return;
    QString err;
    if (!writeText(*w, path, &err)) QMessageBox::warning(this, tx("Esporta"), err);
    else emit statusMessage(tx("Foglio esportato in ") + path);
}

bool WorksheetWindow::writeText(const Worksheet& w, const QString& path, QString* err) {
    bool csv = path.endsWith(".csv", Qt::CaseInsensitive);
    QString sep = csv ? ";" : "\t";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *err = tx("Impossibile scrivere ") + path;
        return false;
    }
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    QStringList head;
    for (const Column& c : w.columns) head << qs(c.fileLabel());
    out << head.join(sep) << "\n";
    for (size_t r = 0; r < w.rowCount(); ++r) {
        QStringList cells;
        for (const Column& c : w.columns)
            cells << (c.kind == ColumnKind::Text ? qs(c.textAt(r)) : cellNumber(c, r, true));
        out << cells.join(sep) << "\n";
    }
    out.flush();
    if (out.status() == QTextStream::Ok && f.flush()) return true;
    *err = tx("Impossibile scrivere ") + path;  // full disk
    return false;
}

void WorksheetWindow::headerMenu(const QPoint& pos) {
    if (project_->isConstants(id_)) return;
    int c = view_->horizontalHeader()->logicalIndexAt(pos);
    if (c >= 0 && !view_->selectionModel()->isColumnSelected(c, {})) view_->selectColumn(c);
    QMenu m(this);
    QMenu* plot = m.addMenu(tx("Grafico"));
    plot->addAction(tx("Linea"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Line)); });
    plot->addAction(tx("Dispersione"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Scatter)); });
    plot->addAction(tx("Linea + simboli"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::LineSymbol)); });
    plot->addAction(tx("Colonne"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Columns)); });
    plot->addAction(tx("Mappa di colore…"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Map)); });
    plot->addAction(tx("Grafico 3D…"), this, [this] { emit plotRequested(kInSpace); });
    QMenu* roles = m.addMenu(tx("Imposta come"));
    for (ColumnRole r : {ColumnRole::X, ColumnRole::Y, ColumnRole::Z, ColumnRole::YErr, ColumnRole::XErr,
                         ColumnRole::Label, ColumnRole::None})
        roles->addAction(tx(sing::roleName(r)), this, [this, r] { setRole(r); });
    m.addSeparator();
    m.addAction(tx("Imposta valori (formula)…"), this, [this] { setColumnFormula(); });
    m.addAction(tx("Converti unità…"), this, [this] { convertUnits(); });
    m.addAction(tx("Proprietà colonna…"), this, [this] { columnProperties(); });
    referenceActions(m);
    m.addAction(tx("Riempi con numeri di riga"), this, &WorksheetWindow::fillRowNumbers);
    m.addSeparator();
    m.addAction(tx("Filtra…"), this, [this] { filterColumn(); });
    m.addAction(tx("Ordina il foglio (crescente)"), this, [this] { sortBy(true); });
    m.addAction(tx("Ordina il foglio (decrescente)"), this, [this] { sortBy(false); });
    m.addSeparator();
    m.addAction(tx("Aggiungi colonna"), this, &WorksheetWindow::addColumn);
    m.addAction(tx("Inserisci colonna"), this, &WorksheetWindow::insertColumn);
    m.addAction(tx("Elimina colonne"), this, &WorksheetWindow::deleteColumns);
    m.exec(view_->horizontalHeader()->mapToGlobal(pos));
}

void WorksheetWindow::cellMenu(const QPoint& pos) {
    QMenu m(this);
    m.addAction(tx("Copia"), this, &WorksheetWindow::copy);
    m.addAction(tx("Incolla"), this, &WorksheetWindow::paste);
    m.addAction(tx("Cancella"), this, &WorksheetWindow::clearSelection);
    const QModelIndex at = view_->indexAt(pos);
    m.addAction(tx("Riempi con questo valore"), this, [this, at] { fillWith(at); })->setEnabled(canFillWith(at));
    m.addSeparator();
    m.addAction(tx("Inserisci riga"), this, &WorksheetWindow::insertRow);
    m.addAction(tx("Elimina righe selezionate"), this, &WorksheetWindow::deleteRows);
    if (!project_->isConstants(id_)) {
        m.addSeparator();
        m.addAction(tx("Escludi da grafici e analisi"), this, [this] { maskSelection(true); })->setEnabled(canMask(true));
        m.addAction(tx("Includi di nuovo"), this, [this] { maskSelection(false); })->setEnabled(canMask(false));
        m.addSeparator();
        m.addAction(tx("Proprietà colonna…"), this, [this] { columnProperties(); });
        referenceActions(m);
    }
    m.exec(view_->viewport()->mapToGlobal(pos));
}
