// Checks and screenshots of what belongs to the figures of a paper: fonts,
// sizes, cursors, presets, layouts; and of notes, calculator and elements.
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QFile>
#include <QAbstractButton>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSpinBox>
#include <QTimer>
#include <QTreeWidget>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "app/Batch.h"
#include "app/Calculator.h"
#include "app/ChromWindow.h"
#include "app/Demo.h"
#include "app/Dialogs.h"
#include "app/EisWindow.h"
#include "app/Fits.h"
#include "app/GraphWindow.h"
#include "app/ImpedanceGraph.h"
#include "app/Lang.h"
#include "app/LayoutWindow.h"
#include "app/MainWindow.h"
#include "app/NoteWindow.h"
#include "app/PeriodicTable.h"
#include "app/PlotDialogs.h"
#include "app/Presets.h"
#include "app/Settings.h"
#include "app/VoltWindow.h"
#include "app/WorksheetWindow.h"

#include "eis/circuit.h"

using sing::Column;
using sing::ColumnRole;

namespace demo {

namespace {

void settle() {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
}

struct Report {
    const char* name;
    bool good = true;
    void check(bool ok, const char* what) {
        if (!ok) std::printf("  %s: no\n", what);
        good = good && ok;
    }
    ~Report() { std::printf("[demo] %s: %s\n", name, good ? "ok" : "ERRORE"); std::fflush(stdout); }
};

void mouse(QWidget* w, QEvent::Type t, QPointF at, Qt::MouseButton b = Qt::LeftButton) {
    QMouseEvent e(t, at, w->mapToGlobal(at), b, t == QEvent::MouseButtonRelease ? Qt::NoButton : b, Qt::NoModifier);
    QApplication::sendEvent(w, &e);
}
void drag(QWidget* w, QPointF from, QPointF to) {
    mouse(w, QEvent::MouseButtonPress, from);
    for (int k = 1; k <= 4; ++k) mouse(w, QEvent::MouseMove, from + (to - from) * (k / 4.0));
    mouse(w, QEvent::MouseButtonRelease, to);
    settle();
}
void key(QWidget* w, int k, const QString& text = {}) {
    QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier, text);
    QApplication::sendEvent(w, &e);
    settle();
}
void typeText(QWidget* w, const QString& t) {
    for (QChar c : t) key(w, 0, QString(c));
}

}  // namespace

void figures(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    auto file = [&](const char* n) { return QDir(dir).filePath(n); };
    mw.resize(1440, 900);
    mw.show();
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    mdi->closeAllSubWindows();
    p->clear();
    settle();

    sing::Worksheet* w = p->addSheet("Voltammetria");
    w->addColumn(ColumnRole::X, "Potenziale", "V");
    w->addColumn(ColumnRole::Y, "Corrente", "µA");
    w->addColumn(ColumnRole::Y, "Bianco", "µA");
    for (int k = 0; k <= 400; ++k) {
        const double x = -0.2 + k * 0.002;
        w->columns[0].data.push_back(x);
        w->columns[1].data.push_back(12 * std::exp(-std::pow((x - 0.15) / 0.05, 2)) + 6 * std::exp(-std::pow((x - 0.42) / 0.06, 2)) - 5 * std::exp(-std::pow((x - 0.29) / 0.03, 2)) + 0.05 * std::sin(k * 1.7));
        w->columns[2].data.push_back(1 + 2 * x);
    }
    w->recalc();
    GraphWindow* g = mw.plotColumns(w->id, {1, 2}, SeriesStyle::Line);
    settle();
    PlotWidget* pl = g->plot();
    auto* sub = qobject_cast<QMdiSubWindow*>(g->parentWidget());
    auto L = [g]() -> LayerSpec& { return g->graph()->layers[0]; };
    auto pixel = [&](double x, double y) {
        double x0, x1, y0, y1;
        pl->shownRange(0, 0, x0, x1);
        pl->shownRange(0, 1, y0, y1);
        const QRectF xr = pl->axisRect(0, PlotWidget::X), yr = pl->axisRect(0, PlotWidget::Y);
        return QPointF(xr.left() + (x - x0) / (x1 - x0) * xr.width(), yr.bottom() - (y - y0) / (y1 - y0) * yr.height());
    };

    {
        Report r{"dimensioni"};
        r.check(g->graph()->sizeMode == GraphSize::Custom && g->graph()->size == QSizeF(pl->size()), "la prima volta è quella della finestra");
        g->setSize(GraphSize::SingleColumn);
        settle();
        r.check(pl->size() == QSize(321, 246) && g->graph()->sizeMode == GraphSize::SingleColumn, "singola colonna");
        pl->grab().save(file("30-singola-colonna.png"));
        ExportDialog ex(pl, &mw);
        r.check(std::fabs(ex.size().width() / kMm - 85) < 0.01 && std::fabs(ex.size().height() / kMm - 65) < 0.01, "esportazione a 85 x 65 mm");
        g->setSize(GraphSize::DoubleColumn);
        settle();
        r.check(pl->size() == QSizeF(QSizeF(175, 110) * kMm).toSize(), "doppia colonna");
        sub->showMaximized();
        settle();
        r.check(g->graph()->sizeMode == GraphSize::DoubleColumn && pl->pictureSize() == g->graph()->size, "a tutto schermo resta");
        sub->showNormal();
        settle();
        r.check(g->graph()->sizeMode == GraphSize::DoubleColumn && pl->size() == g->graph()->size.toSize(), "tornando indietro resta");
        sub->resize(700, 520);
        settle();
        r.check(g->graph()->sizeMode == GraphSize::Custom && g->graph()->size == QSizeF(pl->size()), "tirando la finestra diventa personalizzata");
        GraphSizeDialog d(g->graph()->size, false);
        r.check(!d.keepRatio() && std::fabs(d.size().width() - g->graph()->size.width()) < 0.5, "finestrella");
        d.grab().save(file("31-dimensioni.png"));
    }

    {
        Report r{"cursori"};
        r.check(pl->addCursor(0, CursorSpec::Maximum, pixel(0.40, 7)), "massimo");
        settle();
        r.check(std::fabs(L().cursors[0].x - 0.42) < 0.012 && L().cursors[0].series == 0, "sul picco vicino");
        r.check(pl->addCursor(0, CursorSpec::Minimum, pixel(0.31, -3)), "minimo");
        settle();
        r.check(std::fabs(L().cursors[1].x - 0.29) < 0.012 && L().cursors[1].y < -3, "sulla valle");
        auto apart = [&] {
            QVector<QRectF> used{pl->legendRect(0)};
            const QRectF xr = pl->axisRect(0, PlotWidget::X), yr = pl->axisRect(0, PlotWidget::Y);
            const QRectF frame(QPointF(xr.left(), yr.top()), QPointF(xr.right(), yr.bottom()));
            for (int k = 0; k < L().cursors.size(); ++k) {
                const auto c = pl->cursorGeo(0, k);
                if (!c.shown || !frame.contains(c.label)) return false;
                for (const QRectF& u : used)
                    if (u.intersects(c.label)) return false;
                for (size_t i = 0; i < w->columns[0].data.size(); ++i)
                    for (int s : {1, 2})
                        if (c.label.contains(pixel(w->columns[0].data[i], w->columns[size_t(s)].data[i]))) return false;
                used << c.label;
            }
            return true;
        };
        r.check(apart(), "etichette libere");
        // drag the first from its label to the other peak
        const auto c0 = pl->cursorGeo(0, 0);
        drag(pl, c0.label.center(), c0.label.center() + pixel(0.16, 11) - c0.at);
        r.check(std::fabs(L().cursors[0].x - 0.15) < 0.012 && L().cursors[0].y > 11.5, "trascinato sull'altro picco");
        // and on the other curve: its highest point is the last
        drag(pl, pl->cursorGeo(0, 0).at, pixel(0.55, 2.2));
        r.check(L().cursors[0].series == 1 && L().cursors[0].x > 0.59, "sull'altra curva");
        drag(pl, pl->cursorGeo(0, 0).at, pixel(0.15, 12));
        pl->addCursor(0, CursorSpec::Free, pixel(0.0, 8));
        pl->addCursor(0, CursorSpec::Free, pixel(0.52, 3));
        settle();
        auto height = [&](int column, double x) {  // of the curve there
            const double at = (x + 0.2) / 0.002;
            const auto& y = w->columns[size_t(column)].data;
            const size_t i = std::min<size_t>(size_t(at), y.size() - 2);
            return y[i] + (at - double(i)) * (y[i + 1] - y[i]);
        };
        auto upon = [&](int k, int series) { return L().cursors[k].series == series && std::fabs(L().cursors[k].y - height(series + 1, L().cursors[k].x)) < 0.01; };
        r.check(L().cursors.size() == 4 && upon(2, 0) && upon(3, 1), "liberi sulla curva piu' vicina al clic");
        // along its curve: past the crossing (0,08 V) it stays on it
        drag(pl, pl->cursorGeo(0, 3).at, pixel(0.02, 1.1));
        r.check(upon(3, 1) && std::fabs(L().cursors[3].x - 0.02) < 0.02, "scorre oltre l'incrocio");
        drag(pl, pl->cursorGeo(0, 3).at, pixel(0.15, 11.9));
        r.check(upon(3, 0), "portato sull'altra curva");
        drag(pl, pl->cursorGeo(0, 3).at, pixel(0.42, 5.9));
        r.check(upon(3, 0) && std::fabs(L().cursors[3].x - 0.42) < 0.02, "scorre sul picco vicino");
        r.check(apart(), "quattro etichette libere");
        pl->grab().save(file("32-cursori.png"));
        QMenu m;
        pl->fillMenu(m, pixel(0.1, 5).toPoint());
        m.popup({50, 50});
        settle();
        m.grab().save(file("33-menu-grafico.png"));
        m.hide();
        pl->setMinimumSize(150, 110);
        // selected by a click, deleted with Canc
        mouse(pl, QEvent::MouseButtonPress, pl->cursorGeo(0, 3).label.center());
        mouse(pl, QEvent::MouseButtonRelease, pl->cursorGeo(0, 3).label.center());
        r.check(L().cursors.size() == 4, "un clic non sposta");
        key(pl, Qt::Key_Delete);
        r.check(L().cursors.size() == 3, "Canc");
        key(pl, Qt::Key_Delete);
        r.check(L().cursors.size() == 3, "Canc senza selezione");
        // the data change: the cursor follows its peak
        const double was = L().cursors[0].x;
        p->beginEdit(w->id);
        for (double& v : w->columns[1].data) v *= 1.5;
        p->endEdit(w->id);
        settle();
        r.check(std::fabs(pl->cursorGeo(0, 0).y - 18) < 0.3 && std::fabs(pl->cursorGeo(0, 0).x - was) < 0.02, "segue i dati");
        r.check(L().cursors[2].kind == CursorSpec::Free && std::fabs(pl->cursorGeo(0, 2).x - L().cursors[2].x) < 1e-9 &&
                    std::fabs(pl->cursorGeo(0, 2).y - height(L().cursors[2].series + 1, L().cursors[2].x)) < 0.02, "il libero resta sulla curva");
        // a series removed takes its cursors with it
        LayerSpec t = L();
        t.removeSeries(0);
        r.check(t.cursors.isEmpty() && t.series.size() == 1, "serie tolta");
        L().cursors.removeLast();
        settle();
    }

    {
        Report r{"caratteri degli assi"};
        r.check(paperFonts().contains("Times New Roman") && paperFonts().contains("Arial"), "caratteri da articolo");
        bool opened = false;
        QTimer::singleShot(100, [&] {
            if (auto* d = qobject_cast<AxisStyleDialog*>(QApplication::activeModalWidget())) {
                opened = true;
                d->grab().save(file("34-caratteri.png"));
                d->reject();
            }
        });
        const QJsonObject before = toJson(*g->graph());
        mouse(pl, QEvent::MouseButtonDblClick, pl->axisRect(0, PlotWidget::X).center());
        settle();
        r.check(opened && toJson(*g->graph()) == before, "doppio clic, Annulla");
        const QRectF plain = pl->axisRect(0, PlotWidget::X);
        for (AxisSpec* a : {&L().x, &L().y}) {
            a->numbers = {"Times New Roman", 14, false, false};
            a->titleStyle = {"Times New Roman", 20, true, true};
        }
        p->notifyGraph(g->graphId());
        settle();
        r.check(pl->axisRect(0, PlotWidget::X).height() > plain.height() + 15, "più spazio ai testi");
        r.check(toJson(graphFromJson(toJson(*g->graph()))) == toJson(*g->graph()), "salvati nel progetto");
        pl->grab().save(file("35-times.png"));
    }

    {
        Report r{"unita' negli assi"};
        const QString q = QString::fromUtf8("mA/cm²");
        r.check(titleWithUnit("E", "V", UnitStyle::Round) == "E (V)" && titleWithUnit("E", "V", UnitStyle::Square) == "E [V]" && titleWithUnit("E", "V", UnitStyle::Slash) == "E / V" &&
                    titleWithUnit("j", q, UnitStyle::Slash) == "j / (" + q + ")" && titleWithUnit("n", "", UnitStyle::Slash) == "n", "i tre modi");
        GraphPropertiesDialog d(*g->graph(), 0, p, pl, &mw);
        QComboBox* box = nullptr;
        for (auto* c : d.findChildren<QComboBox*>())
            if (c->count() == 3 && c->itemText(2).contains(" / ")) box = c;
        r.check(box && box->currentIndex() == 1, "in Proprieta' del grafico");
        if (box) box->setCurrentIndex(2);
        d.show();
        settle();
        d.grab().save(file("43-proprieta.png"));
        QImage before = pl->grab().toImage();
        for (auto* b : d.findChildren<QDialogButtonBox*>()) b->button(QDialogButtonBox::Ok)->click();
        r.check(d.graph().layers[0].unitStyle == UnitStyle::Slash, "scelta");
        *g->graph() = d.graph();
        p->notifyGraph(g->graphId());
        settle();
        r.check(pl->grab().toImage() != before && toJson(graphFromJson(toJson(*g->graph()))) == toJson(*g->graph()), "disegnata e salvata");
        pl->grab().save(file("44-unita.png"));
    }

    {
        Report r{"legenda e pedici"};
        const GraphSpec keep = *g->graph();
        const SeriesSpec first = L().series[0];
        sing::Column* c = p->sheet(first.sheet)->byId(first.yCol);
        const std::string was = c->comment, title = c->longName;
        auto name = [&] {
            PlotWidget::Data d;
            p->seriesData(first, d);
            return d.name;
        };
        c->comment.clear();
        r.check(name() == QString::fromStdString(title), "senza commento il nome lungo");
        c->comment = "Pt in H/d2/dSO/d4/d, 50 mV/s";
        r.check(name() == "Pt in H/d2/dSO/d4/d, 50 mV/s", "il commento");
        L().x.title = "/iE/i/dcella/d (V)";
        L().y.title = "/ij/i (/gm/gA cm/u−2/u)";
        L().x.numbers = L().x.titleStyle = L().y.titleStyle = {};
        L().cursors.clear();
        g->setSize(GraphSize::SingleColumn);
        settle();
        pl->toImage(presetSize(GraphSize::SingleColumn), 3).save(file("49-pedici.png"));
        L().series[0].name = "scritto a mano";
        const GraphSpec back = graphFromJson(toJson(*g->graph()));
        r.check(back.layers[0].series[0].name == "scritto a mano" && back.layers[0].x.title == L().x.title, "salvati");
        c->comment = was;
        *g->graph() = keep;
        g->setSize(keep.sizeMode, keep.size);
        settle();
    }

    {
        Report r{"legenda spostata"};
        const GraphSpec keep = *g->graph();
        L().cursors.clear();
        L().legend = true;
        L().legendAt.reset();
        settle();
        const double lo = L().x.min;
        const bool autoX = L().x.autoRange;
        auto near2 = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < 1; };
        QRectF was = pl->legendRect(0);
        const QPointF by(-90, 40);
        drag(pl, was.center(), was.center() + by);
        r.check(near2(pl->legendRect(0).topLeft(), was.topLeft() + by), "segue il mouse");
        r.check(L().x.autoRange == autoX && L().x.min == lo, "gli assi restano fermi");
        // a corner is the same corner at every size
        was = pl->legendRect(0);
        drag(pl, was.center(), was.center() + QPointF(-5000, 5000));
        r.check(L().legendAt == QPointF(0, 1), "si ferma ai bordi");
        g->setSize(GraphSize::SingleColumn);
        settle();
        pl->toImage(presetSize(GraphSize::SingleColumn), 3).save(file("50-legenda.png"));
        const QRectF in(pl->legendRect(0));
        r.check(!in.isEmpty() && L().legendAt == QPointF(0, 1), "a un'altra misura");
        const QPointF mid = in.center();
        // its font: Annulla puts it back, OK keeps it
        for (const bool ok : {false, true}) {
            bool opened = false;
            QTimer::singleShot(100, [&] {
                auto* d = qobject_cast<LegendStyleDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                opened = true;
                auto* family = d->findChild<QComboBox*>();
                family->setCurrentIndex(family->findData("Times New Roman"));
                d->findChild<QDoubleSpinBox*>()->setValue(11);
                settle();
                if (ok) d->grab().save(file("51-caratteri-legenda.png"));
                if (ok) d->accept();
                else d->reject();
            });
            mouse(pl, QEvent::MouseButtonDblClick, mid);
            settle();
            r.check(opened && L().legendStyle == (ok ? TextStyle{"Times New Roman", 11, false, false} : TextStyle{}), ok ? "caratteri, OK" : "caratteri, Annulla");
        }
        r.check(pl->legendRect(0).height() > in.height() * 1.2 && L().legendAt == QPointF(0, 1), "più grande, stesso posto");
        pl->toImage(presetSize(GraphSize::SingleColumn), 3).save(file("52-legenda-times.png"));
        const GraphSpec back = graphFromJson(toJson(*g->graph()));
        r.check(back.layers[0].legendAt == L().legendAt && back.layers[0].legendStyle == L().legendStyle, "salvata");
        GraphSpec styled = *g->graph();
        applyGraphPreset(styled, graphPreset(keep));
        r.check(styled.layers[0].legendAt == L().legendAt && styled.layers[0].legendStyle == keep.layers[0].legendStyle, "un preset cambia i caratteri, non il posto");
        {
            QMenu m;
            pl->fillMenu(m, mid.toPoint());
            bool found = false;
            for (QAction* a : m.actions())
                if (a->isEnabled() && a->text().startsWith("Riporta la legenda")) a->trigger(), found = true;
            r.check(found && !L().legendAt, "torna al suo posto");
        }
        r.check(!graphFromJson(toJson(*g->graph())).layers[0].legendAt, "automatica, salvata");
        *g->graph() = keep;
        g->setSize(keep.sizeMode, keep.size);
        settle();
    }

    {
        Report r{"unita' mescolate"};
        const GraphSpec keep = *g->graph();
        sing::Worksheet* w = p->sheet(L().series[0].sheet);
        sing::Column *a = w->byId(L().series[0].yCol), *b = w->byId(L().series[1].yCol);
        const std::string unitA = a->unit, unitB = b->unit;
        auto* bar = g->findChild<QLabel*>("mixedUnits");
        g->setSize(GraphSize::SingleColumn);
        settle();
        auto with = [&](const char* ua, const char* ub) {
            a->unit = ua;
            b->unit = ub;
            emit p->sheetChanged(w->id);
            settle();
            return bar->isVisible() ? bar->text().mid(2) : QString();
        };
        r.check(with("mA", "mA").isEmpty(), "stessa unità");
        const QImage plain = pl->toImage(presetSize(GraphSize::SingleColumn), 2);
        r.check(with("mA", "A") == QString::fromUtf8("Asse Y: unità diverse (mA, A)"), "mA e A");
        r.check(pl->size() == presetSize(GraphSize::SingleColumn).toSize() && g->graph()->sizeMode == GraphSize::SingleColumn, "il grafico non cambia misura");
        g->parentWidget()->grab().save(file("53-avviso-unita.png"));
        r.check(with("mA", "V") == "Asse Y: grandezze diverse (mA, V)", "mA e V");
        r.check(with("mA", "") == QString::fromUtf8("Asse Y: unità mancante in una serie (mA, nessuna)"), "senza unità");
        r.check(with("mAh/g", "Ah/kg").isEmpty(), "unità uguali scritte diversamente");
        r.check(!with("K", QString::fromUtf8("°C").toUtf8().constData()).isEmpty(), "K e gradi");
        with("mA", "V");
        L().series[1].y2 = true;
        p->notifyGraph(g->graphId());
        settle();
        r.check(!bar->isVisible() && pl->size() == presetSize(GraphSize::SingleColumn).toSize(), "asse destro: nessun avviso");
        L().series[1].y2 = false;
        r.check(with("mA", "mA").isEmpty() && pl->toImage(presetSize(GraphSize::SingleColumn), 2) == plain, "tolto l'avviso, tutto come prima");
        a->unit = unitA;
        b->unit = unitB;
        emit p->sheetChanged(w->id);
        *g->graph() = keep;
        g->setSize(keep.sizeMode, keep.size);
        settle();
    }

    {
        Report r{"numeri degli assi"};
        const GraphSpec keep = *g->graph();
        const QSizeF size = keep.size;
        for (AxisSpec* a : {&L().x, &L().y}) a->numbers = a->titleStyle = {};
        g->setSize(GraphSize::SingleColumn);
        settle();
        pl->grab().save(file("45-singola-7pt.png"));
        const QImage plain = pl->grab().toImage();
        L().x.step = 0.25;
        L().y.step = 4;
        pl->update();
        settle();
        r.check(pl->grab().toImage() != plain, "intervallo scelto");
        pl->grab().save(file("46-intervallo.png"));
        r.check(graphFromJson(toJson(*g->graph())).layers[0].x.step == 0.25 && !QString(QJsonDocument(graphPreset(*g->graph())).toJson()).contains("step"), "salvato, non nei preset");
        L().x.step = 0.0000001;  // too many: automatic
        L().y.step = 0;
        pl->update();
        settle();
        r.check(pl->grab().toImage() == plain, "troppi numeri: automatico");
        L().x.step = 0.01;  // many: the ones that fit
        pl->update();
        settle();
        pl->grab().save(file("47-fitti.png"));
        AxisRangeDialog d(pl, 0, &mw);
        d.show();
        settle();
        d.grab().save(file("48-intervallo-assi.png"));
        QList<QLineEdit*> free;
        for (auto* e : d.findChildren<QLineEdit*>())
            if (e->placeholderText() == "automatico") free << e;
        r.check(free.size() == 2 && !free[0]->text().isEmpty() && free[1]->text().isEmpty(), "nella finestra");
        if (free.size() == 2) free[0]->setText("0,2");
        d.accept();
        r.check(L().x.step == 0.2 && L().x.autoRange && L().y.step == 0, "scritto nella finestra");
        *g->graph() = keep;
        g->setSize(GraphSize::Custom, size);
        settle();
    }

    {
        Report r{"simboli"};
        const GraphSpec keep = *g->graph();
        auto dialog = [&](auto change) {
            GraphPropertiesDialog d(*g->graph(), 0, p, pl, &mw);
            QComboBox *shape = nullptr, *style = nullptr;
            for (auto* b : d.findChildren<QComboBox*>()) {
                if (b->findText("Rombo") >= 0) shape = b;
                if (b->findText("Linea + simboli") >= 0) style = b;
            }
            auto* every = d.findChild<QSpinBox*>("symbolEvery");
            r.check(shape && style && every, "campi");
            if (!shape || !style || !every) return;
            change(shape, style, every);
            for (auto* b : d.findChildren<QDialogButtonBox*>()) emit b->accepted();
            *g->graph() = d.graph();
            p->notifyGraph(g->graphId());
            settle();
        };
        auto pick = [](QComboBox* b, int i) {
            b->setCurrentIndex(i);
            emit b->activated(i);
        };
        const auto was = pl->toImage(pl->size(), 1);
        dialog([&](QComboBox* shape, QComboBox* style, QSpinBox* every) {
            r.check(shape->currentIndex() == 0 && shape->itemText(0) == "Nessuno" && !every->isEnabled(), "una linea non ne ha");
            pick(shape, 4);
            r.check(style->currentIndex() == static_cast<int>(SeriesStyle::LineSymbol) && every->value() == 0 && every->isEnabled(), "scelti da una linea");
        });
        r.check(L().series[0].style == SeriesStyle::LineSymbol && L().series[0].symbol == SymbolShape::Diamond && L().series[0].symbolEvery == 0, "accesi");
        r.check(pl->toImage(pl->size(), 1) != was, "si vedono");
        pl->grab().save(file("54-simboli-auto.png"));
        const GraphSpec back = graphFromJson(toJson(*g->graph()));
        r.check(back.layers[0].series[0].symbolEvery == 0, "salvati");
        dialog([&](QComboBox* open, QComboBox*, QSpinBox*) { pick(open, open->findText("Rombo vuoto")); });
        const SeriesSpec look = L().series[0];
        r.check(look.symbol == SymbolShape::OpenDiamond && graphFromJson(toJson(*g->graph())).layers[0].series[0].symbol == SymbolShape::OpenDiamond, "vuoto");
        QImage sheet(QSize(pl->width() * 2, pl->height() * 2), QImage::Format_ARGB32);
        QPainter q(&sheet);
        for (int k = 0; k < 4; ++k) {
            L().series[0].symbol = static_cast<SymbolShape>(static_cast<int>(SymbolShape::OpenCircle) + k);
            L().series[0].symbolSize = 9;
            q.drawImage(QRect(k % 2 * pl->width(), k / 2 * pl->height(), pl->width(), pl->height()), pl->toImage(pl->size(), 1));
        }
        q.end();
        sheet.save(file("56-simboli-vuoti.png"));
        L().series[0] = look;
        L().series[0].symbol = SymbolShape::Diamond;
        dialog([&](QComboBox*, QComboBox*, QSpinBox* every) { every->setValue(50); });
        r.check(L().series[0].symbolEvery == 50, "ogni 50");
        pl->grab().save(file("55-simboli-50.png"));
        dialog([&](QComboBox* shape, QComboBox*, QSpinBox*) { pick(shape, 0); });
        r.check(L().series[0].style == SeriesStyle::Line && L().series[0].symbol == SymbolShape::Diamond && pl->toImage(pl->size(), 1) == was, "spenti");
        dialog([&](QComboBox* shape, QComboBox* style, QSpinBox*) {
            pick(style, static_cast<int>(SeriesStyle::Scatter));
            r.check(shape->currentIndex() == 4, "la forma torna");
        });
        QVector<QPointF> dense, sparse;
        for (int i = 0; i < 1000; ++i) dense << QPointF(i * 0.5, i == 10 ? NAN : 40 * std::sin(i * 0.02));
        for (int i = 0; i < 20; ++i) sparse << QPointF(i * 15, 0);
        SeriesSpec s;
        r.check(symbolPoints(dense, s, 500).size() == 999, "tutti");
        s.symbolEvery = 100;
        r.check(symbolPoints(dense, s, 500).size() == 10, "uno ogni 100");
        s.symbolEvery = 0;
        const QVector<int> some = symbolPoints(dense, s, 500);
        double nearest = 1e9;
        for (int i = 1; i < some.size(); ++i) nearest = std::min(nearest, std::hypot(dense[some[i]].x() - dense[some[i - 1]].x(), dense[some[i]].y() - dense[some[i - 1]].y()));
        r.check(some.size() >= 10 && some.size() <= 25 && nearest >= 24, "auto: distanziati");
        r.check(symbolPoints(sparse, s, 500).size() == 20, "auto: pochi punti, tutti");
        *g->graph() = keep;
        p->notifyGraph(g->graphId());
        settle();
    }

    {
        Report r{"preset"};
        L().series[0].color = QColor(200, 0, 100);
        L().series[0].width = 3;
        g->setSize(GraphSize::SingleColumn);
        settle();
        const PresetSpec* s = p->addPreset("graph", "Articolo", graphPreset(*g->graph()));
        QString err;
        PresetSpec back;
        r.check(presets::write(file("articolo.gsd"), *s, &err) && presets::read(file("articolo.gsd"), back, &err) && back.data == s->data && back.name == "Articolo", "file gsd");
        QFile bad(file("rotto.gsd"));
        bad.open(QIODevice::WriteOnly);
        bad.write("{\"format\":\"altro\"}");
        bad.close();
        r.check(!presets::read(file("rotto.gsd"), back, &err) && !err.isEmpty(), "file sbagliato");
        QFile::remove(file("rotto.gsd"));
        r.check(presets::importFile(p, file("articolo.gsd"), &mw) && p->presets.size() == 2 && p->presets[1]->name != "Articolo", "importato con un altro nome");
        r.check(!QString(QJsonDocument(s->data).toJson()).contains("Corrente") && !QString(QJsonDocument(s->data).toJson()).contains("\"sheet\""), "senza dati");
        GraphWindow* g2 = mw.plotColumns(w->id, {1, 2}, SeriesStyle::Scatter);
        settle();
        g2->graph()->layers[0].x.title = "Titolo mio";
        applyGraphPreset(*g2->graph(), s->data);
        p->notifyGraph(g2->graphId());
        settle();
        const LayerSpec& M = g2->graph()->layers[0];
        r.check(g2->plot()->size() == QSize(321, 246) && M.series[0].color == QColor(200, 0, 100) && M.series[0].width == 3 && M.series[0].style == SeriesStyle::Line &&
                    M.x.numbers.family == "Times New Roman" && M.x.title == "Titolo mio" && M.series[0].yCol == w->columns[1].id,
                "applicato");
    }

    {
        Report r{"layout"};
        for (int k = 0; k < 2; ++k) mw.plotColumns(w->id, {k + 1}, SeriesStyle::Line);
        settle();
        mw.openGraph(p->graphs[2]->id)->setSize(GraphSize::DoubleColumn);
        mw.openGraph(p->graphs[3]->id)->setSize(GraphSize::SingleColumn);
        settle();
        mw.newLayout(0, false);
        LayoutSpec* l = p->layouts[0].get();
        LayoutWindow* lw = mw.openLayout(l->id);
        lw->parentWidget()->resize(760, 760);
        {
            LayoutDialog d(p, l->id, &mw);
            for (const auto& q : p->graphs) d.add(q->id);
            d.add(p->graphs[0]->id);
            r.check(l->items.size() == 4, "ogni grafico una volta");
            d.removeGraph(p->graphs[1]->id);
            r.check(l->items.size() == 3, "tolto");
            d.add(p->graphs[1]->id);
            d.show();
            settle();
            d.grab().save(file("36-finestra-layout.png"));
            d.accept();
        }
        auto mm = [&](int k) { const QRectF q = p->layoutPlaces(*l)[k]; return QRectF(q.topLeft() / kMm, q.size() / kMm); };
        auto near_ = [](double a, double b) { return std::fabs(a - b) < 0.05; };
        // single, double, single, single
        r.check(near_(mm(0).width(), 85) && near_(mm(0).height(), 65) && near_(mm(1).width(), 175) && near_(mm(1).height(), 110), "dimensioni dei grafici");
        r.check(mm(1).top() > mm(0).bottom() && near_(mm(1).left(), 0) && mm(2).top() > mm(1).bottom(), "la doppia prende due colonne");
        r.check(near_(mm(2).top(), mm(3).top()) && near_(mm(3).left(), 90) && near_(mm(3).right(), 175), "due singole affiancate");
        settle();
        lw->grab().save(file("37-layout-quadrato.png"));
        l->arrangement = LayoutSpec::SingleColumn;
        r.check(mm(0).bottom() < mm(1).top() && mm(1).bottom() < mm(2).top() && mm(2).bottom() < mm(3).top() && near_(mm(0).center().x(), mm(1).center().x()), "in linea");
        l->arrangement = LayoutSpec::DoubleColumn;
        r.check(layoutIndexText(1, 0) == "A" && layoutIndexText(2, 27) == "ab" && layoutIndexText(6, 2) == "3)" && layoutIndexText(4, 1) == "B)" && layoutIndexText(0, 0).isEmpty(), "indici");
        p->notifyLayout(l->id);
        settle();
        // a graph dragged: the arrangement becomes free, the others stay
        LayoutView* v = lw->view();
        const QRectF three = mm(3), two = mm(2);
        drag(v, v->onScreen(3).center(), v->onScreen(3).center() + QPointF(0, 60));
        r.check(l->arrangement == LayoutSpec::Free && mm(3).top() > three.top() + 10 && near_(mm(3).left(), three.left()) && mm(2) == two, "trascinato: libero");
        const QRectF big = mm(3);
        const QPointF corner = v->onScreen(3).bottomRight() - QPointF(4, 4);
        drag(v, corner, corner + QPointF(-40, -30));
        r.check(mm(3).width() < big.width() - 5 && mm(3).height() < big.height() - 5 && near_(mm(3).left(), big.left()), "ridimensionato");
        lw->grab().save(file("38-layout-libero.png"));
        const QImage im = v->toImage(v->pictureSize(), 2);
        r.check(std::abs(im.width() - 2 * v->page().width()) <= 1 && v->exportTo(file("39-layout.pdf"), v->pictureSize(), 300) && v->exportTo(file("39-layout.png"), v->pictureSize(), 300), "esportato");
        const PresetSpec* s = p->addPreset("layout", "Pagina", layoutPreset(*l));
        LayoutSpec copy = *l;
        copy.arrangement = LayoutSpec::SingleColumn;
        for (auto& i : copy.items) i.rect = QRectF();
        applyLayoutPreset(copy, s->data);
        r.check(toJson(copy) == toJson(*l), "preset di layout");
        {
            // a right click on a graph: its axes and letters, changed from here
            GraphSpec* g = p->graph(l->items[1].graph);
            const QJsonObject before = toJson(*g);
            auto choose = [&](QPointF at, const QString& text) {
                QMenu m;
                lw->fillMenu(m, at);
                for (QAction* a : m.findChildren<QAction*>())
                    if (a->text() == text && a->isEnabled()) {
                        a->trigger();
                        settle();
                        return true;
                    }
                return false;
            };
            bool shown = false;
            QTimer t;
            QObject::connect(&t, &QTimer::timeout, &mw, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || shown) return;
                shown = true;
                for (QLineEdit* e : d->findChildren<QLineEdit*>())
                    if (e->placeholderText() == tx("dal nome della colonna")) {
                        e->setText("Dal layout");
                        emit e->textEdited(e->text());
                    }
                settle();
                d->grab().save(file("39-assi-dal-layout.png"));
                d->accept();
            });
            t.start(40);
            const QRectF on = v->onScreen(1);
            const bool asked = choose({on.center().x(), on.bottom() - 0.09 * on.height()}, tx("Caratteri dell'asse…"));
            t.stop();
            r.check(asked && shown && toJson(*g) != before && g->layers[0].x.title == "Dal layout", "assi cambiati dal layout");
            r.check(lw->step(true) && toJson(*p->graph(l->items[1].graph)) == before, "e annullato");
            {
                QMenu m;
                lw->fillMenu(m, {1, 1});
                bool any = false;
                for (QAction* a : m.actions()) any = any || a->text() == tx("Sfondo trasparente");
                r.check(!any, "fuori dai grafici solo il layout");
            }
            // the distance between them, in columns and free
            {
                LayoutSpec c = *l;
                c.arrangement = LayoutSpec::DoubleColumn;
                auto places = [&] { return p->layoutPlaces(c); };
                auto wide = [&](int a, int b) { return (places()[b].left() - places()[a].right()) / kMm; };
                int left = -1;  // a graph with another one on its right
                for (int k = 0; k + 1 < c.items.size(); ++k)
                    if (std::fabs(places()[k].top() - places()[k + 1].top()) < 1) left = k;
                const double five = left < 0 ? 0 : wide(left, left + 1);
                setLayoutGap(c, 12);
                const double twelve = left < 0 ? 0 : wide(left, left + 1);
                c.arrangement = LayoutSpec::Free;
                for (auto& i : c.items) i.rect = QRectF();
                p->placeAll(c);
                setLayoutGap(c, 3);
                const double three = left < 0 ? 0 : wide(left, left + 1);
                r.check(near_(five, 5) && near_(twelve, 12) && near_(three, 3) && layoutFromJson(toJson(c)).gapMm == 3, "spazio tra i grafici");
            }
            // the same intervals for two graphs, one in mA and one in A; then with volts
            {
                sing::Worksheet* q = p->addSheet("Scale");
                auto put = [&](sing::ColumnRole role, const char* n, const char* u, std::vector<double> v) {
                    auto& col = q->addColumn(role, n, u);
                    col.unitAuto = false;
                    col.data = std::move(v);
                };
                put(sing::ColumnRole::X, "t", "s", {0, 1, 2, 3});
                put(sing::ColumnRole::Y, "I1", "mA", {0, 100, 200, 300});
                put(sing::ColumnRole::Y, "I2", "A", {0.1, 0.5, 0.8, 1});
                put(sing::ColumnRole::Y, "E", "V", {1, 2, 3, 4});
                const quint64 a = mw.plotColumns(q->id, {1}, SeriesStyle::Line)->graphId(), b = mw.plotColumns(q->id, {2}, SeriesStyle::Line)->graphId(),
                              c = mw.plotColumns(q->id, {3}, SeriesStyle::Line)->graphId();
                LayoutSpec* two = p->addLayout();
                const quint64 id = two->id;
                for (quint64 k : {a, b}) two->items.append(LayoutItem{k});
                LayoutWindow* window = mw.openLayout(id);
                settle();
                QString err;
                auto axis = [&](quint64 k) -> const AxisSpec& { return p->graph(k)->layers[0].y; };
                r.check(commonScale(*p, *p->layout(id), true, true, &err) && !axis(a).autoRange && axis(a).max >= 1000 && std::fabs(axis(a).max - 1000 * axis(b).max) < 1e-6 &&
                            std::fabs(axis(a).min - 1000 * axis(b).min) < 1e-6, "scala comune: mA e A");
                settle();
                window->grab().save(file("39-scala-comune.png"));
                automaticScale(*p, *p->layout(id));
                p->layout(id)->items.append(LayoutItem{c});
                p->notifyLayout(id);
                LayoutDialog d(p, id, &mw);
                const bool refused = !d.scaleTogether(true, true, &err) && err.contains("V") && err.contains("mA") && axis(a).autoRange;
                std::printf("  %s\n", err.toUtf8().constData());
                r.check(refused, "scala comune: volt e ampere rifiutati");
                r.check(d.scaleTogether(true, false, &err) && !p->graph(c)->layers[0].x.autoRange && axis(c).autoRange, "solo X");
                d.show();
                settle();
                d.grab().save(file("36-finestra-layout.png"));
                d.reject();
                r.check(p->graph(c)->layers[0].x.autoRange, "Annulla rimette le scale");
                window->parentWidget()->close();
                p->removeLayout(id);
                for (quint64 k : {a, b, c}) mw.openGraph(k)->parentWidget()->close();
                settle();
                QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                for (quint64 k : {a, b, c}) p->removeGraph(k);
                p->removeSheet(q->id);
                settle();
            }
            // one over another: white hides it, transparent does not
            const QRectF kept = l->items[3].rect;
            l->items[3].rect = QRectF(l->items[1].rect.center() - QPointF(150, 100), QSizeF(240, 180));
            p->notifyLayout(l->id);
            settle();
            const QImage covered = v->toImage(v->pictureSize(), 2);
            r.check(choose(v->onScreen(3).center(), tx("Sfondo trasparente")) && l->items[3].clear && layoutFromJson(toJson(*l)).items[3].clear, "sfondo trasparente");
            const QImage seen = v->toImage(v->pictureSize(), 2);
            long less = 0, more = 0;
            for (int y = 0; y < seen.height(); ++y)
                for (int x = 0; x < seen.width(); ++x) {
                    const int a = qGray(covered.pixel(x, y)), b = qGray(seen.pixel(x, y));
                    more += b < a - 60, less += b > a + 60;
                }
            r.check(more > 200 && less == 0, "si vede quello sotto");
            lw->grab().save(file("39-layout-trasparente.png"));
            l->items[3].rect = kept;
            l->items[3].clear = false;
            p->notifyLayout(l->id);
            settle();
        }
        mw.newLayout(p->graphs[0]->id, false);
        r.check(p->layouts.size() == 2 && p->layouts[1]->items.size() == 1, "nuovo da un grafico");
    }

    {
        Report r{"nota di testo"};
        mw.newNote();
        auto* n = mw.openNote(p->notes[0]->id);
        typeText(n, "Elettrolita: KOH 1 M");
        r.check(p->notes[0]->text == "Elettrolita: KOH 1 M", "nel progetto");
        n->parentWidget()->close();
        settle();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        r.check(mw.openNote(p->notes[0]->id)->toPlainText() == "Elettrolita: KOH 1 M", "riaperta");
        r.check(p->rename(p->notes[0]->id, "Condizioni") && !p->rename(p->notes[0]->id, "Articolo"), "nomi");
    }

    {
        Report r{"progetto salvato e riaperto"};
        QString err;
        Project q;
        r.check(p->writeTo(file("figure.sgp"), &err) && q.load(file("figure.sgp"), &err), "scritto e letto");
        r.check(q.layouts.size() == p->layouts.size() && q.notes.size() == 1 && q.presets.size() == p->presets.size() && q.graphs.size() == p->graphs.size(), "quanti");
        for (size_t k = 0; r.good && k < q.graphs.size(); ++k) r.check(toJson(*q.graphs[k]) == toJson(*p->graphs[k]), "grafico");
        for (size_t k = 0; r.good && k < q.layouts.size(); ++k) r.check(toJson(*q.layouts[k]) == toJson(*p->layouts[k]), "layout");
        for (size_t k = 0; r.good && k < q.presets.size(); ++k) r.check(q.presets[k]->data == p->presets[k]->data && q.presets[k]->name == p->presets[k]->name, "preset");
        r.check(q.notes[0]->text == p->notes[0]->text, "nota");
        const quint64 first = q.graphs[0]->id;
        q.removeGraph(first);
        r.check(q.layouts[1]->items.isEmpty() && q.layouts[0]->items.size() == 3, "grafico eliminato, tolto dai layout");
        // opened in the window: sizes as they were, nothing to be saved
        const auto before = toJson(*p->graphs[0]);
        r.check(mw.openFile(file("figure.sgp")), "aperto");
        settle();
        r.check(!p->isModified(), "aprire non modifica");
        r.check(toJson(*p->graphs[0]) == before && mw.openGraph(p->graphs[0]->id)->plot()->size() == p->graphs[0]->size.toSize(), "stesse dimensioni");
        settle();
        mw.grab().save(file("40-progetto.png"));
        QFile::remove(file("figure.sgp"));
    }

    {
        Report r{"calcolatrice"};
        Calculator* c = mw.openCalculator();
        auto run = [&](std::initializer_list<const char*> keys) {
            c->press("C");
            for (const char* k : keys) c->press(QString::fromUtf8(k));
            return c->shown();
        };
        auto is = [&](const QString& line, const QString& point) {
            const QString want = prefs::inSheet(point);
            const QString got = c->result(line);
            if (got != want) std::printf("  %s = %s, atteso %s\n", qPrintable(line), qPrintable(got), qPrintable(want));
            r.check(got == want, "conto");
        };
        c->press("RAD");
        const bool wasDegrees = !(c->result("sin(30)").endsWith("5") && c->result("sin(30)").size() == 3);  // before the press above
        const bool degrees = c->result("sin(30)").startsWith("0") && c->result("sin(30)").endsWith("5");
        if (!degrees) c->press("RAD");
        is("sin(30)", "0.5");
        is("asin(1)", "90");
        is("2*tan(45)+cos(60)", "2.5");
        c->press("RAD");
        is("sin(pi/2)", "1");
        is("sqrt(-4)", "2i");
        is("5[mV]/2[mA]", "2.5 Ω");
        is("1,5*2", "3");
        is("max(1,5)", "5");
        is("fact(5)/2^3", "15");
        r.check(run({"7", "×", "8", "="}) == "= 56", "7 x 8");
        c->press("+");
        c->press("4");
        c->press("=");
        r.check(c->shown() == "= 60" && c->line() == "ans+4", "continua dal risultato");
        c->press("√");
        c->press("=");
        r.check(c->shown() == c->result("sqrt(60)").prepend("= "), "radice del risultato");
        r.check(run({"1", "÷", "0", "="}) != "= inf" && !run({"1", "÷", "0", "="}).startsWith("="), "diviso zero");
        r.check(run({"1", ".", "5", "EE", "−", "3", "="}) == prefs::inSheet("= 0.0015"), "1.5e-3");
        run({"3", "M+", "C", "4", "M+"});
        r.check(run({"MR", "="}) == "= 7", "memoria");
        run({"5", "[ ]", "V", "="});
        settle();
        c->grab().save(file("41-calcolatrice.png"));
        if (wasDegrees) c->press("RAD");  // the choice of who uses this computer stays
        c->hide();
    }

    {
        Report r{"tavola periodica"};
        PeriodicTable* t = mw.openPeriodicTable();
        for (char ch : std::string("CuSO4.5H2O")) t->type(QString(QChar(ch)));
        settle();
        r.check(t->formula() == QString::fromUtf8("CuSO₄·5H₂O") && t->result() == prefs::inSheet("249.677") + " g/mol", "formula scritta");
        if (!r.good) std::printf("  %s %s\n", qPrintable(t->formula()), qPrintable(t->result()));
        QPushButton* add = nullptr;
        for (auto* b : t->findChildren<QPushButton*>()) add = b;
        auto write = [&](const char* formula) {
            t->findChild<QLineEdit*>()->clear();
            t->type(formula);
            settle();
        };
        const auto& K = p->constants();
        auto value = [&](const std::string& name) {
            for (const auto& k : K)
                if (k.name == name && k.error.empty() && k.unit == "g/mol") return k.value;
            return 0.0;
        };
        const size_t rows = K.size();
        r.check(add && add->isEnabled(), "tasto delle costanti");
        if (add) {
            add->click();
            settle();
            t->grab().save(file("42-tavola-periodica.png"));
            r.check(K.size() == rows + 1 && std::fabs(value("MCuSO4_5H2O") - 249.677) < 1e-9, "idrato fra le costanti");
            add->click();
            r.check(K.size() == rows + 1, "non due volte");
            write("Ca(OH)2");
            add->click();
            r.check(std::fabs(value("MCa_OH_2") - 74.092) < 1e-3, "parentesi");
            write("H2SO4");
            add->click();
            r.check(K.size() == rows + 3 && K.back().name == "MH2SO4", "una riga dopo l'altra");
            // used in a formula: grams over molar mass are moles
            sing::Worksheet* s = p->sheets.front().get();  // the project was opened again
            p->beginEdit(s->id);
            sing::Column& c = s->addColumn();
            c.formula = "98.072[g]/$MH2SO4";
            p->endEdit(s->id);
            const sing::Column& done = s->columns.back();
            r.check(done.formulaError.empty() && !done.data.empty() && std::fabs(done.data[0] - 1) < 1e-3 && done.unit == "mol", "in una formula");
            if (!r.good) std::printf("  %s %g %s\n", done.formulaError.c_str(), done.data.empty() ? 0 : done.data[0], done.unit.c_str());
            // a value changed by hand stays
            const quint64 kid = p->constantsSheet()->id;
            p->beginEdit(kid);
            p->constantsSheet()->columns[1].setValue(K.size() - 1, 98);
            p->endEdit(kid);
            add->click();
            r.check(value("MH2SO4") == 98, "il valore cambiato a mano resta");
            p->undo(kid);
            p->undo(kid);
            r.check(value("MH2SO4") == 0 && value("MCa_OH_2") > 0, "si annulla");
            write("Xx2");
            r.check(!add->isEnabled(), "formula sbagliata: tasto spento");
        }
        t->hide();
    }

    {
        Report r{"annulla nei grafici"};
        sing::Worksheet* s = p->sheets.front().get();
        GraphWindow* h = mw.plotColumns(s->id, {1}, SeriesStyle::Line);
        settle();
        const quint64 id = h->graphId();
        auto now = [&] { return toJson(*h->graph()); };
        const QJsonObject start = now();
        r.check(!p->undoGraph(id), "nuovo: niente da annullare");
        // a drag of four moves is one step
        const QRectF in = h->plot()->axisRect(0, PlotWidget::X);
        const QPointF mid(in.center().x(), in.top() - 60);
        drag(h->plot(), mid, mid + QPointF(40, 20));
        const QJsonObject moved = now();
        r.check(moved != start, "trascinata");
        // the wheel turned three times at once too
        for (int k = 0; k < 3; ++k) {
            QWheelEvent e(mid, h->plot()->mapToGlobal(mid), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(h->plot(), &e);
        }
        settle();
        const QJsonObject zoomed = now();
        h->setSize(GraphSize::SingleColumn);
        settle();
        const QJsonObject small = now();
        r.check(zoomed != moved && small != zoomed, "ingrandita e rimpicciolita");
        p->rename(id, "Annullato");
        auto same = [&](QJsonObject a) {
            QJsonObject b = now();
            a.remove("name");
            b.remove("name");
            return a == b;
        };
        auto undo = [&] { const bool ok = p->undoGraph(id); settle(); return ok; };
        auto redo = [&] { const bool ok = p->redoGraph(id); settle(); return ok; };
        r.check(undo() && same(zoomed), "dimensioni annullate");
        r.check(QSizeF(h->plot()->size()) == h->graph()->size, "la finestra segue");
        r.check(undo() && same(moved), "rotella annullata");
        r.check(undo() && same(start), "trascinamento annullato");
        r.check(!undo() && h->graph()->name == "Annullato", "il nome resta");
        r.check(redo() && same(moved) && redo() && same(zoomed) && redo() && same(small) && !redo(), "ripetute");
        undo();
        // the dialog that shows while choosing: one step, none when cancelled
        for (const bool ok : {false, true}) {
            QTimer::singleShot(0, &mw, [ok] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                for (double v : {9.0, 10.0, 11.0}) d->findChild<QDoubleSpinBox*>()->setValue(v);
                ok ? d->accept() : d->reject();
            });
            h->axisStyle(0, 0);
            settle();
            if (!ok) r.check(same(zoomed) && redo() && same(small) && undo(), "finestra annullata: nessun passo");
        }
        r.check(!same(zoomed) && !redo() && undo() && same(zoomed), "caratteri: un passo solo");
        mdi->setActiveSubWindow(qobject_cast<QMdiSubWindow*>(h->parentWidget()));
        for (QAction* a : mw.findChildren<QAction*>())
            if (a->shortcut() == QKeySequence(QKeySequence::Undo)) a->trigger();
        settle();
        r.check(same(moved), "dal menu Modifica");
    }

    {
        Report r{"punti esclusi"};
        sing::Worksheet* s = p->addSheet("Retta");
        s->addColumn(ColumnRole::X, "t", "s");
        s->addColumn(ColumnRole::Y, "v", "V");
        s->addColumn(ColumnRole::Y, "doppio").formula = "B*2";
        for (int k = 0; k < 20; ++k) {
            s->columns[0].data.push_back(k);
            s->columns[1].data.push_back(k == 7 ? 100 : k == 12 ? -60 : 2 * k + 1);
        }
        s->recalc();
        const quint64 sid = s->id;
        GraphWindow* h = mw.plotColumns(sid, {1}, SeriesStyle::LineSymbol);
        settle();
        PlotWidget* q = h->plot();
        const quint64 id = h->graphId();
        h->graph()->layers[0].series[0].firstRow = 3;  // rows drawn from the third: the cell must still be right
        h->graph()->layers[0].series[0].symbolEvery = 1;
        p->notifyGraph(id);
        settle();
        auto Y = [&]() -> sing::Column& { return p->sheet(sid)->columns[1]; };
        auto at = [&](double x, double y) {
            double x0, x1, y0, y1;
            q->shownRange(0, 0, x0, x1);
            q->shownRange(0, 1, y0, y1);
            const QRectF xr = q->axisRect(0, PlotWidget::X), yr = q->axisRect(0, PlotWidget::Y);
            return QPointF(xr.left() + (x - x0) / (x1 - x0) * xr.width(), yr.bottom() - (y - y0) / (y1 - y0) * yr.height());
        };
        auto click = [&](QPointF w) { mouse(q, QEvent::MouseButtonPress, w); mouse(q, QEvent::MouseButtonRelease, w); settle(); };
        double lo, hi;
        q->setMaskMode(true);
        click(at(7, 100));
        r.check(Y().masked == std::set<size_t>{7} && Y().data[7] == 100, "un clic: la cella giusta, il numero resta");
        q->shownRange(0, 1, lo, hi);
        r.check(hi >= 100, "mentre si sceglie resta in vista");
        h->grab().save(file("71-punti-esclusi.png"));
        click(at(7, 100));
        r.check(Y().masked.empty(), "un altro clic lo include");
        click(at(7, 100));
        drag(q, at(11.5, -70), at(12.5, -50));
        r.check(Y().masked == std::set<size_t>{7, 12}, "rettangolo");
        key(q, Qt::Key_Escape);
        q->shownRange(0, 1, lo, hi);
        r.check(!q->maskMode() && hi < 60 && lo > -10, "la scala non li conta");
        q->grab().save(file("72-punti-esclusi-scala.png"));
        const QImage with = q->toImage(q->pictureSize(), 1);
        Y().data[7] = 20;  // out of a picture, wherever it is
        r.check(with == q->toImage(q->pictureSize(), 1), "non nelle immagini");
        Y().data[7] = 100;
        r.check(s->columns[2].data[7] == 200, "le formule lo usano");
        // the rows move, and they follow
        WorksheetWindow* sw = mw.openSheet(sid);
        sw->selectColumn(0);
        sw->sortBy(false);
        r.check(Y().masked == std::set<size_t>{7, 12} && Y().data[7] == -60 && Y().data[12] == 100, "ordinando seguono i numeri");
        p->undo(sid);
        // a fit leaves them out
        sw->selectColumn(1);
        settle();
        for (QAction* a : mw.findChildren<QAction*>())
            if (a->text() == tx("Regressione lineare")) { a->trigger(); break; }
        settle();
        const sing::Worksheet* fit = p->sheets.back().get();
        double worst = 0;
        if (fit->columns.size() > 3)
            for (double v : fit->columns[3].data) worst = std::max(worst, std::fabs(v));
        r.check(fit->id != sid && fit->columns.size() == 6 + (analysis::bands() == analysis::Bands::None ? 0 : analysis::bands() == analysis::Bands::Both ? 4 : 2) && fit->columns[1].data.size() == 18 && worst < 1e-9, "il fit li ignora");
        // undone from the graph, saved and read
        r.check(p->undoGraph(id) && Y().masked == std::set<size_t>{7} && p->undoGraph(id) && Y().masked.empty(), "annulla dal grafico");
        r.check(p->redoGraph(id) && Y().masked == std::set<size_t>{7}, "ripeti");
        QTemporaryDir tmp;
        QString err;
        Project other;
        r.check(p->save(tmp.filePath("m.sgp"), &err) && other.load(tmp.filePath("m.sgp"), &err) && other.sheet(sid)->columns[1].masked == Y().masked && Y().masked.size() == 1, "salvati");
        QMenu m;
        q->fillMenu(m, at(5, 11).toPoint());
        QAction *one = nullptr, *all = nullptr;
        for (QMenu* x : m.findChildren<QMenu*>())
            for (QAction* a : x->actions()) {
                if (a->text() == tx("Escludi questo punto")) one = a;
                if (a->text() == tx("Includi di nuovo tutti")) all = a;
            }
        r.check(one && one->isEnabled() && all && all->isEnabled(), "nel menu");
        if (one && all) {
            all->trigger();
            r.check(Y().masked.empty(), "inclusi tutti");
            one->trigger();
            r.check(Y().masked == std::set<size_t>{5}, "questo punto");
        }
    }

    {
        Report r{"grafico di impedenza"};
        // three spectra: two analysed and fitted, one only in a sheet, as -Z'' in kΩ
        const sing::eis::Circuit c("R0-p(R1,CPE1)");
        for (int k = 0; k < 3; ++k) {
            sing::Worksheet* z = p->addSheet(QString("Cella %1").arg(k + 1));
            const bool kilo = k == 2;
            z->addColumn(ColumnRole::X, "Frequenza", "Hz");
            z->addColumn(ColumnRole::Y, "Z'", kilo ? "kΩ" : "Ω");
            z->addColumn(ColumnRole::Y, kilo ? "-Z''" : "Z''", kilo ? "kΩ" : "Ω");
            for (int i = 0; i <= 50; ++i) {
                const double hz = std::pow(10.0, 5 - 0.14 * i);
                const auto v = c.impedance(hz, {10.0 + k, 80.0 + 30 * k, 2e-4, 0.88});
                z->columns[0].data.push_back(hz);
                z->columns[1].data.push_back(v.real() / (kilo ? 1000 : 1));
                z->columns[2].data.push_back(v.imag() / (kilo ? -1000 : 1));
            }
            if (k == 0) z->columns[1].setMasked(50, true);
            z->recalc();
            emit p->sheetChanged(z->id);
            if (kilo) continue;
            auto* e = qobject_cast<EisWindow*>(mw.newAnalysis("eis", z->id));
            e->setCircuitText("R0-p(R1,CPE1)");
            e->guess();
            e->runFit();
            p->rename(p->analyses.back()->id, QString("%1 °C").arg(25 * (k + 1)));
        }
        settle();
        const auto all = impedance::spectra(*p);
        auto named = [&](const QString& n) {
            for (const auto& s : all)
                if (s.name == n) return s;
            return impedance::Spectrum{};
        };
        const auto a = named(QString::fromUtf8("25 °C")), b = named("Cella 3");
        r.check(a.data.f.size() == 50 && a.fitF.size() == 301 && a.circuit == "R0-p(R1,CPE1)", "dall'analisi, senza il punto escluso");
        r.check(std::abs(a.fitZ.front() - c.impedance(a.fitF.front(), {10.0, 80.0, 2e-4, 0.88})) < 0.05, "la curva del fit");
        r.check(b.data.f.size() == 51 && b.data.negated && b.fitF.empty() && std::fabs(b.data.z.back().real() - 152) < 5 && b.data.z[25].imag() < 0, "dal foglio, in ohm");
        r.check(named("Cella 1").name.isEmpty(), "non due volte");
        const size_t before = p->graphs.size();
        QTimer::singleShot(60, &mw, [&] {
            auto* d = qobject_cast<impedance::SpectraDialog*>(QApplication::activeModalWidget());
            r.check(d, "finestra");
            if (!d) return;
            auto* list = d->findChild<QTreeWidget*>();
            for (int i = 0; i < list->topLevelItemCount(); ++i) {
                QTreeWidgetItem* it = list->topLevelItem(i);
                if (it->text(0) == "Cella 3") {
                    it->setCheckState(0, Qt::Checked);
                    it->setText(0, QString::fromUtf8("75 °C"));
                }
            }
            settle();
            d->grab().save(file("80-spettri.png"));
            d->accept();
        });
        for (QAction* x : mw.findChildren<QAction*>())
            if (x->text() == tx("Impedenza…")) { x->trigger(); break; }
        settle();
        GraphWindow* h = p->graphs.size() > before ? mw.openGraph(p->graphs.back()->id) : nullptr;
        r.check(h, "grafico");
        if (h) {
            const LayerSpec& N = h->graph()->layers[0];
            QStringList names;
            for (const SeriesSpec& s : N.series) {
                PlotWidget::Data d;
                p->seriesData(s, d);
                if (s.inLegend) names << d.name;
            }
            r.check(N.series.size() == 5 && names == QStringList{QString::fromUtf8("25 °C"), QString::fromUtf8("50 °C"), QString::fromUtf8("75 °C")}, "tre spettri e due fit");
            h->plot()->grab().save(file("81-nyquist-sovrapposti.png"));
            // the circuit is dragged, and saved with the graph
            const QRectF box = h->plot()->circuitRect(0);
            r.check(!box.isEmpty(), "riquadro");
            drag(h->plot(), box.center(), box.center() + QPointF(60, 30));
            const QPointF moved = h->plot()->circuitRect(0).topLeft() - box.topLeft();
            r.check(std::hypot(moved.x() - 60, moved.y() - 30) < 1, "riquadro trascinato");
            const LayerSpec back = graphFromJson(toJson(*h->graph())).layers[0];
            r.check(back.circuit == N.circuit && back.circuitAt == N.circuitAt && back.circuitFrame, "riquadro salvato");
            p->undoGraph(h->graphId());
            settle();
            r.check((h->plot()->circuitRect(0).topLeft() - box.topLeft()).manhattanLength() < 0.5, "riquadro annullato");
            QTimer::singleShot(60, &mw, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                d->findChild<QLineEdit*>()->setText("R0-p(C1,R1-Ws1)-L1");
                d->findChild<QDoubleSpinBox*>()->setValue(50);
                d->grab().save(file("82-circuito.png"));
                d->accept();
            });
            h->circuit(0);
            settle();
            const LayerSpec& now = h->graph()->layers[0];  // undoing has put others in their place
            r.check(now.circuit == "R0-p(C1,R1-Ws1)-L1" && now.circuitWidth == 0.5, "circuito cambiato");
            h->setSize(GraphSize::SingleColumn);
            settle();
            h->plot()->grab().save(file("83-nyquist-colonna.png"));
        }
        QVector<impedance::Spectrum> three{a, named(QString::fromUtf8("50 °C")), b};
        GraphWindow* two = impedance::draw(mw, three, impedance::Kind::Bode, true, "R0-p(R1,CPE1)");
        settle();
        two->plot()->grab().save(file("84-bode.png"));
        GraphWindow* both = impedance::draw(mw, three, impedance::Kind::Both, true, "R0-p(R1,CPE1)");
        settle();
        both->plot()->grab().save(file("85-nyquist-bode.png"));
        QString err;
        r.check(both->graph()->layers.size() == 3 && both->plot()->exportTo(file("85-nyquist-bode.pdf"), both->graph()->pageSize(), 300, &err), "tre riquadri");
    }

    {
        Report r{"analisi su piu' fogli"};
        // files: three alike (one in mA), one with a column more
        QTemporaryDir tmp;
        auto cv = [&](const QString& name, double height, const char* unit, double k, bool whole, bool extra) {
            QFile f(tmp.filePath(name));
            f.open(QIODevice::WriteOnly);
            f.write(QString("E (V);I (%1)%2\n").arg(unit, extra ? ";T (K)" : "").toUtf8());
            for (int i = 0; i <= (whole ? 400 : 60); ++i) {
                const double e = i <= 200 ? -0.2 + 0.004 * i : 0.6 - 0.004 * (i - 200);
                const double peak = height * std::exp(-std::pow((e - 0.2) / 0.05, 2));
                f.write(QString("%1;%2%3\n").arg(e, 0, 'g', 10).arg((i <= 200 ? 5 + peak : -5 - peak) * k, 0, 'g', 10).arg(extra ? ";300" : "").toUtf8());
            }
            return tmp.filePath(name);
        };
        const QStringList paths{cv("CV 10 mV.csv", 10, "µA", 1, true, false), cv("CV 20 mV.csv", 20, "mA", 1e-3, true, false),
                                cv("CV 30 mV.csv", 30, "µA", 1, true, true), cv("CV 40 mV.csv", 40, "µA", 1, false, false)};
        int asked = 0;
        std::function<void()> answer = [&] {
            auto* d = qobject_cast<ImportDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (++asked == 1) {
                r.check(d->forAll(), "la spunta");
                d->grab().save(file("86-importa-tanti.png"));
            }
            if (asked == 2) QTimer::singleShot(60, &mw, answer);
            if (asked == 1) QTimer::singleShot(60, &mw, answer);
            static_cast<QDialog*>(d)->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        };
        const size_t before = p->sheets.size();
        QTimer::singleShot(60, &mw, answer);
        const int made = mw.importFiles(paths);
        settle();
        // the third is asked by itself: it has three columns, and then so are the choices for the fourth
        r.check(made == 4 && p->sheets.size() == before + 4 && asked == 3, "importati");
        const sing::Worksheet* first = p->sheets[before].get();
        r.check(p->sheets[before + 1]->columns[1].unit == "mA" && p->sheets[before + 1]->columns[1].data.size() == 401, "ognuno con le sue unita'");

        auto* v = qobject_cast<VoltWindow*>(mw.newAnalysis("volt", first->id));
        v->setAnchorsX({0.0, 0.4});
        QString why;
        r.check(v->run({}, &why), "il primo picco");
        settle();
        const quint64 source = p->analyses.back()->id;
        QTimer::singleShot(60, &mw, [&] {
            auto* d = qobject_cast<batch::RepeatDialog*>(QApplication::activeModalWidget());
            r.check(d, "finestra");
            if (!d) return;
            r.check(d->source() == source && d->sheets().size() == 3, "i fogli simili gia' spuntati");
            d->grab().save(file("87-ripeti.png"));
            d->accept();
        });
        batch::repeatAsking(mw, source);
        settle();
        const sing::Worksheet* t = p->sheets.back().get();
        auto col = [](const sing::Worksheet* q, const QString& n) -> const Column* {
            for (const Column& c : q->columns)
                if (QString::fromStdString(c.longName) == n) return &c;
            return nullptr;
        };
        const Column *height = col(t, "Altezza"), *charge = col(t, "Carica"), *note = col(t, "Nota");
        r.check(height && charge && note && t->columns[0].data == std::vector<double>{10, 20, 30, 40}, "tabella");
        if (height && charge && note) {
            r.check(height->unit == "µA" && std::fabs(height->data[0] - 10) < 0.05 && std::fabs(height->data[1] - 20) < 0.05 && std::fabs(height->data[2] - 30) < 0.05 && std::isnan(height->data[3]), "altezze in µA");
            r.check(std::fabs(charge->data[1] / charge->data[0] - 2) < 0.01, "cariche");
            r.check(note->text[0].empty() && note->text[1].empty() && note->text[2].empty() && !note->text[3].empty(), "nota sul file incompleto");
        }
        mw.openSheet(t->id)->grab().save(file("88-riassunto.png"));
        // the analysis of a file is an analysis like the others
        const auto* a2 = p->analyses[p->analyses.size() - 3].get();
        r.check(!mw.openAnalysis(a2->id)->grab().isNull() && batch::hasResult(*p, *a2), "si apre");

        // impedance: from the first cell to the third, which is in kΩ
        quint64 eis = 0, cell = 0;
        for (const auto& a : p->analyses)
            if (a->name == QString::fromUtf8("25 °C")) eis = a->id;
        for (const auto& s : p->sheets)
            if (s->name == "Cella 3") cell = s->id;
        for (const bool fresh : {false, true}) {
            const auto o = batch::repeat(mw, eis, {cell}, fresh);
            const sing::Worksheet* q = o.analyses.isEmpty() ? nullptr : batch::summary(mw, QVector<quint64>{eis} + o.analyses, o.notes);
            r.check(q && o.notes.isEmpty(), "impedenza ripetuta");
            const Column* R1 = q ? col(q, "R1") : nullptr;
            r.check(R1 && std::fabs(R1->data[0] - 80) < 0.01 && std::fabs(R1->data[1] - 140) < 0.01 && col(q, QString::fromUtf8("Errore R1")), "parametri");
            const Column* chi = q ? col(q, QString::fromUtf8("χ² ridotto")) : nullptr;
            r.check(chi && std::isfinite(chi->data[0]) && std::isfinite(chi->data[1]), "chi quadro");
            if (q) mw.openSheet(q->id)->grab().save(file("89-riassunto-impedenza.png"));
        }

        // chromatography: a peak known by its time, a signal twice as high, times in seconds
        for (int k = 0; k < 3; ++k) {
            sing::Worksheet* z = p->addSheet(QString("Iniezione %1").arg(k + 1));
            z->addColumn(ColumnRole::X, "Tempo", k == 1 ? "s" : "min");
            z->addColumn(ColumnRole::Y, "Segnale", "mV");
            for (int i = 0; i <= (k == 2 ? 150 : 600); ++i) {
                const double m = 0.01 * i;
                z->columns[0].data.push_back(k == 1 ? 60 * m : m);
                z->columns[1].data.push_back(1 + 50 * (k + 1) * std::exp(-std::pow((m - 3) / 0.1, 2)));
            }
            z->recalc();
            emit p->sheetChanged(z->id);
        }
        const size_t n = p->sheets.size();
        auto* ch = qobject_cast<ChromWindow*>(mw.newAnalysis("chrom", p->sheets[n - 3]->id));
        ch->addZone({2.5, 3.5});
        settle();
        const quint64 chrom = p->analyses.back()->id;
        const auto o = batch::repeat(mw, chrom, {p->sheets[n - 2]->id, p->sheets[n - 1]->id}, false);
        r.check(o.analyses.size() == 2 && o.notes.size() == 1 && o.notes.contains(o.analyses.value(1)), "un cromatogramma troppo corto");
        const sing::Worksheet* q = batch::summary(mw, QVector<quint64>{chrom} + o.analyses, o.notes);
        const Column *area = q ? col(q, "Area picco 1") : nullptr, *time = q ? col(q, "t ritenzione picco 1") : nullptr;
        r.check(area && time && std::fabs(area->data[1] / area->data[0] - 2) < 0.01 && std::fabs(time->data[1] - 3) < 0.01 && std::isnan(area->data[2]), "aree nella stessa unita'");
        if (q) mw.openSheet(q->id)->grab().save(file("90-riassunto-cromatografia.png"));

        // nothing of this is lost on disk
        const QJsonObject before2 = p->analysis(o.analyses[0])->state;
        QString err;
        r.check(p->save(file("piu-fogli.sgp"), &err) && p->analysis(o.analyses[0])->state == before2, "salvato");
        using V = std::vector<double>;
        r.check(batch::numbersIn({"a 25 C", "a 50 C"}) == V{25, 50} && batch::numbersIn({"x -5 mV", "x 5 mV"}).empty() == false &&
                    batch::numbersIn({"cella-5", "cella-6"}) == V{5, 6} && batch::numbersIn({"1 a 2", "2 a 3"}).empty() && batch::numbersIn({"uno", "due"}).empty(),
                "numeri nei nomi");
    }

    {
        Report r{"recupero e recenti"};
        QTemporaryDir tmp;
        const QString folder = tmp.filePath("recupero"), key = "recentTest";
        QSettings().remove(key);
        auto copies = [&] { return QDir(folder).entryList({"*.sgp"}, QDir::Files).size(); };
        auto answer = [&](const QString& button) {
            QTimer::singleShot(60, &mw, [button, &file, &r] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                r.check(box, "domanda");
                if (!box) return;
                if (button == "Recupera") box->grab().save(file("70-recupero.png"));
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == tx(button.toUtf8().constData())) return b->click();
                box->reject();
            });
        };
        // saved: no copy left, and first of the recent ones
        const QString mine = tmp.filePath("Prova & c.sgp");
        QString err;
        r.check(p->save(mine, &err), "salvato");
        mw.startSession(folder, key);
        mw.autosave();
        r.check(copies() == 0, "senza modifiche nessuna copia");
        mw.newNote();
        settle();
        mw.autosave();
        r.check(copies() == 1 && Recovery(folder).found().isEmpty(), "copia di chi sta lavorando: non è da recuperare");
        r.check(p->save(mine, &err) && copies() == 0, "salvando la copia sparisce");
        const size_t sheets = p->sheets.size();
        r.check(mw.openFile(mine) && mw.recentProjects() == QStringList{mine}, "fra i recenti");
        settle();
        // another Singularity dies
        auto die = [&] {
            QProcess other;
            other.start(QCoreApplication::applicationFilePath(), {"--demo-crash", folder});
            return other.waitForFinished(20000) && other.exitCode() == 9;
        };
        r.check(die() && die() && Recovery(folder).found().size() == 2, "due copie dopo due arresti");
        answer("Decidi dopo");
        mw.offerRecovery();
        r.check(copies() == 2 && p->sheets.size() == sheets, "decidi dopo: tutto resta");
        answer("Elimina la copia");
        mw.offerRecovery();
        r.check(copies() == 1, "eliminata");
        answer("Recupera");
        mw.offerRecovery();
        settle();
        r.check(p->sheets.size() == 1 && p->sheets[0]->name == "Persa" && p->sheets[0]->columns[0].data == std::vector<double>{1, 2, 3}, "recuperata");
        r.check(p->isModified() && p->filePath == QDir(folder).filePath("mai-salvato.sgp"), "da salvare, con il suo nome");
        r.check(copies() == 1 && Recovery(folder).found().isEmpty() && mw.recentProjects() == QStringList{mine}, "la copia ora è di questa sessione");
        p->setModified(false);
        r.check(copies() == 0 && QDir(folder).isEmpty(QDir::Files), "niente resta nella cartella");
        // a broken file leaves the project of before
        const QString broken = tmp.filePath("rotto.sgp");
        if (QFile f(broken); f.open(QIODevice::WriteOnly)) f.write("{");
        answer("OK");
        r.check(!mw.openFile(broken) && p->sheets.size() == 1 && !p->isModified() && mdi->subWindowList().size() >= 1, "file rotto");
        settle();
        // dropped on the window
        QMimeData m;
        m.setUrls({QUrl::fromLocalFile(mine)});
        QDragEnterEvent in(QPoint(50, 50), Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&mw, &in);
        QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &m, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&mw, &drop);
        settle();
        r.check(in.isAccepted() && drop.isAccepted() && p->filePath == mine && p->sheets.size() == sheets, "trascinato sulla finestra");
        // gone: said, and out of the list
        QFile::remove(mine);
        QMenu* recent = nullptr;
        for (QMenu* x : mw.findChildren<QMenu*>())
            if (x->title() == tx("Progetti recenti")) recent = x;
        r.check(recent && recent->actions().size() == 3 && recent->actions().front()->text().startsWith("Prova && c"), "nel menu");
        if (recent) {
            answer("OK");
            recent->actions().front()->trigger();
            settle();
            settle();
        }
        r.check(mw.recentProjects().isEmpty(), "sparito: fuori dall'elenco");
        QSettings().remove(key);
    }
}

void crash(MainWindow& mw, const QString& folder) {
    Project* p = mw.project();
    p->clear();
    sing::Worksheet* w = p->addSheet("Persa");
    w->addColumn(ColumnRole::X).data = {1, 2, 3};
    p->filePath = QDir(folder).filePath("mai-salvato.sgp");
    mw.startSession(folder, "recentTest");
    mw.autosave();
    std::_Exit(9);
}

}  // namespace demo
