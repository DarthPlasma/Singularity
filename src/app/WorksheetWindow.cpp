#include "app/Lang.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QHeaderView>
#include <QPainter>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>

#include "app/Dialogs.h"
#include "core/expr.h"
#include "core/textio.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

namespace {

// as files want it: always the decimal point
QString formatNumber(double v) {
    if (!std::isfinite(v)) return std::isnan(v) ? QString() : (v > 0 ? "∞" : "−∞");
    return QString::number(v, 'g', 10);
}

// as the sheet shows it (Impostazioni: point or comma)
QString showNumber(double v) { return prefs::inSheet(formatNumber(v)); }

bool readNumber(QString t, double& v) {
    t = t.trimmed();
    if (t.isEmpty()) return false;
    if (t.contains(',') && !t.contains('.')) t.replace(',', '.');
    bool ok = false;
    v = t.toDouble(&ok);
    return ok;
}

void trimTail(Column& c) {
    while (!c.data.empty() && std::isnan(c.data.back())) c.data.pop_back();
    while (!c.text.empty() && c.text.back().empty()) c.text.pop_back();
}

const QColor kMetaBg(236, 241, 248);
const QColor kErrBg(253, 222, 222);
const QColor kFormulaBg(255, 250, 230);

}  // namespace

// ================================================================= model

WorksheetModel::WorksheetModel(Project* p, quint64 id, QObject* parent)
    : QAbstractTableModel(parent), project_(p), id_(id) {}

int WorksheetModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid() || !sheet()) return 0;
    return kMeta + std::max<int>(static_cast<int>(sheet()->rowCount()) + 30, 60);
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
                if (role == Qt::DisplayRole && up.ok) return qs(up.unit.pretty());
                return qs(c.unit);
            case 2: return qs(c.comment);
            case 3: return qs(c.formula);
            }
        }
        if (role == Qt::BackgroundRole) {
            if (r == 1 && !up.ok) return kErrBg;
            if (r == 3 && !c.formulaError.empty()) return kErrBg;
            return kMetaBg;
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
        if (role == Qt::ForegroundRole && r == 3 && !c.formulaWarnings.empty()) return QColor(170, 90, 0);
        return {};
    }
    size_t row = static_cast<size_t>(r - kMeta);
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        if (c.kind == ColumnKind::Text) return qs(c.textAt(row));
        return showNumber(c.value(row));
    }
    if (role == Qt::TextAlignmentRole)
        return c.kind == ColumnKind::Text ? QVariant(Qt::AlignLeft | Qt::AlignVCenter) : QVariant(Qt::AlignRight | Qt::AlignVCenter);
    if (role == Qt::BackgroundRole && !c.formula.empty()) return kFormulaBg;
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
        p.setPen(QPen(QColor(150, 150, 150), 1));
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
        const Column& c = w->columns[static_cast<size_t>(section)];
        if (role == Qt::DisplayRole) return QString("%1(%2)").arg(qs(c.name), sing::roleTag(c.role));
        if (role == Qt::ToolTipRole) {
            QString t = qs(c.displayName()) + " — " + tx(sing::roleName(c.role));
            if (c.kind == ColumnKind::Text) t += " (testo)";
            return t;
        }
        return {};
    }
    if (role == Qt::DisplayRole) {
        const QString kNames[] = {tx("Nome lungo"), tx("Unità"), tx("Commento"), "F(x)="};
        if (section < kMeta) return kNames[section];
        return section - kMeta + 1;
    }
    if (role == Qt::BackgroundRole && section < kMeta) return kMetaBg;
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
        size_t row = static_cast<size_t>(r - kMeta);
        if (c.kind == ColumnKind::Text) {
            c.setText(row, ss(text));
        } else {
            double x;
            if (readNumber(text, x)) c.setValue(row, x);
            else if (text.trimmed().isEmpty()) { if (row < c.data.size()) c.data[row] = sing::kNaN; }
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
        trimTail(c);
    }
    project_->endEdit(id_);
    return true;
}

void WorksheetModel::refresh() {
    beginResetModel();
    endResetModel();
}

// ================================================================ window

WorksheetWindow::WorksheetWindow(Project* p, quint64 id, QWidget* parent)
    : QWidget(parent), project_(p), id_(id) {
    model_ = new WorksheetModel(p, id, this);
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
        if (cur.isValid()) view_->setCurrentIndex(model_->index(cur.row(), cur.column()));
    });

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(view_);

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

void WorksheetWindow::edit(const std::function<void(Worksheet&)>& f) {
    Worksheet* w = sheet();
    if (!w) return;
    project_->beginEdit(id_);
    f(*w);
    for (Column& c : w->columns) trimTail(c);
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
    if (w) r1 = std::min(r1, WorksheetModel::kMeta + static_cast<int>(w->rowCount()) - 1);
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
                double v;
                if (!cell.trimmed().isEmpty() && !readNumber(cell, v)) return false;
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
                size_t row = static_cast<size_t>(r - WorksheetModel::kMeta);
                if (c.kind == ColumnKind::Text) { c.setText(row, ss(cell)); continue; }
                double v;
                if (readNumber(cell, v)) c.setValue(row, v);
                else if (cell.trimmed().isEmpty()) c.setValue(row, sing::kNaN);
                else if (c.data.empty() || std::all_of(c.data.begin(), c.data.end(), [](double x) { return std::isnan(x); })) {
                    c.kind = ColumnKind::Text;
                    c.data.clear();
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
            size_t row = static_cast<size_t>(r - WorksheetModel::kMeta);
            if (c.kind == ColumnKind::Text) { if (row < c.text.size()) c.text[row].clear(); }
            else if (row < c.data.size()) c.data[row] = sing::kNaN;
        }
    });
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
    if (col < 0) col = currentColumn();
    Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return;
    ColumnDialog dlg(*w, col, this);
    if (dlg.exec() != QDialog::Accepted) return;
    edit([&](Worksheet& ws) { dlg.apply(ws); });
    emit statusMessage(qs(w->columns[static_cast<size_t>(col)].formulaError));
}

void WorksheetWindow::setColumnFormula(int col) {
    if (col < 0) col = currentColumn();
    Worksheet* w = sheet();
    if (!w || col < 0 || col >= static_cast<int>(w->columns.size())) return;
    ColumnDialog dlg(*w, col, this, true);
    if (dlg.exec() != QDialog::Accepted) return;
    edit([&](Worksheet& ws) { dlg.apply(ws); });
}

void WorksheetWindow::convertUnits(int col) {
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
        if (cc.formula.empty()) sing::convertValues(cc.data, from.unit, to.unit);
        cc.unit = ss(target.trimmed());
        cc.unitAuto = false;
    });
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
            for (size_t i = 0; i < n; ++i) col.data[i] = static_cast<double>(i + 1);
        }
    });
}

void WorksheetWindow::deleteRows() {
    std::set<int> rows;
    for (const QModelIndex& i : view_->selectionModel()->selectedIndexes())
        if (i.row() >= WorksheetModel::kMeta) rows.insert(i.row() - WorksheetModel::kMeta);
    if (rows.empty()) return;
    edit([&](Worksheet& w) {
        for (Column& c : w.columns) {
            if (!c.formula.empty()) continue;
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
                size_t r = static_cast<size_t>(*it);
                if (c.kind == ColumnKind::Text) { if (r < c.text.size()) c.text.erase(c.text.begin() + static_cast<long>(r)); }
                else if (r < c.data.size()) c.data.erase(c.data.begin() + static_cast<long>(r));
            }
        }
    });
}

void WorksheetWindow::insertRow() {
    QModelIndex cur = view_->currentIndex();
    if (!cur.isValid() || cur.row() < WorksheetModel::kMeta) return;
    size_t r = static_cast<size_t>(cur.row() - WorksheetModel::kMeta);
    edit([&](Worksheet& w) {
        for (Column& c : w.columns) {
            if (!c.formula.empty()) continue;
            if (c.kind == ColumnKind::Text) { if (r <= c.text.size()) c.text.insert(c.text.begin() + static_cast<long>(r), ""); }
            else if (r <= c.data.size()) c.data.insert(c.data.begin() + static_cast<long>(r), sing::kNaN);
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
            double x = k.value(a), y = k.value(b);
            if (std::isnan(x)) return false;
            if (std::isnan(y)) return true;
            return ascending ? x < y : x > y;
        });
        for (Column& c : ws.columns) {
            if (!c.formula.empty()) continue;
            if (c.kind == ColumnKind::Text) {
                std::vector<std::string> t(n);
                for (size_t i = 0; i < n; ++i) t[i] = c.textAt(idx[i]);
                c.text = t;
            } else {
                std::vector<double> d(n);
                for (size_t i = 0; i < n; ++i) d[i] = c.value(idx[i]);
                c.data = d;
            }
        }
    });
}

void WorksheetWindow::exportText() {
    Worksheet* w = sheet();
    if (!w) return;
    QString path = QFileDialog::getSaveFileName(this, tx("Esporta foglio"), qs(w->name) + ".txt",
                                                tx("Testo con tabulazioni (*.txt);;CSV con punto e virgola (*.csv)"));
    if (path.isEmpty()) return;
    bool csv = path.endsWith(".csv", Qt::CaseInsensitive);
    QString sep = csv ? ";" : "\t";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, tx("Esporta"), tx("Impossibile scrivere ") + path);
        return;
    }
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    QStringList head;
    for (const Column& c : w->columns) head << qs(c.axisLabel());
    out << head.join(sep) << "\n";
    for (size_t r = 0; r < w->rowCount(); ++r) {
        QStringList cells;
        for (const Column& c : w->columns)
            cells << (c.kind == ColumnKind::Text ? qs(c.textAt(r)) : formatNumber(c.value(r)));
        out << cells.join(sep) << "\n";
    }
    emit statusMessage(tx("Foglio esportato in ") + path);
}

void WorksheetWindow::headerMenu(const QPoint& pos) {
    int c = view_->horizontalHeader()->logicalIndexAt(pos);
    if (c >= 0 && !view_->selectionModel()->isColumnSelected(c, {})) view_->selectColumn(c);
    QMenu m(this);
    QMenu* plot = m.addMenu(tx("Grafico"));
    plot->addAction(tx("Linea"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Line)); });
    plot->addAction(tx("Dispersione"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Scatter)); });
    plot->addAction(tx("Linea + simboli"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::LineSymbol)); });
    plot->addAction(tx("Colonne"), this, [this] { emit plotRequested(static_cast<int>(SeriesStyle::Columns)); });
    QMenu* roles = m.addMenu(tx("Imposta come"));
    for (ColumnRole r : {ColumnRole::X, ColumnRole::Y, ColumnRole::Z, ColumnRole::YErr, ColumnRole::XErr,
                         ColumnRole::Label, ColumnRole::None})
        roles->addAction(tx(sing::roleName(r)), this, [this, r] { setRole(r); });
    m.addSeparator();
    m.addAction(tx("Imposta valori (formula)…"), this, [this] { setColumnFormula(); });
    m.addAction(tx("Converti unità…"), this, [this] { convertUnits(); });
    m.addAction(tx("Proprietà colonna…"), this, [this] { columnProperties(); });
    m.addAction(tx("Riempi con numeri di riga"), this, &WorksheetWindow::fillRowNumbers);
    m.addSeparator();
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
    m.addSeparator();
    m.addAction(tx("Inserisci riga"), this, &WorksheetWindow::insertRow);
    m.addAction(tx("Elimina righe selezionate"), this, &WorksheetWindow::deleteRows);
    m.addSeparator();
    m.addAction(tx("Proprietà colonna…"), this, [this] { columnProperties(); });
    m.exec(view_->viewport()->mapToGlobal(pos));
}
