#include "app/Batch.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <utility>

#include "app/AnalysisView.h"
#include "app/EisWindow.h"
#include "app/PeaksWindow.h"
#include "app/ImpedanceGraph.h"
#include "app/Lang.h"
#include "app/MainWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

namespace batch {

namespace {

constexpr int kId = Qt::UserRole;

QStringList keys(const QString& kind) { return kind == "eis" ? QStringList{"f", "re", "im"} : QStringList{"x", "y"}; }
quint64 number(const QJsonObject& o, const char* k) { return o[k].toString().toULongLong(); }

QString kindName(const QString& kind) {
    return kind == "eis" ? tx("Impedenza") : kind == "volt" ? tx("Voltammetria") : kind == "peaks" ? tx("Picchi") : tx("Cromatografia");
}

// The sheets where the windows write their results are not data.
std::set<quint64> logSheets(const Project& p) {
    std::set<quint64> out;
    for (const auto& a : p.analyses) out.insert(number(a->state, "logSheet"));
    return out;
}

// The state of an analysis moved to another sheet, without its results.
QJsonObject moved(const Project& p, const AnalysisSpec& a, const Worksheet& to, const Match& m, bool fresh, QString* problem) {
    QJsonObject o = a.state;
    const Worksheet& from = *p.sheet(number(a.state, "sheet"));
    o["sheet"] = QString::number(to.id);
    for (auto it = m.columns.begin(); it != m.columns.end(); ++it) o[it.key()] = QString::number(to.columns[static_cast<size_t>(it.value())].id);
    for (const char* k : {"stderr", "chi2r", "kk", "result", "data"}) o.remove(k);
    if (a.kind == "eis") return o;

    o["computed"] = false;
    o["logSheet"] = "0";
    o["logCount"] = 0;
    // the unit written in the window goes with the numbers of the first sheet
    auto unitOf = [&](const char* key, const char* unit) {
        const Column& c = to.columns[static_cast<size_t>(m.columns[key])];
        const QString old = o[unit].toString();
        if (!c.unit.empty()) o[unit] = qs(c.unit);
        const int i = from.indexOf(number(a.state, key));
        // corrected by hand there, and the same column here: corrected here too
        if (i >= 0 && from.columns[static_cast<size_t>(i)].unit == c.unit) o[unit] = old;
        const auto u = sing::parseUnit(ss(old)), v = sing::parseUnit(ss(o[unit].toString()));
        return u.ok && v.ok && u.unit.compatible(v.unit) ? u.unit.factor / v.unit.factor : 1.0;
    };
    const double k = unitOf("x", "xUnit");
    unitOf("y", "yUnit");
    double lo = INFINITY, hi = -INFINITY;
    for (double v : to.columns[static_cast<size_t>(m.columns["x"])].kept())
        if (std::isfinite(v)) lo = std::min(lo, v), hi = std::max(hi, v);
    bool outside = false;
    auto scaled = [&](const QJsonValue& v) {
        QJsonArray out;
        for (const auto& x : v.toArray()) {
            const double t = x.toDouble() * k, slack = 0.005 * (hi - lo);
            outside = outside || !(t >= lo - slack && t <= hi + slack);
            out.append(t);
        }
        return out;
    };
    if (a.kind == "volt") o["anchors"] = scaled(o["anchors"]);
    else if (a.kind == "peaks") {
        o["peaks"] = scaled(o["peaks"]);
        const bool lost = std::exchange(outside, false);
        o["points"] = scaled(o["points"]);
        for (const char* e : {"lo", "hi"}) {  // written by hand
            bool ok = false;
            const double v = o[e].toString().trimmed().replace(',', '.').toDouble(&ok);
            if (ok) o[e] = QString::number(v * k, 'g', 12);
        }
        if (lost && !fresh) *problem = tx("i picchi sono fuori dai dati");
    } else {
        QJsonArray zones;
        for (const auto& v : o["zones"].toArray()) {
            QJsonObject z = v.toObject();
            z["base"] = scaled(z["base"]);
            z["tops"] = scaled(z["tops"]);
            zones.append(z);
        }
        o["zones"] = zones;
        o["pending"] = QJsonArray();
    }
    if (outside) *problem = tx("i punti della linea di base sono fuori dai dati");
    return o;
}

// What the window could not take as asked: it would be another measure.
QString refused(const QString& kind, const QJsonObject& asked, const QJsonObject& got) {
    if (kind != "volt") return {};
    for (const char* k : {"work", "background"})
        if (asked[k].toInt() != got[k].toInt()) return tx("non ha la scansione scelta");
    const QJsonArray a = asked["anchors"].toArray(), b = got["anchors"].toArray();
    if (a.size() != b.size()) return tx("i punti della linea di base sono fuori dai dati");
    double lo = INFINITY, hi = -INFINITY, off = 0;
    for (int i = 0; i < a.size(); ++i) {
        lo = std::min(lo, a[i].toDouble());
        hi = std::max(hi, a[i].toDouble());
        off = std::max(off, std::fabs(a[i].toDouble() - b[i].toDouble()));
    }
    return off > 0.05 * (hi - lo) ? tx("i punti della linea di base sono fuori dai dati") : QString();
}

void tickAll(QTreeWidget* t, bool on) {
    for (int i = 0; i < t->topLevelItemCount(); ++i)
        if (QTreeWidgetItem* it = t->topLevelItem(i); it->flags() & Qt::ItemIsEnabled) it->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
}

QVector<quint64> ticked(const QTreeWidget* t) {
    QVector<quint64> out;
    for (int i = 0; i < t->topLevelItemCount(); ++i)
        if (const QTreeWidgetItem* it = t->topLevelItem(i); it->checkState(0) == Qt::Checked) out << it->data(0, kId).toULongLong();
    return out;
}

// The list, the buttons for all and none, OK and Annulla.
void finish(QDialog* d, QVBoxLayout* lay, QTreeWidget* list, const QString& okText) {
    list->setRootIsDecorated(false);
    list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    list->header()->setStretchLastSection(true);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* ok = bb->button(QDialogButtonBox::Ok);
    ok->setText(okText);
    auto* all = bb->addButton(tx("Tutti"), QDialogButtonBox::ResetRole);
    auto* none = bb->addButton(tx("Nessuno"), QDialogButtonBox::ResetRole);
    QObject::connect(all, &QPushButton::clicked, d, [list] { tickAll(list, true); });
    QObject::connect(none, &QPushButton::clicked, d, [list] { tickAll(list, false); });
    QObject::connect(bb, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    QObject::connect(list, &QTreeWidget::itemChanged, d, [ok, list] { ok->setEnabled(!ticked(list).isEmpty()); });
    ok->setEnabled(!ticked(list).isEmpty());
    lay->addWidget(list);
    lay->addWidget(bb);
    d->resize(680, 460);
}

}  // namespace

bool hasResult(const Project& p, const AnalysisSpec& a) {
    if (!p.sheet(number(a.state, "sheet"))) return false;
    if (a.kind == "eis") return a.state.contains("stderr");
    if (a.kind == "volt") return a.state["computed"].toBool();
    if (a.kind == "peaks") return !a.state["peaks"].toArray().isEmpty();
    return a.kind == "chrom" && !a.state["zones"].toArray().isEmpty();
}

Match match(const Project& p, const AnalysisSpec& a, const Worksheet& to) {
    Match m;
    const Worksheet* from = p.sheet(number(a.state, "sheet"));
    if (!from) return m;
    std::set<int> used;
    m.sure = true;
    const int n = static_cast<int>(to.columns.size());
    for (const QString& key : keys(a.kind)) {
        const int i = from->indexOf(a.state[key].toString().toULongLong());
        if (i < 0) return m;
        const Column& c = from->columns[static_cast<size_t>(i)];
        const auto u = c.parsedUnit();
        auto like = [&](int k) {
            const Column& d = to.columns[static_cast<size_t>(k)];
            const auto v = d.parsedUnit();
            return !used.count(k) && d.kind == ColumnKind::Number && !d.data.empty() && u.ok == v.ok && c.unit.empty() == d.unit.empty() &&
                   (u.ok ? u.unit.dim == v.unit.dim : c.unit == d.unit);
        };
        int at = i < n && like(i) ? i : -1;
        if (at < 0) m.sure = false;
        else if (to.columns.size() != from->columns.size() && to.columns[static_cast<size_t>(at)].longName != c.longName) m.sure = false;
        for (int k = 0; at < 0 && k < n; ++k)
            if (!c.longName.empty() && to.columns[static_cast<size_t>(k)].longName == c.longName && like(k)) at = k;
        // by its unit only, if it has one
        for (int k = 0; at < 0 && k < n && !c.unit.empty(); ++k)
            if (like(k)) at = k;
        if (at < 0) {
            m.why = QString(tx("manca una colonna come «%1»")).arg(qs(c.displayName()));
            return m;
        }
        const Column& d = to.columns[static_cast<size_t>(at)];
        if (c.reference && d.reference && c.reference->shown.name != d.reference->shown.name) {
            m.why = tx("altro elettrodo di riferimento");
            return m;
        }
        used.insert(at);
        m.columns[key] = at;
    }
    m.ok = true;
    return m;
}

Outcome repeat(MainWindow& mw, quint64 source, const QVector<quint64>& sheets, bool fresh) {
    Outcome out;
    Project* p = mw.project();
    emit p->aboutToWrite();
    const AnalysisSpec* found = p->analysis(source);
    if (!found) return out;
    const AnalysisSpec a = *found;
    QProgressDialog prog(tx("Analisi in corso…"), tx("Interrompi"), 0, static_cast<int>(sheets.size()), &mw);
    prog.setWindowModality(Qt::WindowModal);
    prog.setMinimumDuration(400);
    for (int i = 0; i < sheets.size(); ++i) {
        prog.setValue(i);
        if (prog.wasCanceled()) {
            out.stopped = true;
            break;
        }
        const Worksheet* w = p->sheet(sheets[i]);
        if (!w) continue;
        const Match m = match(*p, a, *w);
        if (!m.ok) continue;
        prog.setLabelText(QString(tx("Analisi di «%1»…")).arg(qs(w->name)));
        QString problem;
        const QJsonObject asked = moved(*p, a, *w, m, fresh, &problem);
        // a window never shown: the analysis is opened only if the user wants
        std::unique_ptr<QWidget> widget(mw.makeView(a.kind, w->id));
        auto* view = dynamic_cast<AnalysisView*>(widget.get());
        if (!view) continue;
        view->restore(asked);
        if (problem.isEmpty()) problem = refused(a.kind, asked, view->state());
        if (problem.isEmpty()) {
            if (auto* e = qobject_cast<EisWindow*>(widget.get());
                e && fresh && impedance::read(*w, m.columns["f"], m.columns["re"], m.columns["im"], asked["sign"].toInt()).error.isEmpty())
                e->guess();
            if (auto* k = qobject_cast<PeaksWindow*>(widget.get()); k && fresh) k->search();
            const bool ok = view->run([&](int, int) {
                prog.setValue(i);  // lets the button work
                return !prog.wasCanceled();
            }, &problem);
            if (!ok && problem.isEmpty()) {
                out.stopped = true;
                break;
            }
        }
        AnalysisSpec* made = p->addAnalysis(a.kind, kindName(a.kind) + " " + qs(w->name));
        made->state = view->state();
        out.analyses << made->id;
        if (!problem.isEmpty()) out.notes[made->id] = problem;
    }
    prog.close();
    p->setModified();
    return out;
}

std::vector<double> numbersIn(const QStringList& names) {
    // a minus only after a space or a sign: "cella-5" is the fifth, "a -5 mV" is negative
    static const QRegularExpression re(QStringLiteral("(?<![^\\s_(=])[-+]\\d+(?:[.,]\\d+)?|\\d+(?:[.,]\\d+)?"));
    std::vector<double> out;
    if (names.size() < 2) return out;
    QString text;
    QVector<QStringList> all;
    for (const QString& n : names) {
        QStringList v;
        for (auto it = re.globalMatch(n); it.hasNext();) v << it.next().captured().replace(',', '.');
        QString rest = n;
        rest.replace(re, "#");
        if (all.isEmpty()) text = rest;
        if (rest != text) return out;
        all << v;
    }
    int which = -1;
    for (int k = 0; k < all[0].size(); ++k)
        if (std::any_of(all.begin(), all.end(), [&](const QStringList& v) { return v[k] != all[0][k]; })) {
            if (which >= 0) return out;
            which = k;
        }
    if (which >= 0)
        for (const QStringList& v : all) out.push_back(v[which].toDouble());
    return out;
}

Worksheet* summary(MainWindow& mw, const QVector<quint64>& analyses, const QMap<quint64, QString>& notes) {
    Project* p = mw.project();
    emit p->aboutToWrite();
    struct Quantity {
        QString name, unit;
        std::vector<double> value, error;
    };
    std::vector<Quantity> table;
    QStringList sheets, remarks;
    QString kind;
    for (quint64 id : analyses) {
        const AnalysisSpec* a = p->analysis(id);
        if (!a) continue;
        std::unique_ptr<QWidget> widget(mw.makeView(a->kind, number(a->state, "sheet")));
        auto* view = dynamic_cast<AnalysisView*>(widget.get());
        if (!view) continue;
        view->restore(a->state);
        const size_t row = static_cast<size_t>(sheets.size());
        const Worksheet* w = p->sheet(number(a->state, "sheet"));
        kind = a->kind;
        sheets << (w ? qs(w->name) : a->name);
        const auto results = view->results();
        QStringList remark;
        if (notes.contains(id)) remark << notes[id];
        else if (results.isEmpty()) remark << tx("senza risultati: da rifare");
        std::set<QString> here;
        for (const AnalysisResult& r : results) {
            QString name = r.name;
            for (int k = 2; here.count(name); ++k) name = QString("%1 (%2)").arg(r.name).arg(k);
            here.insert(name);
            auto q = std::find_if(table.begin(), table.end(), [&](const Quantity& t) { return t.name == name; });
            if (q == table.end()) q = table.insert(table.end(), {name, r.unit, {}, {}});
            double k = 1;
            if (r.unit != q->unit) {
                const auto u = sing::parseUnit(ss(r.unit)), v = sing::parseUnit(ss(q->unit));
                k = u.ok && v.ok && u.unit.compatible(v.unit) ? u.unit.factor / v.unit.factor : NAN;
                if (std::isnan(k)) remark << QString(tx("%1 è in un'altra unità (%2)")).arg(name, r.unit);
            }
            q->value.resize(row + 1, NAN);
            q->error.resize(row + 1, NAN);
            q->value[row] = r.value * k;
            q->error[row] = r.error * k;
        }
        remarks << remark.join("; ");
    }
    if (table.empty()) return nullptr;
    const size_t rows = static_cast<size_t>(sheets.size());
    Worksheet* w = p->addSheet(tx("Riassunto ") + kindName(kind));
    const std::vector<double> named = numbersIn(sheets);
    auto add = [&](ColumnRole role, const QString& name, const QString& unit) -> Column& {
        Column& c = w->addColumn(role, ss(name), ss(unit));
        c.unitAuto = false;
        return c;
    };
    Column& x = add(ColumnRole::X, named.empty() ? QString("N") : tx("Numero nel nome"), "");
    x.data = named;
    for (size_t i = 0; named.empty() && i < rows; ++i) x.data.push_back(static_cast<double>(i + 1));
    auto text = [&](const QString& name, const QStringList& v) {
        Column& c = add(ColumnRole::Label, name, "");
        c.kind = ColumnKind::Text;
        for (const QString& t : v) c.text.push_back(ss(t));
    };
    text(tx("Foglio"), sheets);
    if (std::any_of(remarks.begin(), remarks.end(), [](const QString& r) { return !r.isEmpty(); })) text(tx("Nota"), remarks);
    for (Quantity& q : table) {
        q.value.resize(rows, NAN);
        q.error.resize(rows, NAN);
        add(ColumnRole::Y, q.name, q.unit).data = q.value;
        if (std::any_of(q.error.begin(), q.error.end(), [](double v) { return std::isfinite(v); }))
            add(ColumnRole::YErr, tx("Errore ") + q.name, q.unit).data = q.error;
    }
    w->recalc();
    p->setModified();
    emit p->sheetChanged(w->id);
    mw.openSheet(w->id);
    return w;
}

void repeatAsking(MainWindow& mw, quint64 source) {
    Project* p = mw.project();
    emit p->aboutToWrite();
    if (source && p->analysis(source) && !hasResult(*p, *p->analysis(source))) source = 0;
    if (std::none_of(p->analyses.begin(), p->analyses.end(), [&](const auto& a) { return hasResult(*p, *a); })) {
        QMessageBox::information(&mw, tx("Ripeti su più fogli"),
                                 tx("Fai prima l'analisi su un foglio: un fit di impedenza, un picco di voltammetria o i picchi di un cromatogramma. Poi si ripete sugli altri. Per i fit, Tafel e Butler-Volmer ci sono i comandi «su più curve»."));
        return;
    }
    RepeatDialog dlg(*p, source, &mw);
    if (dlg.exec() != QDialog::Accepted) return;
    const Outcome o = repeat(mw, dlg.source(), dlg.sheets(), dlg.fresh());
    if (o.analyses.isEmpty()) return mw.status(tx("Analisi interrotte."));
    summary(mw, QVector<quint64>{dlg.source()} + o.analyses, o.notes);
    QString html = QString(tx("%1 analisi, %2 da controllare.")).arg(o.analyses.size()).arg(o.notes.size());
    for (auto it = o.notes.begin(); it != o.notes.end(); ++it) html += "<br>" + p->analysis(it.key())->name.toHtmlEscaped() + ": " + it.value().toHtmlEscaped();
    mw.log(tx("Analisi su più fogli"), html);
    mw.status(o.stopped ? QString(tx("Interrotto dopo %1 analisi.")).arg(o.analyses.size())
                        : QString(tx("%1 analisi, %2 da controllare.")).arg(o.analyses.size()).arg(o.notes.size()));
}

void summaryAsking(MainWindow& mw) {
    Project* p = mw.project();
    emit p->aboutToWrite();
    if (std::none_of(p->analyses.begin(), p->analyses.end(), [&](const auto& a) { return hasResult(*p, *a); })) {
        QMessageBox::information(&mw, tx("Tabella riassuntiva"), tx("Nel progetto non ci sono analisi con un risultato."));
        return;
    }
    SummaryDialog dlg(*p, &mw);
    if (dlg.exec() == QDialog::Accepted) summary(mw, dlg.analyses());
}

// ============================================================= RepeatDialog

RepeatDialog::RepeatDialog(const Project& p, quint64 source, QWidget* parent) : QDialog(parent), p_(p) {
    setWindowTitle(tx("Ripeti su più fogli"));
    source_ = new QComboBox;
    for (const auto& a : p.analyses)
        if (hasResult(p, *a)) source_->addItem(a->name, QVariant::fromValue<quint64>(a->id));
    if (source) source_->setCurrentIndex(std::max(0, source_->findData(QVariant::fromValue<quint64>(source))));
    list_ = new QTreeWidget;
    list_->setHeaderLabels({tx("Foglio"), tx("Colonne"), tx("Stato")});
    fresh_ = new QCheckBox;
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Analisi da ripetere:"), source_);
    form->addRow("", fresh_);
    auto* help = new QLabel(tx("Ogni foglio spuntato avrà la sua analisi, con le stesse scelte. Alla fine una tabella le riassume."));
    help->setWordWrap(true);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(help);
    lay->addLayout(form);
    fill();
    connect(source_, &QComboBox::currentIndexChanged, this, &RepeatDialog::fill);
    finish(this, lay, list_, tx("Ripeti"));
}

void RepeatDialog::fill() {
    list_->clear();
    const AnalysisSpec* a = p_.analysis(source());
    if (!a) return;
    fresh_->setVisible(a->kind == "eis" || a->kind == "peaks");
    fresh_->setText(a->kind == "peaks" ? tx("Cerca di nuovo i picchi su ogni foglio") : tx("Stima da capo i valori iniziali di ogni fit"));
    fresh_->setToolTip(a->kind == "peaks" ? tx("Senza la spunta ogni fit parte dai picchi dell'analisi scelta, e la tabella li mette in fila.")
                                          : tx("Senza la spunta ogni fit parte dai parametri dell'analisi scelta."));
    const std::set<quint64> logs = logSheets(p_);
    QList<QTreeWidgetItem*> unfit;  // at the end
    for (const auto& w : p_.sheets) {
        if (w->id == number(a->state, "sheet") || logs.count(w->id)) continue;
        const Match m = match(p_, *a, *w);
        QStringList columns;
        for (const QString& k : keys(a->kind))
            if (m.ok) columns << qs(w->columns[static_cast<size_t>(m.columns[k])].displayName());
        QString already;
        for (const auto& b : p_.analyses)
            if (b->kind == a->kind && number(b->state, "sheet") == w->id) already = b->name;
        auto* it = new QTreeWidgetItem({qs(w->name), columns.join(", "), !m.ok ? m.why : already.isEmpty() ? QString() : QString(tx("già in «%1»")).arg(already)});
        it->setData(0, kId, QVariant::fromValue<quint64>(w->id));
        it->setCheckState(0, m.ok && m.sure && already.isEmpty() ? Qt::Checked : Qt::Unchecked);
        if (!m.ok) it->setFlags(it->flags() & ~Qt::ItemIsEnabled);
        if (m.ok) list_->addTopLevelItem(it);
        else unfit << it;
    }
    list_->addTopLevelItems(unfit);
}

quint64 RepeatDialog::source() const { return source_->currentData().toULongLong(); }
QVector<quint64> RepeatDialog::sheets() const { return ticked(list_); }
bool RepeatDialog::fresh() const { return fresh_->isVisibleTo(this) && fresh_->isChecked(); }

// ============================================================ SummaryDialog

SummaryDialog::SummaryDialog(const Project& p, QWidget* parent) : QDialog(parent), p_(p) {
    setWindowTitle(tx("Tabella riassuntiva"));
    kind_ = new QComboBox;
    for (const char* k : {"eis", "volt", "chrom", "peaks"})
        if (std::any_of(p.analyses.begin(), p.analyses.end(), [&](const auto& a) { return a->kind == k && hasResult(p, *a); })) kind_->addItem(kindName(k), QString(k));
    list_ = new QTreeWidget;
    list_->setHeaderLabels({tx("Analisi ").trimmed(), tx("Foglio")});
    auto* form = new QFormLayout;
    form->addRow(tx("Tipo:"), kind_);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    fill();
    connect(kind_, &QComboBox::currentIndexChanged, this, &SummaryDialog::fill);
    finish(this, lay, list_, tx("Crea la tabella"));
}

void SummaryDialog::fill() {
    list_->clear();
    for (const auto& a : p_.analyses) {
        if (a->kind != kind_->currentData().toString() || !hasResult(p_, *a)) continue;
        auto* it = new QTreeWidgetItem(list_, {a->name, qs(p_.sheet(number(a->state, "sheet"))->name)});
        it->setData(0, kId, QVariant::fromValue<quint64>(a->id));
        it->setCheckState(0, Qt::Checked);
    }
}

QVector<quint64> SummaryDialog::analyses() const { return ticked(list_); }

}  // namespace batch
