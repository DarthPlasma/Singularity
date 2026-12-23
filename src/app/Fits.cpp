#include "app/Fits.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/WorksheetWindow.h"
#include "stats/stats.h"

using sing::Column;
using sing::ColumnRole;
using sing::Worksheet;
namespace st = sing::stats;

namespace analysis {
namespace {

[[noreturn]] void refuse(const QString& why) { throw std::invalid_argument(ss(why)); }

const st::FitPreset* preset(const QString& name) {
    for (const auto& p : st::fitPresets()) {
        if (name == "Potenza" && QString::fromUtf8(p.name) == "Legge di potenza") return &p;  // its name until 0.7.0
        if (name.compare(QString::fromUtf8(p.name), Qt::CaseInsensitive) == 0 || name.compare(tx(p.name), Qt::CaseInsensitive) == 0 || name == QString::fromUtf8(p.formula)) return &p;
    }
    return nullptr;
}

std::vector<double> grid(const std::vector<double>& x, int n = 300) {
    const auto [a, b] = std::minmax_element(x.begin(), x.end());
    std::vector<double> g;
    for (int k = 0; k <= n; ++k) g.push_back(*a + (*b - *a) * k / n);
    return g;
}

// Finite pairs only.
void clean(std::vector<double>& x, std::vector<double>& y) {
    size_t n = 0;
    for (size_t k = 0; k < std::min(x.size(), y.size()); ++k)
        if (std::isfinite(x[k]) && std::isfinite(y[k])) x[n] = x[k], y[n++] = y[k];
    x.resize(n);
    y.resize(n);
}

QString failure(const std::exception& e) { return QString::fromUtf8(e.what()); }

}  // namespace

// =================================================================== bands

Bands bands() { return static_cast<Bands>(std::clamp(QSettings().value("fit/bands", 1).toInt(), 0, 2)); }
double bandLevel() { return std::clamp(QSettings().value("fit/level", 95).toDouble(), 50.0, 99.9) / 100; }

void bandMenu(QMenu* fit) {
    QMenu* m = fit->addMenu(tx("Bande intorno alla curva"));
    auto choice = [m](QActionGroup* g, const QString& text, bool on, const QString& key, int value) {
        QAction* a = m->addAction(text);
        a->setCheckable(true);
        a->setChecked(on);
        g->addAction(a);
        QObject::connect(a, &QAction::triggered, m, [key, value] { QSettings().setValue(key, value); });
    };
    auto* what = new QActionGroup(m);
    choice(what, tx("Nessuna"), bands() == Bands::None, "fit/bands", 0);
    choice(what, tx("Confidenza: dove sta la curva"), bands() == Bands::Confidence, "fit/bands", 1);
    choice(what, tx("Confidenza e previsione: dove cade un nuovo punto"), bands() == Bands::Both, "fit/bands", 2);
    m->addSeparator();
    auto* level = new QActionGroup(m);
    for (int v : {90, 95, 99}) choice(level, QString::number(v) + " %", std::lround(bandLevel() * 100) == v, "fit/level", v);
}

int addBands(Worksheet* w, const std::vector<double>& x, const std::vector<double>& y, const Spread& s, const std::string& unit) {
    if (bands() == Bands::None || !s.se || s.dof < 1 || !std::isfinite(s.sigma)) return -1;
    const double t = st::studentTQuantile(0.5 + bandLevel() / 2, s.dof);
    const std::vector<double> se = s.se(x);
    std::vector<double> edge[4];
    for (size_t k = 0; k < x.size(); ++k) {
        const double c = t * se[k], p = t * std::hypot(se[k], s.sigma);
        edge[0].push_back(y[k] - c), edge[1].push_back(y[k] + c);
        edge[2].push_back(y[k] - p), edge[3].push_back(y[k] + p);
    }
    const int first = static_cast<int>(w->columns.size());
    const QString level = QString::number(std::lround(bandLevel() * 100)) + "%";
    for (int k = 0; k < (bands() == Bands::Both ? 4 : 2); ++k)
        addCol(w, ColumnRole::Y, (k < 2 ? tx("Confidenza ") : tx("Previsione ")) + level + (k % 2 ? tx(" (sopra)") : tx(" (sotto)")), unit, edge[k]).comment =
            ss((k < 2 ? tx("Confidenza ") : tx("Previsione ")) + level);
    return first;
}

void drawBands(LayerSpec& L, const Worksheet& w, int xCol, int first) {
    if (first < 0) return;
    // after the others, that name the axes; what is filled is painted before every line
    const int base = static_cast<int>(L.series.size());
    const QColor colour(214, 39, 40);
    for (int k = first; k < static_cast<int>(w.columns.size()); ++k) {
        SeriesSpec s;
        s.sheet = w.id;
        s.xCol = w.columns[static_cast<size_t>(xCol)].id;
        s.yCol = w.columns[static_cast<size_t>(k)].id;
        const int at = k - first;
        s.width = 0.8;
        s.color = QColor(colour.red(), colour.green(), colour.blue(), 130);
        s.pen = at < 2 ? Qt::SolidLine : Qt::DashLine;
        s.inLegend = at % 2 == 0;
        if (at == 0) {
            s.fillTo = base + 1;
            s.fillColor = QColor(colour.red(), colour.green(), colour.blue(), 45);
        }
        L.series.append(s);
    }
}

// ============================================================== comparison

namespace {
struct Fitted {
    QString name, formula, why;
    int k = 0;           // free parameters
    int order = 0;       // of a polynomial
    double rss = NAN;
    std::function<std::vector<double>(const std::vector<double>&)> curve;
    st::Criteria c;
};

Fitted fitModel(const QString& model, const std::vector<double>& x, const std::vector<double>& y) {
    Fitted f;
    f.name = model.trimmed();
    static const QRegularExpression poly("^(?:polinomio|polynomial)(?:\\s+di\\s+grado|\\s+of\\s+degree)?\\s+(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    const auto m = poly.match(f.name);
    try {
        if (m.hasMatch() || f.name.compare("lineare", Qt::CaseInsensitive) == 0 || f.name.compare(tx("Lineare"), Qt::CaseInsensitive) == 0) {
            f.order = m.hasMatch() ? m.captured(1).toInt() : 1;
            f.name = f.order == 1 ? tx("Lineare") : QString(tx("Polinomio di grado %1")).arg(f.order);
            const auto r = st::polynomialRegression(x, y, f.order);
            f.k = f.order + 1;
            f.rss = r.rss;
            f.curve = [r](const std::vector<double>& v) {
                std::vector<double> o;
                for (double a : v) o.push_back(r.eval(a));
                return o;
            };
        } else {
            std::string formula;
            std::vector<std::string> names;
            std::vector<double> init;
            if (const auto* p = preset(f.name)) {
                formula = p->formula;
                f.name = tx(p->name);
                names = st::formulaParameters(formula);
                init = p->guess(x, y);
            } else {
                formula = ss(f.name.section(';', 0, 0).trimmed());
                std::string err;
                names = st::formulaParameters(formula, &err);
                if (!err.empty()) refuse(qs(err));
                init.assign(names.size(), 1.0);
                static const QRegularExpression given("([A-Za-z_]\\w*)\\s*=\\s*([-+]?[\\d.]+(?:[eE][-+]?\\d+)?)");
                for (auto it = given.globalMatch(f.name.section(';', 1)); it.hasNext();) {
                    const auto g = it.next();
                    const auto at = std::find(names.begin(), names.end(), ss(g.captured(1)));
                    if (at == names.end()) refuse(QString(tx("«%1» non è un parametro della formula.")).arg(g.captured(1)));
                    init[static_cast<size_t>(at - names.begin())] = g.captured(2).toDouble();
                }
                f.name = qs(formula);
            }
            f.formula = qs(formula);
            const auto r = st::fitUserFunction(formula, names, init, x, y);
            f.k = static_cast<int>(names.size());
            f.rss = r.chi2;
            if (!std::isfinite(f.rss) || f.rss >= 1e15 * static_cast<double>(x.size())) refuse(tx("la funzione non si calcola su questi dati"));
            f.curve = [formula, r](const std::vector<double>& v) { return st::evalUserFunction(formula, r.names, r.values, v); };
        }
        f.c = st::criteria(f.rss, static_cast<int>(x.size()), f.k);
    } catch (const std::exception& e) {
        f.why = failure(e);
        f.rss = NAN;
    }
    return f;
}
}  // namespace

Done compare(MainWindow& mw, const CompareChoices& c) {
    const Worksheet* w = mw.project()->sheet(c.sheet);
    if (!w || c.y < 0 || c.y >= static_cast<int>(w->columns.size())) refuse(tx("Manca una colonna."));
    const int xc = w->xFor(c.y);
    if (xc < 0 || xc == c.y) refuse(tx("La colonna scelta non ha una X."));
    const Column X = w->columns[static_cast<size_t>(xc)], Y = w->columns[static_cast<size_t>(c.y)];
    std::vector<double> x, y;
    points(*mw.project(), {w->id, xc, c.y, 0, {}}, x, y);
    clean(x, y);
    const int n = static_cast<int>(x.size());
    if (c.models.size() < 2) refuse(tx("Scegli almeno due modelli."));
    if (n < 5) refuse(tx("Servono almeno cinque punti."));
    QVector<Fitted> all;
    Done d;
    for (const QString& m : c.models) {
        const Fitted f = fitModel(m, x, y);
        if (f.why.isEmpty()) all << f;
        else d.notes << f.name + ": " + f.why;
    }
    if (all.isEmpty()) refuse(d.notes.join("\n"));
    // few points for the parameters: there AICc does not exist and the model comes last
    auto score = [](const Fitted& f) { return std::isfinite(f.c.aicc) ? f.c.aicc : HUGE_VAL; };
    std::stable_sort(all.begin(), all.end(), [&](const Fitted& a, const Fitted& b) { return score(a) < score(b); });

    double sst = 0, mean = 0, sum = 0;
    for (double v : y) mean += v / n;
    for (double v : y) sst += (v - mean) * (v - mean);
    const double best = score(all[0]);
    for (const Fitted& f : all) sum += std::isfinite(best) && std::isfinite(score(f)) ? std::exp(-(score(f) - best) / 2) : 0;
    std::vector<double> place, k, rss, r2, aicc, delta, weight, bic, pf;
    QStringList names, against;
    for (const Fitted& f : all) {
        names << f.name;
        place.push_back(static_cast<double>(place.size() + 1));
        k.push_back(f.k);
        rss.push_back(f.rss);
        r2.push_back(n > f.k && sst > 0 ? 1 - (f.rss / (n - f.k)) / (sst / (n - 1)) : NAN);
        aicc.push_back(f.c.aicc);
        delta.push_back(std::isfinite(best) ? f.c.aicc - best : NAN);
        weight.push_back(sum > 0 && std::isfinite(f.c.aicc) ? 100 * std::exp(-(f.c.aicc - best) / 2) / sum : NAN);
        bic.push_back(f.c.bic);
        // the largest of the simpler models that this one contains
        const Fitted* inside = nullptr;
        for (const Fitted& g : all) {
            const bool nested = (f.order > g.order && g.order > 0) || (f.formula == preset("Esponenziale doppio")->formula && g.formula == preset("Esponenziale (decadimento)")->formula);
            if (nested && (!inside || g.k > inside->k)) inside = &g;
        }
        pf.push_back(inside ? st::fTestNested(inside->rss, inside->k, f.rss, f.k, n) : NAN);
        against << (inside ? inside->name : QString());
    }
    const QString yn = qs(Y.displayName());
    Worksheet* out = mw.project()->addSheet(tx("Confronto ") + yn);
    addCol(out, ColumnRole::X, tx("Posto"), "", place);
    addText(out, tx("Modello"), names);
    addCol(out, ColumnRole::Y, tx("Parametri"), "", k);
    addCol(out, ColumnRole::Y, tx("Somma dei quadrati dei residui"), "", rss);
    addCol(out, ColumnRole::Y, tx("R² corretto"), "", r2);
    addCol(out, ColumnRole::Y, "AICc", "", aicc);
    addCol(out, ColumnRole::Y, "ΔAICc", "", delta);
    addCol(out, ColumnRole::Y, tx("Peso di Akaike"), "%", weight);
    addCol(out, ColumnRole::Y, "BIC", "", bic);
    if (std::any_of(pf.begin(), pf.end(), [](double v) { return std::isfinite(v); })) {
        addCol(out, ColumnRole::Y, tx("p del test F"), "", pf);
        addText(out, tx("Test F contro"), against);
    }
    finish(mw, out);

    Worksheet* cs = mw.project()->addSheet(tx("Curve del confronto ") + yn);
    addCol(cs, ColumnRole::X, qs(X.displayName()), X.unit, x);
    addCol(cs, ColumnRole::Y, yn, Y.unit, y).comment = ss(tx("Dati"));
    const std::vector<double> gx = grid(x);
    addCol(cs, ColumnRole::X, qs(X.displayName()), X.unit, gx);
    QList<std::tuple<int, int, SeriesStyle>> ser{{0, 1, SeriesStyle::Scatter}};
    for (int j = 0; j < std::min<int>(4, all.size()); ++j) {
        ser.append({2, static_cast<int>(cs->columns.size()), SeriesStyle::Line});
        addCol(cs, ColumnRole::Y, yn, Y.unit, all[j].curve(gx)).comment = ss(all[j].name);
    }
    finish(mw, cs);
    GraphWindow* g = graphOf(mw, cs, tx("Confronto tra modelli ") + yn, ser);
    redrawn(mw, g, [](LayerSpec& L) {
        L.title.clear();
        for (int j = 0; j < L.series.size(); ++j) {
            SeriesSpec& s = L.series[j];
            s.color = j == 0 ? QColor(90, 90, 90) : seriesColor(j - 1);
            s.width = j == 1 ? 2 : 1.3;  // the best
            if (j == 0) s.symbolSize = 5;
        }
    });
    mw.openSheet(out->id);
    d.sheets << out->id << cs->id;
    d.graphs << g->graphId();
    for (int j = 0; j < all.size(); ++j) d.add(all[j].name + ": " + tx("peso"), "%", weight[static_cast<size_t>(j)]);
    if (all.size() > 1 && std::isfinite(delta[1]) && delta[1] < 2) d.notes << QString(tx("«%1» e «%2» sono quasi equivalenti (ΔAICc < 2): i dati non bastano a scegliere.")).arg(all[0].name, all[1].name);
    if (!std::isfinite(aicc.back())) d.notes << tx("Per alcuni modelli i punti sono troppo pochi: l'AICc non si calcola.");
    report(mw, tx("Confronto tra modelli — ") + yn, d);
    return d;
}

void compareAsking(MainWindow& mw) {
    WorksheetWindow* win = mw.lastSheetWindow();
    const Worksheet* w = win ? win->sheet() : nullptr;
    int y = -1;
    if (w)
        for (int k : win->selectedColumns())
            if (k >= 0 && k < static_cast<int>(w->columns.size()) && w->columns[static_cast<size_t>(k)].kind == sing::ColumnKind::Number && w->xFor(k) >= 0 && w->columns[static_cast<size_t>(k)].role != ColumnRole::X) y = k;
    if (y < 0) {
        QMessageBox::information(&mw, tx("Confronto tra modelli"), tx("Seleziona prima una colonna Y che abbia una X."));
        return;
    }
    QDialog d(&mw);
    d.setWindowTitle(tx("Confronto tra modelli — ") + qs(w->columns[static_cast<size_t>(y)].displayName()));
    auto* f = new QFormLayout(&d);
    auto* list = new QListWidget;
    auto add = [list](const QString& shown, const QString& key, bool on) {
        auto* it = new QListWidgetItem(shown, list);
        it->setData(Qt::UserRole, key);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    };
    add(tx("Lineare"), "lineare", true);
    for (int k = 2; k <= 5; ++k) add(QString(tx("Polinomio di grado %1")).arg(k), QString("polinomio %1").arg(k), k <= 3);
    for (size_t k = 1; k < st::fitPresets().size(); ++k) {  // the first is the line
        const auto& p = st::fitPresets()[k];
        add(tx(p.name) + ":  " + p.formula, QString::fromUtf8(p.name), false);
    }
    list->setMinimumSize(460, 240);
    auto* own = new QPlainTextEdit;
    own->setPlaceholderText("a*exp(-x/t)+c; a=1, t=10, c=0");
    own->setMaximumHeight(70);
    f->addRow(new QLabel(tx("Modelli da provare sugli stessi punti:")));
    f->addRow(list);
    f->addRow(new QLabel(tx("Altre formule, una per riga, con i valori iniziali dopo il punto e virgola:")));
    f->addRow(own);
    finishForm(&d, f, [&] {
        CompareChoices c;
        c.sheet = w->id;
        c.y = y;
        for (int k = 0; k < list->count(); ++k)
            if (list->item(k)->checkState() == Qt::Checked) c.models << list->item(k)->data(Qt::UserRole).toString();
        for (const QString& l : own->toPlainText().split('\n', Qt::SkipEmptyParts))
            if (!l.trimmed().isEmpty()) c.models << l.trimmed();
        compare(mw, c);
    });
    d.exec();
}

// ============================================================== global fit

namespace {
// Every free name of a formula but p, the number of the curve.
std::vector<std::string> parametersOf(const std::string& formula, std::string* err) {
    auto names = st::formulaParameters(formula, err);
    names.erase(std::remove(names.begin(), names.end(), "p"), names.end());
    return names;
}
}  // namespace

Done globalFit(MainWindow& mw, const GlobalChoices& c) {
    const st::FitPreset* ready = preset(c.formula);
    const std::string formula = ready ? ready->formula : ss(c.formula.trimmed());
    std::string err;
    const auto names = parametersOf(formula, &err);
    if (!err.empty()) refuse(qs(err));
    if (names.empty()) refuse(tx("La formula non ha parametri."));
    for (const QString& s : c.shared + c.fixed)
        if (std::find(names.begin(), names.end(), ss(s)) == names.end()) refuse(QString(tx("«%1» non è un parametro della formula.")).arg(s));
    std::vector<st::GlobalCurve> curves;
    std::vector<std::vector<double>> init;
    const Column *X = nullptr, *Y = nullptr;
    for (const CurveRef& r : c.curves) {
        const Worksheet* w = mw.project()->sheet(r.sheet);
        const Column &x = w->columns[static_cast<size_t>(r.x)], &y = w->columns[static_cast<size_t>(r.y)];
        if (!X) X = &x, Y = &y;
        if (x.unit != X->unit || y.unit != Y->unit) refuse(tx("Le curve devono avere le stesse unità: converti prima le colonne."));
        st::GlobalCurve g;
        points(*mw.project(), r, g.x, g.y);
        clean(g.x, g.y);
        g.p = r.value;
        std::vector<double> start(names.size(), 1.0);
        const bool guessed = ready && c.guess;
        if (guessed) start = ready->guess(g.x, g.y);
        for (size_t k = 0; k < names.size(); ++k)
            if (const auto it = c.init.find(qs(names[k])); it != c.init.end() && (!guessed || c.fixed.contains(qs(names[k])))) start[k] = *it;
        curves.push_back(g);
        init.push_back(start);
    }
    if (curves.size() < 2) refuse(tx("Servono almeno due curve."));
    std::vector<bool> shared, fixed;
    for (size_t k = 0; k < names.size(); ++k) {
        shared.push_back(c.shared.contains(qs(names[k])));
        fixed.push_back(c.fixed.contains(qs(names[k])));
        if (!shared.back() || !c.guess) continue;
        double mean = 0;  // of a shared one the guess is the mean of those of the curves
        for (const auto& s : init) mean += s[k] / init.size();
        for (auto& s : init) s[k] = mean;
    }
    const std::string xu = X->unit, yu = Y->unit;  // the sheets are about to grow
    const QString xn = qs(X->displayName()), yn = qs(Y->displayName());
    const auto r = st::fitGlobal(formula, names, init, shared, fixed, curves, c.evenly);

    const QStringList labels = labelsOf(*mw.project(), c.curves);
    std::vector<double> ps;
    bool numbered = false;
    for (const CurveRef& k : c.curves) {
        ps.push_back(k.value);
        numbered = numbered || k.value != 0;
    }
    Worksheet* out = mw.project()->addSheet(tx("Fit globale"));
    std::vector<double> count;
    for (size_t k = 0; k < curves.size(); ++k) count.push_back(static_cast<double>(k + 1));
    addCol(out, ColumnRole::X, numbered ? QString("p") : QString("N"), "", numbered ? ps : count);
    addText(out, tx("Curva"), labels);
    Done d;
    for (size_t k = 0; k < names.size(); ++k) {
        std::vector<double> v, e;
        for (size_t j = 0; j < curves.size(); ++j) v.push_back(r.values[j][k]), e.push_back(r.stderr_[j][k]);
        const QString n = qs(names[k]), note = fixed[k] ? tx("fisso") : shared[k] ? tx("comune") : QString();
        addCol(out, ColumnRole::Y, n, "", v).comment = ss(note.isEmpty() ? QString() : n + " (" + note + ")");
        if (!fixed[k]) addCol(out, ColumnRole::YErr, tx("Errore ") + n, "", e);
        if (shared[k] || fixed[k]) d.add(n + " (" + note + ")", "", v[0], e[0]);
        else
            for (size_t j = 0; j < curves.size(); ++j) d.add(n + ", " + labels[static_cast<int>(j)], "", v[j], e[j]);
    }
    addCol(out, ColumnRole::Y, "R²", "", r.r2);
    finish(mw, out);
    Worksheet* cs = mw.project()->addSheet(tx("Curve del fit globale"));
    QList<std::tuple<int, int, SeriesStyle>> ser;
    std::vector<std::string> known = names;
    known.push_back("p");
    for (size_t j = 0; j < curves.size(); ++j) {
        const int at = static_cast<int>(cs->columns.size());
        const std::string label = ss(labels[static_cast<int>(j)]);
        std::vector<double> v = r.values[j];
        v.push_back(curves[j].p);
        const auto gx = grid(curves[j].x);
        addCol(cs, ColumnRole::X, xn, xu, curves[j].x).comment = label;
        addCol(cs, ColumnRole::Y, yn, yu, curves[j].y).comment = label;
        addCol(cs, ColumnRole::X, xn, xu, gx).comment = label;
        addCol(cs, ColumnRole::Y, tx("Modello"), yu, st::evalUserFunction(formula, known, v, gx)).comment = label;
        ser.append({at, at + 1, SeriesStyle::Scatter});
        ser.append({at + 2, at + 3, SeriesStyle::Line});
    }
    finish(mw, cs);
    GraphWindow* g = graphOf(mw, cs, tx("Fit globale"), ser);
    redrawn(mw, g, [&](LayerSpec& L) {
        colourPairs(L);
        L.y.title = titleWithUnit(yn, qs(sing::parseUnit(yu).unit.pretty()), L.unitStyle);
    });
    d.sheets << out->id << cs->id;
    d.graphs << g->graphId();
    d.add(tx("R² complessivo"), "", r.r2All).add(tx("χ² ridotto"), "", r.chi2Reduced).add(tx("Parametri liberi"), "", r.freeCount);
    if (!r.success) d.notes << qs(r.message);
    report(mw, tx("Fit globale — y = ") + qs(formula), d);
    return d;
}

void globalFitAsking(MainWindow& mw) {
    QDialog d(&mw);
    d.setWindowTitle(tx("Fit globale: una formula su più curve"));
    auto* f = new QFormLayout(&d);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* list = new CurveTable(mw, "p");
    auto* model = new QComboBox;
    model->addItem(tx("Funzione personalizzata"));
    for (const auto& p : st::fitPresets()) model->addItem(QString("%1:  %2").arg(tx(p.name), p.formula));
    auto* formula = new QLineEdit("y0 + A*exp(-x/t)");
    auto* params = new QTableWidget(0, 4);
    params->setHorizontalHeaderLabels({tx("Parametro"), tx("Valore iniziale"), tx("Comune a tutte"), tx("Fisso")});
    params->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    params->setMinimumHeight(150);
    auto* guess = new QCheckBox(tx("Stima i valori iniziali curva per curva"));
    auto* evenly = new QCheckBox(tx("Ogni curva pesa in base alla sua escursione, non alla sua altezza"));
    auto* problem = new QLabel;
    problem->setWordWrap(true);
    auto refresh = [=] {
        std::string err;
        const auto names = parametersOf(ss(formula->text()), &err);
        problem->setText(err.empty() ? QString() : "<span style='color:#b00'>" + qs(err).toHtmlEscaped() + "</span>");
        QMap<QString, QPair<QString, int>> old;
        for (int r = 0; r < params->rowCount(); ++r)
            old[params->item(r, 0)->text()] = {params->item(r, 1)->text(), (params->item(r, 2)->checkState() ? 1 : 0) + (params->item(r, 3)->checkState() ? 2 : 0)};
        params->setRowCount(static_cast<int>(names.size()));
        for (int r = 0; r < params->rowCount(); ++r) {
            const QString n = qs(names[static_cast<size_t>(r)]);
            const auto was = old.value(n, {"1", 0});
            auto* it = new QTableWidgetItem(n);
            it->setFlags(Qt::ItemIsEnabled);
            params->setItem(r, 0, it);
            params->setItem(r, 1, new QTableWidgetItem(was.first));
            for (int k : {1, 2}) {
                auto* tick = new QTableWidgetItem;
                tick->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
                tick->setCheckState(was.second & k ? Qt::Checked : Qt::Unchecked);
                params->setItem(r, 1 + k, tick);
            }
        }
        const bool ready = preset(formula->text()) != nullptr;
        guess->setEnabled(ready);
        guess->setChecked(ready);
    };
    QObject::connect(model, &QComboBox::currentIndexChanged, &d, [=](int i) {
        if (i > 0) formula->setText(st::fitPresets()[static_cast<size_t>(i - 1)].formula);
        refresh();
    });
    QObject::connect(formula, &QLineEdit::editingFinished, &d, refresh);
    refresh();
    auto* text = new QLabel(tx("<span style='color:gray'>Un parametro comune ha lo stesso valore in tutte le curve; gli altri ne hanno uno per curva. Nella formula <b>p</b> è il numero scritto accanto a ogni curva, per esempio la temperatura.</span>"));
    text->setWordWrap(true);
    f->addRow(list);
    f->addRow(tx("Modello:"), model);
    f->addRow("y =", formula);
    f->addRow(text);
    f->addRow(params);
    f->addRow(guess);
    f->addRow(evenly);
    f->addRow(problem);
    finishForm(&d, f, [&] {
        refresh();
        GlobalChoices c;
        c.curves = list->curves(false);
        c.formula = formula->text();
        for (int r = 0; r < params->rowCount(); ++r) {
            const QString n = params->item(r, 0)->text();
            bool ok = false;
            c.init[n] = params->item(r, 1)->text().trimmed().replace(',', '.').toDouble(&ok);
            if (!ok) refuse(QString(tx("Il valore iniziale di %1 non è un numero.")).arg(n));
            if (params->item(r, 2)->checkState() == Qt::Checked) c.shared << n;
            if (params->item(r, 3)->checkState() == Qt::Checked) c.fixed << n;
        }
        c.guess = guess->isChecked();
        c.evenly = evenly->isChecked();
        globalFit(mw, c);
    });
    d.exec();
}

// ==================================================== one model, many curves

SeriesChoices& lastFit() {
    static SeriesChoices c;
    return c;
}

namespace {
// 0: not a polynomial
int orderOf(const QString& model) {
    static const QRegularExpression poly("^polinomio\\s+(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    const QString m = model.trimmed();
    if (m.compare("lineare", Qt::CaseInsensitive) == 0) return 1;
    const auto k = poly.match(m);
    return k.hasMatch() ? std::clamp(k.captured(1).toInt(), 1, 12) : 0;
}

void convertTo(std::vector<double>& v, const Column& from, const Column& to) {
    if (from.unit == to.unit) return;
    const auto a = from.parsedUnit(), b = to.parsedUnit();
    if (from.unit.empty() || to.unit.empty() || !a.ok || !b.ok || !a.unit.compatible(b.unit))
        refuse(QString(tx("«%1» non è nella stessa grandezza della prima curva.")).arg(qs(from.axisLabel())));
    for (double& x : v) x = sing::convertValue(x, a.unit, b.unit);
}
}  // namespace

Done seriesFit(MainWindow& mw, const SeriesChoices& c) {
    if (c.curves.isEmpty()) refuse(tx("Scegli almeno una curva."));
    const Project& p = *mw.project();
    const int order = orderOf(c.model);
    const st::FitPreset* ready = order ? nullptr : preset(c.model.trimmed());
    const std::string formula = order ? std::string() : ready ? ready->formula : ss(c.model.trimmed());
    std::vector<std::string> names;
    std::vector<bool> fixed;
    if (!order) {
        std::string err;
        names = st::formulaParameters(formula, &err);
        if (!err.empty()) refuse(qs(err));
        if (names.empty()) refuse(tx("La formula non ha parametri."));
        for (const QString& s : c.fixed + c.init.keys())
            if (std::find(names.begin(), names.end(), ss(s)) == names.end()) refuse(QString(tx("«%1» non è un parametro della formula.")).arg(s));
        for (const auto& n : names) fixed.push_back(c.fixed.contains(qs(n)));
    }
    const Worksheet& first = *p.sheet(c.curves[0].sheet);
    const Column X = first.columns[static_cast<size_t>(c.curves[0].x)], Y = first.columns[static_cast<size_t>(c.curves[0].y)];

    struct Drawn {
        std::vector<double> x, y, gx, gy;
    };
    std::vector<Drawn> drawn(static_cast<size_t>(c.curves.size()));
    std::vector<Row> rows;
    std::vector<double> before;  // the result of the last curve that went well
    bool any = false;
    for (int j = 0; j < c.curves.size(); ++j) {
        const CurveRef& r = c.curves[j];
        const Worksheet& w = *p.sheet(r.sheet);
        Drawn& g = drawn[static_cast<size_t>(j)];
        points(p, r, g.x, g.y);
        convertTo(g.x, w.columns[static_cast<size_t>(r.x)], X);  // not the same quantity: a mistake in the choice, not in a curve
        convertTo(g.y, w.columns[static_cast<size_t>(r.y)], Y);
        clean(g.x, g.y);
        Row row;
        try {
            const size_t free = order ? static_cast<size_t>(order) + 1 : static_cast<size_t>(std::count(fixed.begin(), fixed.end(), false));
            if (g.x.size() < std::max<size_t>(free + 1, 3)) refuse(tx("troppi pochi punti"));
            const auto gx = grid(g.x);
            if (order) {
                const auto f = st::polynomialRegression(g.x, g.y, order);
                if (f.coeffs.empty()) refuse(tx("la funzione non si calcola su questi dati"));
                const sing::Unit ux = X.parsedUnit().unit, uy = Y.parsedUnit().unit;
                for (size_t k = f.coeffs.size(); k-- > 0;) {
                    const QString n = order == 1 ? (k ? tx("Pendenza") : tx("Intercetta")) : "c" + QString::number(k);
                    row.values.append({n, k ? qs((uy / ux.pow(static_cast<int>(k))).symbol()) : qs(Y.unit), f.coeffs[k], f.se[k]});
                }
                row.values.append({"R²", "", f.r2, NAN});
                for (double v : gx) g.gy.push_back(f.eval(v));
            } else {
                std::vector<double> start(names.size(), 1.0);
                const bool guessed = ready && c.guess;
                if (guessed) start = ready->guess(g.x, g.y);
                else if (c.chain && !before.empty()) start = before;
                for (size_t k = 0; k < names.size(); ++k)
                    if (const auto it = c.init.find(qs(names[k])); it != c.init.end() && (fixed[k] || (!guessed && !(c.chain && !before.empty())))) start[k] = *it;
                const auto f = st::fitUserFunction(formula, names, start, g.x, g.y, nullptr, &fixed);
                if (!std::isfinite(f.chi2) || f.chi2 >= 1e15 * static_cast<double>(g.x.size())) refuse(tx("la funzione non si calcola su questi dati"));
                for (size_t k = 0; k < f.names.size(); ++k) row.values.append({qs(f.names[k]), "", f.values[k], fixed[k] ? NAN : f.stderr_[k]});
                row.values.append({"R²", "", f.r2, NAN});
                row.values.append({tx("χ² ridotto"), "", f.chi2Reduced, NAN});
                g.gy = st::evalUserFunction(formula, f.names, f.values, gx);
                if (f.success) before = f.values;
                else row.why = qs(f.message);
            }
            row.values.append({tx("Punti"), "", static_cast<double>(g.x.size()), NAN});
            g.gx = gx;
            any = true;
        } catch (const std::exception& e) {
            row.values.clear();
            row.why = failure(e);
        }
        rows.push_back(row);
    }
    if (!any) {
        QStringList why;
        const QStringList labels = labelsOf(p, c.curves);
        for (int j = 0; j < labels.size(); ++j) why << labels[j] + ": " + rows[static_cast<size_t>(j)].why;
        refuse(why.mid(0, 10).join("\n"));
    }
    const QString name = order == 1 ? tx("Lineare") : order ? QString(tx("Polinomio di grado %1")).arg(order) : ready ? tx(ready->name) : "y = " + qs(formula);
    const QStringList labels = labelsOf(p, c.curves);
    Done d;
    Worksheet* out = rowsTable(mw, tx("Fit su più curve"), tx("Fit su più curve — ") + name, c.curves, rows, d);
    const quint64 table = out->id;
    Worksheet* cs = mw.project()->addSheet(tx("Curve dei fit"));
    QList<std::tuple<int, int, SeriesStyle>> ser;
    for (size_t j = 0; j < drawn.size(); ++j) {
        const Drawn& g = drawn[j];
        const std::string label = ss(labels[static_cast<int>(j)]);
        const int at = static_cast<int>(cs->columns.size());
        addCol(cs, ColumnRole::X, qs(X.displayName()), X.unit, g.x).comment = label;
        addCol(cs, ColumnRole::Y, qs(Y.displayName()), Y.unit, g.y).comment = label;
        addCol(cs, ColumnRole::X, qs(X.displayName()), X.unit, g.gx).comment = label;
        addCol(cs, ColumnRole::Y, tx("Modello"), Y.unit, g.gy).comment = label;
        ser.append({at, at + 1, SeriesStyle::Scatter});
        ser.append({at + 2, at + 3, SeriesStyle::Line});
    }
    finish(mw, cs);
    d.sheets << cs->id;
    GraphWindow* g = graphOf(mw, cs, tx("Fit su più curve"), ser);
    redrawn(mw, g, [&](LayerSpec& L) {
        colourPairs(L);
        L.y.title = titleWithUnit(qs(Y.displayName()), qs(Y.parsedUnit().unit.pretty()), L.unitStyle);
    });
    d.graphs << g->graphId();
    mw.openSheet(table);
    return d;
}

void seriesFitAsking(MainWindow& mw) {
    QDialog d(&mw);
    d.setWindowTitle(tx("Lo stesso fit su più curve"));
    auto* f = new QFormLayout(&d);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    const SeriesChoices& last = lastFit();
    auto* list = new CurveTable(mw, tx("Valore"));
    auto* model = new QComboBox;
    model->addItem(tx("Lineare"), "lineare");
    for (int k = 2; k <= 6; ++k) model->addItem(QString(tx("Polinomio di grado %1")).arg(k), QString("polinomio %1").arg(k));
    for (size_t k = 1; k < st::fitPresets().size(); ++k) {  // the first is the line
        const auto& p = st::fitPresets()[k];
        model->addItem(QString("%1:  %2").arg(tx(p.name), p.formula), QString::fromUtf8(p.formula));
    }
    model->addItem(tx("Funzione personalizzata"), "");
    auto* formula = new QLineEdit("a*exp(-x/t) + y0");
    auto* params = new QTableWidget(0, 3);
    params->setHorizontalHeaderLabels({tx("Parametro"), tx("Valore iniziale"), tx("Fisso")});
    params->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    params->setMinimumHeight(130);
    auto* start = new QComboBox;
    start->addItems({tx("stimati su ogni curva"), tx("quelli scritti, per tutte le curve"), tx("il risultato della curva precedente")});
    auto* problem = new QLabel;
    problem->setWordWrap(true);
    auto refresh = [=] {
        const QString chosen = model->currentData().toString();
        const bool poly = orderOf(chosen) > 0;
        if (!chosen.isEmpty() && !poly) formula->setText(chosen);
        for (QWidget* x : std::initializer_list<QWidget*>{formula, params, start}) x->setEnabled(!poly);
        formula->setReadOnly(!chosen.isEmpty());
        problem->clear();
        if (poly) return params->setRowCount(0);
        std::string err;
        const auto names = st::formulaParameters(ss(formula->text()), &err);
        if (!err.empty()) problem->setText("<span style='color:#b00'>" + qs(err).toHtmlEscaped() + "</span>");
        QMap<QString, QPair<QString, bool>> old;
        for (int r = 0; r < params->rowCount(); ++r) old[params->item(r, 0)->text()] = {params->item(r, 1)->text(), params->item(r, 2)->checkState() == Qt::Checked};
        params->setRowCount(static_cast<int>(names.size()));
        for (int r = 0; r < params->rowCount(); ++r) {
            const QString n = qs(names[static_cast<size_t>(r)]);
            const auto was = old.value(n, {last.init.contains(n) ? num(last.init[n], 6) : QString("1"), last.fixed.contains(n)});
            auto* it = new QTableWidgetItem(n);
            it->setFlags(Qt::ItemIsEnabled);
            params->setItem(r, 0, it);
            params->setItem(r, 1, new QTableWidgetItem(was.first));
            auto* tick = new QTableWidgetItem;
            tick->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            tick->setCheckState(was.second ? Qt::Checked : Qt::Unchecked);
            params->setItem(r, 2, tick);
        }
        const bool ready = preset(formula->text()) != nullptr;
        if (ready) start->setCurrentIndex(0);
        else if (start->currentIndex() == 0) start->setCurrentIndex(1);
    };
    if (!last.model.isEmpty()) {  // after a fit on one curve: the same
        const auto* p = preset(last.model);
        const int at = model->findData(p ? QString::fromUtf8(p->formula) : last.model);
        if (at < 0 && orderOf(last.model) == 0) formula->setText(last.model);
        model->setCurrentIndex(at >= 0 ? at : model->count() - 1);
    }
    QObject::connect(model, &QComboBox::currentIndexChanged, &d, refresh);
    QObject::connect(formula, &QLineEdit::editingFinished, &d, refresh);
    refresh();
    auto* text = new QLabel(tx("<span style='color:gray'>Ogni curva ha i suoi parametri, e una riga nella tabella dei risultati. Il <b>valore</b> accanto a ogni curva, per esempio la temperatura, diventa la X della tabella; si può lasciare vuoto.</span>"));
    text->setWordWrap(true);
    f->addRow(text);
    f->addRow(list);
    f->addRow(tx("Modello:"), model);
    f->addRow("y =", formula);
    f->addRow(params);
    f->addRow(tx("Valori iniziali:"), start);
    f->addRow(problem);
    finishForm(&d, f, [&] {
        refresh();
        SeriesChoices c;
        c.curves = list->curves(false);
        const QString chosen = model->currentData().toString();
        c.model = chosen.isEmpty() ? formula->text() : chosen;
        c.guess = start->currentIndex() == 0;
        c.chain = start->currentIndex() == 2;
        if (c.guess && !orderOf(c.model) && !preset(c.model.trimmed())) refuse(tx("I valori iniziali si stimano solo per i modelli pronti: scrivili nella tabella."));
        for (int r = 0; r < params->rowCount(); ++r) {
            const QString n = params->item(r, 0)->text();
            bool ok = false;
            c.init[n] = params->item(r, 1)->text().trimmed().replace(',', '.').toDouble(&ok);
            if (!ok) refuse(QString(tx("Il valore iniziale di %1 non è un numero.")).arg(n));
            if (params->item(r, 2)->checkState() == Qt::Checked) c.fixed << n;
        }
        seriesFit(mw, c);
    });
    d.exec();
}

}  // namespace analysis
