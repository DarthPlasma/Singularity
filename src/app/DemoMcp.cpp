// Check of the MCP server (--demo-mcp <dir>): a real client talks to the real
// bridge process, which talks to this window through a socket of its own.
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMdiArea>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <cmath>
#include <cstdio>

#include "app/Demo.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/Mcp.h"

namespace demo {
namespace {

struct Client {
    QProcess p;
    QByteArray buffer;
    int id = 0;

    Client() {
        p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        p.start(QCoreApplication::applicationFilePath(), {"--mcp"});
        p.waitForStarted(5000);
    }
    ~Client() {
        p.closeWriteChannel();
        p.waitForFinished(5000);
    }
    void write(const QJsonObject& o) { p.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n"); }
    int post(const QString& method, const QJsonObject& params) {
        write({{"jsonrpc", "2.0"}, {"id", ++id}, {"method", method}, {"params", params}});
        return id;
    }
    // The next answer; meanwhile the window lives, and `during` is called.
    QJsonObject read(const std::function<void()>& during = {}, int ms = 20000) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            buffer += p.readAllStandardOutput();
            if (const auto end = buffer.indexOf('\n'); end >= 0) {
                const QJsonObject o = QJsonDocument::fromJson(buffer.left(end)).object();
                buffer.remove(0, end + 1);
                return o;
            }
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            if (during) during();
        }
        return {};
    }
    struct Got {
        bool ok = false;
        QString text;
        QJsonObject json;
        QImage image;
    };
    static Got got(const QJsonObject& o) {
        Got g;
        const QJsonObject r = o["result"].toObject();
        g.ok = !r.isEmpty() && !r["isError"].toBool();
        for (const auto& v : r["content"].toArray()) {
            const QJsonObject c = v.toObject();
            if (c["type"].toString() == "image") g.image.loadFromData(QByteArray::fromBase64(c["data"].toString().toLatin1()));
            else g.text += c["text"].toString();
        }
        g.json = QJsonDocument::fromJson(g.text.toUtf8()).object();
        return g;
    }
    Got call(const QString& tool, const QJsonObject& args = {}, const std::function<void()>& during = {}) {
        post("tools/call", {{"name", tool}, {"arguments", args}});
        return got(read(during));
    }
};

double found(const QJsonArray& all, const QString& name) {
    for (const auto& v : all)
        if (v.toObject()["nome"].toString() == name) return v.toObject()["valore"].toDouble(NAN);
    return NAN;
}

}  // namespace

bool mcp(MainWindow& mw, const QString& dir) {
    const QDir out(dir + "/mcp");  // its own: what is there is thrown away
    QDir().mkpath(out.path());
    for (const QString& f : out.entryList(QDir::Files | QDir::Hidden)) QFile::remove(out.filePath(f));
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        std::printf("[demo] mcp %s: %s\n", what, ok ? "ok" : "ERRORE");
        std::fflush(stdout);
        bad += !ok;
        return ok;
    };
    qputenv("SINGULARITY_MCP_SOCKET", "singularity-prova-" + QByteArray::number(QCoreApplication::applicationPid()));
    mw.resize(1440, 900);
    Project* p = mw.project();
    if (auto* mdi = mw.findChild<QMdiArea*>()) mdi->closeAllSubWindows();
    p->clear();
    mcp::Server* server = mw.mcp();
    using Level = mcp::Server::Level;

    Client c;
    // ---- the protocol, with the server still off
    c.post("initialize", {{"protocolVersion", "2025-06-18"}, {"clientInfo", QJsonObject{{"name", "claude-code"}}}});
    const QJsonObject hello = c.read()["result"].toObject();
    check(hello["protocolVersion"].toString() == "2025-06-18" && hello["serverInfo"].toObject()["name"].toString() == "singularity", "inizio");
    c.write({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
    c.post("tools/list", {});
    const QJsonArray list = c.read()["result"].toObject()["tools"].toArray();
    bool schemas = list.size() == mcp::tools().size();
    for (const auto& v : list) {
        const QJsonObject o = v.toObject();
        schemas = schemas && o["inputSchema"].toObject().contains("properties") && mcp::title(o["name"].toString()) != o["name"].toString();
    }
    check(schemas, "elenco degli strumenti");
    c.post("boh", {});
    check(c.read()["error"].toObject()["code"].toInt() == -32601, "metodo sconosciuto");
    auto g = c.call("progetto");
    check(!g.ok && g.text.contains("menù MCP"), "server spento");
    QString err;
    check(server->start(&err) && server->running(), "acceso");

    // ---- the consents
    auto dialog = [&] { return server->asking(); };
    auto press = [&](const QString& text) {
        return [&, text] {
            if (!dialog() || !dialog()->isVisible()) return;
            for (QPushButton* b : dialog()->findChildren<QPushButton*>())
                if (b->text() == text) return b->click();
        };
    };
    const QJsonObject sheet{{"nome", "Scarica"},
                            {"colonne", QJsonArray{QJsonObject{{"nome", "Tempo"}, {"unita", "h"}, {"valori", QJsonArray{0, 1, 2, 3, "4", QJsonValue()}}},
                                                   QJsonObject{{"nome", "Corrente"}, {"unita", "mA"}, {"valori", QJsonArray{2, 4, 6, 8, 10}}},
                                                   QJsonObject{{"nome", "Carica"}, {"formula", "A*B"}}, QJsonObject{{"nome", "Nota"}, {"valori", QJsonArray{"a", "b"}}}}}};
    server->setLevel(Level::Step);
    check(c.call("progetto").ok, "leggere non chiede");
    g = c.call("crea_foglio", sheet, press(tx("Rifiuta")));
    check(!g.ok && g.text.contains("rifiutato") && p->sheets.empty(), "rifiutato: niente cambia");
    bool shot = false;
    g = c.call("crea_foglio", sheet, [&] {
        if (dialog() && dialog()->isVisible() && !shot) shot = dialog()->grab().save(out.filePath("consenso.png"));
        press(tx("Approva"))();
    });
    check(g.ok && shot && p->sheets.size() == 1, "approvato");
    const QJsonArray cols = g.json["colonne"].toArray();
    check(cols.size() == 4 && cols[2].toObject()["unita"].toString() == "mAh" && cols[3].toObject()["testo"].toBool(), "foglio con unita' calcolate");
    server->setLevel(Level::Disk);
    g = c.call("costante", {{"nome", "Q0"}, {"valore", 2.5}, {"unita", "mA*h"}});
    check(g.ok && p->constants().size() >= 1, "modifica senza chiedere");
    check(!c.call("costante", {{"nome", "Q0"}, {"valore", 3}}).ok, "costante gia' presente");
    const QString sgp = out.filePath("prova.sgp");
    g = c.call("salva_progetto", {{"percorso", sgp}}, press(tx("Rifiuta")));
    check(!g.ok && !QFile::exists(sgp), "disco: chiede, rifiutato");
    g = c.call("salva_progetto", {{"percorso", sgp}}, press(tx("Approva")));
    check(g.ok && QFile::exists(sgp) && !p->isModified() && server->level() == Level::Disk, "disco: approvato");
    server->setLevel(Level::Step);
    g = c.call("scrivi_nota", {{"nota", "Appunti"}, {"testo", "uno"}}, press(tx("Approva anche le prossime modifiche")));
    check(g.ok && server->level() == Level::Disk, "approva le prossime: non i file");
    // withdrawn by the client: the question goes away and nothing is done
    server->setLevel(Level::Step);
    const int cancelled = c.post("tools/call", {{"name", "scrivi_nota"}, {"arguments", QJsonObject{{"nota", "Mai"}, {"testo", "x"}}}});
    QElapsedTimer t;
    t.start();
    while (!dialog() && t.elapsed() < 5000) QApplication::processEvents(QEventLoop::AllEvents, 10);
    const bool asked = dialog();
    c.write({{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", QJsonObject{{"requestId", cancelled}}}});
    while (dialog() && t.elapsed() < 8000) QApplication::processEvents(QEventLoop::AllEvents, 10);
    check(asked && !dialog() && p->notes.size() == 1, "richiesta ritirata");
    server->setLevel(Level::All);
    // a box of the program is open: it waits for it
    auto* box = new QMessageBox(&mw);
    box->setModal(true);
    box->show();
    t.restart();
    g = c.call("progetto", {}, [&] {
        if (box && t.elapsed() > 600) {
            delete box;
            box = nullptr;
        }
    });
    check(g.ok && t.elapsed() >= 600, "aspetta la finestra di dialogo");

    // ---- sheets
    g = c.call("leggi_foglio", {{"foglio", "Scarica"}, {"colonne", QJsonArray{"Carica", "A"}}, {"da_riga", 2}, {"a_riga", 6}});
    const QJsonArray read = g.json["colonne"].toArray();
    check(read.size() == 2 && read[0].toObject()["valori"].toArray()[1].toDouble() == 12 && read[1].toObject()["valori"].toArray()[2].toDouble() == 3, "lettura");
    check(c.call("modifica_colonna", {{"foglio", "Scarica"}, {"colonna", "B"}, {"valori", QJsonArray{40}}, {"da_riga", 2}}).ok && p->sheets[0]->columns[1].data[1] == 40 &&
              p->sheets[0]->columns[1].data[2] == 6 && p->sheets[0]->columns[2].data[1] == 40,
          "valori e ricalcolo");
    check(c.call("annulla", {{"nome", "Scarica"}}).ok && p->sheets[0]->columns[1].data[1] == 4, "annulla");
    check(!c.call("modifica_colonna", {{"foglio", "Scarica"}, {"colonna", "C"}, {"valori", QJsonArray{1}}}).ok, "valori su una formula: no");
    g = c.call("aggiungi_colonne", {{"foglio", "Scarica"}, {"colonne", QJsonArray{QJsonObject{{"nome", "Resto"}, {"formula", "C/$Q0"}}, QJsonObject{{"formula", "Z9+1"}}}}});
    check(g.ok && g.text.contains("errore_formula"), "errore di formula detto");
    check(c.call("elimina_colonne", {{"foglio", "Scarica"}, {"colonne", QJsonArray{"F", "D"}}}).ok && p->sheets[0]->columns.size() == 4, "colonne eliminate");
    g = c.call("statistica", {{"foglio", "Scarica"}, {"colonna", "Corrente"}});
    check(g.json["n"].toInt() == 5 && g.json["media"].toDouble() == 6, "statistica");
    g = c.call("fit", {{"foglio", "Scarica"}, {"y", "Corrente"}, {"modello", "lineare"}});
    check(std::abs(found(g.json["parametri"].toArray(), "pendenza") - 2) < 1e-9 && g.json["punti"].toInt() == 5, "fit lineare");
    g = c.call("fit", {{"foglio", "Scarica"}, {"y", "C"}, {"modello", "a*x^2+b*x"}, {"iniziali", QJsonObject{{"a", 1}, {"b", 1}}}});
    check(std::abs(found(g.json["parametri"].toArray(), "a") - 2) < 1e-4, "fit con formula");
    check(!c.call("fit", {{"foglio", "Scarica"}, {"y", "C"}, {"modello", "a*x"}}).ok, "fit senza valori iniziali: detto");
    for (const char* k : {"funzioni", "costanti", "fit", "circuiti"})
        if (c.call("riferimento", {{"argomento", k}}).text.size() < 100) check(false, k);

    // ---- whole sheets
    c.call("crea_foglio", {{"nome", "Prove"}, {"colonne", QJsonArray{QJsonObject{{"nome", "Cella"}, {"valori", QJsonArray{"A", "B", "A", "B"}}},
                                                                     QJsonObject{{"nome", "Q"}, {"unita", "mAh"}, {"valori", QJsonArray{1, 2, 3, 40}}}}}});
    g = c.call("filtra_foglio", {{"foglio", "Prove"}, {"colonna", "Q"}, {"condizione", "<"}, {"valori", QJsonArray{10}}});
    check(g.ok && g.json["righe_filtrate"].toInt() == 1 && c.call("statistica", {{"foglio", "Prove"}, {"colonna", "Q"}}).json["n"].toInt() == 3, "filtro");
    check(!c.call("filtra_foglio", {{"foglio", "Prove"}, {"colonna", "Q"}, {"condizione", "contiene"}, {"valori", QJsonArray{"x"}}}).ok &&
              !c.call("filtra_foglio", {{"foglio", "Prove"}, {"colonna", "Q"}, {"condizione", "tra"}, {"valori", QJsonArray{1}}}).ok,
          "filtro sbagliato: detto");
    g = c.call("trova_sostituisci", {{"foglio", "Prove"}, {"cerca", "B"}, {"sostituisci", "C"}, {"cella_intera", true}});
    check(g.json["celle_sostituite"].toInt() == 1 && p->sheets.back()->columns[0].text[3] == "B", "sostituzione, non nelle righe filtrate");
    c.call("filtra_foglio", {{"foglio", "Prove"}});
    check(!p->sheets.back()->hasFilter(), "filtri tolti");
    g = c.call("tabella_pivot", {{"foglio", "Prove"}, {"righe", QJsonArray{"Cella"}}, {"valori", QJsonArray{"Q"}}, {"calcoli", QJsonArray{"media", "n"}}});
    check(g.ok && g.json["righe"].toInt() == 3 && p->sheets.back()->columns[1].data[0] == 2, "tabella pivot");
    const QString pivot = g.json["foglio"].toString();
    g = c.call("unisci_fogli", {{"primo", "Prove"}, {"colonna_primo", "Cella"}, {"secondo", pivot}, {"colonna_secondo", "Cella"}});
    check(g.ok && g.json["righe"].toInt() == 4 && g.json["colonne"].toArray().size() == 4, "fogli uniti");
    for (const QString& n : {g.json["foglio"].toString(), pivot, QString("Prove")}) c.call("elimina", {{"nome", n}});

    // ---- graphs
    g = c.call("crea_grafico", {{"nome", "Corrente"},
                                {"serie", QJsonArray{QJsonObject{{"foglio", "Scarica"}, {"y", "B"}, {"stile", "linea_simboli"}, {"colore", "#d62728"}, {"simbolo", "cerchio_vuoto"}},
                                                     QJsonObject{{"foglio", "Scarica"}, {"y", "C"}, {"asse_destro", true}}}},
                                {"x", QJsonObject{{"min", 0}, {"max", 5}}},
                                {"griglia", true}});
    check(g.ok && p->graphs.size() == 1 && p->graphs[0]->layers[0].series[0].color == QColor(214, 39, 40) && p->graphs[0]->layers[0].series[1].color != QColor(214, 39, 40), "grafico");
    g = c.call("immagine", {{"nome", "Corrente"}});
    check(g.ok && g.image.width() > 500 && g.image.save(out.filePath("grafico.png")), "immagine");
    g = c.call("modifica_grafico", {{"grafico", "Corrente"}, {"togli_serie", QJsonArray{2}}, {"titolo", "Prova"}, {"dimensione", "singola"}});
    check(g.ok && p->graphs[0]->layers[0].series.size() == 1 && p->graphs[0]->sizeMode == GraphSize::SingleColumn, "grafico cambiato");
    check(c.call("annulla", {{"nome", "Corrente"}}).ok && p->graphs[0]->layers[0].series.size() == 2, "grafico annullato");
    check(!c.call("modifica_grafico", {{"grafico", "Corrente"}, {"x", QJsonObject{{"min", 5}, {"max", 1}}}}).ok, "intervallo sbagliato");
    // what goes on a graph besides the curves, given back as it was written
    {
        const QJsonObject note{{"testo", "qui"}, {"x", 1}, {"y", 2}, {"freccia", "punta"}, {"x_punta", 2}, {"y_punta", 3}};
        g = c.call("modifica_grafico", {{"grafico", "Corrente"}, {"testi", QJsonArray{note}}, {"ingrandimenti", QJsonArray{QJsonObject{{"x", QJsonArray{1, 2}}, {"y", QJsonArray{0, 1}}, {"larghezza", 0.3}}}},
                                        {"x", QJsonObject{{"interruzione", QJsonArray{2, 3}}}}, {"serie", QJsonArray{QJsonObject{{"indice", 1}, {"errore_x", "C"}, {"z", "C"}}}}, {"scala_colori", QJsonObject{{"colori", "inferno"}, {"curve_di_livello", 5}}}});
        const LayerSpec L = p->graphs[0]->layers[0];
        check(g.ok && L.annotations.size() == 1 && L.annotations[0].tip == QPointF(2, 3) && L.insets.size() == 1 && L.insets[0].place.width() == 0.3 && L.x.breakTo == 3 && L.series[0].errXCol && L.series[0].zCol && L.scale.map == 1, "testi, riquadri, interruzione e colori");
        const QJsonObject back = g.json["riquadri"].toArray()[0].toObject();
        check(back["testi"].toArray()[0].toObject()["testo"] == "qui" && back["ingrandimenti"].toArray().size() == 1 && back["scala_colori"].toObject()["colori"] == "inferno" && back["x"].toObject()["interruzione"].toArray().size() == 2, "descritti");
        check(!c.call("modifica_grafico", {{"grafico", "Corrente"}, {"testi", QJsonArray{QJsonObject{{"x", 1}, {"y", 2}}}}}).ok && !c.call("modifica_grafico", {{"grafico", "Corrente"}, {"scala_colori", QJsonObject{{"colori", "rosa"}}}}).ok && p->graphs[0]->layers[0].annotations.size() == 1, "testo vuoto e colori sconosciuti: no");
        g = c.call("crea_grafico", {{"nome", "Mappa"}, {"serie", QJsonArray{QJsonObject{{"foglio", "Scarica"}, {"colonne_z", QJsonArray{"B", "C"}}, {"valori_y", QJsonArray{1, 2}}}}}});
        check(g.ok && p->graphs.size() == 2 && p->graphs[1]->layers[0].series[0].style == SeriesStyle::Map && c.call("immagine", {{"nome", "Mappa"}}).ok, "mappa da una tabella");
        check(!c.call("crea_grafico", {{"nome", "Mappa 2"}, {"serie", QJsonArray{QJsonObject{{"foglio", "Scarica"}, {"y", "B"}, {"stile", "mappa"}}}}}).ok && p->graphs.size() == 2, "mappa senza z: no");
        const QJsonObject table{{"foglio", "Scarica"}, {"colonne_z", QJsonArray{"B", "C"}}, {"valori_y", QJsonArray{1, 2}}, {"stile", "linea"}};
        g = c.call("crea_grafico", {{"nome", "Spazio"}, {"serie", QJsonArray{table}}, {"grafico_3d", QJsonObject{{"rotazione", 20}, {"curve_separate", true}}}, {"z", QJsonObject{{"titolo", "Altezza"}}}});
        const LayerSpec S = p->graphs.back()->layers[0];
        check(g.ok && S.space.on && S.space.azimuth == 20 && S.space.perY && S.series[0].style == SeriesStyle::Line && S.y2.title == "Altezza" && c.call("immagine", {{"nome", "Spazio"}}).ok, "grafico 3D");
        const QJsonObject solid = g.json["riquadri"].toArray()[0].toObject();
        check(solid["grafico_3d"].toObject()["rotazione"] == 20 && solid["z"].toObject()["titolo"] == "Altezza", "3D descritto");
        check(!c.call("crea_grafico", {{"nome", "Piatto"}, {"serie", QJsonArray{table}}}).ok && !c.call("modifica_grafico", {{"grafico", "Corrente"}, {"grafico_3d", QJsonObject{}}, {"serie", QJsonArray{QJsonObject{{"foglio", "Scarica"}, {"y", "B"}}}}}).ok, "3D senza z: no");
    }
    for (const char* k : {"g.png", "g.svg", "g.pdf"})
        check(c.call("esporta_grafico", {{"nome", "Corrente"}, {"percorso", out.filePath(k)}}).ok && QFile(out.filePath(k)).size() > 1000, k);
    check(!c.call("esporta_grafico", {{"nome", "Corrente"}, {"percorso", "g.png"}}).ok, "percorso relativo: no");
    check(!c.call("esporta_grafico", {{"nome", "Corrente"}, {"percorso", out.filePath("g.sh")}}).ok, "altra estensione: no");
    check(c.call("esporta_foglio", {{"foglio", "Scarica"}, {"percorso", out.filePath("scarica.csv")}}).ok, "foglio esportato");
    check(c.call("report_pdf", {{"percorso", out.filePath("mcp.pdf")}, {"titolo", "Prova"}, {"contenuto", QJsonArray{QJsonObject{{"titolo", "Dati"}}, QJsonObject{{"nome", "Scarica"}, {"righe", 5}}, QJsonObject{{"testo", "Fine."}}}}}).ok &&
              QFile::exists(out.filePath("mcp.pdf")) && !c.call("report_pdf", {{"percorso", out.filePath("mcp.txt")}}).ok && !c.call("report_pdf", {{"percorso", out.filePath("x.pdf")}, {"contenuto", QJsonArray{QJsonObject{{"nome", "Manca"}}}}}).ok,
          "report in PDF");
    g = c.call("importa_dati", {{"percorso", out.filePath("scarica.csv")}});
    check(g.ok && g.json["righe"].toInt() == 5 && p->sheets.size() == 2, "foglio importato");
    check(!c.call("importa_dati", {{"percorso", out.filePath("manca.csv")}}).ok, "file che non c'e'");

    // ---- analyses, on made-up data whose answer is known
    QJsonArray f, re, im, e, i;
    for (int k = 0; k <= 40; ++k) {  // 10 Ω + (100 Ω || 10 µF)
        const double hz = std::pow(10, 5 - k * 0.15), w = 2 * 3.14159265358979 * hz * 100 * 10e-6;
        f.append(hz);
        re.append(10 + 100 / (1 + w * w));
        im.append(-100 * w / (1 + w * w));
    }
    auto column = [](const char* n, const char* u, const QJsonArray& v) { return QJsonObject{{"nome", n}, {"unita", u}, {"valori", v}}; };
    for (const char* n : {"Cella 1", "Cella 2"})
        c.call("crea_foglio", {{"nome", n}, {"colonne", QJsonArray{column("f", "Hz", f), column("Zre", "Ω", re), column("Zim", "Ω", im)}}});
    g = c.call("analisi_impedenza", {{"foglio", "Cella 1"}, {"frequenza", "f"}, {"z_reale", "Zre"}, {"z_immaginaria", "Zim"}, {"circuito", "R0-p(R1,C1)"}});
    const QString eis = g.json["analisi"].toString();
    check(g.ok && std::abs(found(g.json["risultati"].toArray(), "R1") - 100) < 0.1 && std::abs(found(g.json["risultati"].toArray(), "C1") - 1e-5) < 1e-8, "impedenza");
    const size_t analyses = p->analyses.size();
    check(!c.call("analisi_impedenza", {{"foglio", "Cella 1"}, {"frequenza", "f"}, {"z_reale", "Zre"}, {"z_immaginaria", "Zim"}, {"circuito", "R0-p(R1"}}).ok && p->analyses.size() == analyses,
          "circuito sbagliato: niente resta");
    g = c.call("immagine", {{"nome", eis}});
    check(g.image.width() > 500 && g.image.width() <= 1400 && g.image.save(out.filePath("impedenza.png")), "immagine dell'analisi");
    g = c.call("ripeti_analisi", {{"analisi", eis}, {"fogli", QJsonArray{"Cella 2"}}});
    check(g.ok && g.json["analisi"].toInt() == 1 && g.json["tabella"].toObject()["righe"].toInt() == 2, "ripetuta e riassunta");
    g = c.call("grafico_impedenza", {{"tipo", "nyquist"}, {"circuito", "R0-p(R1,C1)"}});
    check(g.ok, "nyquist sovrapposti");
    for (int k = 0; k <= 200; ++k) {
        const double v = k * 0.005;
        e.append(v);
        i.append(1 + 2 * v + 10 * std::exp(-std::pow((v - 0.5) / 0.05, 2)));
    }
    c.call("crea_foglio", {{"nome", "CV"}, {"colonne", QJsonArray{column("E", "V", e), column("I", "mA", i)}}});
    g = c.call("analisi_voltammetria", {{"foglio", "CV"}, {"potenziale", "E"}, {"corrente", "I"}, {"velocita", 50}, {"punti_base", QJsonArray{0.2, 0.8}}});
    // area 10 mA · 0.05 V · √π over 0.05 V/s
    check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Carica")) - 0.0177245) < 2e-5, "voltammetria");
    g = c.call("analisi_cromatografia", {{"foglio", "CV"}, {"tempo", "E"}, {"segnale", "I"}, {"picchi", QJsonArray{QJsonObject{{"base", QJsonArray{0.2, 0.8}}}}}});
    check(g.ok && !g.json["risultati"].toArray().isEmpty(), "cromatografia");
    g = c.call("analisi_picchi", {{"foglio", "CV"}, {"x", "E"}, {"y", "I"}, {"tecnica", "generica"}, {"linea_di_base", "retta"}, {"forma", "gaussiana"}});
    check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Altezza") + " 1") - 10) < 1e-3 && std::abs(found(g.json["risultati"].toArray(), "FWHM 1") - 0.0832555) < 1e-4, "picchi");
    check(!c.call("analisi_picchi", {{"foglio", "CV"}, {"x", "E"}, {"y", "I"}, {"tecnica", "generica"}, {"forma", "quadrata"}}).ok, "picchi: forma sconosciuta");
    check(c.call("tabella_riassuntiva", {{"analisi", QJsonArray{eis}}}).ok, "tabella riassuntiva");

    QStringList kept;
    for (const auto& s : p->sheets) kept << qs(s->name);
    const size_t graphs = p->graphs.size();
    // ---- batteries and electrochemistry on columns
    {
        QJsonArray t, i, v, x, y;
        for (int k = 0; k < 40; ++k) {  // two cycles at 1 mA: 1 h up, 0.9 h down
            const int half = k / 10 % 2;
            const double at = k % 10 / 9.0;
            t.append((k / 20) * 2.0 + (half ? 1.02 + 0.9 * at : at));
            i.append(half ? -1 : 1);
            v.append(half ? 3.9 - 0.5 * at : 3.5 + 0.5 * at);
        }
        c.call("crea_foglio", {{"nome", "Pila"}, {"colonne", QJsonArray{column("t", "h", t), column("I", "mA", i), column("E", "V", v)}}});
        g = c.call("batteria", {{"foglio", "Pila"}, {"tempo", "t"}, {"corrente", "I"}, {"potenziale", "E"}, {"massa_mg", 10}, {"cicli", "1"}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), QString(tx("Capacità in scarica, ciclo %1")).arg(1)) - 90) < 1 && g.json["fogli"].toArray().size() == 3, "batteria");
        for (int k = 0; k < 20; ++k) x.append(0.2 + 0.03 * k), y.append(1 + k);
        c.call("crea_foglio", {{"nome", "Pol"}, {"colonne", QJsonArray{column("E", "V", x), column("I", "mA", y)}}});
        g = c.call("correggi_ir", {{"foglio", "Pol"}, {"corrente", "I"}, {"resistenza", 10}, {"percentuale", 100}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Correzione massima")) - 200) < 1e-6, "caduta ohmica");
        // C = 1/√(E + 0.5) µF/cm²
        QJsonArray cap;
        for (const auto& e : x) cap.append(1 / std::sqrt(e.toDouble() + 0.5));
        c.call("crea_foglio", {{"nome", "MS"}, {"colonne", QJsonArray{column("E", "V", x), column("C", "µF/cm^2", cap)}}});
        g = c.call("mott_schottky", {{"foglio", "MS"}, {"potenziale", "E"}, {"colonna", "C"}, {"epsilon", 10}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Potenziale di banda piatta")) + 0.5257) < 1e-3, "Mott-Schottky");
        for (int rate : {10, 20, 40}) {
            QJsonArray e, d, j, z;
            const double limit = 0.4 * std::sqrt(rate);
            for (int k = 0; k <= 40; ++k) {
                const bool up = k <= 20;
                e.append(up ? 0.01 * k : 0.4 - 0.01 * k);
                d.append((up ? 1 : -1) * 0.002 * rate + 0.1);
                const double b = (e.last().toDouble() - (up ? 0.12 : 0.08)) / 0.02;
                z.append((up ? 1 : -1) * limit * std::exp(-b * b));
                j.append(-1 / (1 / (0.2 + 0.05 * k) + 1 / (limit * 3)));
            }
            const QString name = QString("V%1").arg(rate);
            c.call("crea_foglio", {{"nome", name}, {"colonne", QJsonArray{column("E", "V", e), column("Doppio", "mA", d), column("Picco", "mA", z)}}});
            QJsonArray ramp;
            for (int k = 0; k <= 40; ++k) ramp.append(0.9 - 0.01 * k);
            c.call("crea_foglio", {{"nome", "R" + name}, {"colonne", QJsonArray{column("E", "V", ramp), column("j", "mA/cm^2", j)}}});
        }
        auto of = [](const QString& start, const char* y) {
            QJsonArray a;
            for (int rate : {10, 20, 40}) a.append(QJsonObject{{"foglio", start + QString::number(rate)}, {"y", y}, {"valore", rate * (start == "RV" ? 40 : 1)}});
            return a;
        };
        g = c.call("doppio_strato", {{"curve", of("V", "Doppio")}, {"potenziale_V", 0.1}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), "ECSA") - 50) < 0.1, "doppio strato");
        g = c.call("randles_sevcik", {{"curve", of("V", "Picco")}, {"concentrazione_mM", 1}, {"area_cm2", 1}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Esponente di v, anodico")) - 0.5) < 0.01, "Randles-Sevcik");
        g = c.call("koutecky_levich", {{"curve", of("RV", "j")}, {"potenziali", QJsonArray{0.6}}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), QString(tx("jk a %1 V")).arg("0.6")) + 1.7) < 0.01, "Koutecky-Levich");
        g = c.call("confronta_modelli", {{"foglio", "Scarica"}, {"y", "Corrente"}, {"modelli", QJsonArray{"lineare", "a*x+b*x^2; a=1, b=1"}}});
        check(g.ok && g.json["fogli"].toArray().size() == 2, "confronto tra modelli");
        g = c.call("fit_globale", {{"curve", of("V", "Doppio")}, {"formula", "a*p*0+b+0*x"}, {"iniziali", QJsonObject{{"a", 1}, {"b", 1}}}, {"fissi", QJsonArray{"a"}}, {"comuni", QJsonArray{"b"}}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), "b (" + tx("comune") + ")") - 0.1) < 0.01, "fit globale");
        QJsonArray wave;
        for (int k = 0; k < 400; ++k) wave.append(3 + 0.5 * std::sin(2 * 3.14159265358979 * 50 * k / 1000.0));
        c.call("crea_foglio", {{"nome", "Rete"}, {"colonne", QJsonArray{column("I", "mA", wave)}}});
        g = c.call("spettro_fft", {{"foglio", "Rete"}, {"y", "I"}, {"passo_s", 0.001}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("Frequenza %1").arg(1)) - 50) < 0.01 && std::abs(found(g.json["risultati"].toArray(), tx("Ampiezza %1").arg(1)) - 0.5) < 1e-6, "spettro");
        g = c.call("filtra_segnale", {{"foglio", "Rete"}, {"colonne", QJsonArray{"I"}}, {"passo_s", 0.001}, {"filtro", "rete"}, {"larghezza", 20}});
        check(g.ok && g.json["grafici"].toArray().size() == 1 && !c.call("filtra_segnale", {{"foglio", "Rete"}, {"colonne", QJsonArray{"I"}}, {"filtro", "rete"}}).ok, "filtro di rete");
        c.call("crea_foglio", {{"nome", "Prove ripetute"}, {"colonne", QJsonArray{column("A", "mA", QJsonArray{1, 2, 3, 2.5}), column("B", "mA", QJsonArray{5, 6, 7.2, 6.1}), column("C", "µA", QJsonArray{1100, 2100, 2900, 2400}), column("Vie", "", QJsonArray{1, 1, 2, 2}), column("Lato", "", QJsonArray{1, 2, 1, 2})}}});
        g = c.call("confronta_gruppi", {{"foglio", "Prove ripetute"}, {"colonne", QJsonArray{"A", "B", "C"}}});
        check(g.ok && g.json["fogli"].toArray().size() == 2 && found(g.json["risultati"].toArray(), "p") < 1e-3, "confronto tra gruppi");
        g = c.call("anova_due_vie", {{"foglio", "Prove ripetute"}, {"valori", "A"}, {"fattore_1", "Vie"}, {"fattore_2", "Lato"}});
        check(!g.ok && c.call("anova_due_vie", {{"foglio", "Prove ripetute"}, {"valori", "A"}, {"fattore_1", "Vie"}, {"fattore_2", "Lato"}, {"senza_interazione", true}}).ok, "ANOVA a due vie");
        g = c.call("test_non_parametrico", {{"foglio", "Prove ripetute"}, {"colonne", QJsonArray{"A", "B"}}, {"test", "mann_whitney"}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), "p") - 2.0 / 70) < 1e-9, "Mann-Whitney");
        g = c.call("test_normalita", {{"foglio", "Prove ripetute"}, {"colonne", QJsonArray{"A"}}});
        const bool normal = g.ok;
        g = c.call("componenti_principali", {{"foglio", "Prove ripetute"}, {"colonne", QJsonArray{"A", "B", "C"}}, {"componenti", 2}});
        check(normal && g.ok && g.json["fogli"].toArray().size() == 3, "normalita' e componenti principali");
        QJsonArray pe, pi;
        for (int k = -40; k <= 40; ++k) pe.append(k * 0.005 + 0.0005), pi.append(std::exp(0.5 * 38.921738 * (k * 0.005 + 0.0005)) - std::exp(-0.5 * 38.921738 * (k * 0.005 + 0.0005)));
        c.call("crea_foglio", {{"nome", "Polare"}, {"colonne", QJsonArray{column("E", "V", pe), column("I", "mA", pi)}}});
        const QJsonArray polar{QJsonObject{{"foglio", "Polare"}, {"y", "I"}}};
        g = c.call("tafel", {{"curve", polar}, {"finestra_anodica_mV", QJsonArray{100, 200}}, {"finestra_catodica_mV", QJsonArray{100, 200}}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), tx("α anodico") + ", I") - 0.5) < 0.01, "Tafel");
        g = c.call("butler_volmer", {{"curve", polar}});
        check(g.ok && std::abs(found(g.json["risultati"].toArray(), "i₀, I") - 1) < 0.01, "Butler-Volmer");
        g = c.call("fit_su_curve", {{"curve", of("V", "Doppio")}, {"modello", "lineare"}});
        check(g.ok && g.json["fogli"].toArray().size() == 2, "fit su piu' curve");
        check(!c.call("randles_sevcik", {{"curve", QJsonArray{QJsonObject{{"foglio", "V10"}, {"y", "Picco"}}}}, {"concentrazione_mM", 1}}).ok, "manca la velocita': detto");
        for (size_t k = p->sheets.size(); k-- > 0;) {  // the picture of the end stays simple
            const QString n = qs(p->sheets[k]->name);
            if (n != "Scarica" && n != "CV" && !kept.contains(n)) mw.remove(1, p->sheets[k]->id);
        }
        while (p->graphs.size() > graphs) mw.remove(2, p->graphs.back()->id);  // its window too
    }

    // ---- the rest
    check(c.call("scrivi_nota", {{"nota", "Appunti"}, {"testo", "due <b>"}}).ok && c.call("leggi_nota", {{"nota", "Appunti"}}).text == "due <b>", "nota");
    check(c.call("rinomina", {{"nome", "CV"}, {"nuovo_nome", "Ciclo"}}).ok && !c.call("rinomina", {{"nome", "Ciclo"}, {"nuovo_nome", "Scarica"}}).ok, "rinomina");
    check(c.call("elimina", {{"nome", "Appunti"}}).ok && p->notes.empty(), "elimina");
    check(!c.call("leggi_foglio").ok && !c.call("boh").ok && !c.call("leggi_foglio", {{"foglio", "boh"}}).ok, "richieste sbagliate");
    g = c.call("progetto");
    check(g.json["fogli"].toArray().size() == static_cast<int>(p->sheets.size()) && g.json["analisi"].toArray().size() == 5, "progetto intero");
    check(c.call("salva_progetto").ok, "salva nel suo file");
    QApplication::processEvents();
    mw.grab().save(out.filePath("finestra.png"));

    // ---- the file for Claude
    const QString conf = out.filePath(".mcp.json");
    auto servers = [&conf] {
        QFile file(conf);
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    };
    check(mcp::writeConfiguration(conf, &err) && servers()["mcpServers"].toObject()["singularity"].toObject()["args"].toArray()[0].toString() == "--mcp" &&
              QFile::exists(servers()["mcpServers"].toObject()["singularity"].toObject()["command"].toString()),
          "file JSON nuovo");
    auto put = [&conf](const QByteArray& text) {
        QFile file(conf);
        if (file.open(QIODevice::WriteOnly)) file.write(text);
    };
    put(R"({"altro":1,"mcpServers":{"mio":{"command":"x"}}})");
    check(mcp::writeConfiguration(conf, &err) && servers()["altro"].toInt() == 1 && servers()["mcpServers"].toObject().size() == 2 && QFile::exists(conf + ".bak"), "file JSON con altri server");
    put("{ rotto");
    check(!mcp::writeConfiguration(conf, &err) && QFile(conf).size() == 7, "file JSON rotto: non toccato");
    mcp::SetupDialog setup(&mw);
    setup.show();
    // for the manual: the place where the program usually is
    auto* text = setup.findChild<QPlainTextEdit*>();
    check(text->toPlainText().contains("--mcp"), "testo della configurazione");
    text->setPlainText(text->toPlainText().replace(QCoreApplication::applicationFilePath(), "/Applications/Singularity.app/Contents/MacOS/Singularity"));
    QApplication::processEvents();
    setup.grab().save(out.filePath("json.png"));

    // ---- switched off while a request waits
    server->setLevel(Level::Step);
    bool off = false;
    g = c.call("scrivi_nota", {{"nota", "x"}, {"testo", "x"}}, [&] {
        if (dialog() && !off) {
            off = true;
            server->stop();
        }
    });
    check(!g.ok && g.text.contains("chiuso il collegamento") && p->notes.empty(), "spento durante una richiesta");
    check(server->start(&err) && c.call("progetto").ok, "riacceso");
    server->stop();
    return bad == 0;
}

}  // namespace demo
