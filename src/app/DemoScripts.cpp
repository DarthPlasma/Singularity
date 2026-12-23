// Python scripts (--demo-scripts <dir>): run by the Python of this computer,
// then the project is checked, with pictures of the window.
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QPushButton>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <cmath>
#include <cstdio>

#include "app/Demo.h"
#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Script.h"
#include "app/WorksheetWindow.h"

namespace demo {

bool scripts(MainWindow& mw, const QString& dir) {
    QDir().mkpath(dir);
    const QDir out(dir);
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] script %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
    };
    auto settle = [] {
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
    };
    mw.resize(1440, 900);
    Project* p = mw.project();
    auto* mdi = mw.findChild<QMdiArea*>();

    mdi->closeAllSubWindows();
    settle();
    p->clear();
    const script::Python py = script::current();
    check(py.ok, "python trovato");
    if (!py.ok) return false;
    std::printf("  Python %s, %s (%s)\n", qPrintable(py.version), qPrintable(py.modules), qPrintable(py.path));

    // the script in a new window, run to its end
    auto wait = [&](ScriptWindow* w, int ms) {
        QElapsedTimer t;
        t.start();
        while (w->runner()->running() && t.elapsed() < ms) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(1);
        }
        settle();
        return !w->runner()->running();
    };
    auto run = [&](const QString& name, const QString& code) {
        ScriptWindow* w = mw.openScript(p->addScript(name, code)->id);
        w->run();
        wait(w, 30000);
        return w;
    };
    auto said = [](ScriptWindow* w) { return w->output()->toPlainText(); };
    auto sheet = [&](const QString& name) -> sing::Worksheet* {
        for (const auto& s : p->sheets)
            if (qs(s->name) == name) return s.get();
        return nullptr;
    };

    ScriptWindow* w = run("uno", R"P(import singularity as sg
s = sg.new_sheet("Prova", {"Tempo [h]": [0, 1, 2, 3], "Corrente [mA]": [2, 4.5, float("nan"), 8], "Nota": ["a", "è", "", "Ω"]})
assert s.name == "Prova" and len(s) == 4, len(s)
assert list(s["A"]) == [0, 1, 2, 3] and s["corrente"][1] == 4.5 and s["B"][2] != s["B"][2]
assert s["Nota"] == ["a", "è", "", "Ω"], s["Nota"]
assert s.unit("B") == "mA" and "Tempo" in s and "Z" not in s
s["Doppio [mA]"] = [2 * x for x in s["B"]]
s["Doppio"] = [1, 2, 3, 4]
s.formula("Carica", "A*B")
assert s.columns[4]["unit"] in ("mAh", "mA·h", "mA*h"), s.columns[4]
assert list(s["Carica"])[3] == 24, s["Carica"]
s.set("Corrente", [1, 1, 1, 1], comment="nuova")
assert list(s["Carica"])[3] == 3
assert [x.name for x in sg.sheets()] == ["Prova"], sg.sheets()
assert sg.sheet().name == "Prova"
sg.set_constant("area", 0.5, "cm^2")
assert sg.constants()["area"] == (0.5, "cm^2"), sg.constants()
print("fatto", "è Ω")
)P");
    check(said(w) == QString::fromUtf8("fatto è Ω\n"), "fogli e costanti");
    if (said(w).size() > 15) std::printf("%s\n", qPrintable(said(w)));
    const sing::Worksheet* s = sheet("Prova");
    check(s && s->columns.size() == 5 && s->columns[3].unit == "mA" && s->columns[3].value(3) == 4 && s->columns[1].comment == "nuova" && s->columns[4].formula == "A*B", "colonne scritte");
    check(s && p->undo(s->id) && s->columns[1].value(1) == 4.5, "annulla");

    // errors: which line, which words, and nothing of the module in between
    w = run("errore", "import singularity as sg\n\ndef leggi():\n    return sg.sheet('Che non c\\'è')\n\nprint('prima')\nleggi()\n");
    check(said(w).startsWith("prima\nTraceback:") && said(w).contains(QString::fromUtf8("«Che non c'è»")) && said(w).contains("errore.py") && !said(w).contains("singularity.py") && !said(w).contains("_script.py") &&
              w->editor()->textCursor().blockNumber() == 3,
          "errore con la riga");
    w = run("sintassi", "a = 1\nb = = 2\n");
    check(said(w).contains("SyntaxError") && !said(w).contains("Traceback") && w->editor()->textCursor().blockNumber() == 1, "errore di sintassi");
    w = run("uscita", "import sys, os\nprint('uno', end='')\nsys.stdout.flush()\nos.system('echo due')\nprint(input.__name__)\ntry:\n    input()\nexcept EOFError:\n    print('niente tastiera')\nsys.exit('basta')\n");
    check(said(w).contains("uno") && said(w).contains("due") && said(w).contains("niente tastiera") && said(w).contains("basta"), "uscita e programmi esterni");

    // many numbers, there and back
    QElapsedTimer t;
    t.start();
    w = run("molti", "import singularity as sg\nn = 100000\ns = sg.new_sheet('Molti', {'x': range(n), 'y': [i * 0.1 for i in range(n)]})\ny = s['y']\nassert len(y) == n and y[-1] == (n - 1) * 0.1\nprint('ok')\n");
    check(said(w) == "ok\n" && t.elapsed() < 15000, "centomila righe");
    std::printf("  100000 righe scritte e lette in %.1f s\n", t.elapsed() / 1000.0);

    // stopped by hand, and by closing its window
    ScriptWindow* loop = mw.openScript(p->addScript("ciclo", "while True:\n    print('ancora')\n")->id);
    loop->run();
    t.restart();
    while (t.elapsed() < 700) QApplication::processEvents(QEventLoop::AllEvents, 20);
    const bool was = loop->runner()->running() && loop->output()->toPlainText().contains("ancora");
    loop->stop();
    check(was && wait(loop, 3000), "interrotto");
    ScriptWindow* closed = mw.openScript(p->addScript("chiuso", "import singularity as sg, time\nwhile True:\n    sg.sheets()\n")->id);
    closed->run();
    t.restart();
    while (t.elapsed() < 300) QApplication::processEvents(QEventLoop::AllEvents, 20);
    mw.remove(7, closed->scriptId());
    settle();
    check(std::none_of(p->scripts.begin(), p->scripts.end(), [](const auto& x) { return x->name == "chiuso"; }), "chiuso mentre lavora");

    // two at once
    ScriptWindow* a = mw.openScript(p->addScript("a", "import singularity as sg\nfor i in range(50):\n    sg.sheets()\nprint('a')\n")->id);
    ScriptWindow* b = mw.openScript(p->addScript("b", "import singularity as sg\nfor i in range(50):\n    sg.sheets()\nprint('b')\n")->id);
    a->run();
    b->run();
    wait(a, 15000);
    wait(b, 15000);
    check(said(a) == "a\n" && said(b) == "b\n", "due insieme");

    // graphs, fit, files, tools by name
    const QString folder = out.absolutePath();
    QFile csv(out.filePath("dati.csv"));
    if (csv.open(QIODevice::WriteOnly)) csv.write("x;y\n1;2\n2;4\n3;6\n");
    csv.close();
    w = run("grafici", QString(R"P(import singularity as sg, os
os.chdir(r"%1")
s = sg.new_sheet("Retta", {"x [s]": [0, 1, 2, 3, 4], "y [V]": [1, 3.1, 4.9, 7, 9], "e [V]": [.1] * 5})
g = sg.plot(s, "y", style="points", yerr="e", name="Punti", title="Prova", xlim=(-1, 5), legend=False)
g.add(s, "e", color="#ff0000", right=True)
g.save("punti.png", dpi=100).save("punti.svg")
f = sg.fit(s, "y")
assert abs(f["pendenza"] - 1.99) < 1e-9 and f.r2 > .99 and f.errors["pendenza"] > 0, f
f = sg.fit(s, "y", "a*x+b", a=1, b=0)
assert abs(f["a"] - 1.99) < 1e-6, f
assert [x.name for x in sg.graphs()] == ["Punti"] and sg.graph("Punti").name == "Punti"
i = sg.import_file("dati.csv")
assert list(i["y"]) == [2, 4, 6]
i.save("copia.csv")
assert sg.call("immagine", nome="Punti")[:4] == b"\x89PNG"
r = sg.call("statistica", foglio=s, colonna="y")
assert abs(r["media"] - 5) < 1e-12
sg.note("Diario", "riga 1")
sg.log("Dal programma", "a < b")
assert len(sg.project()["fogli"]) == 4, sg.project()
try:
    sg.plot(s, "y", style="punti")
except ValueError as e:
    print("ok", f)
)P").arg(folder));
    check(said(w).startsWith("ok y = a*x+b\na = 1.99"), "grafici, fit, file");
    if (!said(w).startsWith("ok")) std::printf("%s\n", qPrintable(said(w)));
    check(QFileInfo(out.filePath("punti.png")).size() > 1000 && QFileInfo(out.filePath("copia.csv")).size() > 10 && p->graphs.size() == 1 && p->graphs[0]->layers[0].series.size() == 2 &&
              p->graphs[0]->layers[0].series[1].y2 && !p->graphs[0]->layers[0].x.autoRange,
          "grafico e immagini");
    if (py.modules.contains("numpy")) {
        w = run("numpy", "import numpy as np, singularity as sg\nx = np.linspace(0, 1, 5)\ns = sg.new_sheet('Np', {'x': x, 'y': x**2, 'k': np.arange(5)})\nassert isinstance(s['y'], np.ndarray)\ns['z'] = s['y'] * 2 + np.where(x > .9, np.nan, 0)\nassert np.isnan(s['z'][4]) and s['z'][2] == .5\nprint('ok')\n");
        check(said(w) == "ok\n", "numpy");
    }
    if (py.modules.contains("pandas")) {
        w = run("pandas", "import pandas as pd, singularity as sg\nd = pd.DataFrame({'t [s]': [1, 2], 'n': ['a', 'b'], 'g': pd.to_datetime(['2026-01-02', '2026-01-03'])})\ns = sg.new_sheet('Pd', d)\nassert list(s.to_pandas().columns) == ['t', 'n', 'g']\nprint(s['g'][0][:10])\n");
        check(said(w) == "2026-01-02\n", "pandas");
    }

    // one that comes with a file asks first
    p->scripts[0]->trusted = false;
    ScriptWindow* unknown = mw.openScript(p->scripts[0]->id);
    int asked = 0;
    QTimer::singleShot(200, &mw, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            ++asked;
            box->grab().save(out.filePath("chiede.png"));
            box->reject();
        }
    });
    unknown->run();
    check(asked == 1 && !unknown->runner()->running() && !p->scripts[0]->trusted, "chiede prima di eseguire");

    // saved and opened again
    const size_t many = p->scripts.size();
    const QString text = p->scripts[0]->text, path = out.filePath("script.sgp");
    QString err;
    check(mw.saveTo(path, &err) && mw.openFile(path) && p->scripts.size() == many && p->scripts[0]->text == text && !p->scripts[0]->trusted, "nel file del progetto");

    // the examples of the menu, in an empty project
    mdi->closeAllSubWindows();
    settle();
    p->clear();
    p->filePath = out.filePath("esempi.sgp");  // its folder is where the last one looks
    w = run("Esempio 1", script::example(1));
    check(p->sheets.size() == 1 && p->graphs.size() == 1 && p->graphs[0]->layers[0].series.size() == 2 && !said(w).contains("Traceback") && p->sheets[0]->columns.size() == 3 &&
              p->sheets[0]->columns[2].formulaError.empty() && std::abs(p->sheets[0]->columns[2].value(0) - 1.7) < 0.05,
          "esempio: fit e grafico");
    if (said(w).contains("Traceback") || !p->sheets[0]->columns.back().formulaError.empty()) std::printf("%s\n%s\n", qPrintable(said(w)), p->sheets[0]->columns.back().formulaError.c_str());
    const quint64 graph = p->graphs.empty() ? 0 : p->graphs[0]->id, first = w->scriptId();
    ScriptWindow* two = run("Esempio 2", script::example(2));
    check(p->sheets.size() == 2 && p->sheets[1]->rowCount() == 3 && said(two) == "3\n", "esempio: riassunto");
    if (said(two) != "3\n") std::printf("%s\n", qPrintable(said(two)));
    ScriptWindow* three = run("Esempio 3", script::example(3));
    check(p->sheets.size() == 4 && p->graphs.size() == 3 && !said(three).contains("Traceback"), "esempio: cartella");
    if (said(three).contains("Traceback")) std::printf("%s\n", qPrintable(said(three)));

    // the pictures
    auto place = [&](QWidget* inside, QRect r) {
        for (QMdiSubWindow* x : mdi->subWindowList())
            if (x->widget() == inside) {
                x->showNormal();
                x->setGeometry(r);
                x->raise();
                mdi->setActiveSubWindow(x);
            }
    };
    for (QMdiSubWindow* x : mdi->subWindowList()) x->hide();
    ScriptWindow* shown = mw.openScript(first);
    place(mw.openSheet(p->sheets[0]->id), {700, 0, 500, 300});
    place(mw.openGraph(graph), {700, 305, 500, 400});
    place(shown, {0, 0, 695, 705});
    mw.status(tx("Progetto"));  // no path in the picture of the manual
    settle();
    mw.grab().save(out.filePath("script.png"));
    shown->grab().save(out.filePath("finestra.png"));
    auto dialogs = [&](const QString& action, const QString& file, bool modal) {
        bool seen = false;
        QTimer::singleShot(modal ? 1500 : 0, &mw, [&] {
            if (QWidget* d = QApplication::activeModalWidget(); d && modal) {
                seen = true;
                d->grab().save(out.filePath(file));
                d->close();
            }
        });
        for (QAction* x : mw.findChildren<QAction*>())
            if (x->text() == action) {
                x->trigger();
                break;
            }
        settle();
        if (!modal)
            for (QDialog* d : mw.findChildren<QDialog*>())
                if (d->isVisible() && d->findChild<QTextBrowser*>()) {
                    seen = true;
                    d->grab().save(out.filePath(file));
                    d->close();
                }
        return seen;
    };
    check(dialogs(tx("Python da usare…"), "python.png", true), "scelta di python");
    check(dialogs(tx("Il modulo singularity"), "modulo.png", false), "guida del modulo");
    return bad == 0;
}

}  // namespace demo
