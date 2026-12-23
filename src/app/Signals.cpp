#include "app/Signals.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PlotWidget.h"
#include "app/Settings.h"
#include "app/WorksheetWindow.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;
namespace dsp = sing::dsp;

namespace analysis {
namespace {

[[noreturn]] void refuse(const QString& why) { throw std::invalid_argument(ss(why)); }

// A signal ready to be worked on.
struct Ready {
    dsp::Samples s;
    std::vector<double> x;  // of the rows, in seconds or in the unit of X
    std::vector<double> y;  // NaN where there is none
    std::string hertz = "Hz";
    sing::Unit perHertz;    // what an integral over the frequencies multiplies by
};

const Column& numeric(const Worksheet& w, int c) {
    if (c < 0 || c >= static_cast<int>(w.columns.size()) || w.columns[static_cast<size_t>(c)].kind != ColumnKind::Number) refuse(tx("Scegli una colonna di numeri."));
    return w.columns[static_cast<size_t>(c)];
}

// most: only the first rows, for a preview.
Ready ready(const Project& p, const SignalOf& c, int y, size_t most = SIZE_MAX) {
    const Worksheet* w = p.sheet(c.sheet);
    if (!w) refuse(tx("Il foglio non c'è più."));
    const Column& Y = numeric(*w, y);
    Ready r;
    r.y = Y.kept();
    if (r.y.size() > most) r.y.resize(most);
    r.perHertz = sing::parseUnit("s").unit;
    if (c.x < 0) {
        if (!(c.step > 0)) refuse(tx("L'intervallo tra i punti deve essere maggiore di zero."));
        for (size_t i = 0; i < r.y.size(); ++i) r.x.push_back(static_cast<double>(i) * c.step);
    } else {
        const Column& X = numeric(*w, c.x);
        if (c.x == y) refuse(tx("Segnale e tempo sono la stessa colonna."));
        const bool time = X.unit.empty() || isA(X, {"s"});
        for (size_t i = 0; i < r.y.size(); ++i) {
            const double v = i < X.data.size() && !X.isOut(i) ? X.data[i] : NAN;
            r.x.push_back(time ? toSI(X, v, "s") : v);
        }
        if (!time) {
            r.perHertz = X.parsedUnit().unit;
            r.hertz = r.perHertz.pow(-1).symbol();
        }
    }
    r.s = dsp::sampled(r.x, r.y);
    return r;
}

QString pretty(const std::string& unit) { return qs(sing::parseUnit(unit).unit.pretty()); }
QString shown(double v, int digits = 4) { return prefs::inSheet(num(v, digits)); }

QString sampling(const Ready& r) {
    return QString(tx("%1 punti, %2 %3 di campionamento: si vedono le frequenze fino a %4 %3.")).arg(r.s.y.size()).arg(shown(r.s.rate()), pretty(r.hertz), shown(r.s.rate() / 2));
}

// Power for each hertz: written as usual, not as a time.
std::string densityUnit(const Column& y, const Ready& r) {
    const sing::Unit u = y.parsedUnit().unit;
    if (r.hertz != "Hz") return (u * u * r.perHertz).symbol();
    return u.isPlain() ? "1/Hz" : (u * u).symbol() + "/Hz";
}

QString resampledNote() { return tx("I punti non sono a passo costante, o ne manca qualcuno: per il calcolo sono stati interpolati a intervalli uguali."); }

dsp::Filter design(const FilterChoices& c, const Ready& r) {
    const double rate = r.s.rate();
    if (c.kind != FilterChoices::Mains) return dsp::butterworth(static_cast<dsp::Pass>(c.kind), c.order, c.f1, c.f2, rate);
    if (c.f1 >= rate / 2)
        refuse(QString(tx("Con questo campionamento il disturbo a %1 %2 non si può tagliare lì dov'è: si vede a %3 %2, mescolato al segnale.")).arg(shown(c.f1), pretty(r.hertz), shown(dsp::aliasOf(c.f1, rate))));
    return dsp::mains(c.f1, c.width, c.harmonics, rate);
}

QString nameOf(const FilterChoices& c, const QString& unit) {
    const QString a = num(c.f1, 6), b = num(c.f2, 6);
    switch (c.kind) {
        case FilterChoices::Low: return QString(tx("passa-basso %1 %2")).arg(a, unit);
        case FilterChoices::High: return QString(tx("passa-alto %1 %2")).arg(a, unit);
        case FilterChoices::Band: return QString(tx("passa-banda %1–%2 %3")).arg(a, b, unit);
        case FilterChoices::Stop: return QString(tx("elimina-banda %1–%2 %3")).arg(a, b, unit);
        case FilterChoices::Mains: break;
    }
    return QString(tx("senza %1 %2")).arg(a, unit);
}

// Back on the rows of the sheet.
std::vector<double> onRows(const Ready& r, std::vector<double> y) {
    dsp::Samples s = r.s;
    s.y = std::move(y);
    std::vector<double> o(r.y.size(), NAN);
    const bool down = !r.s.resampled && r.x.front() > r.x.back();
    for (size_t i = 0, k = 0; i < o.size(); ++i) {
        if (!std::isfinite(r.x[i]) || !std::isfinite(r.y[i])) continue;
        // at equal steps the samples are the rows themselves
        o[i] = r.s.resampled ? s.at(r.x[i]) : s.y[down ? s.y.size() - 1 - k : k];
        ++k;
    }
    return o;
}

}  // namespace

// ================================================================ spectrum

Done spectrumOf(MainWindow& mw, const SignalOf& c, const SpectrumChoices& o) {
    if (c.y.isEmpty()) refuse(tx("Scegli una colonna di numeri."));
    const Ready r = ready(*mw.project(), c, c.y[0]);
    const dsp::Spectrum s = dsp::spectrum(r.s.y, r.s.rate(), o.options);
    const Column Y = numeric(*mw.project()->sheet(c.sheet), c.y[0]);
    const QString name = qs(Y.displayName());
    Done d;
    Worksheet* w = mw.project()->addSheet(tx("Spettro ") + name);
    d.sheets << w->id;
    addCol(w, ColumnRole::X, tx("Frequenza"), r.hertz, s.f);
    addCol(w, ColumnRole::Y, tx("Ampiezza"), Y.unit, s.amplitude).comment = Y.comment;
    addCol(w, ColumnRole::Y, tx("Densità spettrale di potenza"), densityUnit(Y, r), s.density).comment = Y.comment;
    if (!s.phase.empty()) addCol(w, ColumnRole::None, tx("Fase"), "°", s.phase);
    finish(mw, w);
    GraphWindow* g = graphOf(mw, w, tx("Spettro di ") + name, {{0, o.density ? 2 : 1, SeriesStyle::Line}}, o.density);
    d.graphs << g->graphId();
    redrawn(mw, g, [&](LayerSpec& L) {
        L.series[0].width = 1.2;
        L.series[0].firstRow = 2;  // zero is the mean, not an oscillation
        L.x.log = o.density;
        L.legend = false;
    });
    int k = 0;
    for (const dsp::Tone& t : dsp::tones(s, 5)) {
        ++k;
        d.add(QString(tx("Frequenza %1")).arg(k), qs(r.hertz), t.f).add(QString(tx("Ampiezza %1")).arg(k), qs(Y.unit), t.amplitude);
    }
    if (!k) d.notes << tx("Nessuna frequenza spicca sulle altre.");
    if (r.s.resampled) d.notes << resampledNote();
    report(mw, tx("Spettro — ") + name, d);
    return d;
}

// ================================================================= filters

Done filterSignal(MainWindow& mw, const SignalOf& c, const FilterChoices& o) {
    if (c.y.isEmpty()) refuse(tx("Scegli una colonna di numeri."));
    struct Each {
        quint64 id;
        std::vector<double> y;
        double left;  // deviation of what was taken away
    };
    std::vector<Each> all;
    bool uneven = false;
    QString hertz, plain;
    const Worksheet* from = mw.project()->sheet(c.sheet);
    for (int y : c.y) {
        const Ready r = ready(*mw.project(), c, y);
        const auto clean = dsp::filtered(design(o, r), r.s.y);
        double sum = 0, squares = 0;
        for (size_t i = 0; i < clean.size(); ++i) sum += r.s.y[i] - clean[i], squares += std::pow(r.s.y[i] - clean[i], 2);
        const double n = static_cast<double>(clean.size());
        all.push_back({numeric(*from, y).id, onRows(r, clean), std::sqrt(std::max(0.0, squares / n - sum * sum / n / n))});
        uneven = uneven || r.s.resampled;
        hertz = pretty(r.hertz);
    }
    const quint64 time = c.x >= 0 ? from->columns[static_cast<size_t>(c.x)].id : 0;
    const QString what = nameOf(o, hertz);
    Worksheet* w = mw.project()->sheet(c.sheet);
    Done d;
    d.sheets << w->id;
    mw.project()->beginEdit(w->id);
    std::vector<quint64> made;
    for (const Each& e : all) {
        int at = 0;
        while (w->columns[static_cast<size_t>(at)].id != e.id) ++at;
        const Column Y = w->columns[static_cast<size_t>(at)];
        // after its error bars, that belong to it
        int after = at + 1;
        while (after < static_cast<int>(w->columns.size()) && (w->columns[static_cast<size_t>(after)].role == ColumnRole::YErr || w->columns[static_cast<size_t>(after)].role == ColumnRole::XErr)) ++after;
        Column& n = w->insertColumn(after);
        n.longName = Y.displayName() + " (" + ss(what) + ")";
        if (!Y.comment.empty()) n.comment = Y.comment + " (" + ss(what) + ")";
        n.unit = Y.unit;
        n.unitAuto = false;
        n.data = e.y;
        made.push_back(n.id);
        d.add(QString(tx("Scarto tolto a %1")).arg(qs(Y.displayName())), qs(Y.unit), e.left);
    }
    mw.project()->endEdit(w->id);
    if (o.graph) {
        QList<std::tuple<int, int, SeriesStyle>> series;
        auto index = [w](quint64 id) {
            for (size_t k = 0; k < w->columns.size(); ++k)
                if (w->columns[k].id == id) return static_cast<int>(k);
            return -1;
        };
        for (size_t k = 0; k < all.size(); ++k) series << std::tuple{index(time), index(all[k].id), SeriesStyle::Line} << std::tuple{index(time), index(made[k]), SeriesStyle::Line};
        GraphWindow* g = graphOf(mw, w, tx("Filtro: ") + qs(w->name), series);
        d.graphs << g->graphId();
        redrawn(mw, g, [](LayerSpec& L) {
            for (int k = 0; k < L.series.size(); ++k) {
                const QColor c = seriesColor(k / 2);
                L.series[k].color = k % 2 ? c : c.lighter(165);
                L.series[k].width = k % 2 ? 1.8 : 0.8;
            }
            L.legend = true;
        });
    }
    if (uneven) d.notes << resampledNote();
    report(mw, tx("Filtro ") + what + " — " + qs(w->name), d);
    return d;
}

// ================================================================= windows

namespace {

constexpr size_t kPreview = 200000;

// At most some thousands of points: the lowest and the highest of each stretch.
void thin(SeriesSpec& s, const std::vector<double>& x, const std::vector<double>& y) {
    const size_t n = std::min(x.size(), y.size()), each = std::max<size_t>(1, n / 2000);
    for (size_t i = 0; i < n; i += each) {
        size_t lo = i, hi = i;
        for (size_t k = i; k < std::min(n, i + each); ++k) {
            if (y[k] < y[lo]) lo = k;
            if (y[k] > y[hi]) hi = k;
        }
        for (size_t k : {std::min(lo, hi), std::max(lo, hi)}) {
            if (k == hi && k == lo && !s.x.isEmpty() && s.x.last() == x[k]) continue;
            s.x << x[k];
            s.y << y[k];
        }
    }
}

double typed(const QLineEdit* e) {
    bool ok = false;
    const double v = e->text().trimmed().replace(',', '.').toDouble(&ok);
    return ok ? v : NAN;
}

// The choice of the signal and the two graphs beside it, the same for both windows.
struct SignalWindow {
    GraphSpec above, below;
    QDialog dialog;
    QFormLayout* form = new QFormLayout;
    QComboBox *y = nullptr, *x = nullptr;
    QLineEdit* step = new QLineEdit("1");
    QCheckBox* others = nullptr;
    QLabel *about = new QLabel, *problem = new QLabel;
    PlotWidget *top = new PlotWidget, *bottom = new PlotWidget;
    QPushButton* ok = nullptr;
    QTimer later;
    quint64 sheet = 0;
    QList<int> chosen;
    std::function<void()> draw, run;

    SignalWindow(MainWindow& mw, const Worksheet& w, const QList<int>& selected, const QString& title) : dialog(&mw), sheet(w.id) {
        dialog.setWindowTitle(title);
        for (int c : selected)
            if (c >= 0 && c < static_cast<int>(w.columns.size()) && w.columns[static_cast<size_t>(c)].kind == ColumnKind::Number && w.columns[static_cast<size_t>(c)].role != ColumnRole::X) chosen << c;
        y = columnBox(w, [](const Column& c) { return c.role == ColumnRole::Y && c.size() > 0; });
        if (!chosen.isEmpty()) y->setCurrentIndex(y->findData(chosen[0]));
        x = columnBox(w, [](const Column& c) { return !c.unit.empty() && isA(c, {"s"}); }, true);
        x->setItemText(0, tx("nessuna: passo costante"));
        // no time: the X of the signal, unless it is a potential, that goes back and forth
        if (x->currentIndex() == 0)
            if (const int own = w.xFor(y->currentData().toInt()); own >= 0 && !isA(w.columns[static_cast<size_t>(own)], {"V"})) x->setCurrentIndex(std::max(0, x->findData(own)));
        form->addRow(tx("Segnale:"), y);
        if (chosen.size() > 1) {
            others = new QCheckBox(QString(tx("tutte le %1 colonne selezionate")).arg(chosen.size()));
            others->setChecked(true);
        }
        form->addRow(tx("Tempo:"), x);
        form->addRow(tx("Un punto ogni (s):"), step);
        about->setWordWrap(true);
        about->setStyleSheet("color:gray");
        problem->setWordWrap(true);
        problem->setStyleSheet("color:#c62828");
        for (GraphSpec* g : {&above, &below}) {
            if (g->layers.isEmpty()) g->layers.resize(1);
            g->layers[0].legend = false;
        }
        top->setGraph(&above);
        bottom->setGraph(&below);
        for (PlotWidget* p : {top, bottom}) p->setMinimumSize(430, 240);
        later.setSingleShot(true);
        later.setInterval(120);
        QObject::connect(&later, &QTimer::timeout, &dialog, [this] { refresh(); });
        for (QComboBox* b : {y, x}) watch(b);
        watch(step);
    }
    ~SignalWindow() {
        top->setGraph(nullptr);
        bottom->setGraph(nullptr);
    }
    void watch(QComboBox* b) { QObject::connect(b, &QComboBox::currentIndexChanged, &dialog, [this] { later.start(); }); }
    void watch(QLineEdit* e) { QObject::connect(e, &QLineEdit::textChanged, &dialog, [this] { later.start(); }); }
    void watch(QSpinBox* b) { QObject::connect(b, &QSpinBox::valueChanged, &dialog, [this] { later.start(); }); }

    SignalOf signal() const {
        SignalOf s;
        s.sheet = sheet;
        s.y = {y->currentData().toInt()};
        if (others && others->isChecked() && chosen.contains(s.y[0])) s.y = chosen;
        s.x = x->currentData().toInt();
        s.step = typed(step);
        return s;
    }

    void refresh() {
        form->setRowVisible(step, x->currentData().toInt() < 0);
        for (GraphSpec* g : {&above, &below}) g->layers[0].series.clear();
        QString why;
        try {
            draw();
        } catch (const std::exception& e) {
            why = QString::fromUtf8(e.what());
        }
        problem->setText(why);
        ok->setEnabled(why.isEmpty());
        top->update();
        bottom->update();
    }

    void curve(GraphSpec& g, const std::vector<double>& xs, const std::vector<double>& ys, QColor c, double width, const QString& name) {
        SeriesSpec s;
        s.color = c;
        s.width = width;
        s.name = name;
        thin(s, xs, ys);
        g.layers[0].series << s;
    }

    void exec() {
        auto* left = new QVBoxLayout;
        left->addLayout(form);
        left->addWidget(about);
        left->addWidget(problem);
        left->addStretch(1);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        ok = bb->button(QDialogButtonBox::Ok);
        left->addWidget(bb);
        auto* right = new QVBoxLayout;
        right->addWidget(top, 1);
        right->addWidget(bottom, 1);
        auto* all = new QHBoxLayout(&dialog);
        all->addLayout(left, 0);
        all->addLayout(right, 1);
        about->setMinimumWidth(300);
        QObject::connect(bb, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QObject::connect(bb, &QDialogButtonBox::accepted, &dialog, [this] {
            try {
                run();
                dialog.accept();
            } catch (const std::exception& e) {
                QMessageBox::warning(&dialog, dialog.windowTitle(), QString::fromUtf8(e.what()));
            }
        });
        refresh();
        dialog.resize(900, 580);
        dialog.exec();
    }
};

std::vector<double> times(const Ready& r) {
    std::vector<double> t(r.s.y.size());
    for (size_t i = 0; i < t.size(); ++i) t[i] = r.s.start + r.s.step * static_cast<double>(i);
    return t;
}

const Worksheet* front(MainWindow& mw, QList<int>& columns) {
    WorksheetWindow* win = mw.lastSheetWindow();
    const Worksheet* w = win ? win->sheet() : nullptr;
    if (w && std::any_of(w->columns.begin(), w->columns.end(), [](const Column& c) { return c.kind == ColumnKind::Number; })) {
        columns = win->selectedColumns();
        return w;
    }
    QMessageBox::information(&mw, tx("Segnale"), tx("Apri prima un foglio con i dati."));
    return nullptr;
}

const QColor kBefore(160, 175, 195), kAfter(31, 119, 180);

void label(SignalWindow& d, const Ready& r, const Column& y, bool density = false) {
    const QString unit = pretty(y.unit), time = r.hertz == "Hz" ? tx("Tempo (s)") : "X (" + qs(r.perHertz.pretty()) + ")";
    auto with = [](const QString& name, const QString& u) { return u.isEmpty() ? name : name + " (" + u + ")"; };
    d.above.layers[0].x.title = time;
    d.above.layers[0].y.title = with(qs(y.displayName()), unit);
    d.below.layers[0].x.title = with(tx("Frequenza"), pretty(r.hertz));
    d.below.layers[0].y.title = density ? with(tx("Densità"), pretty(densityUnit(y, r))) : with(tx("Ampiezza"), unit);
}

std::vector<double> tail(const std::vector<double>& v) { return {v.begin() + 1, v.end()}; }

QString previewNote(const Ready& r) { return r.y.size() >= kPreview ? "<br>" + QString(tx("L'anteprima usa i primi %1 punti.")).arg(kPreview) : QString(); }

}  // namespace

void spectrumAsking(MainWindow& mw) {
    QList<int> selected;
    const Worksheet* w = front(mw, selected);
    if (!w) return;
    SignalWindow d(mw, *w, selected, tx("Spettro di frequenza (FFT)"));
    delete d.others;
    d.others = nullptr;
    auto* window = new QComboBox;
    window->addItems({tx("nessuna"), "Hann", "Hamming", "Blackman", tx("Flat-top (ampiezze esatte)")});
    window->setCurrentIndex(1);
    auto* trend = new QComboBox;
    trend->addItems({tx("niente"), tx("la media"), tx("una retta")});
    trend->setCurrentIndex(1);
    auto* pieces = new QSpinBox;
    pieces->setRange(1, 200);
    auto* kind = new QComboBox;
    kind->addItems({tx("ampiezza"), tx("densità di potenza, assi logaritmici")});
    d.form->addRow(tx("Finestra:"), window);
    d.form->addRow(tx("Togli prima:"), trend);
    d.form->addRow(tx("Media su tratti:"), pieces);
    d.form->addRow(tx("Grafico:"), kind);
    for (QComboBox* b : {window, trend, kind}) d.watch(b);
    d.watch(pieces);
    auto choices = [=] {
        SpectrumChoices c;
        c.options.window = static_cast<dsp::Window>(window->currentIndex());
        c.options.detrend = static_cast<dsp::Detrend>(trend->currentIndex());
        c.options.segments = pieces->value();
        c.density = kind->currentIndex() == 1;
        return c;
    };
    d.draw = [&] {
        d.about->clear();
        const SignalOf from = d.signal();
        const Ready r = ready(*mw.project(), from, from.y[0], kPreview);
        const SpectrumChoices c = choices();
        const Column& y = numeric(*mw.project()->sheet(from.sheet), from.y[0]);
        label(d, r, y, c.density);
        d.curve(d.above, times(r), r.s.y, kAfter, 1, {});
        const auto s = dsp::spectrum(r.s.y, r.s.rate(), c.options);
        d.below.layers[0].x.log = d.below.layers[0].y.log = c.density;
        d.curve(d.below, tail(s.f), tail(c.density ? s.density : s.amplitude), kAfter, 1.2, {});
        QString t = sampling(r) + (r.s.resampled ? "<br>" + resampledNote() : QString()) + previewNote(r);
        QStringList found;
        for (const dsp::Tone& p : dsp::tones(s, 5)) found << QString("%1 %2: %3 %4").arg(shown(p.f), pretty(r.hertz), shown(p.amplitude, 3), pretty(y.unit));
        t += "<br><br>" + (found.isEmpty() ? tx("Nessuna frequenza spicca sulle altre.") : "<b>" + tx("Frequenze che spiccano:") + "</b><br>" + found.join("<br>"));
        d.about->setText(t);
    };
    d.run = [&] { spectrumOf(mw, d.signal(), choices()); };
    d.exec();
}

void filterAsking(MainWindow& mw) {
    QList<int> selected;
    const Worksheet* w = front(mw, selected);
    if (!w) return;
    SignalWindow d(mw, *w, selected, tx("Filtro di frequenza"));
    if (d.others) d.form->insertRow(1, QString(), d.others);
    auto* kind = new QComboBox;
    kind->addItems({tx("passa-basso: toglie il rumore veloce"), tx("passa-alto: toglie la deriva lenta"), tx("passa-banda: tiene una fascia"), tx("elimina-banda: toglie una fascia"), tx("rete elettrica: toglie 50 Hz e multipli")});
    auto *f1 = new QLineEdit, *f2 = new QLineEdit, *net = new QLineEdit("50"), *width = new QLineEdit("5");
    auto *order = new QSpinBox, *many = new QSpinBox;
    order->setRange(1, 10);
    order->setValue(4);
    many->setRange(1, 50);
    many->setValue(5);
    auto* draw = new QCheckBox(tx("Crea anche il grafico prima e dopo"));
    draw->setChecked(true);
    auto *first = new QLabel, *second = new QLabel(tx("Alla frequenza:"));
    d.form->addRow(tx("Filtro:"), kind);
    d.form->addRow(first, f1);
    d.form->addRow(second, f2);
    d.form->addRow(tx("Frequenza di rete:"), net);
    d.form->addRow(tx("Larghezza del taglio:"), width);
    d.form->addRow(tx("Multipli da togliere:"), many);
    d.form->addRow(tx("Ordine:"), order);
    d.form->addRow(QString(), draw);
    for (QLineEdit* e : {f1, f2, net, width}) d.watch(e);
    for (QSpinBox* b : {order, many}) d.watch(b);
    auto shape = [=, &d, &mw] {
        const int k = kind->currentIndex();
        const bool mains = k == FilterChoices::Mains, two = k == FilterChoices::Band || k == FilterChoices::Stop;
        d.form->setRowVisible(f1, !mains);
        d.form->setRowVisible(f2, two);
        d.form->setRowVisible(order, !mains);
        for (QWidget* e : {static_cast<QWidget*>(net), static_cast<QWidget*>(width), static_cast<QWidget*>(many)}) d.form->setRowVisible(e, mains);
        first->setText(two ? tx("Dalla frequenza:") : tx("Frequenza di taglio:"));
        // where to start from, for this signal
        try {
            const SignalOf s = d.signal();
            const Ready r = ready(*mw.project(), s, s.y[0], kPreview);
            const double rate = r.s.rate();
            double low = rate / 20;  // well under the first disturbance, if there is one
            for (const dsp::Tone& t : dsp::tones(dsp::spectrum(r.s.y, rate, {dsp::Window::Hann, dsp::Detrend::Line, 1}), 5)) low = std::min(low, t.f / 3);
            auto round = [](double v) { return shown(num(v, 2).toDouble(), 6); };  // 100, not 1e+02
            f1->setText(round(k == FilterChoices::Low ? low : k == FilterChoices::High ? rate / 500 : rate / 50));
            f2->setText(round(rate / 10));
        } catch (const std::exception&) {
        }  // the reason is shown by the preview
        d.later.start();
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, &d.dialog, shape);
    for (QComboBox* b : {d.y, d.x}) QObject::connect(b, &QComboBox::currentIndexChanged, &d.dialog, shape);
    auto choices = [=] {
        FilterChoices c;
        c.kind = static_cast<FilterChoices::Kind>(kind->currentIndex());
        c.f1 = typed(c.kind == FilterChoices::Mains ? net : f1);
        c.f2 = typed(f2);
        c.width = typed(width);
        c.harmonics = many->value();
        c.order = order->value();
        c.graph = draw->isChecked();
        return c;
    };
    d.draw = [&] {
        d.about->clear();
        const SignalOf from = d.signal();
        const int shownY = d.y->currentData().toInt();
        const Ready r = ready(*mw.project(), from, shownY, kPreview);
        label(d, r, numeric(*mw.project()->sheet(from.sheet), shownY));
        const auto t = times(r);
        d.curve(d.above, t, r.s.y, kBefore, 1, tx("prima del filtro"));
        const dsp::SpectrumOptions o{dsp::Window::Hann, dsp::Detrend::Line, 1};
        const auto before = dsp::spectrum(r.s.y, r.s.rate(), o);
        d.below.layers[0].y.log = true;
        d.curve(d.below, tail(before.f), tail(before.amplitude), kBefore, 1, tx("prima del filtro"));
        QString text = sampling(r) + (r.s.resampled ? "<br>" + resampledNote() : QString()) + previewNote(r);
        const FilterChoices c = choices();
        if (c.kind != FilterChoices::Mains && r.hertz == "Hz" && r.s.rate() <= 100)
            text += "<br>" + QString(tx("Un disturbo di rete a 50 Hz qui comparirebbe a %1 Hz.")).arg(shown(dsp::aliasOf(50, r.s.rate())));
        d.about->setText(text);
        const auto clean = dsp::filtered(design(c, r), r.s.y);
        d.curve(d.above, t, clean, QColor(214, 39, 40), 1.6, tx("dopo il filtro"));
        auto after = dsp::spectrum(clean, r.s.rate(), o);
        // what is gone altogether would stretch the axis down to nothing
        const double floor = 1e-7 * *std::max_element(before.amplitude.begin(), before.amplitude.end());
        for (double& v : after.amplitude) v = std::max(v, floor);
        d.curve(d.below, tail(after.f), tail(after.amplitude), QColor(214, 39, 40), 1, tx("dopo il filtro"));
        for (GraphSpec* g : {&d.above, &d.below}) g->layers[0].legend = true;
    };
    d.run = [&] { filterSignal(mw, d.signal(), choices()); };
    shape();
    d.exec();
}

}  // namespace analysis
