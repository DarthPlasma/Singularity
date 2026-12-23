// Check of the analyses on columns (--demo-methods <dir>), on made-up data
// whose answer is known: each by its window, with a picture, then the numbers.
#include <QAbstractButton>
#include <QComboBox>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QMdiArea>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <stdexcept>

#include "app/Analysis.h"
#include "app/Demo.h"
#include "app/Electro.h"
#include "app/Fits.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Signals.h"
#include "app/Statistics.h"
#include "app/WorksheetWindow.h"

using sing::ColumnRole;

namespace demo {

bool methods(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    const QDir out(dir);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] metodi %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    mw.resize(1440, 900);
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    auto fresh = [&] {
        mdi->closeAllSubWindows();
        p->clear();
        QApplication::processEvents();
    };
    // the window of an analysis: a picture, OK; a box that says no is a failure
    auto window = [&](const char* action, const char* picture, const std::function<void(QDialog*)>& change = {}) {
        const size_t before = p->sheets.size();
        bool refused = false, seen = false;
        QTimer t;
        QObject::connect(&t, &QTimer::timeout, &mw, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                std::printf("  %s: %s\n", action, qPrintable(box->text()));
                refused = true;
                box->reject();
            } else if (auto* d = qobject_cast<QDialog*>(top)) {
                if (refused) return d->reject();
                if (change && !seen) change(d);
                if (!seen) d->grab().save(out.filePath(QString("m-") + picture + "-finestra.png"));
                seen = true;
                if (auto* bb = d->findChild<QDialogButtonBox*>()) QTimer::singleShot(0, bb->button(QDialogButtonBox::Ok), &QAbstractButton::click);
            }
        });
        t.start(60);
        analysis::run(mw, action);
        t.stop();
        const bool ok = seen && !refused && (p->sheets.size() > before || !std::strcmp(action, "ohmic") || !std::strcmp(action, "ranks") || !std::strcmp(action, "filter"));
        check(ok, (std::string("finestra ") + action).c_str());
        return ok;
    };
    auto picture = [&](quint64 graph, const char* name) {
        GraphWindow* g = mw.openGraph(graph);
        g->plot()->toImage(g->graph()->pageSize(), 1.5).save(out.filePath(QString("m-") + name + ".png"));
    };
    auto last = [&] { return p->graphs.empty() ? 0 : p->graphs.back()->id; };
    auto value = [](const analysis::Done& d, const QString& start) {
        for (const auto& r : d.values)
            if (r.name.startsWith(start)) return r.value;
        return std::nan("");
    };
    auto near = [](double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); };
    auto column = [](sing::Worksheet* w, ColumnRole r, const char* name, const char* unit, const std::vector<double>& v, const char* note = "") -> sing::Column& {
        auto& c = w->addColumn(r, name, unit);
        c.unitAuto = false;
        c.data = v;
        c.comment = note;
        return c;
    };
    std::mt19937 random(5);
    std::normal_distribution<double> noise(0, 1);
    analysis::Done d;

    // ---- a cell of 10 mg: 150 mAh/g that fade 1 % a cycle, 99 % of efficiency
    fresh();
    sing::Worksheet* w = p->addSheet("Cella A");
    {
        std::vector<double> t, i, v;
        double now = 0;  // h
        for (int n = 0; n < 12; ++n) {
            const double q = 1.5 * std::pow(0.99, n);  // mAh discharged
            for (int s = 0; s < 2; ++s) {
                const double cap = s ? q : q / 0.99, amps = 0.75, hours = cap / amps;
                for (int k = 0; k <= 200; ++k) {
                    const double x = s ? 1 - k / 200.0 : k / 200.0;  // state of charge
                    t.push_back(now + hours * k / 200);
                    i.push_back(s ? -amps : amps);
                    v.push_back(3.4 + 0.25 * (std::tanh((x - 0.35) / 0.5) + 0.5 * std::log((x + 0.01) / (1.01 - x)) / 5) + (s ? -0.04 : 0.04));
                }
                now += hours;
                for (int k = 1; k <= 3; ++k) t.push_back(now + k * 0.02), i.push_back(0), v.push_back(3.4);
                now += 0.08;
            }
        }
        column(w, ColumnRole::X, "Tempo", "h", t);
        column(w, ColumnRole::Y, "Potenziale", "V", v);
        column(w, ColumnRole::Y, "Corrente", "mA", i);
        w->recalc();
    }
    mw.openSheet(w->id);
    analysis::BatteryChoices b;
    b.sheet = w->id, b.t = 0, b.v = 1, b.i = 2, b.mass = 0.010, b.curves = "1, 6-7, ultimo";
    d = analysis::battery(mw, b);
    check(near(value(d, tx("Capacità in scarica, ciclo %1").arg(1)), 150, 1e-6) && near(value(d, tx("Efficienza coulombica, ciclo %1").arg(1)), 99, 1e-6) &&
              near(value(d, tx("Ritenzione al ciclo %1").arg(12)), 100 * std::pow(0.99, 11), 1e-6) && value(d, tx("Cicli")) == 12 && d.sheets.size() == 3 && d.graphs.size() == 3,
          "batteria");
    check(p->sheet(d.sheets[0])->columns[1].unit == "mAh/g" && p->sheet(d.sheets[1])->columns.size() == 16, "batteria: fogli");
    picture(d.graphs[0], "batteria-cicli");
    picture(d.graphs[1], "batteria-curve");
    picture(d.graphs[2], "batteria-dqdv");
    mw.openSheet(w->id);
    window("battery", "batteria");

    // ---- cyclic voltammetries: diffusion, D = 7e-6 cm2/s, 1 mM, 0.0707 cm2
    fresh();
    w = p->addSheet("Ferrocene");
    for (double mv : {10., 20., 50., 100., 200.}) {
        std::vector<double> e, i;
        const double top = 0.4463 * 96485.33212 * 0.0707e-4 * std::sqrt(96485.33212 / (8.314462618 * 298.15) * mv * 1e-3 * 7e-10) * 1e6;  // µA, 1 mol/m3
        for (int k = 0; k <= 1200; ++k) {
            const bool up = k <= 600;
            const double x = up ? k * 0.001 : 1.2 - k * 0.001, z = up ? (x - 0.33) / 0.035 : (0.27 - x) / 0.035;
            const double shape = z < 0 ? std::exp(-z * z) : 0.35 + 0.65 * std::exp(-z * z / 2);  // a tail, as of diffusion
            e.push_back(x);
            i.push_back((up ? 1 : -1) * (top * shape + 0.02 * mv * 0.1) + 0.01 * noise(random));
        }
        const std::string note = std::to_string(static_cast<int>(mv)) + " mV/s";
        column(w, ColumnRole::X, "E", "V", e);
        column(w, ColumnRole::Y, "I", "µA", i, note.c_str());
    }
    w->recalc();
    mw.openSheet(w->id);
    analysis::RandlesChoices rs;
    for (int k = 0; k < 5; ++k) rs.curves.append({w->id, 2 * k, 2 * k + 1, std::vector<double>{10, 20, 50, 100, 200}[k], {}});
    rs.area = 0.0707, rs.anodic = {0.02, 0.12, 0, 0}, rs.cathodic = {0.5, 0.58, 0, 0};
    d = analysis::randles(mw, rs);
    check(near(value(d, tx("D dal picco anodico")), 7e-6, 0.03) && near(value(d, tx("D dal picco catodico")), 7e-6, 0.03) && near(value(d, tx("E½ medio")), 0.3, 0.01), "Randles-Sevcik");
    picture(d.graphs[0], "randles");
    mw.openSheet(w->id);
    window("randles", "randles");

    // ---- ohmic drop: 0.1 V at 10 mA with 10 Ω, all of it taken away
    fresh();
    w = p->addSheet("Polarizzazione");
    {
        std::vector<double> e, i, tafel;
        for (int k = 0; k <= 100; ++k) i.push_back(0.1 * (k + 1)), e.push_back(1000 * (0.2 + 0.06 * std::log10(i.back())) + 10 * i.back());
        column(w, ColumnRole::X, "E", "mV", e);
        column(w, ColumnRole::Y, "I", "mA", i);
        w->recalc();
    }
    mw.openSheet(w->id);
    d = analysis::ohmicDrop(mw, {w->id, 1, 10, 100, 0});
    check(w->columns.size() == 4 && w->columns[2].unit == "mV" && near(w->columns[2].data[99], 260, 1e-9) && w->columns[2].role == ColumnRole::X && w->xFor(3) == 2 && w->columns[3].data[99] == 10, "iR");
    check(p->undo(w->id) && w->columns.size() == 2, "iR annullata");
    window("ohmic", "ir");
    w->columns[1].unit = "mA/cm^2";
    w->recalc();
    p->undo(w->id);
    w->columns[1].unit = "mA/cm^2";
    analysis::ohmicDrop(mw, {w->id, 1, 5, 100, 2});  // 5 Ω · 2 cm²
    check(near(w->columns[2].data[99], 260, 1e-9), "iR con una densita'");

    // ---- rotating disc: n = 3.9, jk of a Tafel line
    fresh();
    w = p->addSheet("RDE");
    for (double rpm : {400., 900., 1600., 2500.}) {
        std::vector<double> e, j;
        const double lim = 0.62 * 3.9 * 96485.33212 * std::pow(1.9e-9, 2.0 / 3) * std::pow(1e-6, -1.0 / 6) * 1.2 * std::sqrt(2 * 3.14159265358979323846 * rpm / 60) / 10;
        for (int k = 0; k <= 160; ++k) {
            e.push_back(1 - k * 0.005);
            const double jk = 3 * std::pow(10, (0.85 - e.back()) / 0.12);
            j.push_back(-jk * lim / (jk + lim));
        }
        column(w, ColumnRole::X, "E", "V", e);
        column(w, ColumnRole::Y, "j", "mA/cm^2", j, (std::to_string(static_cast<int>(rpm)) + " rpm").c_str());
    }
    w->recalc();
    mw.openSheet(w->id);
    analysis::KouteckyChoices kl;
    for (int k = 0; k < 4; ++k) kl.curves.append({w->id, 2 * k, 2 * k + 1, std::vector<double>{400, 900, 1600, 2500}[k], {}});
    kl.potentials = {0.8, 0.7, 0.6};
    d = analysis::koutecky(mw, kl);
    check(near(value(d, tx("n a %1 V").arg("0.7")), 3.9, 1e-3) && near(value(d, tx("jk a %1 V").arg("0.7")), -3 * std::pow(10, 0.15 / 0.12), 1e-2), "Koutecky-Levich");
    picture(d.graphs[0], "koutecky");
    mw.openSheet(w->id);
    window("koutecky", "koutecky");

    // ---- Mott-Schottky from Z'' at 1 kHz: n type, 2e18 cm-3, flat band -0.3 V, ε 10
    fresh();
    w = p->addSheet("ZnO");
    {
        std::vector<double> e, re, im;
        for (int k = 0; k <= 40; ++k) {
            e.push_back(-0.2 + 0.03 * k);
            const double c2 = 2 / (10 * 8.8541878128e-12 * 1.602176634e-19 * 2e24) * (e.back() + 0.3 - 0.025693);
            re.push_back(20 + 0.1 * noise(random));
            im.push_back(-1 / (2 * 3.14159265358979323846 * 1000 * 0.5e-4 / std::sqrt(c2)));
        }
        column(w, ColumnRole::X, "E", "V", e);
        column(w, ColumnRole::Y, "Z'", "Ω", re);
        column(w, ColumnRole::Y, "Z''", "Ω", im);
        w->recalc();
    }
    mw.openSheet(w->id);
    d = analysis::mottSchottky(mw, {w->id, 0, 2, true, 1000, 0.5, 10, 25, 0.1, 0.8});
    check(near(value(d, tx("Donatori (tipo n)")), 2e18, 1e-4) && near(value(d, tx("Potenziale di banda piatta")), -0.3, 1e-3), "Mott-Schottky");
    picture(d.graphs[0], "mott");
    mw.openSheet(w->id);
    window("mott", "mott");

    // ---- double layer: 2 mF on 1 cm2, so 50 cm2 at 40 µF/cm2
    fresh();
    for (int mv : {10, 20, 40, 80}) {  // a sheet each: the rate is in its name
        w = p->addSheet(QString("CV %1 mV").arg(mv));
        std::vector<double> e, i;
        for (int k = 0; k <= 400; ++k) {
            const bool up = k <= 200;
            e.push_back(up ? k * 0.0005 : 0.2 - k * 0.0005);
            const double since = up ? k * 0.0005 : (k - 200) * 0.0005;
            i.push_back((up ? 1 : -1) * 2e-3 * mv * (1 - 2 * std::exp(-since / 0.006)) + 0.002 * noise(random));
        }
        column(w, ColumnRole::X, "E", "V", e);
        column(w, ColumnRole::Y, "I", "mA", i);
        w->recalc();
    }
    analysis::LayerChoices dl;
    for (int k = 0; k < 4; ++k) dl.curves.append({p->sheets[k]->id, 0, 1, std::vector<double>{10, 20, 40, 80}[k], {}});
    dl.E = 0.05, dl.area = 1;
    d = analysis::doubleLayer(mw, dl);
    check(near(value(d, "ECSA"), 50, 0.05) && near(value(d, tx("Fattore di rugosità")), 50, 0.05), "doppio strato");
    picture(d.graphs[0], "doppio-strato");
    mw.openSheet(p->sheets[0]->id);
    window("layer", "doppio-strato");

    // ---- fits: which model, with its band; and one for many curves
    fresh();
    w = p->addSheet("Decadimento");
    {
        std::vector<double> x, y;
        for (int k = 0; k < 50; ++k) x.push_back(k), y.push_back(1 + 8 * std::exp(-k / 9.0) + 0.15 * noise(random));
        column(w, ColumnRole::X, "Tempo", "s", x);
        column(w, ColumnRole::Y, "Segnale", "mV", y);
        w->recalc();
    }
    mw.openSheet(w->id);
    d = analysis::compare(mw, {w->id, 1, {"lineare", "polinomio 2", "polinomio 5", "Esponenziale (decadimento)", "a/(x+b); a=50, b=5", "a*boh(x)"}});
    check(d.values.size() == 5 && d.values[0].name.startsWith(tx("Esponenziale (decadimento)")) && d.notes.size() >= 1, "confronto tra modelli");
    picture(d.graphs[0], "confronto");
    mw.openSheet(w->id)->selectColumn(1);
    window("compare", "confronto");
    w = p->addSheet("Taratura");
    {
        std::vector<double> x, y;
        for (int k = 1; k <= 12; ++k) x.push_back(k), y.push_back(0.4 + 1.2 * k + 0.9 * noise(random));
        column(w, ColumnRole::X, "Concentrazione", "mmol/L", x);
        column(w, ColumnRole::Y, "Segnale", "mV", y);
        w->recalc();
    }
    mw.openSheet(w->id)->selectColumn(1);
    analysis::run(mw, "linear");
    const sing::Worksheet* line = p->sheets.back().get();
    check(analysis::bands() == analysis::Bands::None || (line->columns.size() >= 8 && line->columns[6].data[0] < line->columns[5].data[0] && line->columns[7].data[0] > line->columns[5].data[0]), "banda di confidenza");
    picture(last(), "banda");
    {
        GraphWindow* g = mw.openGraph(last());
        const QImage im = g->plot()->toImage(g->graph()->pageSize(), 1);
        int filled = 0;  // the pale red between the two edges
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) {
                const QColor c = im.pixelColor(x, y);
                filled += c.red() > 240 && c.green() > 205 && c.green() < 225 && std::abs(c.green() - c.blue()) < 4;
            }
        check(analysis::bands() == analysis::Bands::None || filled > im.width() * im.height() / 100, "banda riempita nell'immagine");
    }

    fresh();
    w = p->addSheet("Cinetica");
    for (int c = 0; c < 4; ++c) {
        std::vector<double> x, y;
        for (int k = 0; k < 40; ++k) x.push_back(k * 0.5), y.push_back((c + 1) * 3 * std::exp(-x.back() / 4.5) + 0.8 + 0.08 * noise(random));
        column(w, ColumnRole::X, "Tempo", "s", x);
        column(w, ColumnRole::Y, "Segnale", "mV", y, (std::to_string((c + 1) * 10) + " µM").c_str());
    }
    w->recalc();
    mw.openSheet(w->id);
    analysis::GlobalChoices gf;
    for (int k = 0; k < 4; ++k) gf.curves.append({w->id, 2 * k, 2 * k + 1, 10. * (k + 1), QString("%1 µM").arg(10 * (k + 1))});
    gf.formula = "Esponenziale (decadimento)", gf.shared = QStringList{"t", "y0"}, gf.guess = true;
    d = analysis::globalFit(mw, gf);
    check(near(value(d, "t ("), 4.5, 0.03) && near(value(d, "A, 40"), 12, 0.03) && value(d, tx("Parametri liberi")) == 6, "fit globale");
    picture(d.graphs[0], "globale");
    gf.formula = "k*p*exp(-x/t)+y0", gf.shared = QStringList{"k", "t", "y0"}, gf.guess = false, gf.init = {{"k", 1}, {"t", 2}, {"y0", 0}};
    d = analysis::globalFit(mw, gf);
    check(near(value(d, "k ("), 0.3, 0.02) && value(d, tx("Parametri liberi")) == 3, "fit globale con p");
    mw.openSheet(w->id);
    window("global", "globale", [](QDialog* x) {
        auto* t = x->findChild<QTableWidget*>();
        for (int r = 0; r < t->rowCount(); ++r)
            if (t->item(r, 0)->text() != "A") t->item(r, 2)->setCheckState(Qt::Checked);
    });

    // ---- the same analysis on many curves: decays at four temperatures, in sheets of their own
    fresh();
    analysis::SeriesChoices sf;
    for (int k = 0; k < 4; ++k) {
        const double celsius = 25 + 10 * k;
        w = p->addSheet(QString("Decadimento %1 °C").arg(celsius));
        std::vector<double> x, y;
        const double scale = k == 1 ? 1e3 : 1;  // one of them in mV
        for (int j = 0; j <= 60; ++j) {
            x.push_back(j * 0.5);
            y.push_back(scale * ((2 + k) * std::exp(-x.back() / (8 - k)) + 0.5 + 0.02 * noise(random)));
        }
        column(w, ColumnRole::X, "Tempo", "s", x);
        column(w, ColumnRole::Y, "Tensione", k == 1 ? "mV" : "V", y);
        w->recalc();
        sf.curves.append({w->id, 0, 1, celsius, "Tensione"});
    }
    const quint64 firstDecay = p->sheets[0]->id;
    sf.model = "Esponenziale (decadimento)";
    d = analysis::seriesFit(mw, sf);
    {
        const sing::Worksheet* t = p->sheet(d.sheets[0]);
        const sing::Column *tau = t->byName("t"), *A = nullptr;
        for (const auto& c : t->columns) {
            if (c.longName == "t") tau = &c;
            if (c.longName == "A" || c.longName == "a") A = &c;
        }
        check(t->rowCount() == 4 && t->columns[0].data == std::vector<double>({25, 35, 45, 55}) && tau && near(tau->data[0], 8, 0.05) && near(tau->data[3], 5, 0.05) && A &&
                  near(A->data[1], 3, 0.03),
              "stesso fit su piu' fogli, unita' convertite");
        check(t->columns[1].text[0].find("25") != std::string::npos && p->graphs.back()->layers[0].series.size() == 8, "nomi delle curve e grafico");
    }
    picture(d.graphs[0], "serie-fit");
    const size_t made = p->sheets.size();
    bool no = false;
    sf.model = "k*x+", sf.guess = false;
    try {
        analysis::seriesFit(mw, sf);
    } catch (const std::invalid_argument&) {
        no = p->sheets.size() == made;
    }
    check(no, "formula sbagliata: niente resta");
    sf.model = "k*exp(-x/tau)+c", sf.init = {{"k", 2}, {"tau", 5}, {"c", 0.5}}, sf.fixed = QStringList{"c"}, sf.chain = true;
    d = analysis::seriesFit(mw, sf);
    check(near(value(d, "tau, Decadimento 55"), 5, 0.05) && value(d, "c, ") == 0.5, "formula propria, un parametro fisso, dalla curva precedente");
    sf.model = "lineare", sf.init = {}, sf.fixed = QStringList();
    p->sheet(sf.curves[2].sheet)->columns[1].data.assign(61, std::nan(""));
    d = analysis::seriesFit(mw, sf);
    check(d.notes.size() == 1 && p->sheet(d.sheets[0])->columns[3].text[2].size() > 3 && std::isnan(p->sheet(d.sheets[0])->columns[4].data[2]) &&
              p->sheet(d.sheets[0])->columns[4].unit == "V/s",
          "una curva senza dati: resta vuota, con la nota");
    for (size_t k = p->sheets.size(); k-- > 4;) mw.remove(1, p->sheets[k]->id);
    while (!p->graphs.empty()) mw.remove(2, p->graphs.back()->id);
    mw.remove(1, sf.curves[2].sheet);
    mw.openSheet(firstDecay);
    window("series", "serie-fit", [](QDialog* x) {
        for (auto* c : x->findChildren<QComboBox*>())
            if (const int at = c->findData("y0 + A*exp(-x/t)"); at >= 0) c->setCurrentIndex(at);
    });

    // ---- kinetics at three concentrations: i0 = 1, 2, 4 µA, 0.6 and 0.4
    fresh();
    QVector<analysis::CurveRef> polar;
    for (int k = 0; k < 3; ++k) {
        w = p->addSheet(QString("Fe %1 mM").arg(5 << k));
        std::vector<double> e, i;
        for (int j = 0; j <= 80; ++j) {
            e.push_back(0.1 * k + (j - 40) * 5.0 + 0.5);  // mV
            i.push_back(sing::kin::butlerVolmer(e.back() / 1e3, 1 << k, 0.6, 0.4, 0.1e-3 * k, 1, 298.15) * (1 + 0.004 * noise(random)));
        }
        column(w, ColumnRole::X, "Potenziale", "mV", e);
        column(w, ColumnRole::Y, "Corrente", "µA", i);
        w->recalc();
        polar.append({w->id, 0, 1, static_cast<double>(5 << k), "Corrente"});
    }
    const quint64 firstPolar = p->sheets[0]->id;
    d = analysis::seriesTafel(mw, polar, {100, 200, 100, 200, 1, 25});
    check(near(value(d, tx("Pendenza anodica per decade")), 98.6, 0.02) && near(value(d, tx("α catodico")), 0.4, 0.02) && near(value(d, "i_corr, Fe 20 mM"), 4, 0.05) &&
              p->sheet(d.sheets[0])->columns[0].data[2] == 20,
          "Tafel su piu' curve");
    picture(d.graphs[0], "serie-tafel");
    d = analysis::seriesButler(mw, polar, {});
    check(near(value(d, "i₀, Fe 5 mM"), 1, 0.03) && near(value(d, "i₀, Fe 20 mM"), 4, 0.03) && near(value(d, "αa"), 0.6, 0.02) && d.notes.isEmpty(), "Butler-Volmer su piu' curve");
    picture(d.graphs[0], "serie-butler");
    mw.openSheet(d.sheets[0])->parentWidget()->resize(900, 260);
    QApplication::processEvents();
    mw.openSheet(d.sheets[0])->parentWidget()->grab().save(out.filePath("m-serie-tabella.png"));
    for (size_t k = p->sheets.size(); k-- > 3;) mw.remove(1, p->sheets[k]->id);
    mw.openSheet(firstPolar);
    window("tafels", "serie-tafel");
    for (size_t k = p->sheets.size(); k-- > 3;) mw.remove(1, p->sheets[k]->id);
    mw.openSheet(firstPolar);
    window("bvs", "serie-butler");
    QApplication::processEvents();
    mw.grab().save(out.filePath("m-programma.png"));

    // ---- four electrolytes: B and C alike, D the best; one column in µA
    fresh();
    w = p->addSheet("Elettroliti");
    {
        const double at[] = {10, 12, 12.3, 15};
        const char* const names[] = {"LiPF₆", "LiTFSI", "LiFSI", "Misto"};
        for (int k = 0; k < 4; ++k) {
            std::vector<double> v;
            for (int i = 0; i < 8; ++i) v.push_back((at[k] + 0.7 * noise(random)) * (k == 2 ? 1000 : 1));
            column(w, ColumnRole::Y, names[k], k == 2 ? "µA" : "mA", v);
        }
        w->recalc();
    }
    analysis::GroupsOf groups;
    groups.sheet = w->id;
    groups.columns = {0, 1, 2, 3};
    d = analysis::compareGroups(mw, groups, {});
    {
        const auto& t = *p->sheet(d.sheets[0]);
        check(value(d, "p") < 1e-6 && t.columns.back().text == std::vector<std::string>{"c", "b", "b", "a"} && near(t.columns[3].data[2], 12.3, 0.05) && p->sheet(d.sheets[1])->columns[2].data.size() == 6,
              "confronto tra gruppi");
    }
    picture(d.graphs[0], "gruppi");
    mw.openSheet(d.sheets[1])->parentWidget()->resize(720, 260);
    QApplication::processEvents();
    mw.openSheet(d.sheets[1])->parentWidget()->grab().save(out.filePath("m-gruppi-tabella.png"));
    analysis::CompareGroups other;
    other.test = analysis::CompareGroups::Kruskal;
    d = analysis::compareGroups(mw, groups, other);
    check(value(d, "H") > 15 && value(d, "p") < 1e-3 && p->sheet(d.sheets[0])->columns.back().text[3].front() == 'a', "Kruskal-Wallis");
    other.test = analysis::CompareGroups::Welch;
    d = analysis::compareGroups(mw, groups, other);
    check(value(d, "F") > 20 && p->sheet(d.sheets[1])->columns.size() == 7, "Welch");
    d = analysis::rankTest(mw, w->id, {0, 1}, analysis::RankKind::MannWhitney);
    check(near(value(d, tx("Differenza tipica")), -2, 0.5), "Mann-Whitney");
    d = analysis::normality(mw, w->id, {0});
    check(value(d, "p") > 0.01 && d.graphs.size() == 1, "normalita'");
    picture(d.graphs[0], "qq");
    mw.openSheet(w->id);
    window("groups", "gruppi");
    mw.openSheet(w->id);
    window("ranks", "ranghi");
    mw.openSheet(w->id);
    window("normal", "qq");
    {
        bool refused = false;
        column(w, ColumnRole::Y, "Potenziale", "V", {1, 2, 3});
        const size_t before = p->sheets.size();
        try {
            groups.columns << 4;
            analysis::compareGroups(mw, groups, {});
        } catch (const std::exception&) {
            refused = true;
        }
        check(refused && p->sheets.size() == before, "grandezze diverse rifiutate");
    }

    // ---- temperature and catalyst: the second one gains more from the heat
    fresh();
    w = p->addSheet("Catalizzatori");
    {
        std::vector<double> t, y;
        std::vector<std::string> kind;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j)
                for (int k = 0; k < 5; ++k) {
                    t.push_back(25 + 20 * i);
                    kind.push_back(j ? "Pt/C" : "Ni-Fe");
                    y.push_back(20 + 4 * i + (j ? 3 + 5 * i : 0) + noise(random));
                }
        column(w, ColumnRole::X, "Temperatura", "°C", t);
        auto& c = w->addColumn(ColumnRole::None, "Catalizzatore");
        c.kind = sing::ColumnKind::Text;
        c.text = kind;
        column(w, ColumnRole::Y, "Corrente", "mA/cm²", y);
        w->recalc();
    }
    d = analysis::twoFactors(mw, {w->id, 2, 0, 1});
    check(value(d, "p Temperatura") < 1e-6 && value(d, "p Temperatura ×") < 1e-4 && value(d, "p Catalizzatore") < 1e-6 && !d.notes.isEmpty() && p->sheet(d.sheets[1])->columns.size() == 6 &&
              p->sheet(d.sheets[1])->columns[0].data[2] == 65,
          "ANOVA a due vie");
    picture(d.graphs[0], "duevie");
    d = analysis::twoFactors(mw, {w->id, 2, 1, 0});
    picture(d.graphs[0], "duevie-nomi");
    mw.openSheet(w->id);
    window("twoway", "duevie");
    groups = {w->id, {}, 2, 1};
    d = analysis::compareGroups(mw, groups, {});
    check(p->sheet(d.sheets[0])->columns[1].text == std::vector<std::string>{"Ni-Fe", "Pt/C"}, "gruppi da una colonna");

    // ---- spectra of mixtures of two dyes: two components, three families
    fresh();
    w = p->addSheet("Spettri");
    {
        auto& c = w->addColumn(ColumnRole::Label, "Lotto");
        c.kind = sing::ColumnKind::Text;
        std::vector<std::vector<double>> v(41);
        for (int i = 0; i < 24; ++i) {
            const int lot = i / 8;
            c.text.push_back(std::string("Lotto ") + static_cast<char>('A' + lot));
            const double a = (lot == 0 ? 1.0 : lot == 1 ? 0.5 : 0.8) + 0.05 * noise(random), b = (lot == 0 ? 0.2 : lot == 1 ? 0.6 : 0.9) + 0.05 * noise(random);
            for (int k = 0; k <= 40; ++k) {
                const double x = 400 + 7.5 * k;
                v[static_cast<size_t>(k)].push_back(a * std::exp(-std::pow((x - 480) / 35, 2)) + b * std::exp(-std::pow((x - 600) / 40, 2)) + 0.003 * noise(random));
            }
        }
        for (int k = 0; k <= 40; ++k) column(w, ColumnRole::Y, qPrintable(QString("%1 nm").arg(400 + 7.5 * k)), "", v[static_cast<size_t>(k)]);
        w->recalc();
    }
    QList<int> wavelengths;
    for (int k = 1; k <= 41; ++k) wavelengths << k;
    d = analysis::components(mw, {w->id, wavelengths, 0, false, 0});
    check(d.sheets.size() == 3 && d.graphs.size() == 2 && value(d, tx("Varianza spiegata ") + "PC1") + value(d, tx("Varianza spiegata ") + "PC2") > 99 && mw.openGraph(d.graphs[0])->graph()->layers[0].series.size() == 3 &&
              p->sheet(d.sheets[1])->columns[0].data[1] == 407.5,
          "componenti principali");
    picture(d.graphs[0], "pca-punteggi");
    picture(d.graphs[1], "pca-pesi");
    mw.openSheet(w->id);
    window("pca", "pca");

    // ---- a current that decays, with the mains and its third harmonic on it
    fresh();
    w = p->addSheet("Cronoamperometria");
    {
        std::vector<double> t, clean, dirty;
        for (int k = 0; k < 4000; ++k) {
            t.push_back(k * 0.5);  // ms
            clean.push_back(2 + 3 * std::exp(-t.back() / 400));
            dirty.push_back(clean.back() + 0.4 * std::sin(2 * 3.14159265358979 * 0.05 * t.back() + 0.4) + 0.12 * std::sin(2 * 3.14159265358979 * 0.15 * t.back()) + 0.05 * noise(random));
        }
        column(w, ColumnRole::X, "Tempo", "ms", t);
        column(w, ColumnRole::Y, "Corrente", "mA", dirty);
        w->recalc();
        analysis::SignalOf s;
        s.sheet = w->id, s.y = {1}, s.x = 0;
        d = analysis::spectrumOf(mw, s, {});
        check(near(value(d, tx("Frequenza %1").arg(1)), 50, 1e-3) && near(value(d, tx("Ampiezza %1").arg(1)), 0.4, 0.02) && near(value(d, tx("Frequenza %1").arg(2)), 150, 1e-3) && near(value(d, tx("Ampiezza %1").arg(2)), 0.12, 0.06),
              "spettro");
        picture(d.graphs[0], "spettro");
        analysis::SpectrumChoices welch;
        welch.options.segments = 8, welch.density = true;
        d = analysis::spectrumOf(mw, s, welch);
        picture(d.graphs[0], "spettro-densita");
        check(p->sheet(d.sheets[0])->columns.size() == 3 && p->sheet(d.sheets[0])->columns[2].unit == "mA^2/Hz", "densita' spettrale");
        auto away = [&](int c) {  // from the clean one, without the first and last tenth of a second
            double worst = 0;
            for (size_t k = 400; k < 3600; ++k) worst = std::max(worst, std::fabs(w->columns[static_cast<size_t>(c)].data[k] - clean[k]));
            return worst;
        };
        analysis::FilterChoices f;
        f.kind = analysis::FilterChoices::Mains, f.f1 = 50;
        d = analysis::filterSignal(mw, s, f);
        check(w->columns.size() == 3 && away(2) < 0.25 && away(1) > 0.45 && near(value(d, tx("Scarto tolto a %1").arg("Corrente")), 0.297, 0.05), "filtro di rete");
        f.kind = analysis::FilterChoices::Low, f.f1 = 10;
        d = analysis::filterSignal(mw, s, f);
        check(away(2) < 0.03, "passa-basso");
        picture(d.graphs[0], "filtro");
        // left out points and a gap in the time: the rest of the rows as before
        w->columns[1].masked = {100};
        w->columns[1].data[200] = NAN;
        d = analysis::filterSignal(mw, s, f);
        check(std::isnan(w->columns[2].data[200]) && std::isnan(w->columns[2].data[100]) && away(2) < 0.04 && !d.notes.isEmpty(), "filtro con buchi");
        w->columns[1].masked.clear();
        w->columns[1].data[200] = dirty[200];
    }
    mw.openSheet(w->id);
    window("fft", "spettro");
    mw.openSheet(w->id);
    window("filter", "filtro");
    mw.openSheet(w->id);
    window("filter", "filtro-rete", [&](QDialog* q) {
        for (auto* b : q->findChildren<QComboBox*>())
            if (b->count() == 5 && b->itemText(4).contains("50 Hz")) b->setCurrentIndex(4);
        QEventLoop wait;
        QTimer::singleShot(250, &wait, &QEventLoop::quit);
        wait.exec();
    });
    fresh();
    return bad == 0;
}

}  // namespace demo
