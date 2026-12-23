#include "app/ChromWindow.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

#include "app/CalibrationDialog.h"
#include "app/Lang.h"
#include "app/MainWindow.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"
#include "app/Settings.h"
#include "volt/volt.h"

using sing::Column;
using sing::Worksheet;
namespace chrom = sing::chrom;

namespace {
QString num(double v, int p = 5) { return std::isfinite(v) ? prefs::inSheet(QString::number(v, 'g', p)) : QString("—"); }
QString num(const std::optional<double>& v, int p = 4) { return v ? num(*v, p) : QString("—"); }

SeriesSpec curve(const std::vector<double>& x, const std::vector<double>& y, QColor c, double w) {
    SeriesSpec s;
    s.x = QVector<double>(x.begin(), x.end());
    s.y = QVector<double>(y.begin(), y.end());
    s.color = c;
    s.width = w;
    s.inLegend = false;
    return s;
}

enum Col { cCompound, cConc, cErr, cFrac, cTime, cArea, cHeight, cFwhm, cAsym, cRes, cPlates, cCount };
}  // namespace

// ============================================================ start dialog

ChromStartDialog::ChromStartDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tx("Nuova analisi cromatografica"));
    QSettings st;
    auto* tech = new QGroupBox(tx("Tipologia"));
    gas_ = new QRadioButton(tx("Gascromatografia (GC)"));
    liquid_ = new QRadioButton(tx("Cromatografia liquida (LC)"));
    auto* tl = new QVBoxLayout(tech);
    tl->addWidget(gas_);
    tl->addWidget(liquid_);
    auto* res = new QGroupBox(tx("Risultato"));
    conc_ = new QRadioButton(tx("Concentrazioni, dalle rette di taratura"));
    frac_ = new QRadioButton(tx("Frazioni molari, sulla somma totale dei composti"));
    auto* rl = new QVBoxLayout(res);
    rl->addWidget(conc_);
    rl->addWidget(frac_);
    vol_ = new QRadioButton(tx("Volumi, da rette in µL contro area (iniezioni di gas)"));
    rl->addWidget(vol_);
    (st.value("chrom/liquid").toBool() ? liquid_ : gas_)->setChecked(true);
    const int out = st.value("chrom/output", st.value("chrom/fractions").toBool() ? 1 : 0).toInt();
    (out == 2 ? vol_ : out == 1 ? frac_ : conc_)->setChecked(true);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(tech);
    lay->addWidget(res);
    lay->addWidget(bb);
}

chrom::Technique ChromStartDialog::technique() const { return liquid_->isChecked() ? chrom::Technique::Liquid : chrom::Technique::Gas; }
chrom::Output ChromStartDialog::output() const {
    return vol_->isChecked() ? chrom::Output::Volumes : frac_->isChecked() ? chrom::Output::MoleFractions : chrom::Output::Concentrations;
}

void ChromStartDialog::accept() {
    QSettings st;
    st.setValue("chrom/liquid", liquid_->isChecked());
    st.setValue("chrom/output", static_cast<int>(output()));
    QDialog::accept();
}

// ================================================================== window

ChromWindow::ChromWindow(MainWindow* mw, quint64 sheetId, QWidget* parent) : QWidget(parent), mw_(mw), project_(mw->project()) {
    auto* kindBox = new QGroupBox(tx("Analisi ").trimmed());
    technique_ = new QComboBox;
    technique_->addItems({tx("Gascromatografia (GC)"), tx("Cromatografia liquida (LC)")});
    mode_ = new QComboBox;
    mode_->addItems({tx("Concentrazioni"), tx("Frazioni molari"), tx("Volumi")});  // as chrom::Output
    auto* kf = new QFormLayout(kindBox);
    kf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    kf->addRow(tx("Tipologia:"), technique_);
    kf->addRow(tx("Risultato:"), mode_);
    kindForm_ = kf;
    injected_ = new QLineEdit;
    injected_->setPlaceholderText(tx("facoltativo"));
    injected_->setToolTip(tx("Con il volume iniettato (il loop o la siringa) le percentuali sono sul campione intero; senza, sulla somma dei composti."));
    injectedUnit_ = new QLineEdit("µL");
    injectedUnit_->setMaximumWidth(70);
    auto* inj = new QWidget;
    auto* il = new QHBoxLayout(inj);
    il->setContentsMargins(0, 0, 0, 0);
    il->addWidget(injected_, 1);
    il->addWidget(injectedUnit_);
    kf->addRow(tx("Volume iniettato:"), inj);
    internalConc_ = new QLineEdit;
    kf->addRow(tx("Conc. IS") + ":", internalConc_);

    auto* dataBox = new QGroupBox(tx("Dati"));
    sheet_ = new QComboBox;
    xCol_ = new QComboBox;
    yCol_ = new QComboBox;
    xUnit_ = new QLineEdit;
    yUnit_ = new QLineEdit;
    xUnit_->setToolTip(tx("Unità del tempo (presa dalla colonna; modificabile)"));
    yUnit_->setToolTip(tx("Unità del segnale (presa dalla colonna; modificabile)"));
    auto* df = new QFormLayout(dataBox);
    df->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    auto withUnit = [](QComboBox* c, QLineEdit* u) {
        auto* l = new QHBoxLayout;
        l->addWidget(c, 1);
        l->addWidget(u);
        u->setMaximumWidth(70);
        return l;
    };
    df->addRow(tx("Foglio:"), sheet_);
    df->addRow(tx("Tempo:"), withUnit(xCol_, xUnit_));
    df->addRow(tx("Segnale:"), withUnit(yCol_, yUnit_));

    auto* peakBox = new QGroupBox(tx("Picchi per punti"));
    linear_ = new QRadioButton(tx("Base lineare (2 punti)"));
    spline_ = new QRadioButton(tx("Spline (da 3 a 6 punti)"));
    linear_->setChecked(true);
    pick_ = new QPushButton;
    pick_->setCheckable(true);
    pickTops_ = new QPushButton;
    pickTops_->setCheckable(true);
    pickTops_->setToolTip(tx("Per picchi sovrapposti: clicca le cime dentro un picco già delimitato. Un altro clic sulla cima la toglie."));
    closeZone_ = new QPushButton(tx("Aggiungi il picco"));
    points_ = new QLabel;
    auto* undoPt = new QPushButton(tx("Togli l'ultimo"));
    method_ = new QComboBox;
    method_->addItems({tx("Integrazione"), tx("Fit gaussiano"), tx("Fit con coda (EMG)")});
    method_->setToolTip(tx("Con l'integrazione i picchi sovrapposti sono divisi alla valle; con i fit ognuno ha la sua curva."));
    auto* pl = new QVBoxLayout(peakBox);
    auto* r1 = new QHBoxLayout;
    r1->addWidget(linear_);
    r1->addWidget(spline_);
    pl->addLayout(r1);
    pl->addWidget(pick_);
    auto* r2 = new QHBoxLayout;
    r2->addWidget(points_, 1);
    r2->addWidget(undoPt);
    r2->addWidget(closeZone_);
    pl->addLayout(r2);
    pl->addWidget(pickTops_);
    auto* mf = new QFormLayout;
    mf->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    mf->addRow(tx("Aree:"), method_);
    pl->addLayout(mf);

    auto* calBox = new QGroupBox(tx("Taratura"));
    calibration_ = new QComboBox;
    auto* editCal = new QPushButton(tx("Rette e tempi di ritenzione…"));
    auto* cl = new QVBoxLayout(calBox);
    cl->addWidget(calibration_);
    cl->addWidget(editCal);
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setTextFormat(Qt::RichText);
    auto* logBtn = new QPushButton(tx("Registra nel foglio dei risultati"));
    logBtn->setStyleSheet("font-weight:bold");

    auto* left = new QWidget;
    auto* ll = new QVBoxLayout(left);
    for (QWidget* w : std::initializer_list<QWidget*>{kindBox, dataBox, peakBox, calBox, info_, logBtn}) ll->addWidget(w);
    ll->addStretch(1);
    auto* scroll = new QScrollArea;
    scroll->setWidget(left);
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(380);

    plot_ = new PlotWidget;
    graph_ = new GraphSpec;
    plot_->setGraph(graph_);
    table_ = new QTableWidget(0, cCount);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->verticalHeader()->setDefaultSectionSize(26);
    auto* remove = new QPushButton(tx("Elimina i picchi selezionati"));
    auto* clear = new QPushButton(tx("Elimina tutti"));
    auto* tb = new QHBoxLayout;
    tb->addWidget(remove);
    tb->addWidget(clear);
    tb->addStretch(1);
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

    connect(sheet_, &QComboBox::currentIndexChanged, this, [this] {
        if (!loading_) fillColumns();
    });
    for (QComboBox* c : {xCol_, yCol_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) loadData();
        });
    for (QComboBox* c : {technique_, mode_, calibration_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) refresh();
        });
    for (QLineEdit* e : {xUnit_, yUnit_, injected_, injectedUnit_, internalConc_}) connect(e, &QLineEdit::editingFinished, this, &ChromWindow::refresh);
    connect(method_, &QComboBox::currentIndexChanged, this, [this] {
        if (!loading_) computeAll();
    });
    connect(linear_, &QRadioButton::toggled, this, [this] {
        if (linear_->isChecked() && pending_.size() > 2) pending_.resize(2);
        if (!loading_) redraw();
    });
    connect(pick_, &QPushButton::toggled, this, [this](bool on) {
        if (on) pickTops_->setChecked(false);
        pickChanged();
    });
    connect(pickTops_, &QPushButton::toggled, this, [this](bool on) {
        if (on) pick_->setChecked(false);
        pickChanged();
    });
    connect(closeZone_, &QPushButton::clicked, this, &ChromWindow::finishZone);
    connect(undoPt, &QPushButton::clicked, this, [this] {
        // the point of the peak in progress, else the last peak closed
        if (!pending_.empty()) pending_.pop_back();
        else if (!zones_.empty()) zones_.pop_back();
        refresh();
    });
    connect(plot_, &PlotWidget::pointPicked, this, [this](int, double x, double) { addPoint(x); });
    connect(plot_, &PlotWidget::hover, mw_, &MainWindow::status);
    connect(plot_, &PlotWidget::exportRequested, this, [this] { ExportDialog::run(plot_, tx("cromatogramma"), this); });
    connect(remove, &QPushButton::clicked, this, &ChromWindow::removeSelected);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (zones_.empty() && pending_.empty()) return;
        if (QMessageBox::question(this, tx("Cromatografia"), tx("Eliminare tutti i picchi?")) != QMessageBox::Yes) return;
        zones_.clear();
        pending_.clear();
        refresh();
    });
    connect(editCal, &QPushButton::clicked, this, [this] {
        CalibrationDialog dlg(project_, calibration_->currentData().toULongLong(), this);
        if (dlg.exec() == QDialog::Accepted) setCalibration(dlg.selected());
    });
    connect(logBtn, &QPushButton::clicked, this, &ChromWindow::logResult);
    connect(project_, &Project::structureChanged, this, &ChromWindow::fillSheets);
    connect(project_, &Project::calibrationsChanged, this, &ChromWindow::fillCalibrations);
    connect(project_, &Project::sheetChanged, this, [this](quint64 id) {
        if (id == sheet_->currentData().toULongLong() && id != logSheet_) loadData();
    });
    connect(prefs::notifier(), &prefs::Notifier::changed, this, &ChromWindow::refresh);

    pickChanged();
    fillCalibrations();
    fillSheets();
    if (sheetId) setSource(sheetId);
}

ChromWindow::~ChromWindow() { delete graph_; }

void ChromWindow::pickChanged() {
    pick_->setText(pick_->isChecked() ? tx("■ Clic sul grafico: punti della base") : tx("▶ Clicca i punti della base"));
    pickTops_->setText(pickTops_->isChecked() ? tx("■ Clic sul grafico: cime sovrapposte") : tx("▶ Clicca le cime sovrapposte"));
    plot_->setPickMode(pick_->isChecked() || pickTops_->isChecked());
    plot_->setShowFrameHint(pick_->isChecked()      ? tx("Clic: inizio e fine di ogni picco, uno dopo l'altro")
                            : pickTops_->isChecked() ? tx("Clic: una cima dentro un picco già delimitato; un altro clic la toglie")
                                                     : QString());
}

// -------------------------------------------------------------------- data

void ChromWindow::fillSheets() {
    loading_ = true;
    const quint64 cur = sheet_->currentData().toULongLong();
    sheet_->clear();
    for (const auto& s : project_->sheets)
        if (s->id != logSheet_) sheet_->addItem(qs(s->name), QVariant::fromValue<quint64>(s->id));
    const int i = sheet_->findData(QVariant::fromValue<quint64>(cur));
    sheet_->setCurrentIndex(std::max(i, 0));
    loading_ = false;
    if (i < 0) fillColumns();
}

void ChromWindow::fillCalibrations() {
    const bool was = loading_;
    loading_ = true;
    const quint64 cur = calibration_->currentData().toULongLong();
    calibration_->clear();
    calibration_->addItem(tx("Nessuna"), QVariant::fromValue<quint64>(0));
    for (const auto& c : project_->calibrations) calibration_->addItem(c.name, QVariant::fromValue<quint64>(c.id));
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(cur))));
    loading_ = was;
    if (!loading_) refresh();
}

void ChromWindow::fillColumns() {
    loading_ = true;
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    xCol_->clear();
    yCol_->clear();
    if (w) {
        for (const Column& c : w->columns)
            for (QComboBox* b : {xCol_, yCol_}) b->addItem(QString("%1 — %2").arg(qs(c.name), qs(c.axisLabel())));
        const sing::Dim second = sing::parseUnit("s").unit.dim;
        int xi = -1, yi = -1;
        for (size_t k = 0; k < w->columns.size(); ++k) {
            const Column& c = w->columns[k];
            if (c.kind != sing::ColumnKind::Number) continue;
            const auto up = c.parsedUnit();
            if (xi < 0 && up.ok && up.unit.dim == second) xi = static_cast<int>(k);
            else if (yi < 0 && c.role == sing::ColumnRole::Y) yi = static_cast<int>(k);
        }
        if (xi < 0 && yi >= 0) xi = w->xFor(yi);
        xCol_->setCurrentIndex(std::max(xi, 0));
        yCol_->setCurrentIndex(yi >= 0 ? yi : std::min<int>(1, static_cast<int>(w->columns.size()) - 1));
    }
    loading_ = false;
    loadData();
}

void ChromWindow::setSource(quint64 sheetId, int xCol, int yCol) {
    const int i = sheet_->findData(QVariant::fromValue<quint64>(sheetId));
    if (i < 0) return;
    loading_ = true;
    sheet_->setCurrentIndex(i);
    loading_ = false;
    fillColumns();
    if (xCol < 0 || yCol < 0) return;
    loading_ = true;
    xCol_->setCurrentIndex(xCol);
    yCol_->setCurrentIndex(yCol);
    loading_ = false;
    loadData();
}

void ChromWindow::setMode(chrom::Technique t, chrom::Output o) {
    loading_ = true;
    technique_->setCurrentIndex(t == chrom::Technique::Liquid ? 1 : 0);
    mode_->setCurrentIndex(static_cast<int>(o));
    loading_ = false;
    refresh();
}

void ChromWindow::setInjected(const QString& value, const QString& unit) {
    injected_->setText(value);
    injectedUnit_->setText(unit);
    refresh();
}

chrom::Output ChromWindow::output() const { return static_cast<chrom::Output>(std::clamp(mode_->currentIndex(), 0, 2)); }

double ChromWindow::injected(QString* err) const {
    QString t = injected_->text().trimmed();
    if (t.isEmpty()) return NAN;
    bool ok = false;
    const double v = t.replace(',', '.').toDouble(&ok);
    const auto u = sing::parseUnit(ss(injectedUnit_->text().trimmed()));
    if (ok && std::isfinite(v) && v > 0 && u.ok && u.unit.dim == sing::parseUnit("L").unit.dim) return u.unit.toSI(v);
    if (err) *err = tx("Il volume iniettato non è valido: serve un numero maggiore di zero con un'unità di volume.");
    return NAN;
}

void ChromWindow::setMethod(chrom::Method m) { method_->setCurrentIndex(static_cast<int>(m)); }

void ChromWindow::setCalibration(quint64 id) {
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(id))));
    refresh();
}

void ChromWindow::loadData() {
    x_.clear();
    y_.clear();
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    if (w && xCol_->currentIndex() >= 0 && yCol_->currentIndex() >= 0) {
        const Column& cx = w->columns[static_cast<size_t>(xCol_->currentIndex())];
        const Column& cy = w->columns[static_cast<size_t>(yCol_->currentIndex())];
        xUnit_->setText(qs(cx.unit));
        yUnit_->setText(qs(cy.unit));
        std::vector<std::pair<double, double>> p;
        for (size_t i = 0; i < std::min(cx.data.size(), cy.data.size()); ++i)
            if (!cx.isOut(i) && !cy.isOut(i) && std::isfinite(cx.data[i]) && std::isfinite(cy.data[i])) p.push_back({cx.data[i], cy.data[i]});
        std::stable_sort(p.begin(), p.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [a, b] : p) {
            x_.push_back(a);
            y_.push_back(b);
        }
    }
    plot_->autoscale();
    computeAll();  // the same points on the new curve
}

// ------------------------------------------------------------------- peaks

void ChromWindow::computeZone(ZoneState& z) {
    z.error.clear();
    z.result = {};
    if (x_.empty()) return;
    try {
        z.result = chrom::analyse(x_, y_, z.zone, static_cast<chrom::Method>(method_->currentIndex()));
    } catch (const std::exception& e) {
        z.error = qs(e.what());
    }
    if (z.error.isEmpty()) z.chosen.resize(z.result.peaks.size());
}

void ChromWindow::computeAll() {
    for (ZoneState& z : zones_) computeZone(z);
    refresh();
}

void ChromWindow::addZone(const std::vector<double>& base, const std::vector<double>& tops) {
    ZoneState z;
    z.zone = {base, tops};
    std::sort(z.zone.base.begin(), z.zone.base.end());
    computeZone(z);
    zones_.push_back(std::move(z));
    std::stable_sort(zones_.begin(), zones_.end(), [](const auto& a, const auto& b) { return a.zone.base.front() < b.zone.base.front(); });
    refresh();
}

void ChromWindow::finishZone() {
    if (pending_.size() < 2) return;
    const std::vector<double> p = std::exchange(pending_, {});
    addZone(p);
}

void ChromWindow::addPoint(double x) {
    if (x_.empty()) return;
    std::vector<double> px, py;
    sing::volt::snapAnchors(x_, y_, {x}, px, py);
    if (pickTops_->isChecked()) {
        for (ZoneState& z : zones_) {
            const double a = z.zone.base.front(), b = z.zone.base.back();
            if (px[0] <= a || px[0] >= b) continue;
            auto& t = z.zone.tops;
            const auto near = std::find_if(t.begin(), t.end(), [&](double v) { return std::fabs(v - px[0]) < 0.015 * (b - a); });
            if (near != t.end()) t.erase(near);
            else t.push_back(px[0]);
            std::sort(t.begin(), t.end());
            z.chosen.clear();  // the peaks are others
            computeZone(z);
            refresh();
            return;
        }
        mw_->status(tx("Clicca dentro un picco già delimitato con i punti della base."));
        return;
    }
    if (std::find(pending_.begin(), pending_.end(), px[0]) != pending_.end()) return;
    if (pending_.size() < 6) pending_.push_back(px[0]);
    if (linear_->isChecked() && pending_.size() >= 2) finishZone();
    else redraw();
}

void ChromWindow::removeSelected() {
    std::set<size_t> gone;
    for (const QModelIndex& i : table_->selectionModel()->selectedRows())
        if (i.row() < static_cast<int>(rows_.size())) gone.insert(rows_[static_cast<size_t>(i.row())].zone);
    if (gone.empty()) return mw_->status(tx("Seleziona nella tabella i picchi da eliminare."));
    for (auto it = gone.rbegin(); it != gone.rend(); ++it) zones_.erase(zones_.begin() + static_cast<long>(*it));
    refresh();
}

// ----------------------------------------------------------------- results

QString ChromWindow::compoundName(const Row& r) const {
    const CalibrationSpec* c = project_->calibration(calibration_->currentData().toULongLong());
    return c && r.q.compound >= 0 ? qs(c->data.compounds[static_cast<size_t>(r.q.compound)].name) : QString();
}

QString ChromWindow::areaUnit() const {
    return qs((sing::parseUnit(ss(yUnit_->text())).unit * sing::parseUnit(ss(xUnit_->text())).unit).pretty());
}

void ChromWindow::refresh() {
    rows_.clear();
    fractionError_.clear();
    QStringList notes;
    for (size_t z = 0; z < zones_.size(); ++z) {
        if (!zones_[z].error.isEmpty())
            notes << QString(tx("Picco da %1 a %2: %3")).arg(num(zones_[z].zone.base.front(), 4), num(zones_[z].zone.base.back(), 4), zones_[z].error);
        for (size_t k = 0; k < zones_[z].result.peaks.size(); ++k) rows_.push_back({z, k, zones_[z].result.peaks[k], {}, NAN});
    }
    std::stable_sort(rows_.begin(), rows_.end(), [](const Row& a, const Row& b) { return a.peak.time < b.peak.time; });
    const auto tu = sing::parseUnit(ss(xUnit_->text())), su = sing::parseUnit(ss(yUnit_->text()));
    if (!tu.ok) notes << tx("Unità del tempo non riconosciuta: ") + qs(tu.error);
    if (!su.ok) notes << tx("Unità del segnale non riconosciuta: ") + qs(su.error);
    if (const CalibrationSpec* c = project_->calibration(calibration_->currentData().toULongLong()); c && tu.ok && su.ok) {
        std::vector<chrom::Peak> peaks;
        std::vector<int> chosen;
        for (const Row& r : rows_) {
            peaks.push_back(r.peak);
            const QString& n = zones_[r.zone].chosen[r.index];
            int k = n == "-" ? chrom::kNobody : chrom::kAuto;
            for (size_t i = 0; i < c->data.compounds.size(); ++i)
                if (!n.isEmpty() && qs(c->data.compounds[i].name) == n) k = static_cast<int>(i);
            chosen.push_back(k);
        }
        const auto q = chrom::quantify(peaks, tu.unit, su.unit, c->data, chosen, quantities::internalConc(internalConc_));
        std::string err;
        const bool volumes = output() == chrom::Output::Volumes;
        QString badVolume;
        const double whole = volumes ? injected(&badVolume) : NAN;
        auto f = volumes ? chrom::volumeFractions(q, c->data, whole, &err)
                         : chrom::moleFractions(q, c->data, technique_->currentIndex() == 1 ? chrom::Technique::Liquid : chrom::Technique::Gas, &err);
        if (!badVolume.isEmpty()) {  // not silently on the sum
            notes << badVolume;
            std::fill(f.begin(), f.end(), NAN);
        }
        int unknown = 0;
        for (size_t i = 0; i < rows_.size(); ++i) {
            rows_[i].q = q[i];
            rows_[i].fraction = f[i];
            unknown += q[i].compound < 0;
        }
        if (!tu.unit.isPlain() && !tu.unit.compatible(sing::parseUnit("s").unit)) notes << tx("L'asse del tempo non è in un'unità di tempo.");
        if (output() == chrom::Output::Concentrations &&
            std::any_of(q.begin(), q.end(), [&](const chrom::Quantity& k) {
                return k.compound >= 0 && sing::parseUnit(c->data.compounds[static_cast<size_t>(k.compound)].concUnit).unit.dim == sing::parseUnit("L").unit.dim;
            }))
            notes << tx("La taratura è in volume: scegli «Volumi» come risultato.");
        if (volumes && std::accumulate(f.begin(), f.end(), 0.0, [](double a, double b) { return std::isfinite(b) ? a + b : a; }) > 1.0001)
            notes << tx("La somma dei volumi supera il volume iniettato.");
        if (output() != chrom::Output::Concentrations) {
            fractionError_ = qs(err);
            if (!err.empty()) notes << qs(err);
            if (unknown && !std::isfinite(whole)) notes << QString(tx("Picchi senza composto, esclusi dalla somma delle frazioni: %1.")).arg(unknown);
        }
        quantities::remarks(q, c->data, notes);
    } else if (!c && !rows_.empty()) {
        notes << tx("Scegli una taratura per avere i composti e le concentrazioni.");
    }
    for (QString& n : notes) n = n.toHtmlEscaped();
    info_->setText(notes.isEmpty() ? QString() : "<span style='color:#a60'>" + notes.join("<br>") + "</span>");
    fillTable();
    redraw();
}

void ChromWindow::fillTable() {
    const CalibrationSpec* c = project_->calibration(calibration_->currentData().toULongLong());
    const QString t = xUnit_->text().trimmed(), s = yUnit_->text().trimmed(), a = areaUnit();
    auto head = [](const QString& n, const QString& u) { return u.isEmpty() ? n : n + "\n(" + u + ")"; };
    const bool volumes = output() == chrom::Output::Volumes;
    kindForm_->setRowVisible(2, volumes);
    quantities::internalField(kindForm_, internalConc_, c ? &c->data : nullptr);
    table_->setHorizontalHeaderLabels({tx("Composto"), volumes ? tx("Volume") : tx("Concentrazione"), "±",
                                       volumes ? tx("% in volume") + "\n" + (injected_->text().trimmed().isEmpty() ? tx("(sulla somma)") : tx("(sull'iniettato)"))
                                               : tx("Frazione") + "\n" + tx("molare (%)"), head(tx("t ritenzione"), t), head(tx("Area"), a), head(tx("Altezza"), s), head("FWHM", t),
                                       tx("Asimmetria") + "\n(10 %)", tx("Risoluzione"), tx("Piatti") + "\n" + tx("teorici")});
    table_->setRowCount(static_cast<int>(rows_.size()));
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        const Row& r = rows_[static_cast<size_t>(i)];
        const chrom::Peak& p = r.peak;
        auto* who = new QComboBox;
        const QString chosen = zones_[r.zone].chosen[r.index], found = chosen.isEmpty() ? compoundName(r) : QString();
        who->addItem(found.isEmpty() ? tx("(automatico)") : found, "");
        who->addItem(tx("nessuno"), "-");
        if (c)
            for (const auto& k : c->data.compounds) who->addItem(qs(k.name), qs(k.name));
        who->setCurrentIndex(std::max(0, chosen.isEmpty() ? 0 : who->findData(chosen)));
        who->setEnabled(c != nullptr);
        connect(who, &QComboBox::activated, this, [this, who, zone = r.zone, index = r.index] {
            const QString n = who->currentData().toString();
            // the table is made again: not from inside its own box
            QTimer::singleShot(0, this, [this, zone, index, n] {
                if (zone >= zones_.size() || index >= zones_[zone].chosen.size()) return;
                if (n != "-" && !n.isEmpty())  // a compound is one peak only
                    for (ZoneState& z : zones_) std::replace(z.chosen.begin(), z.chosen.end(), n, QString());
                zones_[zone].chosen[index] = n;
                refresh();
            });
        });
        table_->setCellWidget(i, cCompound, who);
        const std::optional<double> rs = i > 0 ? chrom::resolution(rows_[static_cast<size_t>(i - 1)].peak, p) : std::nullopt;
        const QString unit = c && r.q.compound >= 0 ? qs(c->data.compounds[static_cast<size_t>(r.q.compound)].concUnit) : QString();
        const bool have = std::isfinite(r.q.conc);
        const QString cells[] = {"", have ? num(r.q.conc) + " " + unit : QString("—"), have && r.q.seConc > 0 ? num(r.q.seConc, 2) : QString("—"),
                                 std::isfinite(r.fraction) ? num(100 * r.fraction, 4) : QString("—"),
                                 num(p.time), num(p.area), num(p.height, 4), num(p.fwhm), num(p.asymmetry, 3), num(rs, 3),
                                 p.plates ? QString::number(std::lround(*p.plates)) : QString("—")};
        for (int k = 1; k < cCount; ++k) {
            auto* it = new QTableWidgetItem(cells[k]);
            it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (k == cConc) quantities::show(it, r.q);
            table_->setItem(i, k, it);
        }
    }
    table_->setColumnHidden(cFrac, output() == chrom::Output::Concentrations);
    table_->resizeColumnsToContents();
    table_->setColumnWidth(cCompound, 150);
    table_->setColumnWidth(cConc, std::max(120, table_->columnWidth(cConc)));
}

void ChromWindow::redraw() {
    // the view stays where it was zoomed
    const LayerSpec old = graph_->layers[0];
    *graph_ = GraphSpec{};
    LayerSpec& L = graph_->layers[0];
    L.x = old.x;
    L.y = old.y;
    const QString t = xUnit_->text().trimmed(), s = yUnit_->text().trimmed();
    L.x.title = tx("Tempo") + (t.isEmpty() ? "" : " (" + t + ")");
    L.y.title = tx("Segnale") + (s.isEmpty() ? "" : " (" + s + ")");
    L.legend = false;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const chrom::Peak& p = rows_[i].peak;
        const QColor c = seriesColor(static_cast<int>(i) + 1);
        SeriesSpec area = curve(p.x, p.y, c, 1.2);
        if (zones_[rows_[i].zone].result.fit.empty()) area.pen = Qt::NoPen;
        area.fillTo = static_cast<int>(L.series.size()) + 1;  // its baseline, next
        area.fillColor = QColor(c.red(), c.green(), c.blue(), 70);
        L.series.append(area);
        SeriesSpec base = curve(p.x, p.base, QColor(255, 127, 14), 1.2);
        base.pen = Qt::DashLine;
        L.series.append(base);
    }
    L.series.append(curve(x_, y_, QColor(31, 119, 180), 1.6));
    for (const ZoneState& z : zones_)
        if (!z.result.fit.empty()) {
            SeriesSpec fit = curve(z.result.x, z.result.fit, QColor(214, 39, 40), 1.2);
            fit.pen = Qt::DashLine;
            L.series.append(fit);
        }
    auto points = [&](const std::vector<double>& xs, QColor c, SymbolShape shape, double size) {
        if (xs.empty() || x_.empty()) return;
        std::vector<double> px, py;
        sing::volt::snapAnchors(x_, y_, xs, px, py);
        SeriesSpec m = curve(px, py, c, 1);
        m.style = SeriesStyle::Scatter;
        m.symbol = shape;
        m.symbolSize = size;
        L.series.append(m);
    };
    for (const ZoneState& z : zones_) {
        std::vector<double> on;  // the points lie on the baseline
        for (double b : z.zone.base) {
            const auto& rx = z.result.x;
            if (rx.empty()) break;
            size_t k = 0;
            for (size_t i = 1; i < rx.size(); ++i)
                if (std::fabs(rx[i] - b) < std::fabs(rx[k] - b)) k = i;
            on.push_back(z.result.base[k]);
        }
        if (on.size() == z.zone.base.size()) {
            SeriesSpec m = curve(z.zone.base, on, QColor(214, 39, 40), 1);
            m.style = SeriesStyle::Scatter;
            m.symbol = SymbolShape::Diamond;
            m.symbolSize = 7;
            L.series.append(m);
        } else {
            points(z.zone.base, QColor(214, 39, 40), SymbolShape::Diamond, 7);
        }
        points(z.zone.tops, QColor(90, 60, 150), SymbolShape::Triangle, 8);
    }
    points(pending_, QColor(214, 39, 40), SymbolShape::Diamond, 10);
    for (size_t i = 0; i < rows_.size(); ++i) {
        const chrom::Peak& p = rows_[i].peak;
        // over the signal, where the peak is
        const size_t k = static_cast<size_t>(std::min_element(x_.begin(), x_.end(), [&](double a, double b) {
                             return std::fabs(a - p.time) < std::fabs(b - p.time); }) - x_.begin());
        if (k >= x_.size()) continue;
        SeriesSpec name = curve({p.time}, {y_[k]}, seriesColor(static_cast<int>(i) + 1), 0);
        name.pen = Qt::NoPen;
        const QString n = compoundName(rows_[i]);
        name.text = n.isEmpty() ? prefs::inGraph(QString::number(p.time, 'g', 4)) : n;
        L.series.append(name);
    }
    points_->setText(pending_.empty() ? QString(tx("Picchi: %1")).arg(rows_.size())
                                      : QString(tx("Punti: %1 di %2")).arg(pending_.size()).arg(linear_->isChecked() ? "2" : "3–6"));
    closeZone_->setVisible(spline_->isChecked());
    closeZone_->setEnabled(pending_.size() >= 3);
    plot_->update();
    mw_->analysisTouched(this);
}

bool ChromWindow::covered(const ZoneState& z) const {
    if (x_.empty()) return false;
    const double slack = 0.005 * (x_.back() - x_.front());
    return z.zone.base.front() >= x_.front() - slack && z.zone.base.back() <= x_.back() + slack;
}

bool ChromWindow::run(const std::function<bool(int, int)>&, QString* err) {
    computeAll();
    for (const ZoneState& z : zones_)
        if (!covered(z) && err->isEmpty()) *err = tx("i punti della linea di base sono fuori dai dati");
        else if (!z.error.isEmpty() && err->isEmpty())
            *err = QString(tx("Picco da %1 a %2: %3")).arg(num(z.zone.base.front(), 4), num(z.zone.base.back(), 4), z.error);
    if (rows_.empty() && err->isEmpty()) *err = tx("Delimita prima almeno un picco.");
    if (err->isEmpty() && !fractionError_.isEmpty()) *err = fractionError_;
    if (err->isEmpty()) {
        QStringList below;
        for (const Row& r : rows_)
            if (r.q.level != chrom::Quantity::Quantified || !r.q.error.empty()) below << compoundName(r) + " " + quantities::note(r.q);
        *err = below.join("; ");
    }
    return !rows_.empty();
}

QVector<QPair<QString, Picture*>> ChromWindow::pictures() const { return {{tx("Grafico"), plot_}}; }

QVector<AnalysisResult> ChromWindow::results() const {
    QVector<AnalysisResult> out;
    const CalibrationSpec* cal = project_->calibration(calibration_->currentData().toULongLong());
    const QString tu = xUnit_->text().trimmed();
    const QString au = qs((sing::parseUnit(ss(yUnit_->text().trimmed())).unit * sing::parseUnit(ss(tu)).unit).symbol());
    for (const Row& r : rows_) {
        if (!covered(zones_[r.zone])) continue;
        // without a compound, the place of the peak among those delimited
        QString n = compoundName(r);
        if (n.isEmpty()) n = QString(tx("picco %1")).arg(r.zone + 1) + (zones_[r.zone].result.peaks.size() > 1 ? "." + QString::number(r.index + 1) : QString());
        out.append({tx("t ritenzione") + " " + n, tu, r.peak.time, NAN, n});
        out.append({tx("Area") + " " + n, au, r.peak.area, NAN, n});
        if (std::isfinite(r.q.conc) && !r.q.internal)
            out.append({(output() == chrom::Output::Volumes ? tx("Volume") : tx("Concentrazione")) + " " + n,
                        qs(cal->data.compounds[static_cast<size_t>(r.q.compound)].concUnit), r.q.conc, r.q.seConc > 0 ? r.q.seConc : NAN, n});
        if (output() != chrom::Output::Concentrations && std::isfinite(r.fraction))
            out.append({(output() == chrom::Output::Volumes ? tx("Frazione in volume") : tx("Frazione molare")) + " " + n, "%", 100 * r.fraction, NAN, n});
    }
    return out;
}

void ChromWindow::logResult() {
    if (rows_.empty()) return mw_->status(tx("Delimita prima almeno un picco."));
    const CalibrationSpec* cal = project_->calibration(calibration_->currentData().toULongLong());
    const bool frac = output() != chrom::Output::Concentrations, volumes = output() == chrom::Output::Volumes;
    const QString tu = xUnit_->text().trimmed(), su = yUnit_->text().trimmed();
    const QString au = qs((sing::parseUnit(ss(su)).unit * sing::parseUnit(ss(tu)).unit).symbol());
    QString cu;  // the unit of the column: the first concentration's
    for (const Row& r : rows_)
        if (cu.isEmpty() && std::isfinite(r.q.conc)) cu = qs(cal->data.compounds[static_cast<size_t>(r.q.compound)].concUnit);
    enum { N, Hour, Sheet, Name, Time, Area, Height, Fwhm, Asym, Res, Plates, Conc, Err, Unit, Frac, Count, Injected = Count };
    // a value in the unit of its column; false when it cannot be converted
    auto fits = [](const Column& c, const QString& unit) {
        return sing::parseUnit(ss(unit)).unit.compatible(c.parsedUnit().unit) && ss(unit).empty() == c.unit.empty();
    };
    Worksheet* w = project_->sheet(logSheet_);
    if (w && (logVolumes_ != volumes || w->columns.size() < Count + (volumes ? 2 : 1) || !fits(w->columns[Time], tu) || !fits(w->columns[Area], au) || !fits(w->columns[Height], su))) w = nullptr;
    if (!w) {
        w = project_->addSheet(volumes ? tx("Volumi cromatografia") : tx("Risultati cromatografia"));
        logSheet_ = w->id;
        logCount_ = 0;
        logVolumes_ = volumes;
        using R = sing::ColumnRole;
        struct C {
            R role;
            QString name, unit;
            bool text;
        };
        std::vector<C> cols = {{R::X, tx("Analisi ").trimmed(), "", false}, {R::Label, tx("Ora"), "", true}, {R::Label, tx("Foglio"), "", true},
                                     {R::Label, tx("Composto"), "", true}, {R::Y, tx("t ritenzione"), tu, false}, {R::Y, tx("Area"), au, false},
                                     {R::Y, tx("Altezza"), su, false}, {R::Y, "FWHM", tu, false}, {R::Y, tx("Asimmetria"), "", false},
                                     {R::Y, tx("Risoluzione"), "", false}, {R::Y, tx("Piatti teorici"), "", false},
                                     {R::Y, volumes ? tx("Volume") : tx("Concentrazione"), "", false}, {R::YErr, tx("Errore"), "", false},
                                     {R::Label, volumes ? tx("Unità del volume") : tx("Unità conc."), "", true},
                                     {R::Y, volumes ? tx("Frazione in volume") : tx("Frazione molare"), "%", false}};
        if (volumes) cols.push_back({R::Y, tx("Volume iniettato"), "µL", false});
        cols.push_back({R::Label, tx("Nota"), "", true});
        for (const C& c : cols) {
            Column& col = w->addColumn(c.role, ss(c.name), ss(c.unit));
            col.unitAuto = false;
            if (c.text) col.kind = sing::ColumnKind::Text;
        }
        fillSheets();
    }
    project_->beginEdit(w->id);
    auto& c = w->columns;
    if (c[Conc].unit.empty() && c[Conc].data.empty() && !cu.isEmpty()) c[Conc].unit = c[Err].unit = ss(cu);
    auto put = [&](int col, size_t r, double v, const QString& unit) {
        if (std::isfinite(v)) c[static_cast<size_t>(col)].setValue(r, sing::convertValue(v, sing::parseUnit(ss(unit)).unit, c[static_cast<size_t>(col)].parsedUnit().unit));
    };
    ++logCount_;
    size_t r = w->rowCount();
    int mixed = 0;
    for (size_t i = 0; i < rows_.size(); ++i, ++r) {
        const Row& row = rows_[i];
        const chrom::Peak& p = row.peak;
        c[N].setValue(r, logCount_);
        c[Hour].setText(r, ss(QTime::currentTime().toString("HH:mm:ss")));
        c[Sheet].setText(r, ss(sheet_->currentText()));
        c[Name].setText(r, ss(compoundName(row)));
        put(Time, r, p.time, tu);
        put(Area, r, p.area, au);
        put(Height, r, p.height, su);
        if (p.fwhm) put(Fwhm, r, *p.fwhm, tu);
        if (p.asymmetry) c[Asym].setValue(r, *p.asymmetry);
        if (i > 0)
            if (const auto rs = chrom::resolution(rows_[i - 1].peak, p)) c[Res].setValue(r, *rs);
        if (p.plates) c[Plates].setValue(r, *p.plates);
        if (std::isfinite(row.q.conc)) {
            // another quantity than the column's keeps its own number: the unit is written beside
            const QString u = qs(cal->data.compounds[static_cast<size_t>(row.q.compound)].concUnit);
            if (sing::parseUnit(ss(u)).unit.compatible(c[Conc].parsedUnit().unit)) {
                put(Conc, r, row.q.conc, u);
                if (row.q.seConc > 0) put(Err, r, row.q.seConc, u);
                c[Unit].setText(r, c[Conc].unit);
            } else {
                ++mixed;
                c[Unit].setText(r, ss(num(row.q.conc) + " " + u));
            }
        }
        if (frac && std::isfinite(row.fraction)) c[Frac].setValue(r, 100 * row.fraction);
        if (const QString n = quantities::note(row.q); !n.isEmpty()) c[Count + (volumes ? 1 : 0)].setText(r, ss(n));
        if (volumes)
            if (const double v = injected(); std::isfinite(v)) c[Injected].setValue(r, c[Injected].parsedUnit().unit.fromSI(v));
    }
    project_->endEdit(w->id);
    mw_->analysisTouched(this);
    mw_->status(mixed ? QString(tx("Valori in un'altra grandezza, scritti nella colonna dell'unità: %1.")).arg(mixed)
                      : QString(tx("Picchi registrati nel foglio «%2»: %1.")).arg(rows_.size()).arg(qs(w->name)));
}

// ------------------------------------------------------------------- state

QJsonObject ChromWindow::state() {
    QJsonObject o;
    const quint64 sid = sheet_->currentData().toULongLong();
    o["sheet"] = QString::number(sid);
    Worksheet* w = project_->sheet(sid);
    auto column = [&](QComboBox* c) {
        const int i = c->currentIndex();
        return QString::number(w && i >= 0 && i < static_cast<int>(w->columns.size()) ? w->columns[static_cast<size_t>(i)].id : 0);
    };
    o["x"] = column(xCol_);
    o["y"] = column(yCol_);
    o["xUnit"] = xUnit_->text();
    o["yUnit"] = yUnit_->text();
    o["liquid"] = technique_->currentIndex() == 1;
    o["output"] = mode_->currentIndex();
    o["injected"] = injected_->text();
    o["injectedUnit"] = injectedUnit_->text();
    o["internalConc"] = internalConc_->text();
    o["logVolumes"] = logVolumes_;
    o["spline"] = spline_->isChecked();
    o["method"] = method_->currentIndex();
    o["calibration"] = QString::number(calibration_->currentData().toULongLong());
    auto numbers = [](const std::vector<double>& v) {
        QJsonArray a;
        for (double x : v) a.append(x);
        return a;
    };
    QJsonArray zs;
    for (const ZoneState& z : zones_) {
        QJsonArray names;
        for (const QString& n : z.chosen) names.append(n);
        zs.append(QJsonObject{{"base", numbers(z.zone.base)}, {"tops", numbers(z.zone.tops)}, {"compounds", names}});
    }
    o["zones"] = zs;
    o["pending"] = numbers(pending_);
    o["logSheet"] = QString::number(logSheet_);
    o["logCount"] = logCount_;
    return o;
}

void ChromWindow::restore(const QJsonObject& o) {
    logSheet_ = o["logSheet"].toString().toULongLong();
    logCount_ = o["logCount"].toInt();
    zones_.clear();
    fillSheets();
    loading_ = true;
    const quint64 sid = o["sheet"].toString().toULongLong();
    sheet_->setCurrentIndex(sheet_->findData(QVariant::fromValue<quint64>(sid)));  // -1: the sheet is gone
    loading_ = false;
    fillColumns();
    loading_ = true;
    if (Worksheet* w = project_->sheet(sid)) {
        auto column = [&](QComboBox* c, const char* key) {
            const quint64 id = o[key].toString().toULongLong();
            for (size_t k = 0; k < w->columns.size(); ++k)
                if (w->columns[k].id == id) c->setCurrentIndex(static_cast<int>(k));
        };
        column(xCol_, "x");
        column(yCol_, "y");
    }
    technique_->setCurrentIndex(o["liquid"].toBool() ? 1 : 0);
    mode_->setCurrentIndex(std::clamp(o["output"].toInt(o["fractions"].toBool() ? 1 : 0), 0, 2));  // "fractions": 0.3.0
    injected_->setText(o["injected"].toString());
    injectedUnit_->setText(o["injectedUnit"].toString("µL"));
    internalConc_->setText(o["internalConc"].toString());
    logVolumes_ = o["logVolumes"].toBool();
    (o["spline"].toBool() ? spline_ : linear_)->setChecked(true);
    method_->setCurrentIndex(std::clamp(o["method"].toInt(), 0, 2));
    calibration_->setCurrentIndex(std::max(0, calibration_->findData(QVariant::fromValue<quint64>(o["calibration"].toString().toULongLong()))));
    auto numbers = [](const QJsonValue& v) {
        std::vector<double> d;
        for (const auto& x : v.toArray()) d.push_back(x.toDouble());
        return d;
    };
    for (const auto& v : o["zones"].toArray()) {
        ZoneState z;
        z.zone = {numbers(v.toObject()["base"]), numbers(v.toObject()["tops"])};
        for (const auto& n : v.toObject()["compounds"].toArray()) z.chosen.push_back(n.toString());
        if (z.zone.base.size() >= 2) zones_.push_back(z);
    }
    pending_ = numbers(o["pending"]);
    loading_ = false;
    loadData();  // takes the units of the columns: those of the analysis come after
    if (o.contains("xUnit")) {
        xUnit_->setText(o["xUnit"].toString());
        yUnit_->setText(o["yUnit"].toString());
        refresh();
    }
}

QString ChromWindow::debugState() const {
    QString s;
    QTextStream o(&s);
    o << technique_->currentText() << ", " << mode_->currentText() << ", " << method_->currentText() << "; sheet \"" << sheet_->currentText()
      << "\", t " << xCol_->currentText() << " [" << xUnit_->text() << "], signal " << yCol_->currentText() << " [" << yUnit_->text() << "], "
      << x_.size() << " points; injected \"" << injected_->text() << "\" [" << injectedUnit_->text() << "]; calibration \"" << calibration_->currentText() << "\"\n";
    for (const ZoneState& z : zones_) {
        o << "zone";
        for (double b : z.zone.base) o << " " << b;
        o << ", tops";
        for (double t : z.zone.tops) o << " " << t;
        o << (z.error.isEmpty() ? ", R2 " + QString::number(z.result.r2) : ", ERROR " + z.error) << "\n";
    }
    for (const Row& r : rows_)
        o << "peak " << r.peak.time << " area " << r.peak.area << " height " << r.peak.height << " \"" << compoundName(r) << "\" conc " << r.q.conc
          << " fraction " << r.fraction << " " << qs(r.q.error) << "\n";
    if (!fractionError_.isEmpty()) o << "fractions: " << fractionError_ << "\n";
    o << "in progress: " << pending_.size() << " points";
    return s;
}
