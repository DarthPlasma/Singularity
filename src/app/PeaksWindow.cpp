#include "app/PeaksWindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>

#include "app/GraphWindow.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"
#include "app/Results.h"
#include "app/Settings.h"

using sing::Column;
using sing::ColumnRole;
using sing::Worksheet;
namespace peaks = sing::peaks;

namespace {

const QColor kFitColor(45, 45, 45);  // no peak has it
constexpr double kEvMetre = 1.239841984e-6;  // h c / e

QString num(double v, int p = 5) { return std::isfinite(v) ? prefs::inSheet(QString::number(v, 'g', p)) : QString("—"); }

// The value with the digits that its error allows.
QString withError(double v, double se, int p = 6) {
    if (!std::isfinite(v)) return "—";
    if (!(se > 0) || !std::isfinite(se)) return num(v, p);
    const int digits = 1 - static_cast<int>(std::floor(std::log10(se)));  // two of the error
    if (digits > 8 || std::fabs(v) > 1e9) return num(v, p) + " ± " + num(se, 2);
    if (digits < 0) {
        const double k = std::pow(10, -digits);
        return QString("%1 ± %2").arg(std::round(v / k) * k, 0, 'f', 0).arg(std::round(se / k) * k, 0, 'f', 0);
    }
    return prefs::inSheet(QString::number(v, 'f', digits)) + " ± " + prefs::inSheet(QString::number(se, 'f', digits));
}

SeriesSpec curve(const std::vector<double>& x, const std::vector<double>& y, QColor c, double w) {
    SeriesSpec s;
    s.x = QVector<double>(x.begin(), x.end());
    s.y = QVector<double>(y.begin(), y.end());
    s.color = c;
    s.width = w;
    s.inLegend = false;
    return s;
}

double limit(const QLineEdit* e) {
    bool ok = false;
    const double v = e->text().trimmed().replace(',', '.').toDouble(&ok);
    return ok ? v : NAN;
}

bool lengthUnit(const sing::UnitParse& u) { return u.ok && u.unit.dim == sing::parseUnit("m").unit.dim; }
bool wavenumber(const sing::UnitParse& u) { return u.ok && u.unit.dim == sing::parseUnit("1/m").unit.dim; }

enum Col { cX, cHeight, cHeightShare, cArea, cAreaShare, cFwhm, cEta, cSpacing, cSize, cEnergy, cCount };

}  // namespace

PeaksWindow::PeaksWindow(MainWindow* mw, quint64 sheetId, QWidget* parent) : QWidget(parent), mw_(mw), project_(mw->project()) {
    auto form = [](QWidget* box) {
        auto* f = new QFormLayout(box);
        f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        return f;
    };
    auto* dataBox = new QGroupBox(tx("Dati"));
    technique_ = new QComboBox;
    technique_->addItems({tx("Generica"), tx("Diffrazione di raggi X (XRD)"), "Raman", "UV-Vis"});  // as Technique
    sheet_ = new QComboBox;
    xCol_ = new QComboBox;
    yCol_ = new QComboBox;
    lo_ = new QLineEdit;
    hi_ = new QLineEdit;
    lo_->setPlaceholderText(tx("inizio"));
    hi_->setPlaceholderText(tx("fine"));
    auto* interval = new QHBoxLayout;
    interval->addWidget(lo_);
    interval->addWidget(new QLabel("–"));
    interval->addWidget(hi_);
    down_ = new QCheckBox(tx("Picchi verso il basso (trasmittanza)"));
    auto* df = form(dataBox);
    df->addRow(tx("Tecnica:"), technique_);
    df->addRow(tx("Foglio:"), sheet_);
    df->addRow("X:", xCol_);
    df->addRow("Y:", yCol_);
    df->addRow(tx("Intervallo:"), interval);
    df->addRow(down_);

    xrayBox_ = new QGroupBox(tx("Raggi X"));
    radiation_ = new QComboBox;
    for (const auto& r : peaks::radiations()) radiation_->addItem(QString("%1 Kα").arg(r.name));
    radiation_->addItem(tx("Altra lunghezza d'onda"));
    lines_ = new QComboBox;
    lines_->addItems({tx("Kα1 e Kα2, separate nel fit"), tx("Kα1 e Kα2, come una riga sola"), tx("Solo Kα1 (monocromatore)")});
    lines_->setToolTip(tx("Senza monocromatore ogni picco è doppio: Kα2 è alta la metà di Kα1 e poco più a destra. Con la prima scelta posizione, altezza, larghezza e area sono quelle di Kα1."));
    wavelength_ = new QDoubleSpinBox;
    wavelength_->setRange(0.01, 100);
    wavelength_->setDecimals(6);
    wavelength_->setSuffix(" Å");
    wavelength_->setValue(1.540593);
    scherrer_ = new QDoubleSpinBox;
    scherrer_->setRange(0.1, 2);
    scherrer_->setDecimals(3);
    scherrer_->setSingleStep(0.01);
    scherrer_->setValue(0.9);
    scherrer_->setToolTip(tx("Costante di forma della formula di Scherrer: 0.9 di solito, 0.94 per sfere con la larghezza a metà altezza."));
    instrument_ = new QDoubleSpinBox;
    instrument_->setRange(0, 5);
    instrument_->setDecimals(4);
    instrument_->setSingleStep(0.01);
    instrument_->setSuffix("°");
    instrument_->setSpecialValueText(tx("non tolta"));
    instrument_->setToolTip(tx("Larghezza a metà altezza dei picchi di uno standard (per esempio LaB₆), in gradi 2θ: viene tolta da quella misurata. Senza, la dimensione è un limite inferiore."));
    auto* rf = form(xrayBox_);
    rf->addRow(tx("Radiazione:"), radiation_);
    rf->addRow(tx("Righe spettrali:"), lines_);
    rf->addRow(tx("Lunghezza d'onda:"), wavelength_);
    rf->addRow(tx("K di Scherrer:"), scherrer_);
    rf->addRow(tx("Larghezza strumentale:"), instrument_);

    auto* baseBox = new QGroupBox(tx("Linea di base"));
    baseline_ = new QComboBox;
    baseline_->addItems({tx("Nessuna"), tx("Retta, nel fit con i picchi"), tx("Per punti"), tx("Automatica")});  // as peaks::Baseline
    baseline_->setCurrentIndex(3);
    stiffness_ = new QDoubleSpinBox;
    stiffness_->setRange(1, 200);
    stiffness_->setDecimals(0);
    stiffness_->setSingleStep(5);
    stiffness_->setValue(25);
    stiffness_->setSuffix(" %");
    stiffness_->setToolTip(tx("Quanto è larga, rispetto all'intervallo, una gobba perché sia linea di base e non picco. Alzala se la linea sale sotto i picchi, abbassala se non segue il fondo."));
    pickBase_ = new QPushButton;
    pickBase_->setCheckable(true);
    auto* clearBase = new QPushButton(tx("Togli i punti"));
    auto* pb = new QWidget;
    auto* pbl = new QHBoxLayout(pb);
    pbl->setContentsMargins(0, 0, 0, 0);
    pbl->addWidget(pickBase_, 1);
    pbl->addWidget(clearBase);
    baseForm_ = form(baseBox);
    baseForm_->addRow(tx("Tipo:"), baseline_);
    baseForm_->addRow(tx("Rigidità:"), stiffness_);
    baseForm_->addRow(pb);

    auto* peakBox = new QGroupBox(tx("Picchi"));
    share_ = new QDoubleSpinBox;
    share_->setRange(0.1, 90);
    share_->setDecimals(1);
    share_->setValue(3);
    share_->setSuffix(" %");
    share_->setToolTip(tx("Altezza minima di un picco cercato, rispetto al più alto. Il rumore è escluso comunque."));
    auto* find = new QPushButton(tx("Trova i picchi"));
    find->setObjectName("find");
    find->setStyleSheet("font-weight:bold");
    pickPeaks_ = new QPushButton;
    pickPeaks_->setCheckable(true);
    shape_ = new QComboBox;
    shape_->addItems({tx("Gaussiana"), tx("Lorentziana"), "Pseudo-Voigt"});  // as peaks::Shape
    shape_->setCurrentIndex(2);
    shape_->setToolTip(tx("La pseudo-Voigt è una somma di gaussiana e lorentziana con la stessa larghezza: la parte di ognuna viene dal fit."));
    shared_ = new QCheckBox(tx("Stessa larghezza per tutti"));
    auto* pf = form(peakBox);
    pf->addRow(tx("Altezza minima:"), share_);
    pf->addRow(find);
    pf->addRow(pickPeaks_);
    pf->addRow(tx("Forma:"), shape_);
    pf->addRow(shared_);

    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setTextFormat(Qt::RichText);
    auto* logBtn = new QPushButton(tx("Registra nel foglio dei risultati"));
    logBtn->setStyleSheet("font-weight:bold");
    auto* curvesBtn = new QPushButton(tx("Curve del fit in un foglio e un grafico"));

    auto* left = new QWidget;
    auto* ll = new QVBoxLayout(left);
    for (QWidget* w : std::initializer_list<QWidget*>{dataBox, xrayBox_, baseBox, peakBox, info_, logBtn, curvesBtn}) ll->addWidget(w);
    ll->addStretch(1);
    auto* scroll = new QScrollArea;
    scroll->setWidget(left);
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(425);

    plot_ = new PlotWidget;
    graph_ = new GraphSpec;
    plot_->setGraph(graph_);
    table_ = new QTableWidget(0, cCount);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->verticalHeader()->setDefaultSectionSize(26);
    auto* remove = new QPushButton(tx("Elimina i picchi selezionati"));
    remove->setObjectName("remove");
    auto* clear = new QPushButton(tx("Elimina tutti"));
    ratio_ = new QLabel;
    auto* tb = new QHBoxLayout;
    tb->addWidget(remove);
    tb->addWidget(clear);
    tb->addWidget(ratio_, 1);
    auto* bottom = new QWidget;
    auto* bl = new QVBoxLayout(bottom);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->addWidget(table_, 1);
    bl->addLayout(tb);
    auto* right = new QSplitter(Qt::Vertical);
    right->addWidget(plot_);
    right->addWidget(bottom);
    right->setStretchFactor(0, 3);
    right->setStretchFactor(1, 1);
    right->setSizes({480, 220});
    auto* split = new QSplitter;
    split->addWidget(scroll);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->addWidget(split);

    auto again = [this] {
        if (loading_) return;
        choicesShown();
        compute();
    };
    connect(sheet_, &QComboBox::currentIndexChanged, this, [this] {
        if (loading_) return;
        fillColumns();
        guessTechnique();
    });
    for (QComboBox* c : {xCol_, yCol_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) loadData();
        });
    connect(technique_, &QComboBox::activated, this, [this](int k) { setTechnique(static_cast<Technique>(k)); });
    for (QComboBox* c : {radiation_, lines_, baseline_, shape_}) connect(c, &QComboBox::currentIndexChanged, this, again);
    for (QDoubleSpinBox* b : {wavelength_, scherrer_, instrument_, stiffness_}) {
        b->setKeyboardTracking(false);
        connect(b, &QDoubleSpinBox::valueChanged, this, again);
    }
    for (QCheckBox* b : {down_, shared_}) connect(b, &QCheckBox::toggled, this, again);
    for (QLineEdit* e : {lo_, hi_})
        connect(e, &QLineEdit::editingFinished, this, [this, e, again] {
            if (!e->isModified()) return;
            e->setModified(false);
            plot_->autoscale();
            again();
        });
    connect(pickBase_, &QPushButton::toggled, this, [this](bool on) {
        if (on) pickPeaks_->setChecked(false);
        pickChanged();
    });
    connect(pickPeaks_, &QPushButton::toggled, this, [this](bool on) {
        if (on) pickBase_->setChecked(false);
        pickChanged();
    });
    connect(clearBase, &QPushButton::clicked, this, [this] {
        points_.clear();
        compute();
    });
    connect(find, &QPushButton::clicked, this, [this] {
        if (!search() && error_.isEmpty()) QMessageBox::information(this, tx("Trova i picchi"), tx("Nessun picco più alto del minimo scelto e del rumore."));
    });
    connect(plot_, &PlotWidget::pointPicked, this, [this](int, double x, double) { addPoint(x); });
    connect(plot_, &PlotWidget::hover, mw_, &MainWindow::status);
    connect(plot_, &PlotWidget::exportRequested, this, [this] { ExportDialog::run(plot_, tx("picchi"), this); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &PeaksWindow::selectionChanged);
    connect(remove, &QPushButton::clicked, this, &PeaksWindow::removeSelected);
    connect(clear, &QPushButton::clicked, this, [this] {
        starts_.clear();
        compute();
    });
    connect(logBtn, &QPushButton::clicked, this, &PeaksWindow::logResult);
    connect(curvesBtn, &QPushButton::clicked, this, &PeaksWindow::curves);
    connect(project_, &Project::structureChanged, this, &PeaksWindow::fillSheets);
    connect(project_, &Project::sheetChanged, this, [this](quint64 id) {
        if (id == sheet_->currentData().toULongLong() && id != logSheet_) loadData();
    });
    connect(prefs::notifier(), &prefs::Notifier::changed, this, &PeaksWindow::refresh);

    pickChanged();
    choicesShown();
    fillSheets();
    if (sheetId) setSource(sheetId);
}

PeaksWindow::~PeaksWindow() { delete graph_; }

PeaksWindow::Technique PeaksWindow::technique() const { return static_cast<Technique>(std::clamp(technique_->currentIndex(), 0, 3)); }

void PeaksWindow::choicesShown() {
    const bool known = radiation_->currentIndex() < static_cast<int>(peaks::radiations().size());
    xrayBox_->setVisible(technique() == Diffraction);
    lines_->setEnabled(known);
    wavelength_->setReadOnly(known);
    wavelength_->setButtonSymbols(known ? QAbstractSpinBox::NoButtons : QAbstractSpinBox::UpDownArrows);
    if (known) {
        const auto& r = peaks::radiations()[static_cast<size_t>(std::max(0, radiation_->currentIndex()))];
        const QSignalBlocker still(wavelength_);
        wavelength_->setValue(lines_->currentIndex() == 1 ? r.mean() : r.a1);
    }
    const auto b = static_cast<peaks::Baseline>(baseline_->currentIndex());
    baseForm_->setRowVisible(1, b == peaks::Baseline::Auto);
    baseForm_->setRowVisible(2, b == peaks::Baseline::Points);
    if (b != peaks::Baseline::Points) pickBase_->setChecked(false);
}

void PeaksWindow::pickChanged() {
    pickBase_->setText(pickBase_->isChecked() ? tx("■ Clic sul grafico: punti della linea") : tx("▶ Clicca i punti della linea"));
    pickPeaks_->setText(pickPeaks_->isChecked() ? tx("■ Clic sul grafico: aggiungi picchi") : tx("▶ Aggiungi picchi con un clic"));
    plot_->setPickMode(pickBase_->isChecked() || pickPeaks_->isChecked());
    plot_->setShowFrameHint(pickBase_->isChecked()    ? tx("Clic: un punto dove il segnale è solo fondo")
                            : pickPeaks_->isChecked() ? tx("Clic: la cima di un picco, anche nascosto sotto un altro")
                                                      : "");
}

void PeaksWindow::setTechnique(Technique t) {
    loading_ = true;
    technique_->setCurrentIndex(t);
    // bands of UV-Vis are wide as the background: no automatic line under them
    baseline_->setCurrentIndex(static_cast<int>(t == UvVis ? peaks::Baseline::Line : peaks::Baseline::Auto));
    stiffness_->setValue(t == Raman ? 50 : 25);
    shape_->setCurrentIndex(static_cast<int>(t == UvVis ? peaks::Shape::Gaussian : t == Raman ? peaks::Shape::Lorentzian : peaks::Shape::PseudoVoigt));
    loading_ = false;
    choicesShown();
    compute();
}

// By the unit of X.
void PeaksWindow::guessTechnique() {
    const auto u = sing::parseUnit(ss(xUnit_));
    const bool angle = u.ok && !xUnit_.trimmed().isEmpty() && u.unit.dim == sing::parseUnit("°").unit.dim && !u.unit.isPlain();
    setTechnique(angle ? Diffraction : wavenumber(u) ? Raman : lengthUnit(u) ? UvVis : Generic);
}

void PeaksWindow::fillSheets() {
    loading_ = true;
    const quint64 cur = sheet_->currentData().toULongLong();
    sheet_->clear();
    for (const auto& s : project_->sheets)
        if (s->id != logSheet_ && !project_->isConstants(s->id)) sheet_->addItem(qs(s->name), QVariant::fromValue<quint64>(s->id));
    const int i = sheet_->findData(QVariant::fromValue<quint64>(cur));
    sheet_->setCurrentIndex(std::max(i, 0));
    loading_ = false;
    if (i < 0) fillColumns();
}

void PeaksWindow::fillColumns() {
    loading_ = true;
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    xCol_->clear();
    yCol_->clear();
    if (w) {
        int xi = -1, yi = -1;
        for (size_t k = 0; k < w->columns.size(); ++k) {
            const Column& c = w->columns[k];
            for (QComboBox* b : {xCol_, yCol_}) b->addItem(QString("%1 — %2").arg(qs(c.name), qs(c.axisLabel())));
            if (c.kind == sing::ColumnKind::Number && c.role == ColumnRole::Y && yi < 0) yi = static_cast<int>(k);
        }
        if (yi >= 0) xi = w->xFor(yi);
        xCol_->setCurrentIndex(std::max(xi, 0));
        yCol_->setCurrentIndex(yi >= 0 ? yi : std::min<int>(1, static_cast<int>(w->columns.size()) - 1));
    }
    loading_ = false;
    loadData();
}

void PeaksWindow::setSource(quint64 sheetId, int xCol, int yCol) {
    const int i = sheet_->findData(QVariant::fromValue<quint64>(sheetId));
    if (i < 0) return;
    loading_ = true;
    sheet_->setCurrentIndex(i);
    loading_ = false;
    fillColumns();
    if (xCol >= 0 && yCol >= 0) {
        loading_ = true;
        xCol_->setCurrentIndex(xCol);
        yCol_->setCurrentIndex(yCol);
        loading_ = false;
        loadData();
    }
    guessTechnique();
}

void PeaksWindow::loadData() {
    x_.clear();
    y_.clear();
    xUnit_.clear();
    yUnit_.clear();
    xTitle_ = "X";
    yTitle_ = "Y";
    const Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    const int xi = xCol_->currentIndex(), yi = yCol_->currentIndex();
    if (w && xi >= 0 && yi >= 0 && std::max(xi, yi) < static_cast<int>(w->columns.size())) {
        const Column &cx = w->columns[static_cast<size_t>(xi)], &cy = w->columns[static_cast<size_t>(yi)];
        xUnit_ = qs(cx.unit);
        yUnit_ = qs(cy.unit);
        xTitle_ = qs(cx.axisLabel());
        yTitle_ = qs(cy.axisLabel());
        for (size_t i = 0; i < std::min(cx.data.size(), cy.data.size()); ++i)
            if (!cx.isOut(i) && !cy.isOut(i) && std::isfinite(cx.data[i]) && std::isfinite(cy.data[i])) {
                x_.push_back(cx.data[i]);
                y_.push_back(cy.data[i]);
            }
    }
    plot_->autoscale();
    compute();
}

double PeaksWindow::toRad(bool* ok) const {
    // a unit that is not understood ("°2Th") or missing is taken as degrees
    const auto u = sing::parseUnit(ss(xUnit_));
    if (ok) *ok = !u.ok || u.unit.dim == sing::parseUnit("°").unit.dim;
    return u.ok && !xUnit_.trimmed().isEmpty() && !u.unit.isPlain() ? u.unit.factor : std::acos(-1.0) / 180;
}

double PeaksWindow::wavelength() const { return wavelength_->value(); }

peaks::Options PeaksWindow::options() const {
    peaks::Options o;
    o.baseline = static_cast<peaks::Baseline>(std::max(0, baseline_->currentIndex()));
    o.points = points_;
    o.stiffness = stiffness_->value() / 100;
    o.shape = static_cast<peaks::Shape>(std::max(0, shape_->currentIndex()));
    o.sharedWidth = shared_->isChecked();
    o.down = down_->isChecked();
    o.lo = limit(lo_);
    o.hi = limit(hi_);
    if (o.lo > o.hi) std::swap(o.lo, o.hi);
    bool angle = false;
    const double k = toRad(&angle);
    if (technique() == Diffraction && angle && lines_->isEnabled() && lines_->currentIndex() == 0) {
        const auto& r = peaks::radiations()[static_cast<size_t>(std::max(0, radiation_->currentIndex()))];
        o.doublet = peaks::Doublet{r.a2 / r.a1, k, 0.5};
    }
    return o;
}

void PeaksWindow::compute(const std::function<bool()>& progress) {
    fit_ = {};
    extras_.clear();
    base_.clear();
    baseX_.clear();
    used_.clear();
    error_.clear();
    warning_.clear();
    if (x_.empty()) {
        refresh();
        return;
    }
    const peaks::Options o = options();
    const peaks::Curve c = peaks::prepare(x_, y_, o);
    if (!c.x.empty())
        for (size_t k = 0; k < starts_.size(); ++k)
            if (starts_[k] >= c.x.front() && starts_[k] <= c.x.back()) used_.push_back(k);
    std::vector<double> at;
    for (size_t k : used_) at.push_back(starts_[k]);
    QStringList notes;
    if (used_.size() < starts_.size()) notes << QString(tx("Picchi fuori dall'intervallo, non usati: %1.")).arg(starts_.size() - used_.size());
    QElapsedTimer clock;
    clock.start();
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        if (o.baseline == peaks::Baseline::Points && points_.size() < 2) {
            if (!at.empty()) error_ = tx("Clicca almeno 2 punti della linea di base.");
        } else {
            baseX_ = c.x;
            base_ = peaks::baseline(c, o);
            if (!at.empty()) {
                fit_ = peaks::fit(c, at, o, [&] { return progress ? progress() : clock.elapsed() < 15000; });
                base_ = fit_.base;
            }
        }
    } catch (const peaks::Stopped&) {
        error_ = progress ? tx("Interrotto.") : tx("Il fit durava più di 15 secondi: riduci l'intervallo o i picchi.");
    } catch (const std::exception& e) {
        error_ = QString::fromStdString(e.what());
    }
    QGuiApplication::restoreOverrideCursor();
    if (!fit_.peaks.empty()) {
        if (!fit_.converged) notes << tx("Il fit non è arrivato in fondo: controlla i picchi.");
        int flat = 0, narrow = 0;
        double tallest = 0;
        for (const auto& p : fit_.peaks) tallest = std::max(tallest, std::fabs(p.height));
        bool angle = false;
        const double k = toRad(&angle), step = (c.x.back() - c.x.front()) / static_cast<double>(c.x.size());
        const auto xu = sing::parseUnit(ss(xUnit_));
        for (const auto& p : fit_.peaks) {
            flat += std::fabs(p.height) < 1e-3 * tallest;
            narrow += p.fwhm < 3 * step;
            Extra e;
            if (technique() == Diffraction && angle) {
                e.d = peaks::spacing(p.x * k, p.seX * k, wavelength());
                e.size = peaks::scherrer(p.x * k, p.fwhm * k, p.seFwhm * k, p.eta, wavelength(), scherrer_->value(), instrument_->value() * std::acos(-1.0) / 180);
                e.size.v /= 10;  // nm
                e.size.se /= 10;
            }
            if (technique() == UvVis && p.x > 0) {
                if (lengthUnit(xu)) e.energy = kEvMetre / xu.unit.toSI(p.x);
                else if (wavenumber(xu)) e.energy = kEvMetre * xu.unit.toSI(p.x);
            }
            extras_.push_back(e);
        }
        if (flat) notes << QString(tx("Picchi che il fit ha ridotto a zero, da togliere: %1.")).arg(flat);
        if (narrow) notes << QString(tx("Picchi più stretti di 3 punti di misura, larghezza incerta: %1.")).arg(narrow);
        if (technique() == Diffraction) {
            if (!angle) notes << tx("X non è un angolo: d e cristalliti non si possono calcolare.");
            else if (instrument_->value() > 0 && std::any_of(extras_.begin(), extras_.end(), [](const Extra& e) { return !std::isfinite(e.size.v); }))
                notes << tx("Alcuni picchi non sono più larghi dello strumento: cristalliti troppo grandi per Scherrer.");
        }
    }
    warning_ = notes.join("\n");
    refresh();
}

bool PeaksWindow::search() {
    error_.clear();
    std::vector<double> found;
    try {
        const peaks::Options o = options();
        found = peaks::find(peaks::prepare(x_, y_, o), o, share_->value() / 100);
    } catch (const std::exception& e) {
        error_ = QString::fromStdString(e.what());
        refresh();
        return false;
    }
    if (found.empty()) return false;
    starts_ = found;
    compute();
    return true;
}

void PeaksWindow::addPoint(double x) {
    if (x_.empty()) return;
    const auto [a, b] = std::minmax_element(x_.begin(), x_.end());
    x = std::clamp(x, *a, *b);
    (pickBase_->isChecked() ? points_ : starts_).push_back(x);
    compute();
}

void PeaksWindow::removeSelected() {
    std::set<size_t> gone;
    for (const QModelIndex& i : table_->selectionModel()->selectedRows())
        if (const auto* it = table_->item(i.row(), cX)) gone.insert(it->data(Qt::UserRole).toULongLong());
    if (gone.empty()) return mw_->status(tx("Seleziona prima le righe dei picchi da eliminare."));
    for (auto it = gone.rbegin(); it != gone.rend(); ++it)
        if (*it < starts_.size()) starts_.erase(starts_.begin() + static_cast<long>(*it));
    compute();
}

QString PeaksWindow::areaUnit(bool pretty) const {
    const auto x = sing::parseUnit(ss(xUnit_)), y = sing::parseUnit(ss(yUnit_));
    if (!x.ok || !y.ok) return pretty ? QStringList{yUnit_, xUnit_}.join("·") : QString();
    const auto u = y.unit * x.unit;
    return qs(pretty ? u.pretty() : u.symbol());
}

void PeaksWindow::refresh() {
    QString t;
    if (!error_.isEmpty()) t = "<span style='color:#b00'>" + error_.toHtmlEscaped() + "</span>";
    if (!warning_.isEmpty()) t += (t.isEmpty() ? "" : "<br>") + ("<span style='color:#a60'>" + warning_.toHtmlEscaped().replace("\n", "<br>") + "</span>");
    if (!fit_.peaks.empty())
        t += (t.isEmpty() ? "" : "<br>") + QString(tx("Picchi: %1 &nbsp; R² = %2 &nbsp; scarto = %3")).arg(fit_.peaks.size()).arg(prefs::inSheet(QString::number(fit_.r2, 'f', 5)), num(fit_.sd, 3));
    info_->setText(t);
    fillTable();
    redraw();
}

void PeaksWindow::fillTable() {
    auto pretty = [](const QString& u) {
        const auto p = sing::parseUnit(ss(u));
        return p.ok ? qs(p.unit.pretty()) : u;
    };
    auto head = [](const QString& n, const QString& u) { return u.isEmpty() ? n : n + "\n(" + u + ")"; };
    const QString xu = pretty(xUnit_), yu = pretty(yUnit_);
    table_->setHorizontalHeaderLabels({head(tx("Posizione"), xu), head(tx("Altezza"), yu), tx("Altezza") + "\n(%)", head(tx("Area"), areaUnit(true)), tx("Area") + "\n(%)",
                                       head("FWHM", xu), tx("Parte\nlorentziana"), "d\n(Å)", tx("Cristalliti") + "\n(nm)", tx("Energia") + "\n(eV)"});
    const QSignalBlocker still(table_);
    table_->clearContents();
    const bool fitted = !fit_.peaks.empty();
    table_->setRowCount(static_cast<int>(fitted ? fit_.peaks.size() : used_.size()));
    double tallest = 0, whole = 0;
    for (const auto& p : fit_.peaks) {
        tallest = std::max(tallest, std::fabs(p.height));
        whole += std::fabs(p.area);
    }
    for (int i = 0; i < table_->rowCount(); ++i) {
        QStringList cells;
        size_t start;
        if (fitted) {
            const auto& p = fit_.peaks[static_cast<size_t>(i)];
            const Extra& e = extras_[static_cast<size_t>(i)];
            start = used_[p.start];
            cells = {withError(p.x, p.seX), withError(p.height, p.seHeight), num(100 * std::fabs(p.height) / tallest, 3), withError(p.area, p.seArea),
                     num(100 * std::fabs(p.area) / whole, 3), withError(p.fwhm, p.seFwhm), num(p.eta, 2), withError(e.d.v, e.d.se), withError(e.size.v, e.size.se, 3), num(e.energy, 5)};
        } else {
            start = used_[static_cast<size_t>(i)];
            cells = {num(starts_[start], 6)};
        }
        for (int k = 0; k < cells.size(); ++k) {
            auto* it = new QTableWidgetItem(cells[k]);
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (k == cX) it->setData(Qt::UserRole, QVariant::fromValue<qulonglong>(start));
            table_->setItem(i, k, it);
        }
    }
    table_->setColumnHidden(cEta, shape_->currentIndex() != 2);
    table_->setColumnHidden(cSpacing, technique() != Diffraction);
    table_->setColumnHidden(cSize, technique() != Diffraction);
    table_->setColumnHidden(cEnergy, technique() != UvVis);
    table_->resizeColumnsToContents();
    selectionChanged();
}

void PeaksWindow::selectionChanged() {
    // the ratio of two peaks, as D and G of a carbon
    std::vector<size_t> r;
    for (const QModelIndex& i : table_->selectionModel()->selectedRows()) r.push_back(static_cast<size_t>(i.row()));
    std::sort(r.begin(), r.end());
    if (r.size() != 2 || r[1] >= fit_.peaks.size()) {
        ratio_->setText(fit_.peaks.size() > 1 ? tx("Seleziona due righe per avere il loro rapporto.") : QString());
        return;
    }
    const auto &a = fit_.peaks[r[0]], &b = fit_.peaks[r[1]];
    ratio_->setText(QString(tx("Picco %1 su picco %2: altezze %3, aree %4")).arg(r[0] + 1).arg(r[1] + 1).arg(num(a.height / b.height, 4), num(a.area / b.area, 4)));
}

void PeaksWindow::redraw() {
    // the view stays where it was zoomed
    const LayerSpec old = graph_->layers[0];
    *graph_ = GraphSpec{};
    LayerSpec& L = graph_->layers[0];
    L.x = old.x;
    L.y = old.y;
    L.x.title = xTitle_;
    L.y.title = yTitle_;
    L.legend = false;
    if (!base_.empty() && baseline_->currentIndex() > 0) {
        SeriesSpec b = curve(baseX_, base_, QColor(255, 127, 14), 1.2);
        b.pen = Qt::DashLine;
        L.series.append(b);
    }
    const bool withBase = !L.series.isEmpty();
    for (size_t i = 0; i < fit_.peaks.size(); ++i) {
        std::vector<double> y = fit_.peaks[i].y;
        for (size_t k = 0; k < y.size(); ++k) y[k] += fit_.base[k];
        const QColor c = seriesColor(static_cast<int>(i) + 1);
        SeriesSpec s = curve(fit_.x, y, c, 1.1);
        s.fillTo = withBase ? 0 : -2;
        s.fillColor = QColor(c.red(), c.green(), c.blue(), 60);
        L.series.append(s);
    }
    const peaks::Curve shown = peaks::prepare(x_, y_, options());
    L.series.append(curve(shown.x, shown.y, QColor(31, 119, 180), 1.5));
    if (!fit_.fit.empty()) L.series.append(curve(fit_.x, fit_.fit, kFitColor, 1.2));
    auto signalAt = [&](double x, const std::vector<double>& y) {
        const size_t k = static_cast<size_t>(std::lower_bound(shown.x.begin(), shown.x.end(), x) - shown.x.begin());
        return y.empty() ? NAN : y[std::min(k, y.size() - 1)];
    };
    auto marks = [&](const std::vector<double>& xs, const std::vector<double>& ys, SymbolShape shape, double size) {
        if (xs.empty()) return;
        SeriesSpec m = curve(xs, ys, QColor(214, 39, 40), 1);
        m.style = SeriesStyle::Scatter;
        m.symbol = shape;
        m.symbolSize = size;
        L.series.append(m);
    };
    if (static_cast<peaks::Baseline>(baseline_->currentIndex()) == peaks::Baseline::Points && !shown.x.empty()) {
        std::vector<double> px, py;
        for (double p : points_)
            if (p >= shown.x.front() && p <= shown.x.back()) {
                px.push_back(p);
                py.push_back(signalAt(p, base_.empty() ? shown.y : base_));
            }
        marks(px, py, SymbolShape::Diamond, 8);
    }
    if (fit_.peaks.empty()) {
        std::vector<double> px, py;
        for (size_t k : used_) {
            px.push_back(starts_[k]);
            py.push_back(signalAt(starts_[k], shown.y));
        }
        marks(px, py, SymbolShape::Triangle, 8);
    }
    for (size_t i = 0; i < fit_.peaks.size(); ++i) {
        const auto& p = fit_.peaks[i];
        const double top = down_->isChecked() ? signalAt(p.x, fit_.base) : std::max(signalAt(p.x, shown.y), signalAt(p.x, fit_.fit));
        SeriesSpec name = curve({p.x}, {top}, seriesColor(static_cast<int>(i) + 1), 0);
        name.pen = Qt::NoPen;
        name.text = prefs::inGraph(technique() == Diffraction ? QString::number(p.x, 'f', 2) : QString::number(p.x, 'g', 5));
        L.series.append(name);
    }
    plot_->update();
    mw_->analysisTouched(this);
}

bool PeaksWindow::run(const std::function<bool(int, int)>& progress, QString* err) {
    if (starts_.empty()) search();
    if (starts_.empty()) {
        *err = error_.isEmpty() ? tx("Nessun picco più alto del minimo scelto e del rumore.") : error_;
        return false;
    }
    QElapsedTimer last;  // progress lets the windows work: not at each step
    last.start();
    compute([&] {
        if (!progress || last.elapsed() < 50) return true;
        last.restart();
        return progress(0, 0);
    });
    if (fit_.peaks.empty()) {
        *err = error_ == tx("Interrotto.") ? QString() : error_;
        if (err->isEmpty() && used_.empty()) *err = tx("i picchi sono fuori dai dati");
        return false;
    }
    *err = QString(warning_).replace("\n", " ");
    return true;
}

QVector<QPair<QString, Picture*>> PeaksWindow::pictures() const { return {{tx("Grafico"), plot_}}; }

QVector<AnalysisResult> PeaksWindow::results() const {
    QVector<AnalysisResult> out;
    const QString au = areaUnit(false);
    for (size_t i = 0; i < fit_.peaks.size(); ++i) {
        const auto& p = fit_.peaks[i];
        const Extra& e = extras_[i];
        const QString of = QString::number(i + 1), n = " " + of;
        out.append({tx("Posizione") + n, xUnit_, p.x, p.seX, of});
        out.append({tx("Altezza") + n, yUnit_, p.height, p.seHeight, of});
        out.append({tx("Area") + n, au, p.area, p.seArea, of});
        out.append({"FWHM" + n, xUnit_, p.fwhm, p.seFwhm, of});
        if (std::isfinite(e.d.v)) out.append({"d" + n, "Å", e.d.v, e.d.se, of});
        if (std::isfinite(e.size.v)) out.append({tx("Cristalliti") + n, "nm", e.size.v, e.size.se, of});
        if (std::isfinite(e.energy)) out.append({tx("Energia") + n, "eV", e.energy, NAN, of});
    }
    return out;
}

void PeaksWindow::logResult() {
    if (fit_.peaks.empty()) return mw_->status(tx("Trova o aggiungi prima almeno un picco."));
    const Technique kind = technique();
    struct C {
        ColumnRole role;
        QString name, unit;
        bool text;
    };
    using R = ColumnRole;
    const QString error = tx("Errore");
    std::vector<C> cols = {{R::X, tx("Analisi ").trimmed(), "", false}, {R::Label, tx("Ora"), "", true}, {R::Label, tx("Foglio"), "", true}, {R::Y, tx("Picco"), "", false},
                           {R::Y, tx("Posizione"), xUnit_, false}, {R::YErr, error, xUnit_, false}, {R::Y, tx("Altezza"), yUnit_, false}, {R::YErr, error, yUnit_, false},
                           {R::Y, tx("Area"), areaUnit(false), false}, {R::YErr, error, areaUnit(false), false}, {R::Y, "FWHM", xUnit_, false}, {R::YErr, error, xUnit_, false},
                           {R::Y, tx("Area relativa"), "%", false}, {R::Y, tx("Parte lorentziana"), "", false}};
    if (kind == Diffraction) {
        cols.push_back({R::Y, "d", "Å", false});
        cols.push_back({R::YErr, error, "Å", false});
        cols.push_back({R::Y, tx("Cristalliti"), "nm", false});
        cols.push_back({R::YErr, error, "nm", false});
    }
    if (kind == UvVis) cols.push_back({R::Y, tx("Energia"), "eV", false});
    // the same sheet as long as its columns say the same
    Worksheet* w = project_->sheet(logSheet_);
    if (w && (logKind_ != kind || w->columns.size() < cols.size())) w = nullptr;
    for (size_t k = 4; w && k < cols.size(); ++k)
        if (qs(w->columns[k].unit) != cols[k].unit) w = nullptr;
    if (!w) {
        w = project_->addSheet(tx("Risultati picchi"));
        logSheet_ = w->id;
        logCount_ = 0;
        logKind_ = kind;
        for (const C& c : cols) {
            Column& col = w->addColumn(c.role, ss(c.name), ss(c.unit));
            col.unitAuto = false;
            if (c.text) col.kind = sing::ColumnKind::Text;
        }
        fillSheets();
    }
    project_->beginEdit(w->id);
    double whole = 0;
    for (const auto& p : fit_.peaks) whole += std::fabs(p.area);
    ++logCount_;
    size_t r = w->rowCount();
    for (size_t i = 0; i < fit_.peaks.size(); ++i, ++r) {
        const auto& p = fit_.peaks[i];
        const Extra& e = extras_[i];
        w->columns[1].setText(r, ss(QTime::currentTime().toString("HH:mm:ss")));
        w->columns[2].setText(r, ss(sheet_->currentText()));
        std::vector<double> v = {p.x, p.seX, p.height, p.seHeight, p.area, p.seArea, p.fwhm, p.seFwhm, 100 * std::fabs(p.area) / whole, p.eta};
        if (kind == Diffraction) v.insert(v.end(), {e.d.v, e.d.se, e.size.v, e.size.se});
        if (kind == UvVis) v.push_back(e.energy);
        w->columns[0].setValue(r, logCount_);
        w->columns[3].setValue(r, static_cast<double>(i + 1));
        for (size_t k = 0; k < v.size(); ++k)
            if (std::isfinite(v[k])) w->columns[4 + k].setValue(r, v[k]);
    }
    project_->endEdit(w->id);
    mw_->analysisTouched(this);
    mw_->status(QString(tx("Picchi registrati nel foglio «%2»: %1.")).arg(fit_.peaks.size()).arg(qs(w->name)));
}

GraphWindow* PeaksWindow::curves() {
    if (fit_.peaks.empty()) {
        mw_->status(tx("Trova o aggiungi prima almeno un picco."));
        return nullptr;
    }
    const peaks::Fit f = fit_;  // the project changes: this window may compute again
    const bool withBase = baseline_->currentIndex() > 0;
    const std::string xu = ss(xUnit_), yu = ss(yUnit_);
    const Worksheet* from = project_->sheet(sheet_->currentData().toULongLong());
    auto name = [&](const QComboBox* c, const char* other) {
        const int i = c->currentIndex();
        return from && i >= 0 && i < static_cast<int>(from->columns.size()) ? qs(from->columns[static_cast<size_t>(i)].displayName()) : QString(other);
    };
    const QString xn = name(xCol_, "X"), yn = name(yCol_, "Y"), title = QString(tx("Picchi di %1")).arg(sheet_->currentText());
    Worksheet* w = project_->addSheet(title);
    using analysis::addCol;
    addCol(w, ColumnRole::X, xn, xu, f.x);
    addCol(w, ColumnRole::Y, yn, yu, f.y);
    QList<std::tuple<int, int, SeriesStyle>> series = {{0, 1, SeriesStyle::Line}};
    auto add = [&](const QString& n, const std::vector<double>& y) {
        addCol(w, ColumnRole::Y, n, yu, y);
        series.append({0, static_cast<int>(w->columns.size()) - 1, SeriesStyle::Line});
    };
    if (withBase) add(tx("Linea di base"), f.base);
    for (size_t i = 0; i < f.peaks.size(); ++i) {
        std::vector<double> y = f.peaks[i].y;
        for (size_t k = 0; k < y.size(); ++k) y[k] += f.base[k];
        add(QString(tx("Picco %1")).arg(i + 1), y);
    }
    add(tx("Fit"), f.fit);
    addCol(w, ColumnRole::Y, tx("Residui"), yu, f.residual);
    analysis::finish(*mw_, w);
    GraphWindow* g = analysis::graphOf(*mw_, w, title, series);
    analysis::redrawn(*mw_, g, [&](LayerSpec& L) {
        const int first = withBase ? 2 : 1, last = static_cast<int>(L.series.size()) - 1;
        for (int k = first; k < last; ++k) {
            const QColor c = seriesColor(k - first + 1);
            L.series[k].color = c;
            L.series[k].width = 1;
            L.series[k].fillTo = withBase ? 1 : -2;
            L.series[k].fillColor = QColor(c.red(), c.green(), c.blue(), 60);
            L.series[k].inLegend = last - first <= 6;
        }
        if (withBase) {
            L.series[1].color = QColor(255, 127, 14);
            L.series[1].pen = Qt::DashLine;
            L.series[1].width = 1.2;
        }
        L.series[last].color = kFitColor;
        L.series[last].width = 1.4;
    });
    return g;
}

// ------------------------------------------------------------------- state

QJsonObject PeaksWindow::state() {
    QJsonObject o;
    const quint64 sid = sheet_->currentData().toULongLong();
    o["sheet"] = QString::number(sid);
    const Worksheet* w = project_->sheet(sid);
    auto column = [&](const QComboBox* c) {
        const int i = c->currentIndex();
        return QString::number(w && i >= 0 && i < static_cast<int>(w->columns.size()) ? w->columns[static_cast<size_t>(i)].id : 0);
    };
    auto numbers = [](const std::vector<double>& v) {
        QJsonArray a;
        for (double x : v) a.append(x);
        return a;
    };
    o["x"] = column(xCol_);
    o["y"] = column(yCol_);
    o["xUnit"] = xUnit_;  // of the abscissas below
    o["yUnit"] = yUnit_;
    o["technique"] = technique_->currentIndex();
    o["radiation"] = radiation_->currentIndex() < static_cast<int>(peaks::radiations().size()) ? QString(peaks::radiations()[static_cast<size_t>(std::max(0, radiation_->currentIndex()))].name) : QString();
    o["lines"] = lines_->currentIndex();
    o["wavelength"] = wavelength_->value();
    o["scherrer"] = scherrer_->value();
    o["instrument"] = instrument_->value();
    o["lo"] = lo_->text();
    o["hi"] = hi_->text();
    o["down"] = down_->isChecked();
    o["baseline"] = baseline_->currentIndex();
    o["stiffness"] = stiffness_->value();
    o["points"] = numbers(points_);
    o["share"] = share_->value();
    o["shape"] = shape_->currentIndex();
    o["shared"] = shared_->isChecked();
    o["peaks"] = numbers(starts_);
    o["logSheet"] = QString::number(logSheet_);
    o["logCount"] = logCount_;
    o["logKind"] = logKind_;
    return o;
}

void PeaksWindow::restore(const QJsonObject& o) {
    logSheet_ = o["logSheet"].toString().toULongLong();
    logCount_ = o["logCount"].toInt();
    logKind_ = o["logKind"].toInt();
    starts_.clear();  // the fit is made once, at the end
    points_.clear();
    fillSheets();
    loading_ = true;
    const quint64 sid = o["sheet"].toString().toULongLong();
    sheet_->setCurrentIndex(sheet_->findData(QVariant::fromValue<quint64>(sid)));  // -1: the sheet is gone
    loading_ = false;
    fillColumns();
    loading_ = true;
    if (const Worksheet* w = project_->sheet(sid)) {
        auto column = [&](QComboBox* c, const char* key) {
            const quint64 id = o[key].toString().toULongLong();
            for (size_t k = 0; k < w->columns.size(); ++k)
                if (w->columns[k].id == id) c->setCurrentIndex(static_cast<int>(k));
        };
        column(xCol_, "x");
        column(yCol_, "y");
    }
    technique_->setCurrentIndex(std::clamp(o["technique"].toInt(), 0, 3));
    const auto& all = peaks::radiations();
    const QString r = o["radiation"].toString("Cu");
    const auto at = std::find_if(all.begin(), all.end(), [&](const auto& k) { return r == k.name; });
    radiation_->setCurrentIndex(static_cast<int>(at - all.begin()));  // the last: written by hand
    lines_->setCurrentIndex(std::clamp(o["lines"].toInt(), 0, 2));
    wavelength_->setValue(o["wavelength"].toDouble(1.540593));
    scherrer_->setValue(o["scherrer"].toDouble(0.9));
    instrument_->setValue(o["instrument"].toDouble());
    lo_->setText(o["lo"].toString());
    hi_->setText(o["hi"].toString());
    down_->setChecked(o["down"].toBool());
    baseline_->setCurrentIndex(std::clamp(o["baseline"].toInt(3), 0, 3));
    stiffness_->setValue(o["stiffness"].toDouble(25));
    share_->setValue(o["share"].toDouble(3));
    shape_->setCurrentIndex(std::clamp(o["shape"].toInt(2), 0, 2));
    shared_->setChecked(o["shared"].toBool());
    auto numbers = [](const QJsonValue& v) {
        std::vector<double> d;
        for (const auto& x : v.toArray()) d.push_back(x.toDouble());
        return d;
    };
    points_ = numbers(o["points"]);
    starts_ = numbers(o["peaks"]);
    loading_ = false;
    choicesShown();
    loadData();
}

QString PeaksWindow::debugState() const {
    QString s;
    QTextStream o(&s);
    o << technique_->currentText() << "; sheet \"" << sheet_->currentText() << "\", x " << xCol_->currentText() << ", y " << yCol_->currentText() << ", " << x_.size()
      << " points, interval \"" << lo_->text() << "\" to \"" << hi_->text() << "\"" << (down_->isChecked() ? ", down" : "") << "\n";
    o << "baseline " << baseline_->currentText() << ", stiffness " << stiffness_->value() << " %, " << points_.size() << " points; shape " << shape_->currentText()
      << (shared_->isChecked() ? ", shared width" : "") << "\n";
    if (technique() == Diffraction) o << "wavelength " << wavelength_->value() << ", " << lines_->currentText() << ", K " << scherrer_->value() << ", instrument " << instrument_->value() << "\n";
    for (const auto& p : fit_.peaks)
        o << "peak " << p.x << " +- " << p.seX << " height " << p.height << " area " << p.area << " fwhm " << p.fwhm << " eta " << p.eta << "\n";
    o << starts_.size() << " starts, R2 " << fit_.r2 << (error_.isEmpty() ? "" : ", ERROR " + error_) << (warning_.isEmpty() ? "" : ", " + warning_);
    return s;
}
