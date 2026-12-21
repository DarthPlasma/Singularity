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
#include <QFile>
#include <QJsonObject>
#include <QComboBox>
#include <QScrollArea>
#include <QTableView>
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
        auto* ew = qobject_cast<EisWindow*>(mw.newAnalysis("eis", z->id));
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
        auto* vw = qobject_cast<VoltWindow*>(mw.newAnalysis("volt", cv->id));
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

        // an area in one cell: B/C(1), then the cell copied down the column
        if (WorksheetWindow* win = mw.openSheet(cv->id)) {
            sing::Column& ar = cv->addColumn(sing::ColumnRole::Y, "area", "cm^2");
            ar.unitAuto = false;
            ar.data = {0.1963};
            cv->addColumn(sing::ColumnRole::Y).formula = "B/C(1)";
            cv->recalc();
            auto* view = win->findChild<QTableView*>();
            const QModelIndex cell = view->model()->index(WorksheetModel::kMeta, 2);
            view->setCurrentIndex(cell);
            maximize(win);
            shot(mw, dir, "12-cella-singola");
            win->fillWith(cell);
            const auto& d = cv->columns[2].data;
            const bool ok = d.size() == cv->columns[1].data.size() && d.back() == 0.1963 && cv->columns[3].formulaError.empty();
            std::printf("[demo] cella singola e riempimento: %s\n", ok ? "ok" : "ERRORE");
            shot(mw, dir, "13-riempi-con-questo-valore");
            // the same with a constant of the project
            Project* p = mw.project();
            const quint64 kid = p->constantsSheet()->id;
            WorksheetWindow* kw = mw.openSheet(kid);
            auto type = [&](int r, int c, const QString& t) {
                auto* m = kw->table()->model();
                m->setData(m->index(WorksheetModel::kMeta + r, c), t, Qt::EditRole);
            };
            type(0, 0, "$area"); type(0, 1, "0,1963"); type(0, 2, "cm^2");
            type(1, 0, "T0"); type(1, 1, "298.15"); type(1, 2, "K");
            type(2, 0, "raggio 1"); type(2, 1, "2,5"); type(2, 2, "mm");
            type(3, 0, "rt"); type(3, 1, "c_R*$T0");
            type(4, 0, "vt"); type(4, 1, "=$rt/c_F"); type(4, 2, "mV");
            type(5, 0, "raggio"); type(5, 1, "2,5*1[mm]");
            type(6, 0, "cerchio"); type(6, 1, "pi*$raggio^2");
            type(7, 0, "somma"); type(7, 1, "$area + $T0");
            p->beginEdit(cv->id);
            cv->addColumn(sing::ColumnRole::Y).formula = "B/$area";
            p->endEdit(cv->id);
            const double before = cv->columns[4].data.at(0);
            maximize(kw);
            shot(mw, dir, "14-costanti");
            type(0, 1, "0.3926");  // twice: the column follows
            const double after = cv->columns[4].data.at(0);
            p->beginEdit(kid);
            p->constantsSheet()->addColumn();  // refused
            p->endEdit(kid);
            const bool kok = std::fabs(before / after - 2) < 1e-9 && cv->columns[4].unit == "µA/cm^2" &&
                             p->constantsSheet()->columns.size() == 3;
            QString tmp = QDir(dir).filePath("costanti.sgp"), err;
            Project copy;
            const bool file = p->writeTo(tmp, &err) && copy.load(tmp, &err) && copy.constants().size() == 8 && copy.constants()[4].formula == "$rt/c_F" &&
                              std::fabs(copy.constants()[4].value - 25.6926) < 1e-3 && copy.constants()[6].unit == "mm^2" &&
                              !copy.constants()[7].error.empty() &&
                              copy.sheet(cv->id)->columns[4].data.at(0) == after;
            QFile::remove(tmp);
            std::printf("[demo] costanti: %s\n", kok && file ? "ok" : "ERRORE");
            {
                ColumnDialog dlg(*cv, 4, &mw, true);
                dlg.show();
                settle();
                dlg.grab().save(QDir(dir).filePath("15-costanti-nella-colonna.png"));
            }
            // names: who came first keeps them, formulas follow
            {
                const sing::Column& K = p->constantsSheet()->columns[0];
                const sing::Column& V = p->constantsSheet()->columns[1];
                int boxes = 0;
                auto counter = QObject::connect(p, &Project::conflict, &mw, [&] { ++boxes; });
                auto closeBoxes = [&] {
                    settle();
                    for (QMessageBox* b : mw.findChildren<QMessageBox*>()) b->close();
                };
                type(1, 0, "Tamb");  // T0, used by rt
                bool good = V.cellFormula(3) == "c_R*$Tamb" && p->constants()[3].error.empty();
                type(0, 0, "S");     // area, used by a column
                good = good && cv->columns[4].formula == "B/$S" && cv->columns[4].formulaError.empty();
                type(1, 0, "S"); closeBoxes();     // taken by a constant
                type(1, 0, "B"); closeBoxes();     // by a column
                type(1, 0, "pi"); closeBoxes();    // by a fundamental constant
                type(1, 0, "T 0"); closeBoxes();   // not a name
                type(9, 0, "Tamb"); closeBoxes();  // new, taken
                good = good && boxes == 5 && K.textAt(1) == "Tamb" && K.textAt(9).empty() && p->constants()[3].error.empty();
                p->beginEdit(cv->id);
                cv->columns[1].name = "corrente";
                p->endEdit(cv->id);
                good = good && cv->columns[3].formula == "corrente/C(1)" && cv->columns[4].formula == "corrente/$S";
                p->undo(cv->id);
                good = good && cv->columns[4].formula == "B/$S" && cv->columns[4].formulaError.empty();
                p->undo(kid);  // back to "area", in the sheet too
                good = good && K.textAt(0) == "area" && cv->columns[4].formula == "B/$area" && cv->columns[4].formulaError.empty();
                QObject::disconnect(counter);
                std::printf("[demo] nomi: %s (%d)\n", good ? "ok" : "ERRORE", boxes);
                std::printf("  %s | %s | %s | %s\n", K.textAt(0).c_str(), K.textAt(1).c_str(), V.cellFormula(3).c_str(), cv->columns[4].formula.c_str());
            }
            // precision, division by zero and complex numbers
            {
                sing::Worksheet* nw = p->addSheet("Precisione e complessi");
                auto& A = nw->addColumn(sing::ColumnRole::X, "x");
                for (int k = -4; k <= 5; ++k) A.data.push_back(k);
                nw->addColumn(sing::ColumnRole::Y, "radice").formula = "sqrt(A)";
                nw->addColumn(sing::ColumnRole::Y, "inverso").formula = "1/A";
                nw->addColumn(sing::ColumnRole::Y, "log").formula = "ln(A)";
                auto& q = nw->addColumn(sing::ColumnRole::Y, "quad");
                q.bits = 128;
                q.formula = "A/3";
                auto& h = nw->addColumn(sing::ColumnRole::Y, "a mano");
                for (double v : {0.1, 123.456, 1e-9, 70000.0}) h.data.push_back(v);
                p->beginEdit(nw->id);
                p->endEdit(nw->id);
                WorksheetWindow* ww = mw.openSheet(nw->id);
                auto* m = ww->table()->model();
                m->setData(m->index(WorksheetModel::kMeta + 4, 5), "3+4i", Qt::EditRole);
                m->setData(m->index(WorksheetModel::kMeta + 5, 5), "1,5-2i", Qt::EditRole);
                maximize(ww);
                shot(mw, dir, "16-complessi");
                ww->selectColumn(2);
                emit ww->plotRequested(static_cast<int>(SeriesStyle::LineSymbol));
                shot(mw, dir, "17-grafico-con-div0");
                QString t2 = QDir(dir).filePath("precisione.sgp"), e2;
                Project again;
                bool same = p->writeTo(t2, &e2) && again.load(t2, &e2);
                const sing::Worksheet* r = same ? again.sheet(nw->id) : nullptr;
                for (size_t k = 0; r && k < nw->columns.size(); ++k)
                    for (size_t row = 0; row < nw->rowCount(); ++row)
                        same = same && r->columns[k].numberText(row, true) == nw->columns[k].numberText(row, true);
                QFile::remove(t2);
                {
                    ColumnDialog dlg(*nw, 5, &mw);
                    for (QComboBox* b : dlg.findChildren<QComboBox*>())
                        if (const int k = b->findText("Draft (16 bit)"); k >= 0) b->setCurrentIndex(k);
                    dlg.show();
                    settle();
                    dlg.grab().save(QDir(dir).filePath("18-precisione.png"));
                    p->beginEdit(nw->id);
                    dlg.apply(*nw);
                    p->endEdit(nw->id);
                    const sing::Column& d = nw->columns[5];
                    same = same && d.bits == 16 && d.numberText(0, true) == "0.1" && std::fabs(d.data[0] - 0.0999755859375) < 1e-15 &&
                           sing::isEmptyCell(d.data[3]) && d.numberText(4, true) == "3+4i";
                }
                std::printf("[demo] precisione e complessi: %s\n", same ? "ok" : "ERRORE");
                ww->parentWidget()->close();
            }
            kw->parentWidget()->close();
            win->parentWidget()->close();
        }

        // Simula on a sheet without impedance data: the curve must be there all the same
        auto* sw = qobject_cast<EisWindow*>(mw.newAnalysis("eis", cv->id));
        maximize(sw);
        settle();
        sw->simulate();
        for (auto* a : sw->findChildren<QScrollArea*>()) a->verticalScrollBar()->setValue(a->verticalScrollBar()->maximum());
        shot(mw, dir, "9-simulazione-impedenza");
        sw->exportToSheet();
        shot(mw, dir, "10-simulazione-esportata");
        sw->parentWidget()->close();
        settle();

        // analyses live in the project: the same after closing, saving and opening again
        std::vector<QJsonObject> before;
        for (const auto& an : mw.project()->analyses) before.push_back(an->state);
        QString tmp = QDir(dir).filePath("analisi.sgp"), err;
        Project copy;
        bool same = mw.project()->writeTo(tmp, &err) && copy.load(tmp, &err) && copy.analyses.size() == before.size();
        QFile::remove(tmp);
        for (size_t k = 0; same && k < before.size(); ++k) {
            same = copy.analyses[k]->state == before[k];
            const quint64 id = mw.project()->analyses[k]->id;
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // the closed windows are gone
            QWidget* w = mw.openAnalysis(id);
            settle();
            const QJsonObject now = mw.project()->analysis(id)->state;
            for (const QString& key : before[k].keys())
                if (now[key] != before[k][key]) {
                    same = false;
                    std::printf("[demo] analisi %d: \"%s\" diverso dopo la riapertura\n", static_cast<int>(k), qPrintable(key));
                }
            maximize(w);
            shot(mw, dir, QString("11-analisi-riaperta-%1").arg(k + 1));
            w->parentWidget()->close();
            settle();
        }
        std::printf("[demo] analisi nel progetto: %s\n", same ? "ok" : "ERRORE");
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
