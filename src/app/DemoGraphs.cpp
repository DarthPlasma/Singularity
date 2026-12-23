// Check of what a graph can have besides its curves (--demo-graphs <dir>):
// errors on X, texts and arrows, broken axes, parts drawn larger, colour maps.
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QMdiArea>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>
#include <random>

#include "app/ColorMap.h"
#include "app/Demo.h"
#include "app/Dialogs.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/LayoutWindow.h"
#include "app/MapDialog.h"
#include "app/PlotDialogs.h"
#include "app/WorksheetWindow.h"

using sing::ColumnRole;

namespace demo {
namespace {

void settle() {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
}
void mouse(QWidget* w, QEvent::Type t, QPointF at, Qt::KeyboardModifiers keys = Qt::NoModifier) {
    QMouseEvent e(t, at, w->mapToGlobal(at), Qt::LeftButton, t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, keys);
    QApplication::sendEvent(w, &e);
}
void drag(QWidget* w, QPointF from, QPointF to, Qt::KeyboardModifiers keys = Qt::NoModifier) {
    mouse(w, QEvent::MouseButtonPress, from, keys);
    for (int k = 1; k <= 4; ++k) mouse(w, QEvent::MouseMove, from + (to - from) * (k / 4.0), keys);
    mouse(w, QEvent::MouseButtonRelease, to, keys);
    settle();
}
void key(QWidget* w, int k) {
    QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier);
    QApplication::sendEvent(w, &e);
    settle();
}
bool close(double a, double b, double by) { return std::fabs(a - b) <= by; }
int apart(QColor a, QColor b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()); }

}  // namespace

bool graphs(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    const QDir out(dir);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] grafici %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    mw.resize(1440, 900);
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    mdi->closeAllSubWindows();
    p->clear();
    settle();
    // runs something that opens a window; a box that says no counts apart
    int refused = 0;
    auto during = [&](const std::function<void()>& open, const char* picture, const std::function<void(QDialog*)>& change, bool cancel = false) {
        bool seen = false;
        QTimer t;
        QObject::connect(&t, &QTimer::timeout, &mw, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                ++refused;
                box->accept();
                if (refused > 20) std::exit(3);
            } else if (auto* d = qobject_cast<QDialog*>(top)) {
                if (seen) return d->reject();  // refused: once is enough
                seen = true;
                if (change) change(d);
                settle();
                if (picture) d->grab().save(out.filePath(QString("g-") + picture + "-finestra.png"));
                if (auto* bb = d->findChild<QDialogButtonBox*>()) QTimer::singleShot(0, bb->button(cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok), &QAbstractButton::click);
            }
        });
        t.start(40);
        open();
        t.stop();
        settle();
        return seen;
    };
    auto column = [](sing::Worksheet* w, ColumnRole r, const char* name, const char* unit, const std::vector<double>& v) {
        auto& c = w->addColumn(r, name, unit);
        c.unitAuto = false;
        c.data = v;
    };
    auto picture = [&](GraphWindow* g, const char* name) {
        const QImage im = g->plot()->toImage(g->graph()->pageSize(), 1.5);
        im.save(out.filePath(QString("g-") + name + ".png"));
        return im;
    };
    auto menu = [](PlotWidget* w, QPointF at, const QString& text) {
        QMenu m;
        w->fillMenu(m, at.toPoint());
        for (QAction* a : m.findChildren<QAction*>())
            if (a->text() == text && a->isEnabled()) {
                a->trigger();
                return true;
            }
        return false;
    };
    auto dataOf = [](PlotWidget* w, double x, double y) {  // where it is drawn, from the ranges shown
        double x0, x1, y0, y1;
        w->shownRange(0, 0, x0, x1);
        w->shownRange(0, 1, y0, y1);
        const QRectF bottom = w->axisRect(0, PlotWidget::X), left = w->axisRect(0, PlotWidget::Y);
        return QPointF(bottom.left() + (x - x0) / (x1 - x0) * bottom.width(), left.bottom() - (y - y0) / (y1 - y0) * left.height());
    };

    // ---- a spectrum: errors, a text, an arrow, a part drawn larger
    sing::Worksheet* w = p->addSheet("Spettro");
    std::mt19937 random(3);
    std::normal_distribution<double> noise(0, 1);
    {
        std::vector<double> x, y, ex, ey;
        for (int k = 0; k <= 60; ++k) {
            const double nm = 400 + 5 * k;
            x.push_back(nm);
            y.push_back(0.9 * std::exp(-std::pow((nm - 480) / 22, 2)) + 0.08 * std::exp(-std::pow((nm - 620) / 12, 2)) + 0.06 * std::exp(-std::pow((nm - 650) / 12, 2)) + 0.02 + 0.002 * noise(random));
            ex.push_back(4);
            ey.push_back(0.02 + 0.02 * y.back());
        }
        column(w, ColumnRole::X, "Lunghezza d'onda", "nm", x);
        column(w, ColumnRole::XErr, "Errore X", "nm", ex);
        column(w, ColumnRole::Y, "Assorbanza", "", y);
        column(w, ColumnRole::YErr, "Errore Y", "", ey);
        w->recalc();
    }
    mw.openSheet(w->id);
    GraphWindow* g = mw.plotColumns(w->id, {0, 1, 2, 3}, SeriesStyle::Scatter, nullptr);
    check(g && g->graph()->layers[0].series.size() == 1 && g->graph()->layers[0].series[0].errXCol == w->columns[1].id && g->graph()->layers[0].series[0].errCol == w->columns[3].id, "errori presi dal foglio");
    if (!g) return false;
    g->setSize(GraphSize::DoubleColumn);
    settle();
    PlotWidget* plot = g->plot();
    // asked each time: a step to undo shares the layers, and changing them moves them
    auto L = [&g]() -> LayerSpec& { return g->graph()->layers[0]; };
    {
        double lo, hi;
        plot->shownRange(0, 0, lo, hi);
        const QImage with = plot->toImage(g->graph()->pageSize(), 1);
        const quint64 col = L().series[0].errXCol;
        L().series[0].errXCol = 0;
        const QImage without = plot->toImage(g->graph()->pageSize(), 1);
        L().series[0].errXCol = col;
        check(lo <= 396 && hi >= 704 && with != without, "barre di errore X");
        L().series[0].symbolSize = 4;
    }
    picture(g, "errori");
    p->notifyGraph(g->graphId());
    settle();

    // a text by the menu and its window; Esc or Annulla: nothing is left
    const QPointF above = dataOf(plot, 545, 0.36);
    check(during([&] { check(menu(plot, above, tx("Aggiungi testo…")), "menu del testo"); }, nullptr, [](QDialog* d) { d->findChild<QPlainTextEdit*>()->setPlainText("via"); }, true) && L().annotations.isEmpty(), "testo annullato");
    during([&] { menu(plot, above, tx("Aggiungi testo…")); }, "testo", [](QDialog* d) {
        d->findChild<QPlainTextEdit*>()->setPlainText("Banda principale\n/gl/g/dmax/d = 480 nm");
    });
    check(L().annotations.size() == 1 && close(L().annotations[0].at.x(), 545, 1) && close(L().annotations[0].at.y(), 0.36, 0.01), "testo");
    check(p->undoGraph(g->graphId()) && g->graph()->layers[0].annotations.isEmpty() && p->redoGraph(g->graphId()) && g->graph()->layers[0].annotations.size() == 1, "testo: un passo solo da annullare");
    settle();
    during([&] { menu(plot, dataOf(plot, 490, 0.86), tx("Aggiungi freccia…")); }, "freccia", [](QDialog* d) {
        d->findChild<QPlainTextEdit*>()->setPlainText("massimo");
    });
    check(L().annotations.size() == 2 && L().annotations[1].arrow == AnnotationSpec::ToTip && close(L().annotations[1].tip.x(), 490, 1), "freccia");
    // the text moves, the end of the arrow stays
    {
        const auto a = plot->annotationGeo(0, 1);
        const QPointF tip = L().annotations[1].tip;
        drag(plot, a.text.center(), a.text.center() + QPointF(30, -12));
        const auto b = plot->annotationGeo(0, 1);
        check(close(b.at.x() - a.at.x(), 30, 1) && close(b.at.y() - a.at.y(), -12, 1) && L().annotations[1].tip == tip, "testo trascinato");
        drag(plot, b.tip, b.tip + QPointF(-6, -4));
        check(close(plot->annotationGeo(0, 1).tip.x(), b.tip.x() - 6, 1) && close(plot->annotationGeo(0, 1).at.x(), b.at.x(), 0.01), "punta trascinata");
        // in the frame instead of on the data: it does not move by itself, and stays when these do
        AnnotationSpec s = L().annotations[0];
        plot->anchor(0, s, true);
        const QPointF was = plot->annotationGeo(0, 0).at;
        L().annotations[0] = s;
        L().x.autoRange = false, L().x.min = 300, L().x.max = 900;
        plot->repaint();
        settle();
        const QPointF now = plot->annotationGeo(0, 0).at;
        check(s.fixed && close(was.x(), now.x(), 6) && close(was.y(), now.y(), 1) && plot->annotationGeo(0, 1).tip.x() < b.tip.x(), "testo fermo, freccia sui dati");
        L().x.autoRange = true;
        plot->repaint();
        settle();
        during([&] { mouse(plot, QEvent::MouseButtonDblClick, plot->annotationGeo(0, 0).text.center()); }, nullptr, [](QDialog* d) { auto* c = d->findChild<QComboBox*>("place"); c->setCurrentIndex(0); emit c->activated(0); });
        check(!L().annotations[0].fixed && close(L().annotations[0].at.x(), 545, 8), "doppio clic sul testo");
    }
    // nothing written: refused
    refused = 0;
    during([&] { menu(plot, above, tx("Aggiungi testo…")); }, nullptr, {});
    check(refused == 1 && L().annotations.size() == 2, "testo vuoto rifiutato");

    // ---- the part drawn larger, by the mouse
    check(menu(plot, above, tx("Nuovo: traccia la zona da ingrandire")) && plot->insetMode(), "riquadro: modo");
    drag(plot, dataOf(plot, 590, 0.13), dataOf(plot, 680, 0.0));
    check(!plot->insetMode() && L().insets.size() == 1 && close(L().insets[0].x0, 590, 1) && close(L().insets[0].x1, 680, 1) && close(L().insets[0].y1, 0.13, 0.01), "riquadro");
    if (L().insets.isEmpty()) return false;
    {
        const QRectF a = plot->insetRect(0, 0);
        const QPointF s = dataOf(plot, 480, 0.9), z = dataOf(plot, 635, 0.05);
        check(!a.contains(s) && !a.contains(z) && plot->rect().contains(a.toRect()), "riquadro: posto libero");
        drag(plot, a.center(), a.center() + QPointF(-25, 18));
        const QRectF b = plot->insetRect(0, 0);
        check(close(b.left(), a.left() - 25, 1) && close(b.top(), a.top() + 18, 1) && close(b.width(), a.width(), 0.5), "riquadro trascinato");
        drag(plot, b.bottomRight() - QPointF(3, 3), b.bottomRight() + QPointF(17, 7));
        const QRectF c = plot->insetRect(0, 0);
        check(close(c.width(), b.width() + 20, 1) && close(c.height(), b.height() + 10, 1) && close(c.left(), b.left(), 1), "riquadro allargato");
        const double wide = L().insets[0].x1 - L().insets[0].x0, x0 = L().x.min;
        QWheelEvent e(c.center(), plot->mapToGlobal(c.center()), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(plot, &e);
        settle();
        if (!(L().insets[0].x1 - L().insets[0].x0 < wide)) std::printf("  %g..%g, prima %g\n", L().insets[0].x0, L().insets[0].x1, wide);
        check(L().insets[0].x1 - L().insets[0].x0 < wide && L().x.autoRange && L().x.min == x0, "rotella nel riquadro");
        during([&] { mouse(plot, QEvent::MouseButtonDblClick, plot->insetRect(0, 0).center()); }, "riquadro", [](QDialog* d) {
            const char* v[] = {"585", "685", "0", "0,13"};
            for (int k = 0; k < 4; ++k) d->findChild<QLineEdit*>(QString("end%1").arg(k))->setText(v[k]);
        });
        check(L().insets[0].x0 == 585 && L().insets[0].x1 == 685 && L().insets[0].y1 == 0.13, "finestra del riquadro");
        plot->grab().save(out.filePath("g-schermo.png"));
    }
    picture(g, "riquadro");
    // saved and read again, all the same
    {
        QString err;
        const QJsonObject before = toJson(*g->graph());
        GraphSpec again = graphFromJson(QJsonDocument::fromJson(QJsonDocument(before).toJson()).object());
        check(toJson(again) == before && again.layers[0].annotations.size() == 2 && again.layers[0].insets.size() == 1, "salvato e riletto");
        check(plot->exportTo(out.filePath("g-spettro.svg"), g->graph()->pageSize(), 300) && plot->exportTo(out.filePath("g-spettro.pdf"), g->graph()->pageSize(), 300), "esportato");
        QFile f(out.filePath("g-spettro.svg"));
        check(f.open(QIODevice::ReadOnly) && f.readAll().contains("clipPath"), "SVG con il ritaglio");
    }
    // Canc takes away what is selected
    mouse(plot, QEvent::MouseButtonPress, plot->insetRect(0, 0).center());
    mouse(plot, QEvent::MouseButtonRelease, plot->insetRect(0, 0).center());
    key(plot, Qt::Key_Delete);
    check(g->graph()->layers[0].insets.isEmpty(), "riquadro eliminato");
    p->undoGraph(g->graphId());
    settle();
    check(g->graph()->layers[0].insets.size() == 1, "riquadro di nuovo");
    mouse(plot, QEvent::MouseButtonPress, plot->annotationGeo(0, 1).text.center());
    mouse(plot, QEvent::MouseButtonRelease, plot->annotationGeo(0, 1).text.center());
    key(plot, Qt::Key_Delete);
    check(g->graph()->layers[0].annotations.size() == 1, "freccia eliminata");

    // ---- broken axes
    mdi->closeAllSubWindows();
    w = p->addSheet("Resa");
    {
        std::vector<double> x, y, z;
        for (int k = 0; k <= 10; ++k) x.push_back(k), y.push_back(2 + 0.5 * k), z.push_back(900 + 12 * k);
        column(w, ColumnRole::X, "Tempo", "h", x);
        column(w, ColumnRole::Y, "Campione A", "mg", y);
        column(w, ColumnRole::Y, "Campione B", "mg", z);
        w->recalc();
    }
    g = mw.plotColumns(w->id, {0, 1, 2}, SeriesStyle::LineSymbol, nullptr);
    g->setSize(GraphSize::SingleColumn);
    settle();
    plot = g->plot();
    during([&] { AxisRangeDialog(plot, 0, &mw).exec(); }, "assi", [](QDialog* d) {
        QList<QLineEdit*> e;
        for (QLineEdit* x : d->findChildren<QLineEdit*>())
            if (x->placeholderText() == tx("nessuna")) e << x;
        if (e.size() == 4) e[2]->setText("10"), e[3]->setText("880");
    });
    check(L().y.breakFrom == 10 && L().y.breakTo == 880 && L().y.autoRange, "interruzione");
    {
        double x, y;
        const QRectF left = plot->axisRect(0, PlotWidget::Y);
        // the two pieces: each value is where the inverse finds it, and the pieces do not mix
        bool same = plot->toData(0, QPointF(left.right() + 20, left.bottom() - 0.1 * left.height()), x, y) && y > 0 && y < 10;
        same = same && plot->toData(0, QPointF(left.right() + 20, left.top() + 0.1 * left.height()), x, y) && y > 880 && y < 1100;
        PlotWidget::Axis a;
        for (bool log : {false, true})
            for (bool reversed : {false, true}) {
                a.lo = 1, a.hi = 1000, a.breakFrom = 10, a.breakTo = 500, a.a = 50, a.b = 350, a.log = log, a.reversed = reversed;
                double before = reversed ? 1e9 : -1e9;
                for (double v : {1., 3., 10., 100., 499., 500., 700., 1000.}) {
                    const double q = a.toPix(v);
                    same = same && close(a.fromPix(q), v, 1e-6 * v) && (reversed ? q < before : q > before);
                    before = q;
                }
            }
        check(same, "asse interrotto: andata e ritorno");
    }
    picture(g, "interrotto");
    refused = 0;
    during([&] { AxisRangeDialog(plot, 0, &mw).exec(); }, nullptr, [](QDialog* d) {
        for (QLineEdit* x : d->findChildren<QLineEdit*>())
            if (x->text() == "880") x->setText("5");
    });
    check(refused == 1 && L().y.breakTo == 880, "interruzione sbagliata rifiutata");

    // ---- maps: scattered points of a known surface, then a table, then symbols
    mdi->closeAllSubWindows();
    auto surface = [](double x, double y) { return 100 * std::exp(-std::pow((x - 60) / 18, 2) - std::pow((y - 5) / 1.8, 2)); };
    w = p->addSheet("Resa e condizioni");
    {
        std::vector<double> x, y, z;
        std::uniform_real_distribution<double> u(0, 1);
        for (int k = 0; k < 400; ++k) {
            x.push_back(k < 4 ? (k % 2 ? 100 : 20) : 20 + 80 * u(random));
            y.push_back(k < 4 ? (k / 2 ? 9 : 1) : 1 + 8 * u(random));
            z.push_back(surface(x.back(), y.back()));
        }
        column(w, ColumnRole::X, "Temperatura", "°C", x);
        column(w, ColumnRole::Y, "pH", "", y);
        column(w, ColumnRole::Z, "Resa", "%", z);
        w->recalc();
    }
    auto* sheet = mw.openSheet(w->id);
    settle();
    const size_t had = p->graphs.size();
    during([&] {
        for (QAction* a : mw.findChildren<QAction*>())
            if (a->text() == tx("Mappa di colore…")) {
                a->trigger();
                break;
            }
    }, "mappa", [](QDialog* d) { d->findChild<QSpinBox*>()->setValue(6); });
    check(p->graphs.size() == had + 1, "mappa: grafico");
    if (p->graphs.size() == had) return false;
    (void)sheet;
    g = mw.openGraph(p->graphs.back()->id);
    g->setSize(GraphSize::SingleColumn);
    settle();
    plot = g->plot();
    auto right = [&](double x, double y, double z) {  // the colour there is that of its number
        double lo, hi;
        plot->colorRange(0, lo, hi);
        const QImage im = plot->toImage(plot->size(), 1);
        const QPointF at = dataOf(plot, x, y);
        return apart(QColor(im.pixel(at.toPoint())), QColor(colormap::color(L().scale.map, (z - lo) / (hi - lo)))) < 45;
    };
    L().scale.contours = 0;
    {
        double lo, hi;
        plot->shownRange(0, 0, lo, hi);
        check(lo == 20 && hi == 100 && plot->colorRange(0, lo, hi) && lo >= 0 && hi > 95 && hi <= 100, "mappa: intervalli");
        check(right(60, 5, 100) && right(75, 5, surface(75, 5)) && right(60, 3.5, surface(60, 3.5)) && right(25, 8.5, 0), "mappa: colori");
        check(!plot->scaleRect(0).isEmpty(), "mappa: barra");
    }
    L().scale.contours = 6;
    during([&] { mouse(plot, QEvent::MouseButtonDblClick, plot->scaleRect(0).center()); }, "colori", [](QDialog* d) { d->findChild<QComboBox*>()->setCurrentIndex(1); emit d->findChild<QComboBox*>()->activated(1); }, true);
    check(L().scale.map == 0, "scala di colori annullata");
    picture(g, "mappa");
    check(plot->exportTo(out.filePath("g-mappa.svg"), g->graph()->pageSize(), 300) && plot->exportTo(out.filePath("g-mappa.pdf"), g->graph()->pageSize(), 300), "mappa esportata");

    // a column for each temperature: the numbers come from their names
    w = p->addSheet("Spettri nel tempo");
    {
        std::vector<double> nm;
        for (int k = 0; k <= 120; ++k) nm.push_back(400 + 2.5 * k);
        column(w, ColumnRole::X, "Lunghezza d'onda", "nm", nm);
        for (int t : {0, 5, 10, 20, 30, 45, 60}) {
            std::vector<double> a;
            for (double x : nm) a.push_back(std::exp(-t / 25.0) * std::exp(-std::pow((x - 480) / 25, 2)) + 0.6 * (1 - std::exp(-t / 25.0)) * std::exp(-std::pow((x - 610) / 30, 2)));
            column(w, ColumnRole::Y, qPrintable(QString("%1 min").arg(t)), "", a);
        }
        w->recalc();
    }
    {
        MapDialog dlg(*w, {0, 1, 2, 3, 4, 5, 6, 7});
        for (QLineEdit* e : dlg.findChildren<QLineEdit*>())
            if (e->placeholderText() == tx("per esempio Temperatura [°C]")) e->setText("Tempo [min]");
            else if (e->placeholderText() == tx("per esempio Assorbanza") || e->placeholderText() == tx("quello della barra, per esempio Assorbanza")) e->setText("Assorbanza");
        dlg.show();
        settle();
        dlg.grab().save(out.filePath("g-tabella-finestra.png"));
        GraphSpec* made = p->addGraph("Spettri");
        made->layers[0] = dlg.layer();
        p->notifyGraph(made->id);
        g = mw.openGraph(made->id);
        g->setSize(GraphSize::SingleColumn);
        settle();
        plot = g->plot();
        const auto& at = L().series[0].zAt;
        check(at.size() == 7 && at[0] == 0 && at[3] == 20 && at[6] == 60 && L().series[0].xCol == w->columns[0].id, "tabella: Y dai nomi");
        check(right(485, 10, std::exp(-10 / 25.0) * 0.961) && right(610, 45, 0.6 * (1 - std::exp(-45 / 25.0))), "tabella: colori");
        picture(g, "tabella");
        L().scale.smooth = false;
        const QImage cells = picture(g, "tabella-celle");
        L().scale.smooth = true;
        check(cells != plot->toImage(g->graph()->pageSize(), 1.5), "tabella: celle");
        QString err;
        const QString path = out.filePath("g-mappe.sgp");
        const QJsonObject before = toJson(*g->graph());
        const quint64 id = g->graphId();
        check(p->save(path, &err), "progetto salvato");
        mdi->closeAllSubWindows();
        p->clear();
        check(p->load(path, &err) && p->graph(id) && toJson(*p->graph(id)) == before, "progetto riletto");
    }
    // symbols with a colour each, from the properties of the graph
    for (const auto& s : p->sheets)
        if (s->name == "Resa e condizioni") w = s.get();
    g = mw.plotColumns(w->id, {0, 1}, SeriesStyle::Scatter, nullptr);
    g->setSize(GraphSize::SingleColumn);
    settle();
    plot = g->plot();
    during([&] { g->properties(0); }, "proprieta", [](QDialog* d) {
        auto* z = d->findChild<QComboBox*>("zColumn");
        z->setCurrentIndex(z->count() - 1);
        emit z->activated(z->currentIndex());
    });
    check(L().series[0].zCol == w->columns[2].id && L().hasColors(), "simboli colorati");
    picture(g, "simboli");

    // ---- in space
    const size_t flatOnes = p->graphs.size();
    mw.openSheet(w->id);
    settle();
    during([&] {
        for (QAction* a : mw.findChildren<QAction*>())
            if (a->text() == tx("Grafico 3D…")) {
                a->trigger();
                break;
            }
    }, "3d", nullptr);
    check(p->graphs.size() == flatOnes + 1, "3D: grafico");
    if (p->graphs.size() == flatOnes) return false;
    g = mw.openGraph(p->graphs.back()->id);
    g->setSize(GraphSize::SingleColumn);
    settle();
    plot = g->plot();
    check(L().space.on && L().series[0].style == SeriesStyle::Map && plot->inSpace(0), "3D: superficie");
    picture(g, "3d-superficie");
    {
        const QPointF mid(plot->width() / 2.0, plot->height() / 2.0);
        const SpaceSpec before = L().space;
        mouse(plot, QEvent::MouseButtonPress, mid);
        mouse(plot, QEvent::MouseMove, mid + QPointF(100, 20));
        const SpaceSpec turned = L().space;
        mouse(plot, QEvent::MouseButtonRelease, mid + QPointF(100, 20));
        check(std::fabs(turned.azimuth - before.azimuth - 45) < 1e-6 && std::fabs(turned.elevation - before.elevation - 9) < 1e-6, "3D: ruota");
        auto wheel = [&](QPointF at) {
            QWheelEvent e(at, plot->mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(plot, &e);
            settle();
        };
        wheel(mid);
        check(L().space.zoom > 1.1 && L().x.autoRange, "3D: ingrandisce");
        plot->repaint();
        const QPolygonF zone = plot->spaceAxis(0, 0);
        QPointF at;
        for (const QPointF& q : zone) at += q / zone.size();
        double lo, hi, lo2, hi2;
        plot->shownRange(0, 0, lo, hi);
        wheel(at);
        plot->shownRange(0, 0, lo2, hi2);
        check(!zone.isEmpty() && !L().x.autoRange && L().y.autoRange && lo2 > lo && hi2 < hi, "3D: ingrandisce un asse");
        picture(g, "3d-girata");
        mouse(plot, QEvent::MouseButtonDblClick, mid);
        settle();
        check(L().space.zoom == 1 && L().x.autoRange && L().space.azimuth == turned.azimuth, "3D: vista intera");
    }
    during([&] { emit plot->spaceRequested(0); }, "3d-aspetto", [](QDialog* d) {
        for (QCheckBox* c : d->findChildren<QCheckBox*>())
            if (c->text() == tx("Mappa di colore anche sul piano")) c->setChecked(true);
    });
    check(L().space.floorMap && L().space.azimuth != -35, "3D: aspetto");
    L().space.azimuth = -35;
    L().scale.contours = 6;
    L().space.surface = SpaceSpec::Filled;
    picture(g, "3d-livelli");
    L().space.floorMap = false;
    L().scale.contours = 0;
    L().space.surface = SpaceSpec::Mesh;
    picture(g, "3d-reticolo");
    L().space.surface = SpaceSpec::FilledMesh;
    for (auto way : {QPointF(0, 90), QPointF(0, 0), QPointF(-90, 0), QPointF(140, 20), QPointF(-35, -30)}) {
        L().space.azimuth = way.x();
        L().space.elevation = way.y();
        picture(g, qPrintable(QString("3d-vista%1_%2").arg(way.x()).arg(way.y())));
    }
    L().space = SpaceSpec();
    L().space.on = true;
    {
        // turning it must follow the hand, on a large window
        QElapsedTimer clock;
        g->setSize(GraphSize::Custom);
        plot->resize(1400, 900);
        settle();
        clock.start();
        for (int k = 0; k < 10; ++k) L().space.azimuth = 10 * k, plot->grab();
        std::printf("[demo] grafici 3D: %.0f ms a immagine, finestra intera\n", clock.elapsed() / 10.0);
        L().space.azimuth = -35;
        plot->grab().save(out.filePath("g-3d-grande.png"));
        std::printf("[demo] grafici 3D: %d x %d\n", plot->width(), plot->height());
        g->setSize(GraphSize::SingleColumn);
        settle();
    }
    check(plot->exportTo(out.filePath("g-3d.svg"), g->graph()->pageSize(), 300) && plot->exportTo(out.filePath("g-3d.pdf"), g->graph()->pageSize(), 300), "3D: esportato");
    during([&] { g->properties(0); }, "3d-proprieta", nullptr);
    during([&] { AxisRangeDialog(plot, 0, &mw).exec(); }, "3d-intervallo", nullptr);
    {
        LayoutSpec* l = p->addLayout();
        LayoutItem one;
        one.graph = g->graphId();
        l->items.append(one);
        const quint64 id = l->id;
        LayoutWindow* window = mw.openLayout(id);
        settle();
        window->grab().save(out.filePath("g-3d-layout.png"));
        window->parentWidget()->close();
        p->removeLayout(id);
        settle();
    }
    check(L().space.on && L().series[0].style == SeriesStyle::Map, "3D: proprietà");
    // spectra one behind the other, from the table and from three columns
    const sing::Worksheet* spectra = nullptr;
    for (const auto& s : p->sheets)
        if (s->name == "Spettri nel tempo") spectra = s.get();
    auto from = [&](const sing::Worksheet& ws, const QList<int>& cols, int form, const char* name) {
        MapDialog dlg(ws, cols, nullptr, true);
        dlg.findChild<QComboBox*>("form")->setCurrentIndex(form);
        for (QLineEdit* e : dlg.findChildren<QLineEdit*>())
            if (e->placeholderText() == tx("per esempio Temperatura [°C]")) e->setText("Tempo [min]");
            else if (e->placeholderText() == tx("per esempio Assorbanza") || e->placeholderText() == tx("quello della barra, per esempio Assorbanza")) e->setText("Assorbanza");
        GraphSpec* made = p->addGraph(name);
        made->layers[0] = dlg.layer();
        p->notifyGraph(made->id);
        g = mw.openGraph(made->id);
        g->setSize(GraphSize::SingleColumn);
        settle();
        plot = g->plot();
        picture(g, name);
    };
    from(*spectra, {0, 1, 2, 3, 4, 5, 6, 7}, 5, "3d-affiancate");
    check(L().space.perY && L().space.curtain && L().y2.title == "Assorbanza", "3D: curve affiancate");
    from(*spectra, {0, 1, 2, 3, 4, 5, 6, 7}, 0, "3d-tabella");
    from(*w, {0, 1, 2}, 2, "3d-punti");
    from(*w, {0, 1, 2}, 6, "3d-steli");
    sing::Worksheet* helix = p->addSheet("Elica");
    {
        std::vector<double> x, y, z;
        for (int k = 0; k <= 300; ++k) x.push_back(std::cos(k * 0.08)), y.push_back(std::sin(k * 0.08)), z.push_back(k * 0.02);
        column(helix, ColumnRole::X, "x", "mm", x);
        column(helix, ColumnRole::Y, "y", "mm", y);
        column(helix, ColumnRole::Z, "Quota", "mm", z);
        helix->recalc();
    }
    from(*helix, {0, 1, 2}, 3, "3d-linea");
    L().legend = true;
    L().series[0].name = "Percorso";
    L().title = "Un'elica";
    L().space.colour = SpaceSpec::Single;
    L().y2.reversed = false;
    picture(g, "3d-linea-serie");
    {
        QString err;
        const QString path = out.filePath("g-3d.sgp");
        const QJsonObject before = toJson(*g->graph());
        const quint64 id = g->graphId();
        check(p->save(path, &err), "3D: salvato");
        mdi->closeAllSubWindows();
        p->clear();
        check(p->load(path, &err) && p->graph(id) && toJson(*p->graph(id)) == before && p->graph(id)->layers[0].space.on, "3D: riletto");
    }
    std::printf("[demo] grafici: %d errori\n", bad);
    return bad == 0;
}

}  // namespace demo
