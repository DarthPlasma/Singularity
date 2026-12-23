// The report in PDF (--demo-report <dir> <examples>): from two example
// projects, checked and written, with pictures of its pages and window.
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QListWidget>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <cmath>
#include <cstdio>

#include "app/Demo.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PdfReportDialog.h"
#include "app/PlotWidget.h"
#include "app/Project.h"

namespace demo {

bool pdfReport(MainWindow& mw, const QString& dir, const QString& examples) {
    QDir().mkpath(dir);
    const QDir out(dir), from(examples);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] report %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    auto settle = [] {
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
    };
    const bool comma = pdf::plainNumber(1.5, 3) == "1,5";
    auto same = [comma](QString a, QString b) { return a == (comma ? b.replace('.', ',') : b); };
    check(same(pdf::plainNumber(-1.5e-6, 5), "−1.5·10⁻⁶") && pdf::plainNumber(1234, 5) == "1234" && same(pdf::plainNumber(0.123456, 3), "0.123") && pdf::plainNumber(NAN, 5).isEmpty() &&
              pdf::plainNumber(2.4e12, 1) == "2·10¹²",
          "numeri");
    check(same(pdf::withError(0.60044, 0.00027, 5), "0.60044 ± 0.00027") && same(pdf::withError(12.3456, 0.21, 5), "12.35 ± 0.21") && same(pdf::withError(1.234e-6, 5e-9, 5), "(1.2340 ± 0.0050)·10⁻⁶") &&
              pdf::withError(1234.5, 210, 5) == "1230 ± 210" && same(pdf::withError(2.5, NAN, 5), "2.5") && same(pdf::withError(0, 0.013, 5), "0.000 ± 0.013"),
          "valori con errore");

    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();
    mw.resize(1280, 800);
    if (!mw.openFile(from.filePath("impedenza-due-costanti-di-tempo.sgp"))) {
        check(false, "progetto di esempio");
        return false;
    }
    settle();
    auto item = [](const char* kind, quint64 id = 0, const QString& words = {}) {
        pdf::Item i;
        i.kind = kind;
        i.id = id;
        i.text = words;
        return i;
    };
    // a long sheet, wide too
    sing::Worksheet* w = p->addSheet(tx("Misure"));
    const quint64 longSheet = w->id;
    for (int c = 0; c < 14; ++c) {
        w->addColumn(c == 0 ? sing::ColumnRole::X : sing::ColumnRole::Y, c == 0 ? ss(tx("Tempo")) : ss(QString("c_%1 di H/d2/dO").arg(c)), c == 0 ? "s" : "mmol/L");
        for (size_t k = 0; k < 200; ++k) w->columns.back().setValue(k, c == 0 ? 0.5 * k : std::exp(-0.01 * k * c) * 1e-5 * c);
    }
    w->columns[1].setMasked(3, true);
    w->recalc();
    mw.log(tx("Analisi di Tafel"), "<table cellspacing=4><tr><td>E</td><td align=right>0.123 V</td></tr></table>");

    {
        PdfReportDialog d(mw);
        const bool suggested = d.spec().items.size() >= 2 && std::none_of(d.spec().items.begin(), d.spec().items.end(), [](const pdf::Item& i) { return i.kind == "sheet"; });
        check(suggested, "contenuto proposto, senza i fogli");
        d.show();
        settle();
        d.grab().save(out.filePath("report-finestra.png"));
        while (!d.spec().items.isEmpty()) d.removeCurrent();
        check(d.pages() == 1, "vuoto");
        d.add(item("heading", 0, "Metodo"));
        d.add(item("text", 0, QString("Lo spettro va da 100 kHz a 10 mHz, con 10 mV di ampiezza. ").repeated(6)));
        d.add(item("heading", 0, "Risultati"));
        for (const auto& a : p->analyses) {
            pdf::Item i = item("analysis", a->id);
            i.views = {0, 1};
            i.width = pdf::Item::Half;
            d.add(i);
        }
        const int two = d.pages();
        check(two == 1, "due figure affiancate, tabella e testo in una pagina");
        // a layout with a map in it, half as wide
        {
            sing::Worksheet* m = p->addSheet("Mappa");
            for (int c = 0; c < 3; ++c) m->addColumn(c == 0 ? sing::ColumnRole::X : c == 1 ? sing::ColumnRole::Y : sing::ColumnRole::Z, c == 0 ? "x" : c == 1 ? "y" : "z", "");
            for (size_t k = 0; k < 400; ++k) {
                const double x = double(k % 20), y = double(k / 20);
                m->columns[0].setValue(k, x), m->columns[1].setValue(k, y), m->columns[2].setValue(k, std::exp(-((x - 9) * (x - 9) + (y - 9) * (y - 9)) / 40));
            }
            m->recalc();
            GraphSpec* g = p->addGraph("Mappa");
            SeriesSpec line;
            line.sheet = m->id;
            line.xCol = m->columns[0].id;
            line.yCol = m->columns[1].id;
            line.zCol = m->columns[2].id;
            line.style = SeriesStyle::Map;
            g->layers[0].series.append(line);
            LayoutSpec* l = p->addLayout();
            for (quint64 id : {p->graphs[0]->id, g->id}) {
                LayoutItem x;
                x.graph = id;
                l->items.append(x);
            }
            d.add(item("layout", l->id));
            d.add(item("graph", g->id));
        }
        d.add(item("break"));
        const auto graph = p->graphs.empty() ? 0 : p->graphs[0]->id;
        if (graph) d.add(item("graph", graph));
        pdf::Item s = item("sheet", longSheet);
        s.rows = 60;
        d.add(s);
        pdf::Item log = item("log", 0, mw.records().back().html);
        log.caption = mw.records().back().title;
        d.add(log);
        const int many = d.pages();
        check(many == 5, "foglio lungo e largo su piu' pagine");
        d.select(static_cast<int>(d.spec().items.size()) - 2);
        settle();
        d.grab().save(out.filePath("report-foglio.png"));
        d.moveCurrent(-1);
        check(d.spec().items[d.spec().items.size() - 3].kind == "sheet", "spostato in su");
        d.moveCurrent(1);
        QString err;
        check(d.exportTo(out.filePath("report.pdf"), &err) && QFile(out.filePath("report.pdf")).size() > 20000, "scritto");
        check(!d.exportTo(out.filePath("non-c'e/report.pdf"), &err) && !err.isEmpty(), "cartella che non c'e'");
        pdf::Sources sources(mw);
        const pdf::Document doc(sources, d.spec());
        for (int k = 0; k < std::min(6, doc.pages()); ++k) {
            QImage img((doc.pageSize() * 1.25).toSize(), QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter q(&img);
            q.scale(1.25, 1.25);
            doc.paint(q, k);
            q.end();
            img.save(out.filePath(QString("report-pagina-%1.png").arg(k + 1)));
        }
        d.accept();
    }
    // kept with the project; what is deleted leaves the report
    check(p->isModified() && pdf::saved(*p).items.size() >= 7, "scelte nel progetto");
    const QJsonObject before = p->reportChoices;
    QString err;
    check(p->save(out.filePath("report.sgp"), &err) && mw.openFile(out.filePath("report.sgp")) && p->reportChoices == before && !p->isModified() && mw.records().isEmpty(), "salvato e riaperto");
    settle();
    {
        PdfReportDialog d(mw);
        d.accept();
        check(!p->isModified(), "guardarlo non cambia il progetto");
    }
    mw.remove(1, longSheet);
    {
        pdf::Sources sources(mw);
        const pdf::Document doc(sources, pdf::saved(*p));
        check(doc.missing() == 1 && doc.pages() >= 1, "foglio eliminato: saltato");
    }
    p->setModified(false);

    // many peaks: a row for each
    if (mw.openFile(from.filePath("gascromatografia.sgp"))) {
        settle();
        pdf::Spec s;
        s.title = "Miscela di gas";
        for (const auto& a : p->analyses) s.items.append(item("analysis", a->id));
        s.landscape = true;
        s.paper = "Letter";
        pdf::Sources sources(mw);
        const pdf::Document doc(sources, s);
        check(!s.items.isEmpty() && doc.pageSize().width() > doc.pageSize().height() && doc.write(out.filePath("picchi.pdf"), &err), "picchi, pagina orizzontale");
        QImage img(doc.pageSize().toSize(), QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter q(&img);
        doc.paint(q, doc.pages() - 1);
        q.end();
        img.save(out.filePath("report-picchi.png"));
    } else {
        check(false, "secondo esempio");
    }
    mdi->closeAllSubWindows();
    p->clear();
    p->setModified(false);
    settle();
    return bad == 0;
}

}  // namespace demo
