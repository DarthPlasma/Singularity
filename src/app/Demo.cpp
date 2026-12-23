#include "app/Demo.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"

#include <cstdio>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMouseEvent>
#include <QWheelEvent>
#include <array>
#include <QPainter>
#include <QMenu>
#include <QMenuBar>
#include <QApplication>
#include <QElapsedTimer>
#include <QDialogButtonBox>
#include <QDialog>
#include <QDir>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMessageBox>
#include <QPushButton>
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
#include "app/Workbook.h"
#include "app/CalibrationDialog.h"
#include "app/CalibrationLineDialog.h"
#include <QCheckBox>
#include <QJsonArray>
#include <QLineEdit>
#include <QToolButton>
#include "app/ChromTableWindow.h"
#include "app/ChromWindow.h"
#include "app/ElectrodeDialog.h"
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

    // --- the graph: zoom of one axis, series added, rows, exported images
    if (g) {
        PlotWidget* pl = g->plot();
        auto wheel = [&](PlotWidget::Part part, int delta) {
            const QPointF at = part == PlotWidget::All ? QRectF(pl->rect()).center() : pl->axisRect(0, part).center();
            QMouseEvent mv(QEvent::MouseMove, at, pl->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(pl, &mv);
            QWheelEvent we(at, pl->mapToGlobal(at), {}, {0, delta}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(pl, &we);
            settle();
        };
        auto ranges = [&] {
            std::array<double, 6> r{};
            for (int k = 0; k < 3; ++k) pl->shownRange(0, k, r[2 * k], r[2 * k + 1]);
            return r;
        };
        bool good = true;
        const PlotWidget::Part parts[] = {PlotWidget::X, PlotWidget::Y, PlotWidget::Y2};
        for (int k = 0; k < 3; ++k) {
            pl->autoscale();
            settle();
            const auto a = ranges();
            wheel(parts[k], 240);
            const auto b = ranges();
            for (int j = 0; j < 3; ++j) {
                const bool same = a[2 * j] == b[2 * j] && a[2 * j + 1] == b[2 * j + 1];
                const bool in = b[2 * j + 1] - b[2 * j] < a[2 * j + 1] - a[2 * j];
                good = good && (j == k ? in : same);
            }
            wheel(parts[k], -240);
            const auto c = ranges();
            good = good && std::fabs((c[2 * k + 1] - c[2 * k]) / (a[2 * k + 1] - a[2 * k]) - 1) < 1e-6;
            if (k == 0) shot(mw, dir, "19-zoom-asse");
        }
        pl->autoscale();
        settle();
        const auto a = ranges();
        wheel(PlotWidget::All, 240);
        const auto b = ranges();
        for (int j = 0; j < 3; ++j) good = good && b[2 * j + 1] - b[2 * j] < a[2 * j + 1] - a[2 * j];
        // same scale on X and Y: one axis alone leaves the other as it was shown
        LayerSpec& L = g->graph()->layers[0];
        L.equalAspect = true;
        pl->autoscale();
        settle();
        const auto e = ranges();
        wheel(PlotWidget::X, 240);
        const auto f = ranges();
        good = good && !L.equalAspect && e[2] == f[2] && e[3] == f[3] && f[1] - f[0] < e[1] - e[0];
        pl->autoscale();
        settle();
        std::printf("[demo] zoom di un asse: %s\n", good ? "ok" : "ERRORE");

        // a series added, then only some rows of it
        const GraphSpec before = *g->graph();
        GraphPropertiesDialog dlg(before, 0, p, pl, &mw);
        dlg.addSeries();
        dlg.show();
        settle();
        dlg.grab().save(QDir(dir).filePath("20-proprieta-grafico.png"));
        SeriesSpec s = dlg.graph().layers[0].series.last();
        good = dlg.graph().layers[0].series.size() == 3 && s.sheet == w->id && s.yCol != before.layers[0].series[0].yCol &&
               s.yCol != before.layers[0].series[1].yCol && s.xCol == w->columns[0].id && s.width == 1.5 && s.inLegend;
        // the series there were are as before
        GraphSpec same = dlg.graph();
        same.layers[0].series.removeLast();
        good = good && toJson(same)["layers"].toArray()[0].toObject()["series"] == toJson(before)["layers"].toArray()[0].toObject()["series"];
        dlg.close();
        g->graph()->layers[0].series = {before.layers[0].series[0]};
        g->graph()->layers[0].series[0].firstRow = 3;
        g->graph()->layers[0].series[0].lastRow = 5;
        const GraphSpec back = graphFromJson(toJson(*g->graph()));
        good = good && back.layers[0].series[0].firstRow == 3 && back.layers[0].series[0].lastRow == 5;
        pl->autoscale();
        settle();
        const auto r = ranges();
        good = good && r[0] <= w->columns[0].data[2] && r[1] >= w->columns[0].data[4] && r[1] < w->columns[0].data.back() &&
               r[1] - r[0] < 2 * (w->columns[0].data[4] - w->columns[0].data[2]);
        std::printf("[demo] serie e righe: %s\n", good ? "ok" : "ERRORE");
        if (!good) std::printf("  y %llu, x %g..%g, dati %g..%g di %g\n", static_cast<unsigned long long>(s.yCol), r[0], r[1], w->columns[0].data[2], w->columns[0].data[4], w->columns[0].data.back());
        *g->graph() = before;
        p->notifyGraph(before.id);
        settle();

        // 8 x 6 cm at 600 dpi
        ExportDialog ex(pl, &mw);
        ex.show();
        settle();
        ex.grab().save(QDir(dir).filePath("21-esporta-immagine.png"));
        ex.close();
        AxisRangeDialog ax(pl, 0, &mw);
        ax.show();
        settle();
        ax.grab().save(QDir(dir).filePath("22-intervallo-assi.png"));
        ax.close();
        good = true;
        for (const char* ext : {"png", "jpg", "svg", "pdf"}) {
            const QString file = QDir(dir).filePath(QString("23-esportato.") + ext);
            good = good && pl->exportTo(file, {8 / 2.54 * 96, 6 / 2.54 * 96}, 600) && QFileInfo(file).size() > 1000;
            if (ext[0] != 'p' || ext[1] != 'n') continue;
            const QImage im(file);
            good = good && im.size() == QSize(1890, 1417) && std::abs(im.dotsPerMeterX() - 23622) <= 1;
        }
        good = good && !pl->exportTo(QDir(dir).filePath("manca/x.png"), {100, 100}, 96) &&
               !pl->exportTo(QDir(dir).filePath("manca/x.pdf"), {100, 100}, 96);
        std::printf("[demo] immagini esportate: %s\n", good ? "ok" : "ERRORE");
    }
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

    // --- Excel: a workbook with gaps, units on their own row, dates, words
    {
        bool good = true;
        auto check = [&](bool ok, const char* what) {
            if (!ok) std::printf("  excel, %s: no\n", what);
            good = good && ok;
        };
        const QString path = QDir(dataDir).filePath("misure.xlsx");
        {
            ImportDialog dlg(path, &mw);
            dlg.show();
            settle();
            check(dlg.choices().sheet == "Polarizzazione", "il primo foglio con numeri");
            dlg.grab().save(QDir(dir).filePath("36-importa-excel.png"));
        }
        const size_t before = mw.project()->sheets.size();
        QTimer::singleShot(80, &mw, [&] {
            auto* d = qobject_cast<ImportDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            for (auto* b : d->findChildren<QCheckBox*>())
                if (b->isVisible()) b->setChecked(true);
            static_cast<QDialog*>(d)->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            // the other sheets are made in another way, and are asked for one by one
            for (int k = 1; k < 3; ++k)
                QTimer::singleShot(150 * k, &mw, [] {
                    if (auto* e = qobject_cast<ImportDialog*>(QApplication::activeModalWidget()))
                        static_cast<QDialog*>(e)->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                });
        });
        const int made = mw.importFiles({path});
        const auto& all = mw.project()->sheets;
        check(made == 3 && all.size() == before + 3, "tre fogli con numeri");
        if (made == 3) {
            const auto &a = *all[before], &b = *all[before + 1], &c = *all[before + 2];
            check(a.name == "misure Polarizzazione" && a.columns.size() == 4 && a.columns[1].longName == "Corrente" && a.columns[1].unit == "mA" && a.columns[0].unit == "V", "nomi e unita'");
            check(a.columns[0].data.size() == 20 && std::isnan(a.columns[1].data[0]) && std::isnan(a.columns[1].data[7]) && std::fabs(a.columns[1].data[8] - 0.8) < 1e-12, "celle vuote al loro posto");
            check(a.columns[2].text[1] == "A&B <1>" && a.columns[3].data[2] == 6 && a.columns[3].unit.empty(), "parole e formati");
            check(b.columns[0].unit == "s" && b.columns[0].data[2] == 600 && b.columns[0].comment == "2026-03-29 10:30:00" && b.columns[1].data[3] == 90, "date e durate");
            check(b.columns[2].data[1] == 298.1 && b.columns[3].data.size() == 6 && b.columns[3].unit == "mAh", "numeri scritti come testo");
            check(c.columns[2].longName == "50" && c.columns[2].data[7] == 350, "numeri come nomi");
        }
        std::printf("[demo] excel: %s\n", good ? "ok" : "ERRORE");
        // files given by hand: how they are read, and how long it takes
        const QString extra = qEnvironmentVariable("SING_XLSX");
        for (const QFileInfo& f : extra.isEmpty() ? QFileInfoList() : QDir(extra).entryInfoList({"*.xls*"}, QDir::Files)) {
            QElapsedTimer t;
            t.start();
            QString err;
            const auto w = Workbook::open(f.filePath(), &err);
            const auto r = w ? sing::tableFromCells(w->cells(0), '.', 0) : sing::ImportResult{};
            std::printf("[xlsx] %s: %s, %zu columns, %zu rows, %d formulas empty, first name \"%s\" [%s], %lld ms\n", qPrintable(f.fileName()), qPrintable(err), r.columns.size(),
                        r.ok ? r.columns[0].data.size() : 0, w ? w->cells(0).formulasWithoutValue : 0, r.ok ? r.columns[0].longName.c_str() : r.error.c_str(),
                        r.ok ? r.columns[0].unit.c_str() : "", static_cast<long long>(t.elapsed()));
        }
        while (mw.project()->sheets.size() > before) mw.project()->removeSheet(mw.project()->sheets.back()->id);
        settle();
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

    // --- chromatography: a gas mixture, 1 % of noise-free drift, two peaks overlapped
    {
        namespace ch = sing::chrom;
        sing::Worksheet* gc = p->addSheet("Cromatogramma GC");
        gc->addColumn(ColumnRole::X, "Tempo", "min");
        gc->addColumn(ColumnRole::Y, "TCD", "mV");
        struct Truth { const char* name; double t, area, tau, slope, conc; };  // area = slope * conc
        const Truth mix[] = {{"H2", 1.2, 30, 0.02, 1.5, 20}, {"O2", 2.6, 8, 0.02, 0.8, 10}, {"N2", 2.95, 32, 0.02, 0.8, 40}, {"CO2", 5.2, 27, 0.12, 0.9, 30}};
        for (int k = 0; k <= 4000; ++k) {
            const double t = k * 0.002;
            double s = 2 + 0.05 * t;
            for (const Truth& m : mix) s += m.area * ch::emg(t, m.t, 0.07, m.tau);
            gc->columns[0].data.push_back(t);
            gc->columns[1].data.push_back(s);
        }
        gc->recalc();
        CalibrationDialog cal(p, 0, &mw);
        for (int k = 0; k < 4; ++k) {
            const QString cells[] = {mix[k].name, QString::number(mix[k].t + 0.02), "0,15", QString::number(mix[k].slope).replace('.', ','), "0,01", "0", "",
                                     "mV·min", "%", "0", k == 2 ? "35" : "100"};
            for (int c = 0; c < 11; ++c) cal.setCell(k, c, cells[c]);
        }
        cal.resize(1400, 560);
        cal.show();
        settle();
        {   // the line of the first compound from its standards, then opened again
            bool good = true;
            QToolButton* first = nullptr;
            for (auto* b : cal.findChildren<QToolButton*>())
                if (b->text() == tx("Inserisci retta di taratura") && !first) first = b;
            auto open = [&](auto use) {
                QTimer::singleShot(0, qApp, [&good, use] {
                    auto* d = qobject_cast<CalibrationLineDialog*>(QApplication::activeModalWidget());
                    if (!d) { good = false; return; }
                    use(d);
                    d->accept();
                });
                if (first) first->click();
            };
            open([&](CalibrationLineDialog* d) {
                const char* const rows[][2] = {{"5", "7,6"}, {"10", "14,8"}, {"25", "37,9"}, {"50", "74,6"}, {"100", "150,1"}};
                for (int k = 0; k < 5; ++k)
                    for (int c = 0; c < 2; ++c) d->setCell(k, c, rows[k][c]);
                const auto boxes = d->findChildren<QComboBox*>();
                good = good && boxes.size() == 2;
                if (boxes.size() == 2) {
                    boxes[0]->setCurrentIndex(1);
                    boxes[1]->setCurrentIndex(1);
                }
                settle();
                d->grab().save(QDir(dir).filePath("34-retta-di-taratura.png"));
            });
            auto* t = cal.findChild<QTableWidget*>();
            auto cell = [&](int c) { return t->item(0, c)->text().replace(',', '.').toDouble(); };
            good = good && first && std::fabs(cell(CalibrationDialog::Slope) - 1.5) < 0.01 && cell(CalibrationDialog::Intercept) != 0 && cell(CalibrationDialog::Min) == 5 &&
                   cell(CalibrationDialog::Max) == 100 && cell(CalibrationDialog::Lod) > 0 && std::fabs(cell(CalibrationDialog::Loq) / cell(CalibrationDialog::Lod) - 10 / 3.3) < 0.01 && first->text().contains("5");
            const double free = cell(CalibrationDialog::Slope);
            open([&](CalibrationLineDialog* d) {
                good = good && d->compound().standards.size() == 5 && !d->compound().throughZero && d->compound().weight == ch::Weight::InvConc && d->compound().noise == ch::Noise::Intercept;
                for (auto* b : d->findChildren<QComboBox*>()) b->setCurrentIndex(0);
                d->findChild<QCheckBox*>()->setChecked(true);
            });
            good = good && cell(CalibrationDialog::Slope) != free && cell(CalibrationDialog::Intercept) == 0;
            CalibrationSpec c;
            c.data.compounds.resize(1);
            c.data.compounds[0].standards = {{1, 2.5}, {3, 7}};
            c.data.compounds[0].throughZero = true;
            const auto back = calibrationFromJson(toJson(c)).data.compounds[0];
            good = good && back.standards.size() == 2 && back.standards[1].signal == 7 && back.throughZero;
            std::printf("[demo] retta di taratura: %s\n", good ? "ok" : "ERRORE");
            cal.setCell(0, CalibrationDialog::Min, "0");
        }
        cal.grab().save(QDir(dir).filePath("24-tarature.png"));
        cal.accept();
        ChromStartDialog start(&mw);
        start.show();
        settle();
        start.grab().save(QDir(dir).filePath("25-cromatografia-scelta.png"));
        start.close();
        auto* cw = qobject_cast<ChromWindow*>(mw.newAnalysis("chrom", gc->id));
        maximize(cw);
        cw->setMode(ch::Technique::Gas, ch::Output::Concentrations);
        cw->setCalibration(p->calibrations.empty() ? 0 : p->calibrations[0].id);
        auto* plot = cw->findChild<PlotWidget*>();
        auto click = [&](double t) { emit plot->pointPicked(0, t, 0); };
        for (double t : {0.85, 1.7, 2.25, 3.6, 4.75, 7.8}) click(t);
        for (QPushButton* b : cw->findChildren<QPushButton*>())
            if (b->text().contains(tx("▶ Clicca le cime sovrapposte"))) b->click();
        click(2.62);
        click(2.97);
        cw->setMethod(ch::Method::Emg);
        shot(mw, dir, "26-cromatografia-concentrazioni");
        cw->setMode(ch::Technique::Gas, ch::Output::MoleFractions);
        shot(mw, dir, "27-cromatografia-frazioni");
        cw->logResult();
        cw->logResult();
        sing::Worksheet* log = p->sheets.back().get();
        const auto& kept = p->calibrations[0].data.compounds[0];
        bool good = kept.standards.size() == 5 && kept.throughZero && log->columns.size() == 16 && log->rowCount() == 8 && log->columns[11].unit == "%" && p->calibrations.size() == 1;
        for (size_t k = 0; good && k < 4; ++k)
            good = log->columns[3].textAt(k) == mix[k].name && std::fabs(log->columns[11].data[k] / mix[k].conc - 1) < 0.02 &&
                   std::fabs(log->columns[14].data[k] / mix[k].conc - 1) < 0.02 && std::fabs(log->columns[5].data[k] / mix[k].area - 1) < 0.02;
        std::printf("[demo] cromatografia: %s\n", good ? "ok" : "ERRORE");
        if (!good) std::printf("%s\n", qPrintable(cw->debugState()));
        if (WorksheetWindow* rw = mw.openSheet(log->id)) {
            maximize(rw);
            shot(mw, dir, "28-risultati-cromatografia");
            rw->parentWidget()->close();
        }
        {   // volumes: the same lines in uL for 100 uL of mixture, 200 uL injected with the air of the syringe
            std::vector<CalibrationSpec> all = p->calibrations;
            CalibrationSpec v = all[0];
            v.id = sing::newObjectId();
            v.name = "Volumi";
            for (auto& k : v.data.compounds) k.concUnit = "uL";
            all.push_back(v);
            p->setCalibrations(all);
            cw->setMode(ch::Technique::Gas, ch::Output::Volumes);
            cw->setCalibration(v.id);
            cw->logResult();
            cw->setInjected("0,2", "mL");
            maximize(cw);
            cw->parentWidget()->raise();
            cw->setFocus();
            shot(mw, dir, "29-cromatografia-volumi");
            cw->logResult();
            sing::Worksheet* vl = p->sheets.back().get();
            bool ok = vl != log && vl->columns.size() == 17 && vl->rowCount() == 8 && log->rowCount() == 8 && vl->columns[11].unit == "uL";
            for (size_t k = 0; ok && k < 4; ++k)
                ok = std::fabs(vl->columns[11].data[k] / mix[k].conc - 1) < 0.02 && std::fabs(vl->columns[14].data[k] / mix[k].conc - 1) < 0.02 &&
                     std::fabs(vl->columns[14].data[k + 4] / mix[k].conc - 0.5) < 0.01 && std::fabs(vl->columns[15].data[k + 4] - 200) < 1e-6;
            std::printf("[demo] volumi: %s\n", ok ? "ok" : "ERRORE");
            if (!ok) std::printf("%s\n", qPrintable(cw->debugState()));
        }
        cw->parentWidget()->close();
        settle();
        {   // the same mixture from its areas only, two samples; then in uL
            using T = ChromTableWindow;
            auto* tw = qobject_cast<T*>(mw.newAnalysis("chromtable", 0));
            maximize(tw);
            tw->setCalibration(p->calibrations[0].id);
            tw->paste("Campione\tComposto\tArea\tTempo\nA\tH2\t30\n\to2\t8\n\tN2\t32\n\t\t27\t5,2\nB\tH2\t15\t\n\tCO2\t13,5\n\tXe\t4", 0, T::Sample);
            auto near = [](double a, double b) { return std::fabs(a / b - 1) < 1e-3; };
            const auto& R = tw->rows();
            bool ok = R.size() == 7 && R[1].compound == "O2" && R[3].compound == "CO2" && near(R[3].q.conc, 30) && near(R[1].q.conc, 10) &&
                      R[4].sample == "B" && R[5].sample == "B" && near(R[5].q.conc, 15) && R[6].compound.isEmpty() && std::isnan(R[6].q.conc) && !std::isfinite(R[0].fraction);
            tw->setMode(ch::Technique::Gas, ch::Output::MoleFractions);
            const double h2 = R[0].q.conc, all = h2 + 10 + 40 + 30;
            ok = ok && near(R[0].fraction, h2 / all) && near(R[5].fraction, 15 / (15 + R[4].q.conc));
            shot(mw, dir, "35-tabella-aree");
            sing::Worksheet* out = p->sheet(tw->resultsToSheet());
            ok = ok && out && out->rowCount() == 7 && out->columns.size() == 9 && out->columns[4].unit == "%" && near(out->columns[4].data[3], 30) &&
                 out->columns[1].textAt(3) == "CO2" && out->columns[1].textAt(6) == "Xe" && near(out->columns[7].data[0], 100 * h2 / all);
            tw->setMode(ch::Technique::Gas, ch::Output::Concentrations);
            tw->setCalibration(p->calibrations[1].id);  // the lines in uL: volumes by itself
            ok = ok && near(R[3].q.conc, 30) && near(R[3].fraction, 30 / all);
            tw->setInjected("0,2", "mL");
            ok = ok && near(R[3].fraction, 0.15);
            // areas in another unit, and the state kept
            for (auto* e : tw->findChildren<QLineEdit*>())
                if (e->toolTip().contains("mV·s")) { e->setText("mV·s"); emit e->editingFinished(); }
            ok = ok && near(R[3].q.conc, 0.5);
            const QJsonObject state = tw->state();
            tw->setCell(0, T::Signal, "abc");
            ok = ok && R.size() == 6;
            tw->restore(state);
            ok = ok && tw->state() == state && R.size() == 7 && near(R[3].q.conc, 0.5);
            tw->addCompounds();
            ok = ok && R.size() == 7 && tw->state()["rows"].toArray().size() == 11;
            {   // internal standard, chosen in the window of the calibrations; LOD and LOQ
                CalibrationDialog d(p, 0, &mw);
                for (auto* b : d.findChildren<QPushButton*>())
                    if (b->text() == tx("Nuova")) b->click();
                const char* const rows[][11] = {{"Caffeina", "3,1", "", "", "", "", "", "mAU*s", "mg/L", "", ""}, {"Teofillina", "2,2", "", "2", "", "0", "", "mAU*s", "mg/L", "", ""},
                                                {"IS", "4,5", "", "", "", "", "", "mAU*s", "mg/L", "", ""}};
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 11; ++c) d.setCell(r, c, rows[r][c]);
                d.setCell(1, CalibrationDialog::Lod, "3");
                d.setCell(1, CalibrationDialog::Loq, "9");
                const auto boxes = d.findChildren<QComboBox*>();
                QComboBox* internal = nullptr;
                for (auto* b : boxes)
                    if (b->findData("IS") > 0) internal = b;
                ok = ok && internal;
                if (internal) internal->setCurrentIndex(internal->findData("IS"));
                for (auto* e : d.findChildren<QLineEdit*>())
                    if (e->toolTip().startsWith(tx("La concentrazione dello standard interno, nell'unità della sua riga. Vale per standard e campioni che non ne hanno una propria."))) e->setText("20");
                d.resize(1400, 420);
                d.show();
                settle();
                QTimer::singleShot(0, qApp, [&] {
                    auto* l = qobject_cast<CalibrationLineDialog*>(QApplication::activeModalWidget());
                    ok = ok && l;
                    if (!l) return;
                    const char* const st[][3] = {{"1", "0,049", "1"}, {"2", "0,102", "1,01"}, {"5", "0,251", "0,97"}, {"10", "0,498", "1,02"}, {"50", "2,47", "0,99"}, {"100", "5,02", "1"}};
                    for (int r = 0; r < 6; ++r)
                        for (int c = 0; c < 3; ++c) l->setCell(r, c, c ? QString::number(QString(st[r][c]).replace(',', '.').toDouble() * 1000).replace('.', ',') : QString(st[r][c]));
                    const auto b = l->findChildren<QComboBox*>();
                    b[0]->setCurrentIndex(2);
                    b[1]->setCurrentIndex(1);
                    settle();
                    l->grab().save(QDir(dir).filePath("34-retta-standard-interno.png"));
                    l->accept();
                });
                d.editLine(0);
                settle();
                d.grab().save(QDir(dir).filePath("24-tarature-standard-interno.png"));
                const quint64 id = d.selected();
                d.accept();
                const CalibrationSpec* made = p->calibration(id);
                ok = ok && made && made->data.internal == "IS" && made->data.internalConc == 20 && made->data.compounds.size() == 3 && made->data.compounds[0].lod > 0 &&
                     std::fabs(made->data.compounds[0].slope - 1) < 0.05;
                if (made) {
                    const auto back = calibrationFromJson(toJson(*made)).data;
                    ok = ok && back.internal == "IS" && back.compounds[0].standards == made->data.compounds[0].standards && back.compounds[0].weight == ch::Weight::InvConc2 && back.compounds[1].loq == 9;
                }
                tw->restore({});
                tw->setCalibration(id);
                tw->paste("C1\tCaffeina\t1200\n\tTeofillina\t100\n\tIS\t800\nC2\tCaffeina\t1200", 0, T::Sample);
                ok = ok && R.size() == 4 && std::fabs(R[0].q.conc / (30 / made->data.compounds[0].slope) - 1) < 0.02 && near(R[1].q.conc, 1.25) &&
                     R[1].q.level == ch::Quantity::BelowLod && R[2].q.internal && R[2].q.conc == 20 && !R[3].q.error.empty() && !std::isfinite(R[3].q.conc);
                const double before = R[0].q.conc;
                for (auto* e : tw->findChildren<QLineEdit*>())
                    if (e->placeholderText().contains("20")) { ok = ok && !e->isHidden(); e->setText("40"); emit e->editingFinished(); }
                ok = ok && near(R[0].q.conc, 2 * before) && near(R[1].q.conc, 2.5);
                const auto kept = tw->state();
                tw->restore(kept);
                ok = ok && near(R[0].q.conc, 2 * before);
                shot(mw, dir, "35-standard-interno");
                sing::Worksheet* sheet = p->sheet(tw->resultsToSheet());
                ok = ok && sheet && sheet->columns.back().textAt(1) == ss(tx("sotto il LOD")) && sheet->columns.back().textAt(2) == ss(tx("standard interno"));
            }
            std::printf("[demo] tabella delle aree: %s\n", ok ? "ok" : "ERRORE");
            if (!ok) std::printf("%s\n", qPrintable(tw->debugState()));
            tw->parentWidget()->close();
            settle();
        }
    }

    // --- reference electrode of a potential, with undo and a file
    {
        sing::Worksheet* w = p->addSheet("Elettrodi");
        w->addColumn(ColumnRole::X, "Potenziale", "V");
        w->addColumn(ColumnRole::Y, "Corrente", "mA");
        for (int k = 0; k <= 40; ++k) {
            w->columns[0].data.push_back(-0.5 + 0.025 * k);
            w->columns[1].data.push_back(std::exp(k / 10.0) - 1);
        }
        const std::vector<double> was = w->columns[0].data;
        WorksheetWindow* ww = mw.openSheet(w->id);
        maximize(ww);
        ww->selectColumn(0);
        auto el = [](const char* id) { for (const auto& e : sing::electrodes()) if (e.id == id) return e; return sing::Electrode{}; };
        auto picture = [&](bool change, const char* file) {
            ElectrodeDialog dlg(w->columns[0], 1, change, &mw);
            for (QComboBox* b : dlg.findChildren<QComboBox*>())
                if (const int k = b->findData(change ? "RHE" : "HgHgO"); k >= 0) b->setCurrentIndex(k);
            dlg.show();
            settle();
            dlg.grab().save(QDir(dir).filePath(file));
        };
        picture(false, "30-scegli-elettrodo.png");
        ww->setReference({0}, el("HgHgO"), 14, 298.15, false);
        picture(true, "31-cambia-elettrodo.png");
        ww->setReference({0}, el("RHE"), 14, 298.15, true);
        w = p->sheet(w->id);
        const double up = 0.140 + 14 * sing::nernstSlope(298.15);
        bool good = std::fabs(w->columns[0].data[0] - (-0.5 + up)) < 1e-12;
        shot(mw, dir, "32-foglio-vs-rhe");
        QString file = QDir(dir).filePath("elettrodi.sgp"), err;
        Project again;
        good = good && p->writeTo(file, &err) && again.load(file, &err);
        if (good) {
            sing::Column& c = again.sheet(w->id)->columns[0];
            good = c.reference && c.data == w->columns[0].data && c.reference->shown.id == "RHE";
            if (good) c.chooseReference(el("SHE"), 0, 298.15);
            good = good && c.data == was;
        }
        QFile::remove(file);
        p->undo(w->id);
        good = good && p->sheet(w->id)->columns[0].data == was;
        p->redo(w->id);
        good = good && std::fabs(p->sheet(w->id)->columns[0].data[0] - (-0.5 + up)) < 1e-12;
        emit ww->plotRequested(static_cast<int>(SeriesStyle::Line));
        shot(mw, dir, "33-grafico-vs-rhe");
        std::printf("[demo] elettrodi: %s\n", good ? "ok" : "ERRORE");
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
            type(3, 0, "rt"); type(3, 1, "c_R*T0");  // the $ is put in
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
        bool same = mw.project()->writeTo(tmp, &err) && copy.load(tmp, &err) && copy.analyses.size() == before.size() &&
                    copy.calibrations.size() == 3;
        for (size_t k = 0; same && k < 3; ++k) same = toJson(copy.calibrations[k]) == toJson(mw.project()->calibrations[k]);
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
