#include "app/Results.h"

#include <QFormLayout>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/Batch.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

namespace analysis {

QString num(double v, int p) { return std::isfinite(v) ? QString::number(v, 'g', p) : QString("—"); }

Column& addCol(Worksheet* w, ColumnRole role, const QString& name, const std::string& unit, const std::vector<double>& data) {
    Column& c = w->addColumn(role, ss(name), unit);
    c.unitAuto = false;
    c.data = data;
    return c;
}

Column& addText(Worksheet* w, const QString& name, const QStringList& t) {
    Column& c = w->addColumn(ColumnRole::Label, ss(name));
    c.kind = ColumnKind::Text;
    for (const QString& s : t) c.text.push_back(ss(s));
    return c;
}

void finish(MainWindow& mw, Worksheet* w) {
    w->recalc();
    mw.project()->setModified();
    emit mw.project()->sheetChanged(w->id);
    mw.openSheet(w->id);
}

QString table(const QList<QStringList>& rows) {
    QString h = tx("<table cellspacing=4>");
    for (const QStringList& r : rows) {
        h += "<tr>";
        for (int k = 0; k < r.size(); ++k) h += (k == 0 ? "<td>" : tx("<td align=right>")) + r[k] + "</td>";
        h += "</tr>";
    }
    return h + "</table>";
}

GraphWindow* graphOf(MainWindow& mw, Worksheet* w, const QString& title,
                     const QList<std::tuple<int, int, SeriesStyle>>& series, bool logY) {
    GraphSpec* g = mw.project()->addGraph(title);
    LayerSpec& L = g->layers[0];
    L.title = title;
    L.y.log = logY;
    int k = 0;
    for (const auto& [xc, yc, style] : series) {
        SeriesSpec s;
        s.sheet = w->id;
        s.xCol = xc >= 0 ? w->columns[static_cast<size_t>(xc)].id : 0;
        s.yCol = w->columns[static_cast<size_t>(yc)].id;
        s.style = style;
        s.color = k == 0 ? QColor(31, 119, 180) : seriesColor(k + 2);
        s.width = 2;
        L.series.append(s);
        ++k;
    }
    L.legend = series.size() > 1;
    mw.project()->notifyGraph(g->id);
    return mw.openGraph(g->id);
}

void redrawn(MainWindow& mw, GraphWindow* g, const std::function<void(LayerSpec&)>& change) {
    LayerSpec& L = g->graph()->layers[0];
    change(L);
    struct Axis {
        double lo = HUGE_VAL, hi = -HUGE_VAL;
        void add(double v) { lo = std::min(lo, v), hi = std::max(hi, v); }
        double at(double v) const { return hi > lo ? (v - lo) / (hi - lo) : 0.5; }
    } X, Y[2];
    QVector<std::vector<QPointF>> all;
    int names = 0;
    for (const SeriesSpec& s : L.series) {
        names += s.inLegend;
        const Worksheet* w = mw.project()->sheet(s.sheet);
        const Column *x = w ? w->byId(s.xCol) : nullptr, *y = w ? w->byId(s.yCol) : nullptr;
        std::vector<QPointF> p;
        if (x && y)
            for (size_t k = 0; k < std::min(x->data.size(), y->data.size()); ++k)
                if (std::isfinite(x->data[k]) && std::isfinite(y->data[k])) p.emplace_back(x->data[k], y->data[k]);
        for (const QPointF& q : p) X.add(q.x()), Y[s.y2].add(q.y());
        all.append(p);
    }
    const double wide = 0.38, high = 0.05 + 0.07 * names;
    double least = HUGE_VAL;
    for (const QPointF corner : {QPointF(1, 0), QPointF(0, 0), QPointF(0, 1), QPointF(1, 1), QPointF(0.5, 0), QPointF(0.5, 1)}) {
        const QRectF box(corner.x() * (1 - wide), corner.y() * (1 - high), wide, high);
        double under = 0;
        for (int k = 0; k < all.size(); ++k) {
            const Axis& y = Y[L.series[k].y2];
            const auto& p = all[k];
            const int steps = p.size() == 2 ? 50 : 1;  // a line is all between its ends
            for (size_t j = 0; j < p.size(); ++j)
                for (int i = 0; i < (j + 1 < p.size() ? steps : 1); ++i) {
                    const QPointF q = steps > 1 && j + 1 < p.size() ? p[j] + (p[j + 1] - p[j]) * i / steps : p[j];
                    under += box.contains(X.at(q.x()), 1 - y.at(q.y()));
                }
        }
        if (under >= least) continue;
        least = under;
        L.legendAt = corner;
    }
    if (L.legendAt == QPointF(1, 0)) L.legendAt.reset();  // where it goes by itself
    mw.project()->notifyGraph(g->graphId());
}

Done& Done::add(const QString& name, const QString& unit, double value, double error) {
    values.append({name, unit, value, error});
    return *this;
}

void report(MainWindow& mw, const QString& title, const Done& d) {
    QList<QStringList> rows;
    for (const AnalysisResult& r : d.values)
        rows << QStringList{r.name.toHtmlEscaped(), num(r.value) + (std::isfinite(r.error) ? " ± " + num(r.error, 2) : QString()) + " " + qs(sing::parseUnit(ss(r.unit)).unit.pretty())};
    QString html = rows.isEmpty() ? QString() : table(rows);
    for (const QString& n : d.notes) html += "<span style='color:#a60'>" + n.toHtmlEscaped() + "</span><br>";
    mw.log(title, html);
}

QString sheetName(const Done& d, const Project& p, int k) { return k < d.sheets.size() && p.sheet(d.sheets[k]) ? qs(p.sheet(d.sheets[k])->name) : QString(); }

double toSI(const Column& c, double v, const char* unit) {
    const sing::Unit u = c.parsedUnit().unit, want = sing::parseUnit(unit).unit;
    return u.isPlain() ? v * want.factor : u.toSI(v);
}

bool isA(const Column& c, std::initializer_list<const char*> units) {
    const auto u = c.parsedUnit();
    if (!u.ok) return false;
    for (const char* t : units)
        if (u.unit.dim == sing::parseUnit(t).unit.dim) return true;
    return false;
}

QDoubleSpinBox* number(double lo, double hi, double v, int decimals, const QString& suffix) {
    auto* b = new QDoubleSpinBox;
    b->setRange(lo, hi);
    b->setDecimals(decimals);
    b->setValue(v);
    b->setSuffix(suffix);
    return b;
}

QDialogButtonBox* finishForm(QDialog* d, QFormLayout* f, const std::function<void()>& run) {
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    f->activate();  // the texts that wrap have their height at this width
    const int wide = f->sizeHint().width();
    d->resize(wide, std::max(f->sizeHint().height(), f->heightForWidth(wide)));
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    QObject::connect(bb, &QDialogButtonBox::accepted, d, [d, run] {
        try {
            run();
            d->accept();
        } catch (const std::exception& e) {
            QMessageBox::warning(d, d->windowTitle(), QString::fromUtf8(e.what()));  // the choices stay there
        }
    });
    return bb;
}

QComboBox* columnBox(const Worksheet& w, const std::function<bool(const Column&)>& likely, bool optional) {
    auto* b = new QComboBox;
    if (optional) b->addItem(tx("nessuna"), -1);
    int found = -1;
    for (size_t k = 0; k < w.columns.size(); ++k) {
        const Column& c = w.columns[k];
        if (c.kind != ColumnKind::Number) continue;
        b->addItem(qs(c.name) + " — " + qs(c.axisLabel()), static_cast<int>(k));
        if (found < 0 && likely(c)) found = b->count() - 1;
    }
    b->setCurrentIndex(found >= 0 ? found : 0);
    return b;
}

// ================================================================== curves

CurveTable::CurveTable(MainWindow& mw, const QString& value, const std::function<bool(const Column&, const Column&)>& fits) : p_(mw.project()) {
    setHeaderLabels(value.isEmpty() ? QStringList{tx("Curva"), "X", tx("Foglio")} : QStringList{tx("Curva"), "X", tx("Foglio"), value});
    setRootIsDecorated(false);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    const WorksheetWindow* active = mw.lastSheetWindow();
    const quint64 now = active ? active->sheetId() : 0;
    const QList<int> chosen = active ? active->selectedColumns() : QList<int>();
    int ticked = 0;
    for (const auto& w : p_->sheets)
        for (size_t k = 0; k < w->columns.size(); ++k) {
            const Column& c = w->columns[k];
            if (c.role != ColumnRole::Y || c.kind != ColumnKind::Number || c.data.empty()) continue;
            const int x = w->xFor(static_cast<int>(k));
            if (x < 0 || (fits && !fits(w->columns[static_cast<size_t>(x)], c))) continue;
            auto* it = new QTreeWidgetItem(this, {qs(c.name) + " — " + qs(c.comment.empty() ? c.displayName() : c.comment), qs(w->columns[static_cast<size_t>(x)].displayName()), qs(w->name), ""});
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
            const bool on = w->id == now && chosen.contains(static_cast<int>(k));
            it->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
            ticked += on;
            refs_.append({w->id, x, static_cast<int>(k), 0, {}});
        }
    if (ticked < 2)  // one column is only where the cursor was: all those of the sheet, or of all the sheets
        for (int pass = 0; pass < 2 && ticked < 2; ++pass)
            for (int k = 0; k < refs_.size(); ++k)
                if (pass == 1 || refs_[k].sheet == now) topLevelItem(k)->setCheckState(0, Qt::Checked), ++ticked;
    if (!value.isEmpty()) guess();
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    setMinimumSize(560, 170);
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int c) {
        if (c == 3) editItem(it, 3);
    });
    connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int c) {
        if (c == 3) editItem(it, 3);
    });
    connect(this, &QTreeWidget::itemChanged, this, [this, value](QTreeWidgetItem*, int c) {
        if (c == 0 && !value.isEmpty()) guess();
        emit changed();
    });
}

// The number that changes among the names, where none was written.
void CurveTable::guess() {
    const QSignalBlocker quiet(this);
    QVector<int> on;
    for (int k = 0; k < refs_.size(); ++k)
        if (topLevelItem(k)->checkState(0) == Qt::Checked) on << k;
    for (int from = 0; from < 3; ++from) {
        QStringList names;
        for (int k : on) {
            const Worksheet* w = p_->sheet(refs_[k].sheet);
            const Column& c = w->columns[static_cast<size_t>(refs_[k].y)];
            names << qs(from == 0 ? c.comment : from == 1 ? c.longName : w->name);
        }
        const auto v = batch::numbersIn(names);
        if (v.empty()) continue;
        for (int j = 0; j < on.size(); ++j)
            if (topLevelItem(on[j])->text(3).isEmpty()) topLevelItem(on[j])->setText(3, QString::number(v[static_cast<size_t>(j)]));
        return;
    }
}

QVector<CurveRef> CurveTable::curves(bool needValue) const {
    QVector<CurveRef> out;
    for (int k = 0; k < refs_.size(); ++k) {
        const QTreeWidgetItem* it = topLevelItem(k);
        if (it->checkState(0) != Qt::Checked) continue;
        CurveRef r = refs_[k];
        r.name = it->text(0).section(" — ", 1);
        bool ok = true;
        if (columnCount() > 3) r.value = it->text(3).trimmed().replace(',', '.').toDouble(&ok);
        if (needValue && (!ok || r.value <= 0)) throw std::invalid_argument(ss(QString(tx("Scrivi il valore di «%1» nella colonna «%2».")).arg(it->text(0), headerItem()->text(3))));
        out.append(r);
    }
    return out;
}

void points(const Project& p, const CurveRef& r, std::vector<double>& x, std::vector<double>& y) {
    const Worksheet* w = p.sheet(r.sheet);
    x = w->columns[static_cast<size_t>(r.x)].kept();
    y = w->columns[static_cast<size_t>(r.y)].kept();
    const size_t n = std::min(x.size(), y.size());
    x.resize(n);
    y.resize(n);
}

QStringList labelsOf(const Project& p, const QVector<CurveRef>& curves) {
    QStringList out;
    QSet<QString> names;
    QSet<quint64> sheets;
    for (const CurveRef& k : curves) names.insert(k.name), sheets.insert(k.sheet);
    if (curves.size() > 1 && names.size() == 1 && sheets.size() == curves.size()) {
        for (const CurveRef& k : curves) out << qs(p.sheet(k.sheet)->name);
        return out;
    }
    for (const CurveRef& k : curves) {
        QString l = k.name;
        for (const CurveRef& other : curves)
            if (&other != &k && other.name == k.name) l = k.name + " (" + qs(p.sheet(k.sheet)->name) + ")";
        out << l;
    }
    return out;
}

Worksheet* rowsTable(MainWindow& mw, const QString& sheet, const QString& title, const QVector<CurveRef>& curves, const std::vector<Row>& rows, Done& d) {
    Project* p = mw.project();
    const QStringList labels = labelsOf(*p, curves);
    struct Quantity {
        QString name, unit;
        std::vector<double> v, e;
    };
    std::vector<Quantity> all;
    QStringList from, why;
    std::vector<double> count, value;
    bool numbered = false;
    for (size_t j = 0; j < rows.size(); ++j) {
        const CurveRef& c = curves[static_cast<int>(j)];
        from << qs(p->sheet(c.sheet)->name);
        why << rows[j].why;
        count.push_back(static_cast<double>(j + 1));
        value.push_back(c.value);
        numbered = numbered || c.value != 0;
        if (!rows[j].why.isEmpty()) d.notes << labels[static_cast<int>(j)] + ": " + rows[j].why;
        for (const AnalysisResult& r : rows[j].values) {
            auto q = std::find_if(all.begin(), all.end(), [&](const Quantity& x) { return x.name == r.name; });
            if (q == all.end()) q = all.insert(all.end(), {r.name, r.unit, std::vector<double>(rows.size(), NAN), std::vector<double>(rows.size(), NAN)});
            q->v[j] = r.value;
            q->e[j] = r.error;
            d.add(r.name + ", " + labels[static_cast<int>(j)], r.unit, r.value, r.error);
        }
    }
    Worksheet* w = p->addSheet(sheet);
    addCol(w, ColumnRole::X, numbered ? tx("Valore") : QString("N"), "", numbered ? value : count);
    addText(w, tx("Curva"), labels);
    addText(w, tx("Foglio"), from);
    if (std::any_of(why.begin(), why.end(), [](const QString& s) { return !s.isEmpty(); })) addText(w, tx("Nota"), why);
    QStringList head{""};
    for (const Quantity& q : all) {
        addCol(w, ColumnRole::Y, q.name, ss(q.unit), q.v);
        const bool known = std::any_of(q.e.begin(), q.e.end(), [](double v) { return std::isfinite(v); });
        if (known) addCol(w, ColumnRole::YErr, tx("Errore ") + q.name, ss(q.unit), q.e);
        const QString u = qs(sing::parseUnit(ss(q.unit)).unit.pretty());
        head << "<b>" + q.name.toHtmlEscaped() + (u.isEmpty() ? QString() : " (" + u + ")") + "</b>";
    }
    finish(mw, w);
    QList<QStringList> lines{head};
    for (size_t j = 0; j < rows.size(); ++j) {
        QStringList l{labels[static_cast<int>(j)].toHtmlEscaped()};
        for (const Quantity& q : all) l << num(q.v[j], 4) + (std::isfinite(q.e[j]) ? " ± " + num(q.e[j], 2) : QString());
        lines << l;
    }
    QString html = table(lines);
    for (const QString& n : d.notes) html += "<span style='color:#a60'>" + n.toHtmlEscaped() + "</span><br>";
    mw.log(title, html);
    d.sheets << w->id;
    return w;
}

void colourPairs(LayerSpec& L) {
    L.title.clear();
    for (int k = 0; k < L.series.size(); ++k) {
        L.series[k].color = seriesColor(k / 2);
        L.series[k].inLegend = k % 2 == 0;
        L.series[k].width = 1.5;
        L.series[k].symbolSize = 4.5;
    }
}

}  // namespace analysis
