#include "app/Demo.h"

#include <cstdio>
#include <QPainter>
#include <QMenu>
#include <QMenuBar>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMessageBox>
#include <QSpinBox>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <cmath>

#include "app/Analysis.h"
#include "app/Dialogs.h"
#include "app/Lang.h"
#include "app/EisWindow.h"
#include <QScrollArea>
#include <QScrollBar>
#include "app/GraphWindow.h"
#include "app/MainWindow.h"
#include "app/VoltWindow.h"
#include "app/WorksheetWindow.h"
#include "core/textio.h"
#include "electro/kinetics.h"

using sing::Column;
using sing::ColumnRole;

namespace demo {

namespace {
void settle() {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
}
void shot(MainWindow& mw, const QString& dir, const QString& name) {
    settle();
    mw.grab().save(QDir(dir).filePath(name + ".png"));
}
sing::Worksheet* load(MainWindow& mw, const QString& path, const QString& name) {
    sing::ImportResult r = sing::readTable(path.toStdString(), {});
    if (!r.ok) return nullptr;
    sing::Worksheet* w = mw.project()->addSheet(name);
    for (size_t k = 0; k < r.columns.size(); ++k) {
        Column& c = w->addColumn(k == 0 ? ColumnRole::X : ColumnRole::Y, r.columns[k].longName, r.columns[k].unit);
        c.unitAuto = false;
        c.data = r.columns[k].data;
    }
    w->recalc();
    return w;
}
void maximize(QWidget* w) {
    if (auto* sub = qobject_cast<QMdiSubWindow*>(w->parentWidget())) sub->showMaximized();
}
// closes any message box left open by an error, printing its text
void watchMessages() {
    auto* t = new QTimer(qApp);
    QObject::connect(t, &QTimer::timeout, [] {
        if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            fprintf(stderr, "[demo] messaggio: %s\n", qPrintable(m->text()));
            m->accept();
        }
    });
    t->start(300);
}
void autoAccept() {
    QTimer::singleShot(200, [] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) d->accept();
    });
}
void placeActive(QMdiArea* mdi, int x, int y, int w, int h) {
    if (!mdi) return;
    if (QMdiSubWindow* a = mdi->activeSubWindow()) {
        a->resize(w, h);
        a->move(x, y);
    }
}
}  // namespace

void run(MainWindow& mw, const QString& dir, const QString& dataDir) {
    QDir().mkpath(dir);
    watchMessages();
    mw.resize(1440, 900);
    mw.show();
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    if (mdi) mdi->closeAllSubWindows();
    p->clear();

    // --- 1. battery discharge: t in h, I in mA, Q = integ(I, t) -> mAh
    sing::Worksheet* w = p->addSheet("Scarica");
    w->addColumn(ColumnRole::X, "Tempo", "h");
    w->addColumn(ColumnRole::Y, "Corrente", "mA");
    w->addColumn(ColumnRole::Y, "Tensione", "V");
    for (int k = 0; k <= 50; ++k) {
        double h = k * 0.1;
        w->columns[0].data.push_back(h);
        w->columns[1].data.push_back(250.0 * (1 - 0.02 * h));
        w->columns[2].data.push_back(std::round((4.15 - 0.12 * h - 0.4 * std::pow(h / 5.0, 6)) * 1e4) / 1e4);
    }
    w->addColumn(ColumnRole::Y, "Carica").formula = "integ(B, A)";
    w->addColumn(ColumnRole::Y, "Carica", "C").formula = "D";
    w->columns.back().unitAuto = false;
    w->addColumn(ColumnRole::Y, "Energia").formula = "integ(B*C, A)";
    w->addColumn(ColumnRole::Y, "Potenza").formula = "B*C";
    w->recalc();
    emit p->sheetChanged(w->id);
    WorksheetWindow* sw = mw.openSheet(w->id);
    if (sw) {
        sw->parentWidget()->resize(760, 600);
        sw->parentWidget()->move(0, 0);
    }
    GraphWindow* g = mw.plotColumns(w->id, {2}, SeriesStyle::Line);
    if (g) {
        GraphSpec* gs = g->graph();
        SeriesSpec s2 = gs->layers[0].series[0];
        s2.yCol = w->columns[3].id;
        s2.y2 = true;
        s2.color = seriesColor(1);
        gs->layers[0].series.append(s2);
        gs->layers[0].legend = true;
        gs->layers[0].title = "Curva di scarica";
        p->notifyGraph(gs->id);
        g->parentWidget()->resize(600, 460);
        g->parentWidget()->move(765, 0);
    }
    shot(mw, dir, "1-foglio-unita");
    if (dataDir.isEmpty()) return;

    // --- import dialog: one column left out, rows 11-60
    {
        ImportDialog dlg(QDir(dataDir).filePath("civetta_2archi.txt"), &mw);
        dlg.resize(860, 600);
        dlg.show();
        settle();
        auto spins = dlg.findChildren<QSpinBox*>();
        if (spins.size() >= 3) {
            spins[1]->setValue(11);
            spins[2]->setValue(60);
        }
        if (auto* t = dlg.findChild<QTableWidget*>())
            if (auto* it = t->item(0, 2)) it->setCheckState(Qt::Unchecked);
        settle();
        dlg.grab().save(QDir(dir).filePath("0-importazione.png"));
        dlg.hide();
    }

    // --- 2. impedance
    sing::Worksheet* z = load(mw, QDir(dataDir).filePath("civetta_2archi.txt"), "Impedenza civetta");
    if (z) {
        auto* ew = new EisWindow(&mw, z->id);
        mw.addTool(ew, "Analisi di impedenza", {1180, 760});
        maximize(ew);
        settle();
        ew->setCircuitText("R1-p(R2,CPE2)-p(R3,CPE3)");
        ew->runFit();
        shot(mw, dir, "2-impedenza-nyquist");
        ew->showTab(1);
        shot(mw, dir, "3-impedenza-bode");
        ew->runKK();
        shot(mw, dir, "4-impedenza-kk");
        ew->parentWidget()->close();
    }

    // --- 3. voltammetry
    sing::Worksheet* cv = load(mw, QDir(dataDir).filePath("cv_sintetica.txt"), "CV sintetica");
    if (cv) {
        auto* vw = new VoltWindow(&mw, cv->id);
        mw.addTool(vw, "Integrazione picchi di voltammetria", {1180, 760});
        maximize(vw);
        settle();
        // anchors around the anodic peak of the first scan
        const auto& E = cv->columns[0].data;
        const auto& I = cv->columns[1].data;
        size_t half = E.size() / 2, kp = 0;
        for (size_t k = 0; k < half; ++k)
            if (I[k] > I[kp]) kp = k;
        vw->setAnchorsX({E[kp] - 0.15, E[kp] + 0.15});
        vw->compute();
        shot(mw, dir, "5-voltammetria");
        vw->parentWidget()->close();

        // Simula on a sheet without impedance data: the curve must be there all the same
        auto* sw = new EisWindow(&mw, cv->id);
        mw.addTool(sw, "Analisi di impedenza", {1180, 760});
        maximize(sw);
        settle();
        sw->simulate();
        for (auto* a : sw->findChildren<QScrollArea*>()) a->verticalScrollBar()->setValue(a->verticalScrollBar()->maximum());
        shot(mw, dir, "9-simulazione-impedenza");
        sw->exportToSheet();
        shot(mw, dir, "10-simulazione-esportata");
        sw->parentWidget()->close();
    }

    // --- 4. Tafel and Butler-Volmer on a synthetic polarisation curve
    sing::Worksheet* pc = p->addSheet("Polarizzazione");
    pc->addColumn(ColumnRole::X, "Potenziale", "mV");
    pc->addColumn(ColumnRole::Y, "Corrente", "µA");
    for (int k = 0; k <= 200; ++k) {
        double e = -0.45 + 0.003 * k;  // V
        double i = sing::kin::butlerVolmer(e, 2e-6, 0.55, 0.45, -0.15, 1, 298.15) * (1 + 0.01 * std::sin(13.0 * k));
        pc->columns[0].data.push_back(e * 1e3);
        pc->columns[1].data.push_back(i * 1e6);
    }
    pc->recalc();
    if (mdi) mdi->closeAllSubWindows();
    WorksheetWindow* pw = mw.openSheet(pc->id);
    pw->parentWidget()->resize(420, 640);
    pw->parentWidget()->move(0, 0);
    pw->selectColumn(1);
    settle();
    autoAccept();
    analysis::run(mw, "tafel");
    settle();
    placeActive(mdi, 425, 0, 800, 600);
    shot(mw, dir, "6-tafel");
    mw.openSheet(pc->id);
    pw->selectColumn(1);
    autoAccept();
    analysis::run(mw, "bv");
    settle();
    placeActive(mdi, 425, 0, 800, 600);
    shot(mw, dir, "7-butler-volmer");

    // --- Impostazioni: the menu and its decimal submenu, side by side
    for (QAction* a : mw.menuBar()->actions())
        if (a->menu() && a->menu()->title() == tx("I&mpostazioni")) {
            QMenu* m = a->menu();
            m->popup({100, 100});
            settle();
            QMenu* sub = m->actions().first()->menu();
            sub->popup({100 + m->width(), 100});
            settle();
            QPixmap pm1 = m->grab(), pm2 = sub->grab();
            QImage img(pm1.width() + pm2.width() + 4, std::max(pm1.height(), pm2.height()), QImage::Format_ARGB32);
            img.fill(QColor(214, 219, 226));
            QPainter g(&img);
            g.drawPixmap(0, 0, pm1);
            g.drawPixmap(pm1.width() + 4, 0, pm2);
            g.end();
            img.save(QDir(dir).filePath("8-impostazioni.png"));
            sub->hide();
            m->hide();
        }

    // --- Segnala
    QString base = mw.makeReport();
    std::printf("[demo] segnalazione: %s\n", base.isEmpty() ? "NON RIUSCITA" : qPrintable(base));
}

}  // namespace demo
