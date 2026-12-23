// Check of the peaks window (--demo-peaks <dir>) on spectra made here, whose
// peaks are known: silicon by X-rays, a carbon by Raman, a dye by UV-Vis.
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QJsonArray>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QPushButton>
#include <QTableWidget>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>

#include "app/Batch.h"
#include "app/Demo.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PeaksWindow.h"

namespace pk = sing::peaks;
using sing::ColumnRole;

namespace demo {

bool peaks(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    const QDir out(dir);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] picchi %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    auto settle = [] {
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
    };
    auto close = [](double a, double b, double share) { return std::fabs(a - b) <= share * std::fabs(b); };
    mw.resize(1440, 900);
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    mdi->closeAllSubWindows();
    p->clear();
    settle();

    struct P {
        double x, h, w, eta;
    };
    std::mt19937 random(5);
    std::normal_distribution<double> gauss(0, 1);
    auto sheet = [&](const char* name, const char* xn, const char* xu, const char* yn, const char* yu, double lo, double hi, int n, const std::vector<P>& ps,
                     const std::function<double(double)>& base, double sd, bool falling = false) {
        std::vector<double> x, y;
        for (int i = 0; i < n; ++i) {
            const double t = lo + (hi - lo) * i / (n - 1);
            double v = base(t) + sd * gauss(random);
            for (const P& q : ps) v += q.h * pk::shape(t - q.x, q.w, q.eta);
            x.push_back(t);
            y.push_back(v);
        }
        if (falling) std::reverse(x.begin(), x.end()), std::reverse(y.begin(), y.end());
        sing::Worksheet* w = p->addSheet(name);
        for (auto* c : {&w->addColumn(ColumnRole::X, xn, xu)}) c->unitAuto = false, c->data = x;
        for (auto* c : {&w->addColumn(ColumnRole::Y, yn, yu)}) c->unitAuto = false, c->data = y;
        w->recalc();
        emit p->sheetChanged(w->id);
        return w;
    };
    auto shot = [&](QWidget* w, const char* name) {
        w->parentWidget()->resize(1240, 800);
        settle();
        w->grab().save(out.filePath(QString("p-") + name + ".png"));
    };
    auto value = [&](PeaksWindow* w, const QString& name) {
        for (const AnalysisResult& r : w->results())
            if (r.name == name) return r.value;
        return static_cast<double>(NAN);
    };

    // ---- silicon, copper tube without monochromator, crystallites of 40 nm
    const double pi = std::acos(-1.0);
    const pk::Radiation& cu = pk::radiations()[0];
    auto silicon = [&](const char* name, double nm) {
        const pk::Doublet two{cu.a2 / cu.a1, pi / 180, 0.5};
        std::vector<P> lines;
        for (const auto& l : std::vector<std::pair<double, double>>{{3, 1000}, {8, 550}, {11, 300}, {16, 60}, {19, 110}, {24, 120}}) {
            const double t = 2 * std::asin(cu.a1 / 2 / (5.4310 / std::sqrt(l.first))), w = 0.9 * cu.a1 / (10 * nm * std::cos(t / 2)) * 180 / pi;
            lines.push_back({t * 180 / pi, l.second, w, 1});
            lines.push_back({two.second(t * 180 / pi), l.second / 2, w, 1});
        }
        return sheet(name, "2θ", "°", "Intensità", "", 20, 95, 3751, lines, [](double x) { return 60 + 200 * std::exp(-x / 15); }, 4);
    };
    sing::Worksheet* si = silicon("Silicio", 40);
    auto* xrd = qobject_cast<PeaksWindow*>(mw.newAnalysis("peaks", si->id));
    check(xrd && xrd->findChild<QTableWidget*>()->isColumnHidden(7) == false, "XRD riconosciuta dai gradi");
    xrd->findChild<QPushButton*>("find")->click();
    settle();
    bool right = xrd->results().size() == 36;
    const double d[] = {3.1356, 1.9202, 1.6375, 1.3578, 1.2459, 1.1086};
    for (int k = 0; k < 6; ++k) {
        const QString n = " " + QString::number(k + 1);
        right = right && close(value(xrd, "d" + n), d[k], 3e-4) && close(value(xrd, tx("Cristalliti") + n), 40, 0.15);
    }
    check(right, "XRD: sei righe, d e cristalliti");
    shot(xrd, "xrd");
    xrd->logResult();
    xrd->logResult();
    const sing::Worksheet* log = p->sheets.back().get();
    check(log->rowCount() == 12 && log->columns.size() == 18 && close(log->columns[14].data[6], d[0], 3e-4), "XRD: registrata due volte");
    // the instrument taken away: larger crystallites
    const double before = value(xrd, tx("Cristalliti") + " 1");
    QJsonObject s = xrd->state();
    s["instrument"] = 0.05;
    xrd->restore(s);
    check(value(xrd, tx("Cristalliti") + " 1") > 1.2 * before, "larghezza strumentale");

    // ---- a carbon: D and G on a fluorescence
    auto glow = [](double x) { return 900 + 700 * std::exp(-x / 900); };
    auto carbon = [&](const char* name, double ratio) {
        return sheet(name, "Raman shift", "cm^-1", "Intensità", "", 1000, 2000, 1001, {{1345, 1000 * ratio, 110, 1}, {1590, 1000, 65, 1}}, glow, 10, true);
    };
    sing::Worksheet* first = carbon("Carbonio 1", 0.9);
    sing::Worksheet* second = carbon("Carbonio 2", 1.2);
    auto* raman = qobject_cast<PeaksWindow*>(mw.newAnalysis("peaks", first->id));
    check(raman->search() && raman->results().size() == 8 && close(value(raman, tx("Posizione") + " 1"), 1345, 2e-3) &&
              close(value(raman, tx("Altezza") + " 1") / value(raman, tx("Altezza") + " 2"), 0.9, 0.05), "Raman: D e G");
    auto* table = raman->findChild<QTableWidget*>();
    table->selectAll();
    shot(raman, "raman");
    GraphWindow* g = raman->curves();
    settle();
    check(g && g->graph()->layers[0].series.size() == 5 && p->sheets.back()->columns.size() == 7, "curve in foglio e grafico");
    if (g) g->plot()->toImage(g->graph()->pageSize(), 1.5).save(out.filePath("p-curve.png"));
    // a peak removed, and put back with a click in its place
    table->clearSelection();
    table->selectRow(0);
    raman->findChild<QPushButton*>("remove")->click();
    settle();
    check(raman->results().size() == 4, "picco tolto");
    raman->addPoint(1350);
    check(raman->results().size() == 8 && close(value(raman, tx("Posizione") + " 1"), 1345, 2e-3), "picco rimesso con un clic");

    // ---- the same on another sheet, and a table of both
    quint64 source = 0;
    for (const auto& a : p->analyses)
        if (a->kind == "peaks") source = a->id;
    mw.analysisTouched(raman);
    for (const bool fresh : {false, true}) {
        const auto o = batch::repeat(mw, source, {second->id}, fresh);
        const sing::Worksheet* q = o.analyses.isEmpty() ? nullptr : batch::summary(mw, QVector<quint64>{source} + o.analyses, o.notes);
        double height[2] = {0, 1};
        if (q)
            for (const auto& c : q->columns)
                for (int k = 0; k < 2; ++k)
                    if (qs(c.longName) == tx("Altezza") + " " + QString::number(k + 1) && c.data.size() > 1) height[k] = c.data[1];
        check(q && o.notes.isEmpty() && close(height[0] / height[1], 1.2, 0.05), fresh ? "ripetuta cercando di nuovo" : "ripetuta su un altro foglio");
    }

    // ---- a dye: two bands that hide a third, against nanometres; then upside down
    sing::Worksheet* dye = sheet("Colorante", "Lunghezza d'onda", "nm", "Assorbanza", "", 350, 750, 801, {{520, 0.8, 60, 0}, {565, 0.5, 45, 0}, {430, 0.25, 50, 0}},
                                 [](double x) { return 0.05 - 5e-5 * (x - 350); }, 0.002, true);
    auto* uv = qobject_cast<PeaksWindow*>(mw.newAnalysis("peaks", dye->id));
    uv->search();
    const size_t seen = static_cast<size_t>(uv->results().size()) / 5;
    if (seen == 2) uv->addPoint(568);  // a shoulder: only a click tells it
    check(uv->results().size() == 15 && close(value(uv, tx("Posizione") + " 3"), 565, 3e-3) && close(value(uv, tx("Energia") + " 2"), 1239.842 / 520, 1e-3) &&
              close(value(uv, tx("Area") + " 2"), 0.8 * pk::shapeArea(60, 0), 0.03), "UV-Vis: banda nascosta, area ed energia");
    shot(uv, "uv");
    s = uv->state();
    s["lo"] = "480";
    uv->restore(s);
    check(uv->results().size() == 10, "intervallo: resta fuori un picco");
    s["lo"] = "";
    uv->restore(s);

    // ---- saved and read again
    QString err;
    const QString path = out.filePath("p-picchi.sgp");
    mw.analysisTouched(uv);
    const double area = value(uv, tx("Area") + " 3");
    quint64 id = 0;
    for (const auto& a : p->analyses) id = a->kind == "peaks" && a->name.contains("Colorante") ? a->id : id;
    check(p->save(path, &err), "progetto salvato");
    mdi->closeAllSubWindows();
    p->clear();
    settle();
    check(p->load(path, &err), "progetto riletto");
    uv = qobject_cast<PeaksWindow*>(mw.openAnalysis(id));
    check(uv && close(value(uv, tx("Area") + " 3"), area, 1e-9), "analisi riaperta uguale");
    std::printf("[demo] picchi: %d errori\n", bad);
    return bad == 0;
}

}  // namespace demo
