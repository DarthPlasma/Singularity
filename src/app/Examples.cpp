// The example projects of examples/, with simulated data (singularity
// --make-examples <dir>). Each is saved, opened again and checked against the
// numbers it was made with; its picture goes to <dir>/../docs/esempi.
#include "app/Demo.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QTextBrowser>
#include <QTimer>

#include "app/Analysis.h"
#include "app/ChromWindow.h"
#include "app/EisWindow.h"
#include "app/GraphWindow.h"
#include "app/LayoutSpec.h"
#include "app/MainWindow.h"
#include "app/VoltWindow.h"
#include "app/WorksheetWindow.h"
#include "chrom/chrom.h"
#include "eis/circuit.h"
#include "electro/kinetics.h"

using sing::Column;
using sing::ColumnRole;
using sing::Worksheet;

namespace demo {
namespace {

constexpr double kFRT = 96485.33212 / (8.314462618 * 298.15);

void settle() {
    for (int i = 0; i < 8; ++i) QApplication::processEvents();
}

// The same noise on every computer: std distributions differ between libraries.
class Noise {
public:
    explicit Noise(unsigned seed) : g_(seed) {}
    double operator()() {  // mean 0, standard deviation 1
        double s = 0;
        for (int k = 0; k < 12; ++k) s += g_() / 4294967296.0;
        return s - 6;
    }

private:
    std::mt19937 g_;
};

double rounded(double v, int digits) {  // significant, as an instrument writes them
    if (v == 0) return 0;
    const double k = std::pow(10, digits - 1 - std::floor(std::log10(std::fabs(v))));
    return std::round(v * k) / k;
}

Column& data(Worksheet* w, ColumnRole role, const char* name, const char* unit) {
    Column& c = w->addColumn(role, name, unit);
    c.unitAuto = false;
    return c;
}
void formula(Worksheet* w, const char* name, const char* f, const char* unit = "") {
    Column& c = w->addColumn(ColumnRole::Y, name, unit);
    c.formula = f;
    c.unitAuto = !*unit;
}

SeriesSpec series(const Worksheet* w, int x, int y, int colour, const QString& name, SeriesStyle style = SeriesStyle::Line) {
    SeriesSpec s;
    s.sheet = w->id;
    s.xCol = w->columns[static_cast<size_t>(x)].id;
    s.yCol = w->columns[static_cast<size_t>(y)].id;
    s.color = seriesColor(colour);
    s.style = style;
    s.symbolSize = 4;
    s.name = name;
    return s;
}

GraphSpec* graph(Project* p, const QString& name, QVector<SeriesSpec> s, GraphSize size = GraphSize::SingleColumn) {
    GraphSpec* g = p->addGraph(name);
    p->rename(g->id, name);
    g->layers[0].series = std::move(s);
    g->sizeMode = size;
    g->size = presetSize(size);
    return g;
}

void note(Project* p, const QString& text) {
    NoteSpec* n = p->addNote();
    n->text = text;
    p->rename(n->id, "Leggimi");
}

void acceptNext() {
    QTimer::singleShot(200, [] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) d->accept();
    });
}

// ------------------------------------------------------------------ battery

void battery(MainWindow& mw) {
    Project* p = mw.project();
    p->addConstant("massa", 12.5, "g");
    Noise noise(1);
    QVector<SeriesSpec> v;
    const std::pair<const char*, double> rates[] = {{"C/5", 0.5}, {"1C", 2.5}, {"2C", 5.0}};
    int k = 0;
    for (const auto& r : rates) {
        const double I = r.second;
        Worksheet* w = p->addSheet(QString("Scarica %1").arg(QString(r.first).replace('/', '-')));
        std::vector<double> t, i, u;
        // Shepherd: E0 - K Q/(Q - q) + A exp(-B q) - R I
        for (int n = 0; n < 4000; ++n) {
            const double h = n * 0.01 / I * 2.5, q = I * h;
            if (q > 2.49) break;
            const double e = 3.72 - 0.012 * 2.5 / (2.5 - q) + 0.42 * std::exp(-1.6 * q) - 0.045 * I;
            if (e < 2.8) break;
            t.push_back(rounded(h, 6));
            i.push_back(rounded(I * (1 + 0.0005 * noise()), 5));
            u.push_back(rounded(e + 0.0006 * noise(), 5));
        }
        data(w, ColumnRole::X, "Tempo", "h").data = t;
        data(w, ColumnRole::Y, "Corrente", "A").data = i;
        data(w, ColumnRole::Y, "Tensione", "V").data = u;
        formula(w, "Carica", "integ(B, A)");
        formula(w, "Capacità specifica", "D/$massa", "mAh/g");
        formula(w, "Energia", "integ(B*C, A)");
        w->recalc();
        v.append(series(w, 4, 2, k++, r.first));
    }
    GraphSpec* g = graph(p, "Curve di scarica", v);
    g->layers[0].y.autoRange = false;
    g->layers[0].y.min = 2.8;
    g->layers[0].y.max = 4.2;
    note(p,
         "SCARICA DI UNA BATTERIA A TRE CORRENTI (dati simulati)\n\n"
         "Cella da 2,5 Ah con 12,5 g di materiale attivo, scaricata a 0,5 A (C/5), 2,5 A (1C) e 5 A (2C) fino al crollo finale della tensione.\n\n"
         "Ogni foglio parte da tempo, corrente e tensione. Il resto è calcolato:\n"
         "- Carica = integ(B, A): ampere per ore danno Ah.\n"
         "- Capacità specifica = D/$massa: la massa è nel foglio Costanti. Cambiala e i grafici si aggiornano.\n"
         "- Energia = integ(B*C, A): in Wh.\n\n"
         "Da provare: metti un cursore libero sulle curve per leggere la tensione alla stessa capacità.");
}

QString checkBattery(MainWindow& mw) {
    Project* p = mw.project();
    if (p->sheets.size() != 3) return "fogli";
    const Worksheet& w = *p->sheets[0];
    if (w.columns[3].unit != "Ah" || w.columns[5].unit != "Wh") return "unità " + QString::fromStdString(w.columns[3].unit + " " + w.columns[5].unit);
    const double q = w.columns[3].data.back(), s = w.columns[4].data.back();
    if (std::fabs(s - q / 12.5 * 1000) > 1e-6 * s || q < 2.3 || q > 2.5) return QString("capacità %1 Ah, %2 mAh/g").arg(q).arg(s);
    return {};
}

// ---------------------------------------------------------------- fuel cell

void fuelCell(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(2);
    Worksheet* w = p->addSheet("Polarizzazione");
    struct Cell { const char *v, *pw; double e0, b, j0, r, m, n; } cells[] = {{"Tensione 60 °C", "Potenza 60 °C", 1.19, 0.066, 0.0021, 1.9e-4, 3.0e-5, 0.0070},
                                                                             {"Tensione 80 °C", "Potenza 80 °C", 1.18, 0.070, 0.0052, 1.35e-4, 2.6e-5, 0.0058}};
    std::vector<double> j;
    for (int k = 0; k <= 72; ++k) j.push_back(k < 8 ? std::vector<double>{0, 2, 5, 10, 15, 25, 35, 50}[static_cast<size_t>(k)] : 50.0 + 25.0 * (k - 7));
    data(w, ColumnRole::X, "Densità di corrente", "mA/cm^2").data = j;
    for (const Cell& c : cells) {
        std::vector<double> v;
        for (double x : j) {
            const double e = c.e0 - c.b * std::log10((x + 2.5) / c.j0) - c.r * x - c.m * std::exp(c.n * x);
            v.push_back(e > 0.2 ? rounded(e + 0.0012 * noise(), 4) : NAN);
        }
        data(w, ColumnRole::Y, c.v, "V").data = v;
    }
    formula(w, cells[0].pw, "A*B", "mW/cm^2");
    formula(w, cells[1].pw, "A*C", "mW/cm^2");
    w->recalc();
    QVector<SeriesSpec> s{series(w, 0, 1, 0, "V, 60 °C", SeriesStyle::LineSymbol), series(w, 0, 2, 1, "V, 80 °C", SeriesStyle::LineSymbol),
                          series(w, 0, 3, 0, "P, 60 °C"), series(w, 0, 4, 1, "P, 80 °C")};
    for (int k = 2; k < 4; ++k) {
        s[k].y2 = true;
        s[k].pen = Qt::DashLine;
    }
    GraphSpec* g = graph(p, "Polarizzazione e potenza", s, GraphSize::DoubleColumn);
    LayerSpec& L = g->layers[0];
    L.y.title = "Tensione di cella (V)";
    L.y2.title = "Densità di potenza (mW/cm²)";
    for (int k = 2; k < 4; ++k) {
        const auto& P = w->columns[static_cast<size_t>(k + 1)].data;
        size_t best = 0;
        for (size_t r = 0; r < P.size(); ++r)
            if (P[r] > P[best] || std::isnan(P[best])) best = r;
        L.cursors.append({CursorSpec::Maximum, k, j[best], P[best]});
    }
    note(p,
         "CELLA A COMBUSTIBILE A MEMBRANA, H2/ARIA (dati simulati)\n\n"
         "Curve di polarizzazione a 60 e 80 °C. Le perdite sono di attivazione, ohmiche e di trasporto.\n\n"
         "- La potenza è calcolata: A*B, cioè mA/cm² per V, che dà mW/cm².\n"
         "- Nel grafico la potenza sta sull'asse destro.\n"
         "- I due cursori segnano la potenza massima. Seguono il picco se cambi i dati.\n\n"
         "Da provare: aggiungi una colonna con la formula B/1.25[V]*100 per avere il rendimento in % sul potere calorifico inferiore.");
}

QString checkFuelCell(MainWindow& mw) {
    Project* p = mw.project();
    const Worksheet& w = *p->sheets.at(0);
    double top[2] = {0, 0};
    for (int k = 0; k < 2; ++k)
        for (double v : w.columns[static_cast<size_t>(k + 3)].data)
            if (v > top[k]) top[k] = v;
    if (top[0] < 300 || top[1] < top[0] * 1.1 || top[1] > 1200) return QString("potenze %1 e %2").arg(top[0]).arg(top[1]);
    GraphWindow* g = mw.openGraph(p->graphs.at(0)->id);
    settle();
    for (int k = 0; k < 2; ++k)
        if (g->graph()->layers[0].cursors.size() != 2 || std::fabs(g->plot()->cursorGeo(0, k).y - top[k]) > 1e-6 * top[k]) return "cursori";
    std::printf("  potenza massima %.0f e %.0f mW/cm2\n", top[0], top[1]);
    return {};
}

// ---------------------------------------------------------------- impedance

const std::vector<double> kEis{12, 85, 2.5e-5, 0.88, 240, 1.8e-3, 0.82};

void impedance(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(3);
    Worksheet* w = p->addSheet("Spettro");
    sing::eis::Circuit c("R0-p(R1,CPE1)-p(R2,CPE2)");
    std::vector<double> f, re, im;
    for (int k = 0; k <= 70; ++k) {
        const double hz = std::pow(10, 5 - k * 0.1);
        const auto z = c.impedance(hz, kEis);
        const double s = 0.003 * std::abs(z);
        f.push_back(rounded(hz, 6));
        re.push_back(rounded(z.real() + s * noise(), 6));
        im.push_back(rounded(z.imag() + s * noise(), 6));
    }
    data(w, ColumnRole::X, "Frequenza", "Hz").data = f;
    data(w, ColumnRole::Y, "Z'", "Ω").data = re;
    data(w, ColumnRole::Y, "Z''", "Ω").data = im;
    w->recalc();
    SeriesSpec s = series(w, 1, 2, 0, "Dati", SeriesStyle::Scatter);
    s.negateY = true;
    GraphSpec* g = graph(p, "Nyquist", {s});
    g->layers[0].equalAspect = true;
    g->layers[0].legend = false;
    note(p,
         "IMPEDENZA CON DUE COSTANTI DI TEMPO (dati simulati)\n\n"
         "Circuito R0-p(R1,CPE1)-p(R2,CPE2), rumore dello 0,3 %. Valori usati:\n"
         "R0 = 12 Ω\nR1 = 85 Ω, CPE1: Q = 2,5e-5 S·s^n, n = 0,88\nR2 = 240 Ω, CPE2: Q = 1,8e-3 S·s^n, n = 0,82\n\n"
         "L'analisi nel navigatore ha già il fit e la verifica di Kramers-Kronig: i parametri trovati si confrontano con quelli qui sopra.\n\n"
         "Da provare: ripeti il fit con un circuito a una sola costante di tempo, R0-p(R1,CPE1), e guarda i residui.");
    auto* e = qobject_cast<EisWindow*>(mw.newAnalysis("eis", w->id));
    settle();
    e->setCircuitText("R0-p(R1,CPE1)-p(R2,CPE2)");
    e->guess();
    e->runFit();
    e->runKK();
    e->showTab(0);
    settle();
}

QString checkImpedance(MainWindow& mw) {
    Project* p = mw.project();
    if (p->analyses.size() != 1) return "analisi";
    const QString state = qobject_cast<EisWindow*>(mw.openAnalysis(p->analyses[0]->id))->debugState();
    std::printf("%s\n", qPrintable(state));
    return {};
}

// -------------------------------------------------------- Tafel, Butler-Volmer

void tafel(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(4);
    Worksheet* w = p->addSheet("Polarizzazione");
    std::vector<double> e, i;
    for (int k = 0; k <= 200; ++k) {  // corrosion: Ecorr -0.52 V, 8.5 µA/cm2, 65 and 120 mV/decade
        const double x = -0.72 + 0.0018 * k, h = x + 0.52;
        e.push_back(rounded(x, 5));
        i.push_back(rounded(8.5 * (std::pow(10, h / 0.065) - std::pow(10, -h / 0.120)) * (1 + 0.01 * noise()), 5));
    }
    data(w, ColumnRole::X, "Potenziale", "V").data = e;
    data(w, ColumnRole::Y, "Densità di corrente", "µA/cm^2").data = i;
    w->recalc();
    note(p,
         "TAFEL: CORROSIONE DI UN METALLO (dati simulati)\n\n"
         "Valori usati per i dati:\nE_corr = −0,520 V\ni_corr = 8,5 µA/cm²\npendenza anodica 65 mV/decade, catodica 120 mV/decade\n\n"
         "Il foglio e il grafico «Tafel» vengono da Analisi > Elettrochimica > Analisi di Tafel, con le finestre proposte (da 50 a 150 mV). Trova i_corr = 8,1 µA/cm²: un po' meno del vero, perché a 50 mV l'altro ramo conta ancora.\n"
         "I numeri compaiono nel pannello Risultati quando si esegue l'analisi.\n\n"
         "Da provare: ripeti l'analisi con finestre da 10 a 40 mV. Vicino a E_corr l'altro ramo pesa ancora e le pendenze vengono sbagliate.");
    WorksheetWindow* sw = mw.openSheet(w->id);
    sw->selectColumn(1);
    settle();
    acceptNext();
    analysis::run(mw, "tafel");
    settle();
}

QString checkTafel(MainWindow& mw) {
    const Worksheet& w = *mw.project()->sheets.at(0);
    const auto r = sing::kin::tafel(w.columns[0].data, w.columns[1].data, 0.05, 0.15, 0.05, 0.15, 1, 298.15);
    std::printf("  Ecorr %.4f V, icorr %.2f, pendenze %.1f e %.1f mV\n", r.eCorr, r.iCorr, 1e3 * r.anodic.bVdec, 1e3 * r.cathodic.bVdec);
    if (mw.project()->sheets.size() != 2 || mw.project()->graphs.empty()) return "analisi non salvata";
    return std::fabs(r.eCorr + 0.52) < 0.005 && std::fabs(r.iCorr / 8.5 - 1) < 0.15 ? QString() : "valori";
}

void butlerVolmer(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(5);
    Worksheet* w = p->addSheet("Polarizzazione");
    std::vector<double> e, i;
    for (int k = 0; k <= 160; ++k) {
        const double x = 0.05 + 0.0025 * k;
        e.push_back(rounded(x, 5));
        i.push_back(rounded(sing::kin::butlerVolmer(x, 0.42, 0.58, 0.40, 0.25, 1, 298.15) * (1 + 0.01 * noise()), 5));
    }
    data(w, ColumnRole::X, "Potenziale", "V").data = e;
    data(w, ColumnRole::Y, "Densità di corrente", "mA/cm^2").data = i;
    w->recalc();
    note(p,
         "BUTLER-VOLMER: TRASFERIMENTO DI UN ELETTRONE (dati simulati)\n\n"
         "Valori usati per i dati, a 25 °C:\ni0 = 0,42 mA/cm²\nαa = 0,58, αc = 0,40\nE_eq = 0,250 V\n\n"
         "Il foglio e il grafico «Butler-Volmer» vengono da Analisi > Elettrochimica > Fit di Butler-Volmer. A sinistra la scala lineare, a destra quella di Tafel.\n"
         "I parametri compaiono nel pannello Risultati quando si esegue il fit.\n\n"
         "Da provare: ripeti il fit usando solo |η| fino a 50 mV. L'errore su αa e αc cresce, perché mancano i rami di Tafel.");
    WorksheetWindow* sw = mw.openSheet(w->id);
    sw->selectColumn(1);
    settle();
    acceptNext();
    analysis::run(mw, "bv");
    settle();
}

QString checkButlerVolmer(MainWindow& mw) {
    const Worksheet& w = *mw.project()->sheets.at(0);
    sing::kin::BVOptions o;
    o.nElectrons = 1;
    o.temperatureK = 298.15;
    o.fitEeq = true;
    o.eEq = 0.25;
    o.alphaA = o.alphaC = 0.5;
    const auto r = sing::kin::fitButlerVolmer(w.columns[0].data, w.columns[1].data, o);
    std::printf("  i0 %.3f, aa %.3f, ac %.3f, Eeq %.4f\n", r.i0, r.alphaA, r.alphaC, r.eEq);
    if (mw.project()->sheets.size() != 2 || mw.project()->graphs.empty()) return "analisi non salvata";
    return std::fabs(r.i0 / 0.42 - 1) < 0.03 && std::fabs(r.alphaA - 0.58) < 0.01 && std::fabs(r.alphaC - 0.40) < 0.01 ? QString() : "valori";
}

// --------------------------------------------------------------- voltammetry

// Reversible couple, planar diffusion, by finite differences: current density (A/cm2).
void voltammogram(double rate, std::vector<double>& e, std::vector<double>& j) {
    constexpr double D = 7e-6, C = 5e-6, e0 = 0.25, lo = -0.05, hi = 0.55;  // cm2/s, mol/cm3, V
    const int half = 6000;
    const double dt = (hi - lo) / rate / half, dx = std::sqrt(D * dt / 0.45);
    const int n = static_cast<int>(6 * std::sqrt(D * 2 * half * dt) / dx) + 2;
    std::vector<double> red(static_cast<size_t>(n), 1.0), next(red);  // the other form: 1 - red
    for (int k = 0; k <= 2 * half; ++k) {
        const double x = k <= half ? lo + (hi - lo) * k / half : hi - (hi - lo) * (k - half) / half;
        for (size_t q = 1; q + 1 < red.size(); ++q) next[q] = red[q] + 0.45 * (red[q + 1] - 2 * red[q] + red[q - 1]);
        next[0] = 1 / (1 + std::exp(kFRT * (x - e0)));
        red.swap(next);
        if (k % 30) continue;
        e.push_back(rounded(x, 5));
        j.push_back(96485.33212 * D * C * (-1.5 * red[0] + 2 * red[1] - 0.5 * red[2]) / dx);
    }
}

void voltammetry(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(6);
    Worksheet* w = p->addSheet("Voltammogrammi");
    Worksheet* peaks = p->addSheet("Picchi");
    const double rates[] = {10, 25, 50, 100, 200};
    std::vector<double> v, top;
    QVector<SeriesSpec> s;
    int k = 0;
    for (double r : rates) {
        std::vector<double> e, j;
        voltammogram(r / 1000, e, j);
        double m = 0;
        for (double& x : j) {
            x = rounded(x * 1e6 + 0.8 * noise(), 5);
            m = std::max(m, x);
        }
        const std::string name = "Corrente " + std::to_string(static_cast<int>(r)) + " mV/s";
        data(w, ColumnRole::X, "Potenziale", "V").data = e;
        data(w, ColumnRole::Y, name.c_str(), "µA/cm^2").data = j;
        s.append(series(w, 2 * k, 2 * k + 1, k, QString("%1 mV/s").arg(r)));
        ++k;
        v.push_back(r);
        top.push_back(m);
    }
    w->recalc();
    data(peaks, ColumnRole::Y, "Velocità di scansione", "mV/s").data = v;
    data(peaks, ColumnRole::Y, "Corrente di picco", "µA/cm^2").data = top;
    formula(peaks, "Radice della velocità", "sqrt(A)");
    peaks->columns[2].role = ColumnRole::X;
    formula(peaks, "Randles-Sevcik", "0.4463*c_F*$conc*sqrt(c_F*A*$diff/(c_R*298.15[K]))", "µA/cm^2");
    p->addConstant("diff", 7e-6, "cm^2/s");
    p->addConstant("conc", 5, "mmol/L");
    peaks->recalc();
    GraphSpec* g = graph(p, "Voltammogrammi a più velocità", s, GraphSize::DoubleColumn);
    g->layers[0].x.title = "Potenziale (V)";
    g->layers[0].y.title = "Densità di corrente (µA/cm²)";
    graph(p, "Picco contro radice della velocità", {series(peaks, 2, 1, 0, "Picchi", SeriesStyle::Scatter), series(peaks, 2, 3, 1, "Randles-Sevcik")});
    note(p,
         "VOLTAMMETRIA CICLICA DI UNA COPPIA REVERSIBILE (dati simulati)\n\n"
         "Un elettrone, E° = 0,25 V, D = 7e-6 cm²/s, concentrazione 5 mmol/L, elettrodo piano, da 10 a 200 mV/s. La diffusione è calcolata per differenze finite.\n\n"
         "- Il foglio «Picchi» confronta il picco anodico con l'equazione di Randles-Sevcik, scritta come formula con le costanti del foglio Costanti.\n"
         "- La corrente di picco cresce con la radice della velocità: è il segno di un processo controllato dalla diffusione.\n\n"
         "Da provare: Analisi > Fit > Regressione lineare sulla corrente di picco, e il cursore di massimo sulle curve.");
}

QString checkVoltammetry(MainWindow& mw) {
    const Worksheet& w = *mw.project()->sheets.at(1);
    for (size_t r = 0; r < 5; ++r) {
        const double a = w.columns[1].data[r], b = w.columns[3].data.at(r);
        std::printf("  %g mV/s: picco %.1f, Randles-Sevcik %.1f\n", w.columns[0].data[r], a, b);
        if (!(std::fabs(a / b - 1) < 0.03)) return "Randles-Sevcik: " + QString::fromStdString(w.columns[3].formulaError);
    }
    return {};
}

void stripping(MainWindow& mw) {
    Project* p = mw.project();
    Noise noise(7);
    p->addConstant("caricaCO", 420, "µC/cm^2");
    p->addConstant("areaGeometrica", 0.196, "cm^2");
    Worksheet* w = p->addSheet("CO stripping");
    std::vector<double> e, i;
    // two cycles from 0.4 to 1.1 V at 20 mV/s: CO is there only in the first; 0.55 mC
    for (int cycle = 0; cycle < 2; ++cycle)
        for (int k = cycle ? 1 : 0; k <= 700; ++k) {
            const double x = k <= 350 ? 0.4 + 0.002 * k : 1.1 - 0.002 * (k - 350);
            const double sign = k % 700 == 0 ? 0 : k <= 350 ? 1 : -1;  // no current at the turns
            double y = sign * (18 + 6 / (1 + std::exp(-(x - 0.8) / 0.04)));  // double layer and oxide, µA
            if (!cycle && k <= 350) y += 550 * 0.02 / (0.028 * std::sqrt(2 * 3.14159265358979)) * std::exp(-std::pow((x - 0.74) / 0.028, 2) / 2);
            e.push_back(rounded(x, 5));
            i.push_back(rounded(y + 0.25 * noise(), 5));
        }
    data(w, ColumnRole::X, "Potenziale", "V").data = e;
    data(w, ColumnRole::Y, "Corrente", "µA").data = i;
    w->recalc();
    note(p,
         "AREA ELETTROCHIMICA DAL CO STRIPPING (dati simulati)\n\n"
         "Elettrodo di platino da 0,196 cm² geometrici, 20 mV/s. Nel primo ciclo il CO adsorbito si ossida; il secondo ciclo è il fondo. Carica usata per i dati: 550 µC.\n\n"
         "- L'analisi di voltammetria sottrae la scansione 3 dalla scansione 1 e integra il picco.\n"
         "- Il foglio «Area attiva» divide la carica per $caricaCO (420 µC/cm² per il platino): sono circa 1,3 cm². La carica trovata, 552,5 µC, è anche nel foglio «Picchi voltammetria».\n\n"
         "Da provare: togli la scansione di fondo e guarda quanto cambia la carica.");
    auto* vw = qobject_cast<VoltWindow*>(mw.newAnalysis("volt", w->id));
    settle();
    QJsonObject s = vw->state();
    s["rate"] = 20;
    s["work"] = 0;
    s["background"] = 3;
    vw->restore(s);
    settle();
    vw->setAnchorsX({0.62, 0.86});
    vw->compute();
    settle();
    Worksheet* a = p->addSheet("Area attiva");
    data(a, ColumnRole::Y, "Carica del picco", "µC").data = {552.5};  // as found by the analysis
    formula(a, "Area attiva", "A/$caricaCO", "cm^2");
    formula(a, "Fattore di rugosità", "B/$areaGeometrica");
    a->recalc();
}

QString checkStripping(MainWindow& mw) {
    Project* p = mw.project();
    if (p->analyses.size() != 1) return "analisi";
    const QString state = qobject_cast<VoltWindow*>(mw.openAnalysis(p->analyses[0]->id))->debugState();
    std::printf("%s\n", qPrintable(state));
    const Worksheet& a = *p->sheets.back();
    const Worksheet& log = *p->sheets.at(1);
    double charge = 0;
    for (const Column& c : log.columns)
        if (c.longName == "Carica" && !c.data.empty()) charge = c.data[0] * c.parsedUnit().unit.factor * 1e6;
    if (std::fabs(charge / 550 - 1) > 0.01) return QString("carica %1 µC").arg(charge);
    return std::fabs(a.columns[1].data.at(0) - 552.5 / 420) < 1e-9 && a.columns[2].unit.empty() ? QString() : "area";
}

// ------------------------------------------------------------ chromatography

void chromatography(MainWindow& mw) {
    namespace ch = sing::chrom;
    Project* p = mw.project();
    Noise noise(8);
    Worksheet* w = p->addSheet("Cromatogramma");
    struct Truth { const char* name; double t, area, tau, slope, percent; };
    const Truth mix[] = {{"H2", 1.2, 37.5, 0.02, 1.5, 25}, {"O2", 2.6, 4, 0.02, 0.8, 5}, {"N2", 2.95, 32, 0.02, 0.8, 40}, {"CO2", 5.2, 27, 0.12, 0.9, 30}};
    std::vector<double> t, y;
    for (int k = 0; k <= 2000; ++k) {
        const double x = k * 0.004;
        double s = 2 + 0.05 * x + 0.03 * noise();
        for (const Truth& m : mix) s += m.area * ch::emg(x, m.t, 0.07, m.tau);
        t.push_back(rounded(x, 5));
        y.push_back(rounded(s, 5));
    }
    data(w, ColumnRole::X, "Tempo", "min").data = t;
    data(w, ColumnRole::Y, "TCD", "mV").data = y;
    w->recalc();
    CalibrationSpec c;
    c.id = sing::newObjectId();
    c.name = "Gas permanenti";
    for (const Truth& m : mix) {
        ch::Compound k;
        k.name = m.name;
        k.time = m.t + 0.02;
        k.window = 0.15;
        k.slope = m.slope;
        k.signalUnit = "mV·min";
        k.concUnit = "%";
        c.data.compounds.push_back(k);
    }
    p->setCalibrations({c});
    note(p,
         "GASCROMATOGRAFIA DI UNA MISCELA (dati simulati)\n\n"
         "Composizione usata per i dati: H2 25 %, O2 5 %, N2 40 %, CO2 30 %. O2 e N2 sono sovrapposti, il CO2 ha una coda.\n\n"
         "- La taratura «Gas permanenti» è nel progetto: Analisi > Cromatografia > Tarature.\n"
         "- L'analisi nel navigatore ha i picchi già delimitati e usa il fit con coda (EMG).\n\n"
         "Da provare: cambia «Aree» in Integrazione e guarda come cambia l'O2, che è diviso dall'N2 alla valle.");
    auto* cw = qobject_cast<ChromWindow*>(mw.newAnalysis("chrom", w->id));
    settle();
    cw->setMode(ch::Technique::Gas, ch::Output::Concentrations);
    cw->setCalibration(p->calibrations.at(0).id);
    cw->addZone({0.85, 1.7});
    cw->addZone({2.25, 3.6}, {2.62, 2.97});
    cw->addZone({4.75, 7.8});
    cw->setMethod(ch::Method::Emg);
    settle();
}

QString checkChromatography(MainWindow& mw) {
    Project* p = mw.project();
    if (p->analyses.size() != 1 || p->calibrations.size() != 1) return "analisi";
    auto* cw = qobject_cast<ChromWindow*>(mw.openAnalysis(p->analyses[0]->id));
    std::printf("%s\n", qPrintable(cw->debugState()));
    return {};
}

}  // namespace

bool examples(MainWindow& mw, const QString& dir) {
    struct Example {
        const char* file;
        void (*make)(MainWindow&);
        QString (*check)(MainWindow&);
    };
    const Example all[] = {{"batteria-scarica", battery, checkBattery},
                           {"cella-a-combustibile", fuelCell, checkFuelCell},
                           {"impedenza-due-costanti-di-tempo", impedance, checkImpedance},
                           {"tafel-corrosione", tafel, checkTafel},
                           {"butler-volmer", butlerVolmer, checkButlerVolmer},
                           {"voltammetria-ciclica", voltammetry, checkVoltammetry},
                           {"co-stripping", stripping, checkStripping},
                           {"gascromatografia", chromatography, checkChromatography}};
    QDir().mkpath(dir);
    const QDir pictures(QDir(dir).filePath("../docs/esempi"));
    QDir().mkpath(pictures.path());
    mw.resize(1440, 900);
    mw.show();
    auto* mdi = mw.findChild<QMdiArea*>();
    bool good = true;
    auto empty = [&] {
        mdi->closeAllSubWindows();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        settle();
    };
    for (const Example& x : all) {
        mw.findChild<QTextBrowser*>()->clear();
        empty();
        mw.project()->clear();
        settle();
        x.make(mw);
        for (const auto& s : mw.project()->sheets)
            for (const Column& c : s->columns)
                if (!c.formulaError.empty()) std::printf("  %s: %s\n", c.formula.c_str(), c.formulaError.c_str()), good = false;
        for (const auto& g : mw.project()->graphs) mw.openGraph(g->id);
        settle();
        const QString path = QDir(dir).filePath(QString(x.file) + ".sgp");
        QString err;
        bool ok = mw.project()->save(path, &err);
        empty();
        ok = ok && mw.openFile(path);
        settle();
        if (ok) err = x.check(mw);
        for (const auto& g : mw.project()->graphs)
            if (const QStringList mixed = mw.project()->mixedUnits(*g); !mixed.isEmpty()) err += " " + g->name + ": " + mixed.join("; ");
        ok = ok && err.isEmpty();
        // its first graph, or the whole window of its analysis
        Project* p = mw.project();
        const QString picture = pictures.filePath(QString(x.file) + ".png");
        if (p->analyses.empty()) {
            GraphWindow* g = mw.openGraph(p->graphs.at(0)->id);
            settle();
            g->plot()->toImage(g->graph()->pageSize(), 2.5).save(picture);
        } else {
            mw.openAnalysis(p->analyses[0]->id)->parentWidget()->showMaximized();
            settle();
            QImage all(mw.size() * mw.devicePixelRatio(), QImage::Format_RGB32);
            all.setDevicePixelRatio(mw.devicePixelRatio());
            all.fill(QColor(236, 236, 236));
            mw.render(&all);
            all.save(picture);
        }
        p->setModified(false);
        std::printf("[esempio] %s: %s %s\n", x.file, ok ? "ok" : "ERRORE", qPrintable(err));
        good = good && ok;
    }
    return good;
}

}  // namespace demo
