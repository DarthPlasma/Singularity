#include "app/Electro.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSpinBox>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnRole;
using sing::Worksheet;
namespace ec = sing::echem;

namespace analysis {
namespace {

[[noreturn]] void refuse(const QString& why) { throw std::invalid_argument(ss(why)); }

Worksheet* sheetOf(MainWindow& mw, quint64 id) {
    Worksheet* w = mw.project()->sheet(id);
    if (!w) refuse(tx("Il foglio non c'è più."));
    return w;
}
const Column& column(const Worksheet& w, int k) {
    if (k < 0 || k >= static_cast<int>(w.columns.size())) refuse(tx("Manca una colonna."));
    return w.columns[static_cast<size_t>(k)];
}

bool current(const Column& c) { return isA(c, {"A", "A/cm^2", "A/g"}); }
bool potential(const Column& c) { return isA(c, {"V"}); }
bool voltammogram(const Column& x, const Column& y) {
    return x.unit.empty() == y.unit.empty() && (x.unit.empty() || (potential(x) && isA(y, {"A", "A/cm^2"})));  // units, or none at all
}

// The sheet of the window in front, for the dialogs on a single one.
Worksheet* front(MainWindow& mw, const QString& title) {
    WorksheetWindow* s = mw.lastSheetWindow();
    if (s && s->sheet() && !mw.project()->isConstants(s->sheetId())) return s->sheet();
    QMessageBox::information(&mw, title, tx("Apri prima il foglio con i dati."));
    return nullptr;
}

// Curves in V and A, or A/m² with density true. All of one kind.
std::vector<ec::Curve> curvesOf(MainWindow& mw, const QVector<CurveRef>& refs, double valueFactor, bool& density) {
    std::vector<ec::Curve> out;
    for (const CurveRef& r : refs) {
        const Worksheet* w = sheetOf(mw, r.sheet);
        const Column &X = column(*w, r.x), &Y = column(*w, r.y);
        const QString name = qs(w->name) + ", " + qs(Y.displayName());
        if (!X.unit.empty() && !potential(X)) refuse(QString(tx("«%1»: la colonna X deve essere un potenziale (V, mV…).")).arg(name));
        const bool perArea = isA(Y, {"A/cm^2"});
        if (!Y.unit.empty() && !perArea && !isA(Y, {"A"})) refuse(QString(tx("«%1»: la colonna Y deve essere una corrente (A, mA…) o una densità di corrente (mA/cm²).")).arg(name));
        if (!out.empty() && perArea != density) refuse(tx("Alcune curve sono correnti e altre densità di corrente: usane di un solo tipo."));
        density = perArea;
        ec::Curve c;
        points(*mw.project(), r, c.E, c.i);
        for (double& e : c.E) e = toSI(X, e, "V");
        for (double& i : c.i) i = toSI(Y, i, "A");
        c.value = r.value * valueFactor;
        out.push_back(c);
    }
    return out;
}

std::vector<double> lineOn(const std::vector<double>& x, const sing::stats::LinearFit& f) {
    std::vector<double> y;
    for (double v : x) y.push_back(f.intercept + f.slope * v);
    return y;
}
std::vector<double> times(std::vector<double> v, double k) {
    for (double& x : v) x *= k;
    return v;
}
// The unit of the first curve is the one of the results: µA stay µA.
std::string shown(MainWindow& mw, const QVector<CurveRef>& refs, bool density) {
    const Column& Y = column(*sheetOf(mw, refs[0].sheet), refs[0].y);
    return !Y.unit.empty() ? Y.unit : density ? "mA/cm^2" : "A";
}

QDialog* form(MainWindow& mw, const QString& title, QFormLayout*& f) {
    auto* d = new QDialog(&mw);
    d->setAttribute(Qt::WA_DeleteOnClose, false);
    d->setWindowTitle(title);
    f = new QFormLayout(d);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return d;
}
QLabel* hint(const QString& html) {
    auto* l = new QLabel("<span style='color:gray'>" + html + "</span>");
    l->setWordWrap(true);
    return l;
}
QWidget* pair(QWidget* a, const QString& between, QWidget* b) {
    auto* w = new QWidget;
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(a);
    l->addWidget(new QLabel(between));
    l->addWidget(b);
    l->addStretch();
    return w;
}
// Zero is "not given" and is shown in words.
QDoubleSpinBox* optional(double v, int decimals, const QString& suffix, const QString& none) {
    auto* b = number(0, 1e9, v, decimals, suffix);
    b->setSpecialValueText(none);
    return b;
}

std::vector<double> numbers(const QString& text) {
    std::vector<double> out;
    // "0,2 0,3" and "0.2, 0.3" and "0.2,0.3": a comma beside points only separates
    static const QRegularExpression gap("[;\\s]+|,(?=\\s)"), points("[;,\\s]+");
    for (const QString& s : text.split(text.contains('.') ? points : gap, Qt::SkipEmptyParts)) {
        bool ok = false;
        const double v = QString(s).replace(',', '.').toDouble(&ok);
        if (!ok) refuse(QString(tx("«%1» non è un numero.")).arg(s));
        out.push_back(v);
    }
    return out;
}

// Potentials reached by all the curves, in V.
bool common(MainWindow& mw, const QVector<CurveRef>& refs, double& lo, double& hi) {
    lo = -HUGE_VAL;
    hi = HUGE_VAL;
    for (const CurveRef& r : refs) {
        std::vector<double> x, y;
        points(*mw.project(), r, x, y);
        double a = HUGE_VAL, b = -HUGE_VAL;
        const Column& X = column(*sheetOf(mw, r.sheet), r.x);
        for (double v : x)
            if (std::isfinite(v)) a = std::min(a, toSI(X, v, "V")), b = std::max(b, toSI(X, v, "V"));
        lo = std::max(lo, a);
        hi = std::min(hi, b);
    }
    return !refs.isEmpty() && hi > lo;
}

}  // namespace

// ================================================================ batteries

QVector<int> cycleList(const QString& text, const std::vector<sing::battery::Cycle>& cycles) {
    QVector<int> out;
    auto add = [&](int n) {
        if (!out.contains(n) && std::any_of(cycles.begin(), cycles.end(), [n](const auto& c) { return c.number == n; })) out << n;
    };
    static const QRegularExpression gap("[,;\\s]+"), range("^(\\d+)-(\\d+)$");
    QString t = text.toLower();
    t.replace(QRegularExpression("\\s*-\\s*"), "-");
    // the words of every language: a project keeps what was typed in another one
    static const QStringList last{"ultimo", "last", "dernier", "letzter", "último", "ostatni"};
    static const QStringList all{"tutti", "all", "tous", "alle", "todos", "wszystkie"};
    for (const QString& s : t.split(gap, Qt::SkipEmptyParts)) {
        bool ok = false;
        const int n = s.toInt(&ok);
        if (ok) add(n);
        else if (const auto m = range.match(s); m.hasMatch()) {
            const int a = m.captured(1).toInt(), b = m.captured(2).toInt();
            for (const auto& c : cycles)
                if (c.number >= a && c.number <= b) add(c.number);
        } else if (last.contains(s)) {
            if (!cycles.empty()) add(cycles.back().number);
        } else if (all.contains(s)) {
            for (const auto& c : cycles) add(c.number);
        } else {
            refuse(QString(tx("Non capisco i cicli «%1»: scrivi per esempio 1, 2, 5-7, ultimo.")).arg(s));
        }
    }
    return out;
}

Done battery(MainWindow& mw, const BatteryChoices& c) {
    const Worksheet* w = sheetOf(mw, c.sheet);
    const Column &T = column(*w, c.t), &I = column(*w, c.i);
    if (!T.unit.empty() && !isA(T, {"s"})) refuse(tx("La colonna del tempo deve essere in s, min o h."));
    if (!I.unit.empty() && !current(I)) refuse(tx("La colonna della corrente deve essere in A, mA, mA/g o mA/cm²."));
    if (c.v >= 0 && !column(*w, c.v).unit.empty() && !potential(column(*w, c.v))) refuse(tx("La colonna del potenziale deve essere in V o mV."));
    auto si = [&](int k, const char* unit) {
        std::vector<double> v;
        if (k < 0) return v;
        v = column(*w, k).kept();
        for (double& x : v) x = toSI(column(*w, k), x, unit);
        return v;
    };
    sing::battery::Options o = c.options;
    if (o.rest > 0) o.rest = std::fabs(toSI(I, o.rest, "A"));
    const auto r = sing::battery::analyse(si(c.t, "s"), si(c.i, "A"), si(c.v, "V"), c.cycle >= 0 ? column(*w, c.cycle).kept() : std::vector<double>(), o);

    const bool perMass = isA(I, {"A/g"}), perArea = isA(I, {"A/cm^2"});
    if (c.mass > 0 && (perMass || perArea)) refuse(tx("La corrente è già divisa per massa o area: lascia vuota la massa."));
    const std::string per = perMass || c.mass > 0 ? "/g" : perArea ? "/cm^2" : "", qu = "mAh" + per, eu = "mWh" + per;
    const double mass = c.mass > 0 ? c.mass * 1e-3 : 1;
    const double kq = 1 / (mass * sing::parseUnit(qu).unit.factor), ke = 1 / (mass * sing::parseUnit(eu).unit.factor);
    const QVector<int> drawn = cycleList(c.curves, r.cycles);
    const bool haveV = c.v >= 0;
    const QString name = qs(w->name);

    Done d;
    std::vector<double> n, qc, qd, ce, keep, ec, ed, ee, vc, vd, gap;
    for (const auto& x : r.cycles) {
        n.push_back(x.number);
        qc.push_back(x.qCharge * kq), qd.push_back(x.qDischarge * kq);
        ce.push_back(100 * x.coulombic), keep.push_back(100 * x.retention);
        ec.push_back(x.eCharge * ke), ed.push_back(x.eDischarge * ke), ee.push_back(100 * x.energetic);
        vc.push_back(x.vCharge), vd.push_back(x.vDischarge), gap.push_back(1e3 * (x.vCharge - x.vDischarge));
    }
    Worksheet* out = mw.project()->addSheet(tx("Cicli ") + name);
    addCol(out, ColumnRole::X, tx("Ciclo"), "", n);
    addCol(out, ColumnRole::Y, tx("Capacità in carica"), qu, qc).comment = ss(tx("Carica ").trimmed());
    addCol(out, ColumnRole::Y, tx("Capacità in scarica"), qu, qd).comment = ss(tx("Scarica"));
    addCol(out, ColumnRole::Y, tx("Efficienza coulombica"), "%", ce);
    addCol(out, ColumnRole::Y, tx("Ritenzione"), "%", keep);
    if (haveV) {
        addCol(out, ColumnRole::Y, tx("Energia in carica"), eu, ec);
        addCol(out, ColumnRole::Y, tx("Energia in scarica"), eu, ed);
        if (!o.halfCell) addCol(out, ColumnRole::Y, tx("Efficienza energetica"), "%", ee);
        addCol(out, ColumnRole::Y, tx("Potenziale medio in carica"), "V", vc);
        addCol(out, ColumnRole::Y, tx("Potenziale medio in scarica"), "V", vd);
        addCol(out, ColumnRole::Y, tx("Isteresi"), "mV", gap);
    }
    finish(mw, out);
    d.sheets << out->id;
    GraphWindow* g = graphOf(mw, out, tx("Ciclaggio ") + name, {{0, 1, SeriesStyle::Scatter}, {0, 2, SeriesStyle::Scatter}, {0, 3, SeriesStyle::Scatter}});
    redrawn(mw, g, [&](LayerSpec& L) {
        L.title.clear();
        L.y.title = titleWithUnit(tx("Capacità"), qs(sing::parseUnit(qu).unit.pretty()), L.unitStyle);
        const QColor blue(31, 119, 180), green(44, 160, 44);
        L.series[0].color = L.series[1].color = blue;
        L.series[0].symbol = SymbolShape::OpenCircle;
        L.series[2].color = green;
        L.series[2].symbol = SymbolShape::Square;
        L.series[2].y2 = true;
    });
    d.graphs << g->graphId();

    if (!drawn.isEmpty() && haveV) {
        Worksheet* cs = mw.project()->addSheet(tx("Curve ") + name);
        Worksheet* ds = c.step > 0 ? mw.project()->addSheet("dQdV " + name) : nullptr;
        QList<std::tuple<int, int, SeriesStyle>> qv, dq;
        QVector<QColor> colours;
        for (const auto& h : r.halves) {
            const int k = static_cast<int>(drawn.indexOf(h.cycle));
            if (k < 0) continue;
            const QString label = QString(h.charge ? tx("Ciclo %1 carica") : tx("Ciclo %1 scarica")).arg(h.cycle);
            const int at = static_cast<int>(cs->columns.size());
            addCol(cs, ColumnRole::X, tx("Capacità"), qu, times(h.q, kq)).comment = ss(label);
            addCol(cs, ColumnRole::Y, tx("Potenziale"), "V", h.v).comment = ss(label);
            qv.append({at, at + 1, SeriesStyle::Line});
            colours << seriesColor(k);
            if (!ds) continue;
            const auto x = sing::battery::differential(h, c.step * 1e-3, c.smooth);
            addCol(ds, ColumnRole::X, tx("Potenziale"), "V", x.v).comment = ss(label);
            addCol(ds, ColumnRole::Y, "dQ/dV", qu + "/V", times(x.dqdv, h.charge ? kq : -kq)).comment = ss(label);
            dq.append({at, at + 1, SeriesStyle::Line});
        }
        // a colour for each cycle, one name in the legend for its two halves
        auto dress = [&](LayerSpec& L) {
            L.title.clear();
            QSet<QRgb> seen;
            for (int k = 0; k < L.series.size(); ++k) {
                SeriesSpec& s = L.series[k];
                s.color = colours[k];
                s.width = 1.5;
                s.inLegend = !seen.contains(s.color.rgb());
                s.name = qs(mw.project()->sheet(s.sheet)->byId(s.yCol)->comment).section(' ', 0, 1);
                seen.insert(s.color.rgb());
            }
        };
        for (Worksheet* s : {cs, ds}) {
            if (!s) continue;
            finish(mw, s);
            d.sheets << s->id;
            GraphWindow* x = graphOf(mw, s, (s == cs ? tx("Carica e scarica ") : QString("dQ/dV ")) + name, s == cs ? qv : dq);
            redrawn(mw, x, dress);
            d.graphs << x->graphId();
        }
    } else if (!drawn.isEmpty()) {
        d.notes << tx("Senza la colonna del potenziale non ci sono energie, curve e dQ/dV.");
    }

    d.add(tx("Cicli"), "", static_cast<double>(r.cycles.size()));
    const auto useful = o.halfCell ? qc : qd;
    const auto ref = std::find(n.begin(), n.end(), o.reference);
    const size_t first = ref == n.end() ? 0 : static_cast<size_t>(ref - n.begin());
    if (ref == n.end()) d.notes << QString(tx("Il ciclo %1 non c'è: la ritenzione è riferita al primo.")).arg(o.reference);
    d.add(QString(o.halfCell ? tx("Capacità in carica, ciclo %1") : tx("Capacità in scarica, ciclo %1")).arg(n[first]), qs(qu), useful[first]);
    d.add(QString(tx("Efficienza coulombica, ciclo %1")).arg(n[0]), "%", ce[0]);
    double sum = 0;
    int count = 0;
    for (size_t k = 1; k < ce.size(); ++k)
        if (std::isfinite(ce[k])) sum += ce[k], ++count;
    if (count) d.add(tx("Efficienza coulombica media dal secondo ciclo"), "%", sum / count);
    size_t last = keep.size() - 1;
    while (last > 0 && !std::isfinite(keep[last])) --last;  // stopped half way
    if (last > 0) d.add(QString(tx("Ritenzione al ciclo %1")).arg(n[last]), "%", keep[last]);
    if (r.cycles.size() > 1 && (!std::isfinite(qc.back()) || !std::isfinite(qd.back()))) d.notes << tx("L'ultimo ciclo è incompleto.");
    report(mw, tx("Batteria — ") + name, d);
    return d;
}

void batteryAsking(MainWindow& mw) {
    Worksheet* w = front(mw, tx("Cicli di batteria"));
    if (!w) return;
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Cicli di batteria — ") + qs(w->name), f));
    auto named = [](const Column& c, const char* what) { return QString::fromStdString(c.displayName()).contains(QString::fromUtf8(what), Qt::CaseInsensitive); };
    auto* t = columnBox(*w, [](const Column& c) { return !c.unit.empty() && isA(c, {"s"}); });
    auto* i = columnBox(*w, [](const Column& c) { return current(c); });
    auto* v = columnBox(*w, [](const Column& c) { return potential(c); }, true);
    auto* n = columnBox(*w, [&](const Column& c) { return named(c, "ciclo") || named(c, "cycle"); }, true);
    auto* mass = optional(0, 4, " mg", tx("non dividere"));
    auto* sign = new QComboBox;
    sign->addItems({tx("La carica ha corrente positiva"), tx("La carica ha corrente negativa")});
    auto* cell = new QComboBox;
    cell->addItems({tx("Cella completa o catodo: scarica / carica"), tx("Anodo contro litio o sodio: carica / scarica")});
    auto* ref = new QSpinBox;
    ref->setRange(1, 100000);
    auto* rest = optional(0, 6, "", tx("automatica"));
    auto* curves = new QLineEdit(tx("1, 2, ultimo"));
    auto* step = optional(5, 2, " mV", tx("non calcolare"));
    auto* smooth = new QSpinBox;
    smooth->setRange(1, 101);
    smooth->setSingleStep(2);
    smooth->setSpecialValueText(tx("nessuna"));
    f->addRow(tx("Tempo:"), t);
    f->addRow(tx("Corrente:"), i);
    f->addRow(tx("Potenziale:"), v);
    f->addRow(tx("Numero del ciclo:"), n);
    f->addRow(hint(tx("Senza la colonna del ciclo, un ciclo comincia ogni volta che la corrente torna al verso iniziale.")));
    f->addRow(tx("Massa attiva:"), mass);
    f->addRow(tx("Segno:"), sign);
    f->addRow(tx("Efficienza coulombica:"), cell);
    f->addRow(tx("Ciclo di riferimento (100% di ritenzione):"), ref);
    f->addRow(tx("Riposo sotto la corrente di:"), rest);
    f->addRow(tx("Curve dei cicli:"), curves);
    f->addRow(tx("Passo di dQ/dV:"), step);
    f->addRow(tx("Lisciatura di dQ/dV (punti):"), smooth);
    finishForm(d.get(), f, [&] {
        BatteryChoices c;
        c.sheet = w->id;
        c.t = t->currentData().toInt();
        c.i = i->currentData().toInt();
        c.v = v->currentData().toInt();
        c.cycle = n->currentData().toInt();
        c.mass = mass->value();
        c.options.chargePositive = sign->currentIndex() == 0;
        c.options.halfCell = cell->currentIndex() == 1;
        c.options.reference = ref->value();
        c.options.rest = rest->value();
        c.curves = curves->text();
        c.step = step->value();
        c.smooth = smooth->value();
        battery(mw, c);
    });
    d->exec();
}

// ============================================================== ohmic drop

Done ohmicDrop(MainWindow& mw, const OhmicChoices& c) {
    Worksheet* w = sheetOf(mw, c.sheet);
    const Column Y = column(*w, c.i);
    const int xc = Y.role == ColumnRole::X ? -1 : w->xFor(c.i);
    if (xc < 0) refuse(tx("Scegli la colonna della corrente: il potenziale è la sua X."));
    const Column X = column(*w, xc);
    if (!(c.ohm > 0)) refuse(tx("La resistenza deve essere maggiore di zero."));
    if (X.unit.empty() != Y.unit.empty()) refuse(tx("Scrivi l'unità sia del potenziale sia della corrente."));
    if (!X.unit.empty() && !potential(X)) refuse(tx("La colonna X deve essere un potenziale (V, mV…)."));
    const bool density = isA(Y, {"A/cm^2"});
    if (!Y.unit.empty() && !density && !isA(Y, {"A"})) refuse(tx("La colonna scelta deve essere una corrente (A, mA…) o una densità di corrente (mA/cm²)."));
    if (density && !(c.area > 0)) refuse(tx("Con una densità di corrente serve l'area dell'elettrodo."));
    const QString r = QString::number(density ? c.ohm * c.area : c.ohm, 'g', 10) + (Y.unit.empty() ? "" : density ? "[Ω*cm^2]" : "[Ω]");
    mw.project()->beginEdit(w->id);
    // the corrected potential, then the same current: a graph of the two is the corrected curve
    Column& e = w->insertColumn(c.i + 1, ColumnRole::X);
    e.longName = X.displayName() + " − iR";
    e.comment = ss(QString(tx("compensato al %1% di %2 Ω")).arg(num(c.percent, 4), num(c.ohm, 4)));
    e.unitAuto = true;
    e.formula = ss(QString("%1-%2*%3*%4").arg(qs(X.name), QString::number(c.percent / 100, 'g', 6), r, qs(Y.name)));
    Column& i = w->insertColumn(c.i + 2, ColumnRole::Y);
    i.longName = Y.displayName();
    i.comment = ss((Y.comment.empty() ? qs(Y.displayName()) : qs(Y.comment)) + tx(" (iR corretto)"));
    i.unitAuto = true;
    i.formula = Y.name;
    mw.project()->endEdit(w->id);
    Done d;
    d.sheets << w->id;
    double top = 0;
    for (double v : Y.kept())
        if (std::isfinite(v)) top = std::max(top, std::fabs(toSI(Y, v, "A")));
    d.add(tx("Correzione massima"), "mV", 1e3 * top * c.ohm * (density ? c.area * 1e-4 : 1) * c.percent / 100);
    if (X.reference) d.notes << tx("La colonna corretta resta contro lo stesso elettrodo di riferimento.");
    report(mw, tx("Correzione iR — ") + qs(w->name), d);
    return d;
}

void ohmicDropAsking(MainWindow& mw) {
    Worksheet* w = front(mw, tx("Correzione iR"));
    if (!w) return;
    const QList<int> chosen = mw.lastSheetWindow()->selectedColumns();
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Correzione della caduta ohmica (iR) — ") + qs(w->name), f));
    auto* i = columnBox(*w, [](const Column& c) { return c.role == ColumnRole::Y && isA(c, {"A", "A/cm^2"}); });
    if (!chosen.isEmpty() && i->findData(chosen.last()) >= 0 && column(*w, chosen.last()).role == ColumnRole::Y) i->setCurrentIndex(i->findData(chosen.last()));
    auto* from = new QComboBox;
    from->addItem(tx("scritta qui sotto"), 0.0);
    for (const auto& a : mw.project()->analyses)
        if (a->kind == "eis" && a->state.contains("stderr"))
            for (const auto& v : a->state["parameters"].toArray()) {
                const QString n = v.toObject()["name"].toString();
                if (!n.startsWith('R')) continue;
                from->addItem(a->name + ": " + n + " = " + num(v.toObject()["value"].toDouble(), 4) + " Ω", v.toObject()["value"].toDouble());
                break;  // the first resistance of a circuit is the one of the solution
            }
    auto* ohm = number(0, 1e9, 1, 4, " Ω");
    auto* percent = number(1, 100, 85, 1, " %");
    auto* area = optional(0, 5, " cm²", tx("non serve"));
    QObject::connect(from, &QComboBox::currentIndexChanged, d.get(), [=] {
        if (from->currentIndex() > 0) ohm->setValue(from->currentData().toDouble());
    });
    auto density = [=] { area->setEnabled(isA(column(*w, i->currentData().toInt()), {"A/cm^2"})); };
    QObject::connect(i, &QComboBox::currentIndexChanged, d.get(), density);
    density();
    f->addRow(tx("Corrente (la X è il potenziale):"), i);
    if (from->count() > 1) f->addRow(tx("Resistenza:"), from);
    f->addRow(from->count() > 1 ? QString() : tx("Resistenza:"), ohm);
    f->addRow(tx("Compensazione:"), percent);
    f->addRow(tx("Area, per una densità di corrente:"), area);
    f->addRow(hint(tx("E corretto = E − compensazione · R · i. Sono formule: seguono i dati, e resistenza e percentuale si cambiano lì.")));
    finishForm(d.get(), f, [&] { ohmicDrop(mw, {w->id, i->currentData().toInt(), ohm->value(), percent->value(), area->value()}); });
    d->exec();
}

// ========================================================= Koutecký-Levich

Done koutecky(MainWindow& mw, const KouteckyChoices& c) {
    bool density = false;
    auto curves = curvesOf(mw, c.curves, 1, density);
    if (!density) {
        if (!(c.area > 0)) refuse(tx("Con una corrente serve l'area dell'elettrodo."));
        for (auto& k : curves) k.i = times(k.i, 1 / (c.area * 1e-4));
    }
    if (c.potentials.empty()) refuse(tx("Scrivi almeno un potenziale."));
    const auto r = ec::koutecky(curves, c.potentials, c.electrolyte);
    Done d;
    Worksheet* lines = mw.project()->addSheet(tx("Koutecký-Levich"));
    Worksheet* out = mw.project()->addSheet(tx("Koutecký-Levich risultati"));
    QList<std::tuple<int, int, SeriesStyle>> ser;
    std::vector<double> E, n, sn, jk, sk, r2, count;
    for (const auto& p : r) {
        if (!p.ok) {
            d.notes << QString(tx("A %1 V non c'è una retta: servono almeno tre velocità e una corrente che cresce con la rotazione.")).arg(num(p.E, 4));
            continue;
        }
        const int at = static_cast<int>(lines->columns.size());
        const std::string label = ss(num(p.E, 4) + " V");
        addCol(lines, ColumnRole::X, "ω^(−1/2)", "s^0.5", p.x).comment = label;
        addCol(lines, ColumnRole::Y, "1/|j|", "cm^2/mA", times(p.y, 10)).comment = label;
        const std::vector<double> x{0, *std::max_element(p.x.begin(), p.x.end())};  // from infinite rotation
        addCol(lines, ColumnRole::X, "ω^(−1/2)", "s^0.5", x).comment = label;
        addCol(lines, ColumnRole::Y, tx("Retta"), "cm^2/mA", times(lineOn(x, p.line), 10)).comment = label;
        ser.append({at, at + 1, SeriesStyle::Scatter});
        ser.append({at + 2, at + 3, SeriesStyle::Line});
        E.push_back(p.E), n.push_back(p.n), sn.push_back(p.seN), jk.push_back(p.jk / 10), sk.push_back(p.seJk / 10), r2.push_back(p.line.r2), count.push_back(p.line.n);
        d.add(QString(tx("n a %1 V")).arg(num(p.E, 4)), "", p.n, p.seN);
        if (std::isfinite(p.jk)) d.add(QString(tx("jk a %1 V")).arg(num(p.E, 4)), "mA/cm^2", p.jk / 10, p.seJk / 10);
        else d.notes << QString(tx("A %1 V la retta passa per zero o sotto: la corrente è limitata dal solo trasporto e jk non si ricava.")).arg(num(p.E, 4));
    }
    if (E.empty()) {
        mw.project()->removeSheet(lines->id);
        mw.project()->removeSheet(out->id);
        refuse(d.notes.join("\n"));
    }
    addCol(out, ColumnRole::X, tx("Potenziale"), "V", E);
    addCol(out, ColumnRole::Y, tx("Elettroni n"), "", n);
    addCol(out, ColumnRole::YErr, tx("Errore n"), "", sn);
    addCol(out, ColumnRole::Y, "jk", "mA/cm^2", jk);
    addCol(out, ColumnRole::YErr, tx("Errore jk"), "mA/cm^2", sk);
    addCol(out, ColumnRole::Y, "R²", "", r2);
    addCol(out, ColumnRole::Y, tx("Velocità usate"), "", count);
    finish(mw, lines);
    finish(mw, out);
    GraphWindow* g = graphOf(mw, lines, tx("Koutecký-Levich"), ser);
    redrawn(mw, g, [](LayerSpec& L) {
        L.title.clear();
        L.x.title = titleWithUnit("ω/u−1/2/u", "s/u1/2/u", L.unitStyle);
        for (int k = 0; k < L.series.size(); ++k) L.series[k].color = seriesColor(k / 2), L.series[k].inLegend = k % 2 == 0, L.series[k].width = 1.5;
    });
    d.sheets << out->id << lines->id;
    d.graphs << g->graphId();
    report(mw, tx("Koutecký-Levich"), d);
    return d;
}

void kouteckyAsking(MainWindow& mw) {
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Koutecký-Levich"), f));
    auto* list = new CurveTable(mw, "rpm", voltammogram);
    auto* at = new QLineEdit;
    double lo, hi;
    if (common(mw, list->curves(false), lo, hi)) {
        QStringList s;  // the lower part, where a reduction is limited by transport
        for (int k = 1; k <= 4; ++k) s << QString::number(lo + (hi - lo) * k * 0.1, 'f', 2);
        at->setText(s.join("  "));
    }
    auto* area = number(0, 1e6, 0.196, 5, " cm²");
    auto* medium = new QComboBox;
    medium->addItems({tx("O₂ in KOH 0,1 M, 25 °C"), tx("O₂ in HClO₄ 0,1 M, 25 °C"), tx("altro")});
    auto* D = number(0, 1e6, 1.9, 4, tx(" ·10⁻⁵ cm²/s"));
    auto* nu = number(0, 1e6, 1, 4, tx(" ·10⁻² cm²/s"));
    auto* C = number(0, 1e6, 1.2, 4, " mmol/L");
    QObject::connect(medium, &QComboBox::currentIndexChanged, d.get(), [=](int k) {
        if (k == 0) D->setValue(1.9), nu->setValue(1), C->setValue(1.2);
        if (k == 1) D->setValue(1.93), nu->setValue(1.009), C->setValue(1.26);
    });
    f->addRow(hint(tx("Una curva per ogni velocità di rotazione, ognuna con i suoi giri al minuto.")));
    f->addRow(list);
    f->addRow(tx("Potenziali (V):"), at);
    f->addRow(tx("Area del disco (se è una corrente):"), area);
    f->addRow(tx("Elettrolita:"), medium);
    f->addRow(tx("Coefficiente di diffusione D:"), D);
    f->addRow(tx("Viscosità cinematica ν:"), nu);
    f->addRow(tx("Concentrazione:"), C);
    finishForm(d.get(), f, [&] {
        koutecky(mw, {list->curves(true), numbers(at->text()), area->value(), {D->value() * 1e-9, nu->value() * 1e-6, C->value()}});
    });
    d->exec();
}

// =========================================================== Mott-Schottky

Done mottSchottky(MainWindow& mw, const MottChoices& c) {
    const Worksheet* w = sheetOf(mw, c.sheet);
    const Column &X = column(*w, c.e), &Y = column(*w, c.y);
    if (!X.unit.empty() && !potential(X)) refuse(tx("La colonna X deve essere un potenziale (V, mV…)."));
    const bool perArea = c.impedance ? isA(Y, {"Ω*cm^2"}) : isA(Y, {"F/cm^2"});
    if (!Y.unit.empty() && !perArea && !isA(Y, {c.impedance ? "Ω" : "F"}))
        refuse(c.impedance ? tx("La colonna di Z'' deve essere in Ω o Ω·cm².") : tx("La colonna della capacità deve essere in F, µF o µF/cm²."));
    if (!perArea && !(c.area > 0)) refuse(tx("Serve l'area dell'elettrodo."));
    if (c.impedance && !(c.hz > 0)) refuse(tx("La frequenza deve essere maggiore di zero."));
    std::vector<double> E, y;
    points(*mw.project(), {w->id, c.e, c.y, 0, {}}, E, y);
    for (double& e : E) e = toSI(X, e, "V");
    for (double& v : y) {
        v = toSI(Y, v, c.impedance ? "Ω" : "F");
        // C = 1/(2π f |Z''|), as an ideal capacitor in series
        if (c.impedance) v = 1 / (2 * 3.14159265358979323846 * c.hz * std::fabs(v));
        if (!perArea) v = v / (c.area * 1e-4);
        v = 1 / (v * v);
    }
    const auto r = ec::mottSchottky(E, y, c.lo, c.hi, c.epsilon, c.celsius + 273.15);
    const double k = 1e8;  // m⁴/F² → cm⁴/F²
    const QString name = qs(w->name);
    Worksheet* out = mw.project()->addSheet("Mott-Schottky " + name);
    addCol(out, ColumnRole::X, qs(X.displayName()), "V", E);
    addCol(out, ColumnRole::Y, "1/C²", "cm^4/F^2", times(y, k)).comment = ss(tx("Dati"));
    // from the crossing to the end of the points used
    double a = HUGE_VAL, b = -HUGE_VAL;
    for (double e : E)
        if (std::isfinite(e) && (c.lo == c.hi || (e >= c.lo && e <= c.hi))) a = std::min(a, e), b = std::max(b, e);
    const double cross = -r.line.intercept / r.line.slope;
    const std::vector<double> x = r.nType ? std::vector<double>{std::min(cross, a), b} : std::vector<double>{a, std::max(cross, b)};
    addCol(out, ColumnRole::X, qs(X.displayName()), "V", x);
    addCol(out, ColumnRole::Y, tx("Retta"), "cm^4/F^2", times(lineOn(x, r.line), k)).comment = ss(tx("Retta"));
    finish(mw, out);
    GraphWindow* g = graphOf(mw, out, "Mott-Schottky " + name, {{0, 1, SeriesStyle::Scatter}, {2, 3, SeriesStyle::Line}});
    redrawn(mw, g, [](LayerSpec& L) { L.title.clear(), L.series[1].color = QColor(214, 39, 40); });
    Done d;
    d.sheets << out->id;
    d.graphs << g->graphId();
    d.add(r.nType ? tx("Donatori (tipo n)") : tx("Accettori (tipo p)"), "cm^-3", r.carriers * 1e-6, r.seCarriers * 1e-6);
    d.add(tx("Potenziale di banda piatta"), "V", r.flatBand, r.seFlatBand);
    d.add("R²", "", r.line.r2);
    d.add(tx("Punti usati"), "", r.line.n);
    if (c.lo == c.hi) d.notes << tx("La retta usa tutti i punti: se i dati si incurvano, limita l'intervallo di potenziale al tratto dritto.");
    report(mw, "Mott-Schottky — " + name, d);
    return d;
}

void mottSchottkyAsking(MainWindow& mw) {
    Worksheet* w = front(mw, "Mott-Schottky");
    if (!w) return;
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, "Mott-Schottky — " + qs(w->name), f));
    auto* e = columnBox(*w, [](const Column& c) { return potential(c); });
    const bool haveC = std::any_of(w->columns.begin(), w->columns.end(), [](const Column& c) { return isA(c, {"F", "F/cm^2"}); });
    auto* kind = new QComboBox;
    kind->addItems({tx("Capacità"), tx("Z'' a una frequenza")});
    kind->setCurrentIndex(haveC ? 0 : 1);
    int seen = 0;  // of the two impedances Z'' comes second
    auto* y = columnBox(*w, [&](const Column& c) { return haveC ? isA(c, {"F", "F/cm^2"}) : isA(c, {"Ω", "Ω*cm^2"}) && ++seen == 2; });
    auto* hz = number(0, 1e9, 1000, 3, " Hz");
    auto* area = number(0, 1e6, 1, 5, " cm²");
    auto* eps = number(0.1, 1e6, 10, 2);
    auto* T = number(-200, 2000, 25, 2, " °C");
    auto* limited = new QCheckBox(tx("Solo i potenziali fra"));
    double lo = 0, hi = 1;
    common(mw, {{w->id, e->currentData().toInt(), y->currentData().toInt(), 0, {}}}, lo, hi);
    auto* a = number(-100, 100, lo, 3, " V");
    auto* b = number(-100, 100, hi, 3, " V");
    auto update = [=] {
        hz->setEnabled(kind->currentIndex() == 1);
        a->setEnabled(limited->isChecked());
        b->setEnabled(limited->isChecked());
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, d.get(), update);
    QObject::connect(limited, &QCheckBox::toggled, d.get(), update);
    update();
    f->addRow(tx("Potenziale:"), e);
    f->addRow(tx("I dati sono:"), kind);
    f->addRow(tx("Colonna:"), y);
    f->addRow(tx("Frequenza:"), hz);
    f->addRow(tx("Area (se non è già divisa):"), area);
    f->addRow(tx("Costante dielettrica relativa ε:"), eps);
    f->addRow(tx("Temperatura:"), T);
    f->addRow(limited, pair(a, "…", b));
    f->addRow(hint(tx("I portatori dipendono da ε: metti quella del tuo materiale (per esempio circa 10 per ZnO, 11,7 per Si).")));
    finishForm(d.get(), f, [&] {
        const bool on = limited->isChecked();
        if (on && !(b->value() > a->value())) refuse(tx("L'intervallo di potenziale è vuoto."));
        mottSchottky(mw, {w->id, e->currentData().toInt(), y->currentData().toInt(), kind->currentIndex() == 1, hz->value(), area->value(), eps->value(), T->value(), on ? a->value() : 0, on ? b->value() : 0});
    });
    d->exec();
}

// ============================================================ double layer

Done doubleLayer(MainWindow& mw, const LayerChoices& c) {
    bool density = false;
    const auto curves = curvesOf(mw, c.curves, 1e-3, density);
    if (!(c.specific > 0)) refuse(tx("La capacità specifica deve essere maggiore di zero."));
    const auto r = ec::doubleLayer(curves, c.E);
    const std::string iu = shown(mw, c.curves, density), cu = density ? "mF/cm^2" : "mF";
    const double ki = 1 / sing::parseUnit(iu).unit.factor, kc = density ? 0.1 : 1e3;  // F/m² → mF/cm², F → mF
    Worksheet* out = mw.project()->addSheet(tx("Doppio strato"));
    addCol(out, ColumnRole::X, tx("Velocità di scansione"), "mV/s", times(r.rate, 1e3));
    addCol(out, ColumnRole::Y, density ? "Δj/2" : "Δi/2", iu, times(r.half, ki)).comment = ss(tx("Dati"));
    const std::vector<double> x{0, *std::max_element(r.rate.begin(), r.rate.end())};
    addCol(out, ColumnRole::X, tx("Velocità di scansione"), "mV/s", times(x, 1e3));
    addCol(out, ColumnRole::Y, tx("Retta"), iu, times(lineOn(x, r.line), ki)).comment = ss(tx("Retta"));
    finish(mw, out);
    GraphWindow* g = graphOf(mw, out, tx("Doppio strato"), {{0, 1, SeriesStyle::Scatter}, {2, 3, SeriesStyle::Line}});
    redrawn(mw, g, [](LayerSpec& L) { L.title.clear(), L.series[1].color = QColor(214, 39, 40); });
    Done d;
    d.sheets << out->id;
    d.graphs << g->graphId();
    d.add(tx("Capacità di doppio strato"), qs(cu), r.line.slope * kc, r.line.seSlope * kc);
    d.add("R²", "", r.line.r2);
    // in F/m² of real surface; an area in m², or a roughness if it was per area
    const double cs = c.specific * 1e-2, value = r.line.slope / cs, error = r.line.seSlope / cs;
    if (density) {
        d.add(tx("Fattore di rugosità"), "", value, error);
        if (c.area > 0) d.add("ECSA", "cm^2", value * c.area, error * c.area);
    } else {
        d.add("ECSA", "cm^2", value * 1e4, error * 1e4);
        if (c.area > 0) d.add(tx("Fattore di rugosità"), "", value * 1e4 / c.area, error * 1e4 / c.area);
    }
    if (r.rate.size() < curves.size()) d.notes << QString(tx("%1 curve non passano per il potenziale scelto nei due versi: non sono usate.")).arg(curves.size() - r.rate.size());
    if (r.line.r2 < 0.99) d.notes << tx("La corrente non è proporzionale alla velocità: forse a questo potenziale c'è anche una reazione.");
    report(mw, tx("Capacità di doppio strato (ECSA)"), d);
    return d;
}

void doubleLayerAsking(MainWindow& mw) {
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Capacità di doppio strato (ECSA)"), f));
    auto* list = new CurveTable(mw, "mV/s", voltammogram);
    double lo = 0, hi = 0;
    common(mw, list->curves(false), lo, hi);
    auto* E = number(-100, 100, (lo + hi) / 2, 3, " V");
    auto* cs = number(0, 1e6, 40, 2, " µF/cm²");
    auto* area = optional(0, 5, " cm²", tx("non indicata"));
    f->addRow(hint(tx("Voltammetrie in una zona senza reazioni, una per ogni velocità di scansione.")));
    f->addRow(list);
    f->addRow(tx("Potenziale a cui leggere la corrente:"), E);
    f->addRow(tx("Capacità specifica di riferimento:"), cs);
    f->addRow(tx("Area geometrica:"), area);
    finishForm(d.get(), f, [&] { doubleLayer(mw, {list->curves(true), E->value(), cs->value(), area->value()}); });
    d->exec();
}

// ========================================================= Randles-Ševčík

Done randles(MainWindow& mw, const RandlesChoices& c) {
    bool density = false;
    const auto curves = curvesOf(mw, c.curves, 1e-3, density);
    const double area = density ? 1 : c.area * 1e-4;
    const std::string iu = curves.empty() ? "A" : shown(mw, c.curves, density);
    const double ki = 1 / sing::parseUnit(iu).unit.factor;
    Done d;
    std::vector<double> v, ep[2], ip[2], gap, half, ratio;
    for (size_t k = 0; k < curves.size(); ++k) {
        ec::Peak p[2];
        for (int s = 0; s < 2; ++s) {
            p[s] = ec::findPeak(curves[k], s == 0, s == 0 ? c.anodic : c.cathodic);
            if (!p[s].ok) d.notes << QString(s == 0 ? tx("%1 mV/s, picco anodico: %2") : tx("%1 mV/s, picco catodico: %2")).arg(num(curves[k].value * 1e3, 4), qs(p[s].why));
            ep[s].push_back(p[s].ok ? p[s].E : NAN);
            ip[s].push_back(p[s].ok ? p[s].height : NAN);
        }
        v.push_back(curves[k].value);
        const bool both = p[0].ok && p[1].ok;
        gap.push_back(both ? 1e3 * (p[0].E - p[1].E) : NAN);
        half.push_back(both ? (p[0].E + p[1].E) / 2 : NAN);
        ratio.push_back(both ? std::fabs(p[0].height / p[1].height) : NAN);
    }
    ec::Randles r[2];
    bool ok[2] = {false, false};
    QString why;
    for (int s = 0; s < 2; ++s) try {
            r[s] = ec::randles(v, ip[s], c.n, area, c.conc, c.celsius + 273.15, c.reversible, c.alpha);
            ok[s] = true;
        } catch (const std::invalid_argument& e) {
            why = qs(e.what());
        }
    if (!ok[0] && !ok[1]) refuse(why + (d.notes.isEmpty() ? "" : "\n" + d.notes.join("\n")));

    Worksheet* out = mw.project()->addSheet("Randles-Ševčík");
    std::vector<double> root;
    for (double x : v) root.push_back(std::sqrt(x));
    addCol(out, ColumnRole::X, "√v", "(V/s)^0.5", root);
    addCol(out, ColumnRole::None, tx("Velocità di scansione"), "mV/s", times(v, 1e3));
    QList<std::tuple<int, int, SeriesStyle>> ser;
    const QString names[2] = {tx("Anodico"), tx("Catodico")};
    const std::vector<double> x{0, *std::max_element(root.begin(), root.end())};
    QList<int> lines;
    for (int s = 0; s < 2; ++s) {
        std::vector<double> size;
        for (double y : ip[s]) size.push_back(std::fabs(y) * ki);
        ser.append({0, static_cast<int>(out->columns.size()), SeriesStyle::Scatter});
        addCol(out, ColumnRole::Y, tx("|Corrente di picco|"), iu, size).comment = ss(names[s]);
        addCol(out, ColumnRole::None, tx("Potenziale di picco"), "V", ep[s]).comment = ss(names[s]);
    }
    addCol(out, ColumnRole::None, "ΔEp", "mV", gap);
    addCol(out, ColumnRole::None, "E½", "V", half);
    addCol(out, ColumnRole::None, "|ipa/ipc|", "", ratio);
    for (int s = 0; s < 2; ++s) {
        if (!ok[s]) continue;
        const int at = static_cast<int>(out->columns.size());
        addCol(out, ColumnRole::X, "√v", "(V/s)^0.5", x);
        addCol(out, ColumnRole::Y, tx("Retta"), iu, times(lineOn(x, r[s].line), ki)).comment = ss(tx("Retta ") + names[s].toLower());
        ser.append({at, at + 1, SeriesStyle::Line});
        lines << s;
    }
    finish(mw, out);
    GraphWindow* g = graphOf(mw, out, "Randles-Ševčík", ser);
    redrawn(mw, g, [&](LayerSpec& L) {
        L.title.clear();
        L.x.title = titleWithUnit("v/u1/2/u", "V/u1/2/u s/u−1/2/u", L.unitStyle);
        for (int k = 0; k < L.series.size(); ++k) {
            const int s = k < 2 ? k : lines[k - 2];
            L.series[k].color = s == 0 ? QColor(214, 39, 40) : QColor(31, 119, 180);
            L.series[k].inLegend = k < 2 && ok[k];
            L.series[k].width = 1.5;
        }
    });
    d.sheets << out->id;
    d.graphs << g->graphId();
    for (int s = 0; s < 2; ++s) {
        if (!ok[s]) continue;
        d.add(s == 0 ? tx("D dal picco anodico") : tx("D dal picco catodico"), "cm^2/s", r[s].D * 1e4, r[s].seD * 1e4);
        d.add(s == 0 ? tx("R², anodico") : tx("R², catodico"), "", r[s].line.r2);
        d.add(s == 0 ? tx("Esponente di v, anodico") : tx("Esponente di v, catodico"), "", r[s].exponent);
        if (r[s].exponent > 0.75) d.notes << (s == 0 ? tx("Anodico: la corrente cresce quasi come v, da specie sulla superficie. D non è affidabile.") : tx("Catodico: la corrente cresce quasi come v, da specie sulla superficie. D non è affidabile."));
    }
    double sum = 0, top = 0;
    int count = 0;
    for (size_t k = 0; k < half.size(); ++k)
        if (std::isfinite(half[k])) sum += half[k], ++count, top = std::max(top, gap[k]);
    if (count) d.add(tx("E½ medio"), "V", sum / count).add(tx("ΔEp massimo"), "mV", top);
    if (count && c.reversible && top > 1.5 * 57 / c.n) d.notes << tx("ΔEp è grande per una coppia reversibile: controlla la caduta ohmica o usa l'equazione irreversibile.");
    report(mw, "Randles-Ševčík", d);
    return d;
}

void randlesAsking(MainWindow& mw) {
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, "Randles-Ševčík", f));
    auto* list = new CurveTable(mw, "mV/s", voltammogram);
    double lo = 0, hi = 1;
    common(mw, list->curves(false), lo, hi);
    auto* n = number(0.1, 20, 1, 2);
    auto* area = number(0, 1e6, 0.0707, 5, " cm²");
    auto* conc = number(0, 1e6, 1, 4, " mmol/L");
    auto* T = number(-200, 2000, 25, 2, " °C");
    auto* kind = new QComboBox;
    kind->addItems({tx("reversibile"), tx("irreversibile")});
    auto* alpha = number(0.01, 1, 0.5, 3);
    alpha->setEnabled(false);
    QObject::connect(kind, &QComboBox::currentIndexChanged, alpha, [=](int k) { alpha->setEnabled(k == 1); });
    auto* base = new QCheckBox(tx("Altezza da una linea di base, retta sui punti fra:"));
    base->setChecked(true);
    const double w = hi - lo;
    auto* a0 = number(-100, 100, lo + 0.05 * w, 3, " V");
    auto* a1 = number(-100, 100, lo + 0.2 * w, 3, " V");
    auto* c0 = number(-100, 100, hi - 0.2 * w, 3, " V");
    auto* c1 = number(-100, 100, hi - 0.05 * w, 3, " V");
    auto* where = new QCheckBox(tx("Cerca i picchi solo fra:"));
    auto* p0 = number(-100, 100, lo, 3, " V");
    auto* p1 = number(-100, 100, hi, 3, " V");
    auto update = [=] {
        for (QWidget* x : {a0, a1, c0, c1}) x->setEnabled(base->isChecked());
        for (QWidget* x : {p0, p1}) x->setEnabled(where->isChecked());
    };
    QObject::connect(base, &QCheckBox::toggled, d.get(), update);
    QObject::connect(where, &QCheckBox::toggled, d.get(), update);
    update();
    f->addRow(hint(tx("Una voltammetria per ogni velocità di scansione. I picchi si cercano da soli, nell'ultima andata e nell'ultimo ritorno completi.")));
    f->addRow(list);
    f->addRow(tx("Elettroni scambiati n:"), n);
    f->addRow(tx("Area (se è una corrente):"), area);
    f->addRow(tx("Concentrazione:"), conc);
    f->addRow(tx("Temperatura:"), T);
    f->addRow(tx("Coppia:"), kind);
    f->addRow(tx("α (coppia irreversibile):"), alpha);
    f->addRow(base);
    f->addRow(tx("picco anodico (andata):"), pair(a0, "…", a1));
    f->addRow(tx("picco catodico (ritorno):"), pair(c0, "…", c1));
    f->addRow(where, pair(p0, "…", p1));
    finishForm(d.get(), f, [&] {
        RandlesChoices c;
        c.curves = list->curves(true);
        c.n = n->value();
        c.area = area->value();
        c.conc = conc->value();
        c.celsius = T->value();
        c.reversible = kind->currentIndex() == 0;
        c.alpha = alpha->value();
        if (base->isChecked()) {
            c.anodic.baseLo = a0->value(), c.anodic.baseHi = a1->value();
            c.cathodic.baseLo = c0->value(), c.cathodic.baseHi = c1->value();
        }
        if (where->isChecked()) c.anodic.lo = c.cathodic.lo = p0->value(), c.anodic.hi = c.cathodic.hi = p1->value();
        randles(mw, c);
    });
    d->exec();
}

// ================================================== kinetics on many curves

TafelChoices& lastTafel() {
    static TafelChoices c;
    return c;
}
ButlerChoices& lastButler() {
    static ButlerChoices c;
    return c;
}

namespace {

struct Polarisations {
    std::vector<ec::Curve> curves;  // V, and A or A/m²
    std::string unit;               // of the current in the results
    double k = 1;                   // from SI to it
    QString versus;                 // " vs RHE"
};

Polarisations polarisations(MainWindow& mw, const QVector<CurveRef>& refs) {
    if (refs.isEmpty()) refuse(tx("Scegli almeno una curva."));
    Polarisations p;
    bool density = false;
    p.curves = curvesOf(mw, refs, 1, density);
    p.unit = shown(mw, refs, density);
    p.k = 1 / sing::parseUnit(p.unit).unit.factor;
    std::string electrode;
    for (const CurveRef& r : refs) {
        const auto& ref = column(*sheetOf(mw, r.sheet), r.x).reference;
        if (!ref) continue;
        if (!electrode.empty() && ref->shown.name != electrode) refuse(tx("I potenziali sono contro elettrodi diversi: portali prima allo stesso riferimento."));
        electrode = ref->shown.name;
    }
    if (!electrode.empty()) p.versus = " vs " + qs(electrode);
    for (ec::Curve& c : p.curves) {
        size_t n = 0;
        for (size_t j = 0; j < c.E.size(); ++j)
            if (std::isfinite(c.E[j]) && std::isfinite(c.i[j])) c.E[n] = c.E[j], c.i[n++] = c.i[j] * p.k;
        c.E.resize(n);
        c.i.resize(n);
    }
    return p;
}

struct Model {
    std::vector<double> E, i;  // |i|
};

// The table, the sheet of the curves and the graph of log |i|.
Done drawKinetics(MainWindow& mw, const QString& name, const QVector<CurveRef>& refs, const Polarisations& p, const std::vector<Row>& rows, const std::vector<Model>& models) {
    const QStringList labels = labelsOf(*mw.project(), refs);
    if (std::all_of(rows.begin(), rows.end(), [](const Row& r) { return r.values.isEmpty(); })) {
        QStringList why;
        for (int j = 0; j < labels.size(); ++j) why << labels[j] + ": " + rows[static_cast<size_t>(j)].why;
        refuse(why.mid(0, 10).join("\n"));
    }
    Done d;
    const quint64 table = rowsTable(mw, name, name, refs, rows, d)->id;
    Worksheet* cs = mw.project()->addSheet(tx("Curve ") + name);
    QList<std::tuple<int, int, SeriesStyle>> ser;
    for (size_t j = 0; j < p.curves.size(); ++j) {
        const std::string label = ss(labels[static_cast<int>(j)]);
        const int at = static_cast<int>(cs->columns.size());
        std::vector<double> size;
        for (double i : p.curves[j].i) size.push_back(std::fabs(i));
        addCol(cs, ColumnRole::X, tx("Potenziale") + p.versus, "V", p.curves[j].E).comment = label;
        addCol(cs, ColumnRole::Y, "|i|", p.unit, size).comment = label;
        addCol(cs, ColumnRole::X, tx("Potenziale") + p.versus, "V", models[j].E).comment = label;
        addCol(cs, ColumnRole::Y, tx("Modello"), p.unit, models[j].i).comment = label;
        ser.append({at, at + 1, SeriesStyle::Scatter});
        ser.append({at + 2, at + 3, SeriesStyle::Line});
    }
    finish(mw, cs);
    d.sheets << cs->id;
    GraphWindow* g = graphOf(mw, cs, name, ser, true);
    redrawn(mw, g, [&](LayerSpec& L) {
        colourPairs(L);
        L.y.title = titleWithUnit("|i|", qs(sing::parseUnit(p.unit).unit.pretty()), L.unitStyle);
    });
    d.graphs << g->graphId();
    mw.openSheet(table);
    return d;
}

}  // namespace

Done seriesTafel(MainWindow& mw, const QVector<CurveRef>& refs, const TafelChoices& c) {
    const Polarisations p = polarisations(mw, refs);
    std::vector<Row> rows;
    std::vector<Model> models;
    for (const ec::Curve& k : p.curves) {
        Row row;
        Model m;
        const auto r = sing::kin::tafel(k.E, k.i, c.a0 / 1e3, c.a1 / 1e3, c.c0 / 1e3, c.c1 / 1e3, c.n, c.celsius + 273.15);
        row.why = qs(r.message);
        if (r.anodic.ok || r.cathodic.ok) {
            const double none = NAN;
            row.values.append({"E_corr", "V", r.eCorr, none});
            row.values.append({"i_corr", qs(p.unit), r.iCorr, none});
            for (int s = 0; s < 2; ++s) {
                const auto& b = s ? r.cathodic : r.anodic;
                if (!b.ok) continue;
                row.values.append({s ? tx("Pendenza catodica per decade") : tx("Pendenza anodica per decade"), "mV", 1e3 * b.bVdec, 1e3 * b.seB});
                row.values.append({s ? tx("α catodico") : tx("α anodico"), "", b.alpha, none});
                row.values.append({s ? tx("R², catodico") : tx("R², anodico"), "", b.r2, none});
                // from the far end of the window to E_corr; the two branches in one line
                const double end = s ? b.eLo : b.eHi;
                std::vector<double> e, i;
                for (int j = 0; j <= 50; ++j) {
                    e.push_back(end + (r.eCorr - end) * j / 50);
                    i.push_back(std::pow(10.0, b.intercept + b.slope * e.back()));
                }
                if (s && r.anodic.ok) std::reverse(e.begin(), e.end()), std::reverse(i.begin(), i.end());
                m.E.insert(m.E.end(), e.begin(), e.end());
                m.i.insert(m.i.end(), i.begin(), i.end());
            }
            if (r.anodic.ok && r.cathodic.ok) row.values.append({tx("B di Stern-Geary"), "mV", 1e3 * r.anodic.bVdec * r.cathodic.bVdec / (std::log(10.0) * (r.anodic.bVdec + r.cathodic.bVdec)), none});
        }
        rows.push_back(row);
        models.push_back(m);
    }
    return drawKinetics(mw, "Tafel", refs, p, rows, models);
}

Done seriesButler(MainWindow& mw, const QVector<CurveRef>& refs, const ButlerChoices& c) {
    const Polarisations p = polarisations(mw, refs);
    std::vector<Row> rows;
    std::vector<Model> models;
    sing::kin::BVOptions o;
    o.nElectrons = c.n;
    o.temperatureK = c.celsius + 273.15;
    o.fitEeq = c.fitEeq;
    if (!c.fitEeq) o.eEq = c.eEq;  // else the least current of each curve
    o.window = c.window / 1e3;
    o.alphaA = c.alphaA;
    o.alphaC = c.alphaC;
    for (const ec::Curve& k : p.curves) {
        Row row;
        Model m;
        const auto r = k.E.empty() ? sing::kin::BVResult() : sing::kin::fitButlerVolmer(k.E, k.i, o);
        if (k.E.empty() || r.n == 0 || !std::isfinite(r.i0) || !(r.i0 > 0)) {
            row.why = r.message.empty() ? tx("troppi pochi punti") : qs(r.message);
        } else {
            if (!r.ok) row.why = qs(r.message);
            row.values.append({"i₀", qs(p.unit), r.i0, r.seI0});
            row.values.append({"αa", "", r.alphaA, r.seAlphaA});
            row.values.append({"αc", "", r.alphaC, r.seAlphaC});
            row.values.append({"E_eq", "V", r.eEq, r.seEEq});
            row.values.append({tx("Residuo relativo rms"), "%", 100 * r.rmsRel, NAN});
            row.values.append({tx("Punti"), "", static_cast<double>(r.n), NAN});
            if (row.why.isEmpty() && r.rmsRel > 0.2) row.why = tx("il modello non segue bene i dati");
            const auto [lo, hi] = std::minmax_element(k.E.begin(), k.E.end());
            const double from = o.window > 0 ? std::max(*lo, r.eEq - o.window) : *lo, to = o.window > 0 ? std::min(*hi, r.eEq + o.window) : *hi;
            for (int j = 0; j <= 300; ++j) {
                const double e = from + (to - from) * j / 300;
                m.E.push_back(e);
                m.i.push_back(std::fabs(sing::kin::butlerVolmer(e, r.i0, r.alphaA, r.alphaC, r.eEq, c.n, o.temperatureK)));
            }
        }
        rows.push_back(row);
        models.push_back(m);
    }
    return drawKinetics(mw, "Butler-Volmer", refs, p, rows, models);
}

void seriesTafelAsking(MainWindow& mw) {
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Tafel su più curve"), f));
    auto* list = new CurveTable(mw, tx("Valore"), voltammogram);
    const TafelChoices last = lastTafel();
    QDoubleSpinBox* at[4];
    const double was[4] = {last.a0, last.a1, last.c0, last.c1};
    for (int k = 0; k < 4; ++k) at[k] = number(0, 2000, was[k], 1, " mV");
    auto* n = new QSpinBox;
    n->setRange(1, 10);
    n->setValue(last.n);
    auto* T = number(-200, 2000, last.celsius, 2, " °C");
    f->addRow(hint(tx("Una riga di risultati per ogni curva. Le finestre sono sovratensioni dal potenziale di corrente minima di ciascuna. Il <b>valore</b> accanto a ogni curva, per esempio la concentrazione, diventa la X della tabella; si può lasciare vuoto.")));
    f->addRow(list);
    f->addRow(tx("Ramo anodico (+):"), pair(at[0], "…", at[1]));
    f->addRow(tx("Ramo catodico (−):"), pair(at[2], "…", at[3]));
    f->addRow(tx("Elettroni scambiati n:"), n);
    f->addRow(tx("Temperatura:"), T);
    finishForm(d.get(), f, [&] {
        const TafelChoices c{at[0]->value(), at[1]->value(), at[2]->value(), at[3]->value(), n->value(), T->value()};
        seriesTafel(mw, list->curves(false), c);
        lastTafel() = c;
    });
    d->exec();
}

void seriesButlerAsking(MainWindow& mw) {
    QFormLayout* f;
    const std::unique_ptr<QDialog> d(form(mw, tx("Butler-Volmer su più curve"), f));
    auto* list = new CurveTable(mw, tx("Valore"), voltammogram);
    const ButlerChoices last = lastButler();
    auto* n = new QSpinBox;
    n->setRange(1, 10);
    n->setValue(last.n);
    auto* T = number(-200, 2000, last.celsius, 2, " °C");
    auto* fixed = new QCheckBox(tx("E_eq fisso, uguale per tutte:"));
    fixed->setChecked(!last.fitEeq);
    auto* eq = number(-100, 100, last.eEq, 5, " V");
    eq->setEnabled(fixed->isChecked());
    QObject::connect(fixed, &QCheckBox::toggled, eq, &QWidget::setEnabled);
    auto* win = optional(last.window, 1, " mV", tx("tutti i punti"));
    auto* aa = number(0.01, 3, last.alphaA, 3);
    auto* ac = number(0.01, 3, last.alphaC, 3);
    f->addRow(hint(tx("Una riga di risultati per ogni curva. Senza la spunta E_eq si ricava dal fit di ciascuna. Il <b>valore</b> accanto a ogni curva, per esempio la concentrazione, diventa la X della tabella; si può lasciare vuoto.")));
    f->addRow(list);
    f->addRow(tx("Elettroni scambiati n:"), n);
    f->addRow(tx("Temperatura:"), T);
    f->addRow(fixed, eq);
    f->addRow(tx("Usa solo |η| ≤"), win);
    f->addRow(tx("αa iniziale:"), aa);
    f->addRow(tx("αc iniziale:"), ac);
    finishForm(d.get(), f, [&] {
        const ButlerChoices c{n->value(), T->value(), !fixed->isChecked(), eq->value(), win->value(), aa->value(), ac->value()};
        seriesButler(mw, list->curves(false), c);
        lastButler() = c;
    });
    d->exec();
}

}  // namespace analysis
