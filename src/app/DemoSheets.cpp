// Check of the work on whole sheets (--demo-sheets <dir>): filters, find and
// replace, two sheets joined, pivot tables.
#include <QPainter>
#include <QTextBrowser>
#include <QLabel>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QHeaderView>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <cmath>
#include <cstdio>
#include <random>

#include "app/Demo.h"
#include "app/Theme.h"
#include "app/FindBar.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PlotWidget.h"
#include "app/Settings.h"
#include "app/TableDialogs.h"
#include "app/Updates.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Filter;
using sing::Worksheet;

namespace demo {

bool sheets(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    const QDir out(dir);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] fogli %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    auto settle = [] {
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
    };
    mw.resize(1280, 800);
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    mdi->closeAllSubWindows();
    p->clear();
    settle();

    // three cells of two materials, cycled at two currents
    std::mt19937 random(3);
    std::normal_distribution<double> gauss(0, 1);
    auto words = [](Worksheet* w, const QString& name) -> Column& {
        Column& c = w->addColumn(ColumnRole::Label, ss(name));
        c.kind = ColumnKind::Text;
        return c;
    };
    auto numbers = [](Worksheet* w, ColumnRole role, const QString& name, const char* unit) -> Column& {
        Column& c = w->addColumn(role, ss(name), unit);
        c.unitAuto = false;
        return c;
    };
    Worksheet* w = p->addSheet(tx("Cicli"));
    const quint64 id = w->id;
    words(w, tx("Cella"));
    words(w, tx("Materiale"));
    numbers(w, ColumnRole::X, tx("Ciclo"), "");
    numbers(w, ColumnRole::None, tx("Corrente"), "mA");
    numbers(w, ColumnRole::Y, tx("Capacità"), "mAh");
    size_t row = 0;
    for (int cell = 0; cell < 6; ++cell)
        for (int cycle = 1; cycle <= 20; ++cycle, ++row) {
            const bool nmc = cell < 3;
            const double amps = cycle > 10 ? 6 : 3;
            w->columns[0].setText(row, "C" + std::to_string(cell + 1));
            w->columns[1].setText(row, nmc ? "NMC" : "LFP");
            w->columns[2].setValue(row, cycle);
            w->columns[3].setValue(row, amps);
            w->columns[4].setValue(row, std::round(((nmc ? 3.2 : 2.6) - 0.01 * cycle - (nmc ? 0.35 : 0.12) * (amps > 3) + 0.03 * gauss(random)) * 1e4) / 1e4);
        }
    w->recalc();
    emit p->sheetChanged(id);
    WorksheetWindow* s = mw.openSheet(id);
    s->parentWidget()->resize(760, 560);
    settle();
    auto W = [&]() -> Worksheet& { return *p->sheet(id); };
    auto* model = s->table()->model();
    const int first = WorksheetModel::kMeta;
    auto number = [&](int r) { return model->headerData(first + r, Qt::Vertical, Qt::DisplayRole).toInt(); };

    // ---- filters
    {
        FilterDialog d(W(), 1, &mw);
        d.setCondition(Filter::Equal, "nmc");
        d.accept();
        s->setFilter(1, d.filter());
    }
    {
        FilterDialog d(W(), 4, &mw);
        d.setCondition(Filter::Between, "2,7", "3");
        d.show();
        settle();
        d.grab().save(out.filePath("filtro.png"));
        d.accept();
        s->setFilter(4, d.filter());
    }
    settle();
    const auto seen = s->visibleRows();
    bool right = !seen.empty() && seen.size() < 60;
    for (size_t r : seen) right = right && W().columns[1].text[r] == "NMC" && W().columns[4].data[r] >= 2.7 && W().columns[4].data[r] <= 3;
    check(right && W().filteredRows() == 120 - seen.size(), "due filtri insieme");
    check(number(0) == static_cast<int>(seen[0]) + 1 && number(static_cast<int>(seen.size())) == 121 &&
              model->data(model->index(first + 3, 4), Qt::EditRole).toString().replace(',', '.').toDouble() == W().columns[4].data[seen[3]],
          "i numeri delle righe restano i loro");
    s->parentWidget()->grab().save(out.filePath("filtrato.png"));

    GraphSpec* g = p->addGraph("G");
    SeriesSpec series;
    series.sheet = id;
    series.xCol = W().columns[2].id;
    series.yCol = W().columns[4].id;
    series.style = SeriesStyle::Scatter;
    g->layers[0].series << series;
    GraphWindow* gw = mw.openGraph(g->id);
    settle();
    check(gw->plot()->pointsIn(0, QRectF(), false).size() == static_cast<int>(seen.size()) && gw->plot()->pointsIn(0, QRectF(), true).isEmpty(), "nel grafico solo le righe mostrate");
    QMdiSubWindow* sub = nullptr;
    for (auto* x : mdi->subWindowList())
        if (x->widget() == gw) sub = x;
    if (sub) sub->close();
    settle();

    const QString file = out.filePath("filtri.sgp");
    QString err;
    {
        Project other;
        check(p->save(file, &err) && other.load(file, &err) && other.sheet(id)->filteredRows() == W().filteredRows() && other.sheet(id)->columns[1].filter->texts == W().columns[1].filter->texts,
              "salvati con il progetto");
        QFile::remove(file);
    }

    // copy, clear, exclude and delete touch what is seen only
    s->table()->clearSelection();
    s->table()->setCurrentIndex(model->index(first, 4));
    s->table()->selectionModel()->select(QItemSelection(model->index(first, 4), model->index(first + static_cast<int>(seen.size()) - 1, 4)), QItemSelectionModel::ClearAndSelect);
    s->copy();
    check(QApplication::clipboard()->text().trimmed().split('\n').size() == static_cast<int>(seen.size()), "copia");
    const auto before = W().columns[4].data;
    s->maskSelection(true);
    check(W().columns[4].masked.size() == seen.size() && W().columns[4].isMasked(seen.back()), "escludi");
    p->undo(id);
    s->table()->selectionModel()->select(QItemSelection(model->index(first, 4), model->index(first + 1, 4)), QItemSelectionModel::ClearAndSelect);
    s->clearSelection();
    size_t emptied = 0;
    for (size_t r = 0; r < 120; ++r) emptied += std::isnan(W().columns[4].value(r));
    check(emptied == 2 && std::isnan(W().columns[4].data[seen[0]]) && std::isnan(W().columns[4].data[seen[1]]), "cancella");
    p->undo(id);
    settle();
    s->table()->selectionModel()->select(QItemSelection(model->index(first + 1, 0), model->index(first + 2, 0)), QItemSelectionModel::ClearAndSelect);
    s->deleteRows();
    check(W().rowCount() == 118 && s->visibleRows().size() == seen.size() - 2, "elimina righe");
    p->undo(id);
    check(W().columns[4].data == before, "annulla");
    s->copyFiltered();
    settle();
    const quint64 copy = p->sheets.back()->id;
    check(p->sheets.back()->rowCount() == seen.size() && !p->sheets.back()->hasFilter() && p->sheets.back()->columns[4].unit == "mAh", "copia in un foglio nuovo");
    s->clearFilters();
    check(!W().hasFilter() && s->visibleRows().size() == 120, "togli i filtri");
    p->undo(id);
    check(W().hasFilter() && p->redo(id) && !W().hasFilter(), "annulla e ripeti i filtri");
    p->removeSheet(copy);
    settle();

    // ---- find and replace
    s->find();
    FindBar* f = s->findBar();
    f->set("C2", "C20", true);
    check(f->next() && s->table()->currentIndex() == model->index(first + 20, 0) && f->next() && s->table()->currentIndex().row() == first + 21 && f->next(false) &&
              s->table()->currentIndex().row() == first + 20,
          "trova, avanti e indietro");
    settle();
    s->parentWidget()->grab().save(out.filePath("trova.png"));
    f->replaceOne();
    check(W().columns[0].text[20] == "C20" && W().columns[0].text[21] == "C2" && s->table()->currentIndex().row() == first + 21, "sostituisci una");
    check(f->replaceAll() == 19 && W().columns[0].text[39] == "C20" && p->undo(id) && W().columns[0].text[39] == "C2" && W().columns[0].text[20] == "C20" && p->undo(id), "sostituisci tutto, un passo solo");
    f->set("6", QString("7") + prefs::sheetDecimal() + "5", true);
    check(f->replaceAll() == 66 && W().columns[3].data[15] == 7.5 && W().columns[2].data[5] == 7.5 && p->undo(id) && W().columns[3].data[15] == 6, "numeri");
    f->set("mai", "", true);
    check(!f->next() && f->replaceAll() == 0, "non trovato");
    f->hide();

    // ---- pivot
    sing::Pivot how;
    how.rows = {1};
    how.column = 3;
    how.values = {4};
    how.stats = {sing::Stat::Mean, sing::Stat::Sd};
    quint64 pivot = 0;
    {
        PivotDialog d(p, id, &mw);
        d.set(how);
        d.show();
        settle();
        d.grab().save(out.filePath("pivot.png"));
        d.accept();
        pivot = d.result();
    }
    double sum = 0;
    for (size_t r = 0; r < 120; ++r)
        if (W().columns[1].text[r] == "LFP" && W().columns[3].data[r] == 6) sum += W().columns[4].data[r];
    const Worksheet* t = p->sheet(pivot);
    check(t && t->columns.size() == 5 && t->rowCount() == 2 && std::fabs(t->columns[3].data[0] - sum / 30) < 1e-12 && t->columns[3].comment == "6 mA" && t->columns[4].role == ColumnRole::YErr,
          "tabella pivot");
    if (auto* sw = mw.openSheet(pivot)) {
        sw->parentWidget()->resize(760, 300);
        settle();
        sw->parentWidget()->grab().save(out.filePath("pivot_foglio.png"));
    }

    // ---- join: the mass of each cell beside its cycles
    Worksheet* m = p->addSheet(tx("Masse"));
    const quint64 masses = m->id;
    words(m, tx("Cella"));
    numbers(m, ColumnRole::Y, tx("Massa"), "mg");
    for (size_t k = 0; k < 5; ++k) {
        m->columns[0].setText(k, "C" + std::to_string(k + 1));
        m->columns[1].setValue(k, 18 + 0.4 * static_cast<double>(k));
    }
    m->recalc();
    emit p->sheetChanged(masses);
    quint64 joined = 0;
    {
        JoinDialog d(p, id, &mw);
        d.choose(1, masses, 0);
        d.show();
        settle();
        d.grab().save(out.filePath("unisci.png"));
        d.accept();
        joined = d.result();
    }
    const Worksheet* j = p->sheet(joined);
    check(j && j->rowCount() == 100 && j->columns.size() == 6 && j->columns[5].data[99] == 19.6 && j->columns[5].data[0] == 18 && j->columns[5].unit == "mg", "unisci due fogli");
    if (auto* sw = mw.openSheet(joined)) {
        Column* c = nullptr;
        sw->edit([&](Worksheet& x) {
            c = &x.addColumn();
            c->formula = "E/F";
        });
        const Column& q = p->sheet(joined)->columns.back();
        check(q.formulaError.empty() && std::fabs(q.data[0] - p->sheet(joined)->columns[4].data[0] / 18) < 1e-12, "formula sul foglio unito");
        settle();
        sw->parentWidget()->grab().save(out.filePath("unito.png"));
    }
    // ---- the notice of a new version, from a server of our own
    {
        check(Updates::newer(R"({"tag_name":"v0.10.0"})", "0.9.1") == "0.10.0" && Updates::newer(R"({"tag_name":"v0.9.1"})", "0.9.1").isEmpty() && Updates::newer(R"({"tag_name":"v0.9.0"})", "0.9.1").isEmpty() &&
                  Updates::newer(R"({"tag_name":"v1.0.0-beta"})", "0.9.1").isEmpty() && Updates::newer("<html>", "0.9.1").isEmpty(),
              "versioni a confronto");
        QSettings keep;  // those of the user come back at the end
        const QVariant last = keep.value("updates/last"), skip = keep.value("updates/skip");
        QByteArray answer = R"({"tag_name":"v99.1.0"})";
        QTcpServer server;
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket* c = server.nextPendingConnection();
            QObject::connect(c, &QTcpSocket::readyRead, c, [c, &answer] {
                if (!c->readAll().contains("\r\n\r\n")) return;
                c->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(answer.size()) + "\r\n\r\n" + answer);
                c->disconnectFromHost();
            });
        });
        Updates u(&mw);
        u.setSource(QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
        auto wait = [&](bool box) {
            for (int k = 0; k < 100 && (!box || !u.box()); ++k) {
                QApplication::processEvents();
                QThread::msleep(box ? 20 : 3);
            }
        };
        auto press = [&](const QString& text) {
            for (auto* b : u.box()->buttons())
                if (b->text() == text) return b->click();
        };
        keep.remove("updates/skip");
        u.ask(false);
        wait(true);
        const bool told = u.box() && u.box()->text().contains("99.1.0");
        check(told, "una versione nuova si annuncia");
        if (told) {
            settle();
            u.box()->grab().save(out.filePath("versione.png"));
            press(tx("Salta questa"));
            wait(false);
            u.ask(false);
            wait(false);
            check(!u.box(), "saltata: non si ripete");
        }
        answer = R"({"tag_name":"v0.0.1"})";
        u.ask();
        wait(true);
        check(u.box() && u.box()->text().contains(SINGULARITY_VERSION) && u.box()->buttons().size() == 1, "gia' aggiornato");
        if (u.box()) u.box()->close();
        wait(false);
        server.close();
        u.ask(false);
        wait(false);
        check(!u.box(), "senza rete all'avvio non dice niente");
        auto back = [&keep](const char* k, const QVariant& v) {
            if (v.isValid()) keep.setValue(k, v);
            else keep.remove(k);
        };
        back("updates/last", last);
        back("updates/skip", skip);
    }

    // the theme changed with the windows open, and back
    {
        const theme::Mode was = theme::mode();
        theme::setMode(theme::Mode::Light, false);
        settle();
        WorksheetWindow* sheet = mw.openSheet(id);
        mw.log("Tema", "<span style='color:#b00'>rosso</span>");
        QLabel text("<span style='color:#a60'>avviso</span>");
        QPushButton white;
        white.setStyleSheet("background:#ffffff; color:black");
        theme::keepColours(&white);
        auto* list = mw.findChild<QTextBrowser*>("resultsLog");
        auto cell = [&] { return sheet->table()->model()->index(0, 0).data(Qt::BackgroundRole).value<QColor>(); };
        settle();
        const QColor light = cell();
        theme::setMode(theme::Mode::Dark, false);
        settle();
        check(theme::dark() && cell().lightness() < 100 && text.text().contains("#e0a546") && list->toHtml().contains("#ff7b72"), "tema scuro");
        check(white.styleSheet().contains("#ffffff") && theme::plain(text.text()).contains("#aa6600"), "tema scuro: i colori scelti restano");
        {
            const bool had = theme::darkGraphs();
            PlotWidget plot;
            plot.resize(300, 200);
            auto corner = [](const QImage& i) { return i.pixelColor(3, 3).lightness(); };
            auto paper = [&plot] {
                QImage i(300, 200, QImage::Format_ARGB32);
                QPainter q(&i);
                plot.render(q, QRectF(0, 0, 300, 200));
                return i;
            };
            theme::setDarkGraphs(false, false);
            const int white = corner(plot.grab().toImage());
            theme::setDarkGraphs(true, false);
            check(white == 255 && corner(plot.grab().toImage()) < 60 && corner(paper()) == 255, "grafici scuri solo sullo schermo");
            theme::setDarkGraphs(had, false);
        }
        theme::setMode(theme::Mode::Light, false);
        settle();
        check(!theme::dark() && cell() == light && text.text().contains("#aa6600") && list->toHtml().contains("#bb0000"),
              "tema chiaro di nuovo");
        theme::setMode(was, false);
        settle();
    }

    mdi->closeAllSubWindows();
    p->clear();
    p->setModified(false);
    settle();
    return bad == 0;
}

}  // namespace demo
