#include "app/Lang.h"
#include "app/Settings.h"
#include "app/VoltWindow.h"

#include <QJsonArray>
#include <QTextStream>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/MainWindow.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"

using sing::Column;
using sing::Worksheet;
namespace volt = sing::volt;

namespace {
QString num(double v, int p = 4) { return std::isfinite(v) ? QString::number(v, 'g', p) : QString("n/d"); }
SeriesSpec line(const QString& n, const std::vector<double>& x, const std::vector<double>& y, QColor c, double w = 1.6) {
    SeriesSpec s;
    s.name = n;
    s.x = QVector<double>(x.begin(), x.end());
    s.y = QVector<double>(y.begin(), y.end());
    s.color = c;
    s.width = w;
    return s;
}
}  // namespace

VoltWindow::VoltWindow(MainWindow* mw, quint64 sheetId, QWidget* parent)
    : QWidget(parent), mw_(mw), project_(mw->project()) {
    auto* dataBox = new QGroupBox(tx("Dati"));
    sheet_ = new QComboBox;
    xCol_ = new QComboBox;
    yCol_ = new QComboBox;
    xUnit_ = new QLineEdit;
    yUnit_ = new QLineEdit;
    xUnit_->setPlaceholderText("V");
    yUnit_->setPlaceholderText("A");
    xUnit_->setToolTip(tx("Unità del potenziale usata nel calcolo (presa dalla colonna; modificabile)"));
    yUnit_->setToolTip(tx("Unità della corrente usata nel calcolo (presa dalla colonna; modificabile)"));
    auto* df = new QFormLayout(dataBox);
    df->addRow(tx("Foglio:"), sheet_);
    auto* xr = new QHBoxLayout;
    xr->addWidget(xCol_, 1);
    xr->addWidget(xUnit_);
    xUnit_->setMaximumWidth(70);
    auto* yr = new QHBoxLayout;
    yr->addWidget(yCol_, 1);
    yr->addWidget(yUnit_);
    yUnit_->setMaximumWidth(70);
    df->addRow(tx("Potenziale:"), xr);
    df->addRow(tx("Corrente:"), yr);
    rate_ = new QDoubleSpinBox;
    rate_->setRange(1e-6, 1e9);
    rate_->setDecimals(4);
    rate_->setValue(50);
    rateUnit_ = new QLineEdit("mV/s");
    rateUnit_->setMaximumWidth(70);
    auto* rr = new QHBoxLayout;
    rr->addWidget(rate_, 1);
    rr->addWidget(rateUnit_);
    df->addRow(tx("Velocità di scansione:"), rr);

    auto* scanBox = new QGroupBox(tx("Scansioni"));
    work_ = new QComboBox;
    background_ = new QComboBox;
    scanInfo_ = new QLabel;
    scanInfo_->setWordWrap(true);
    scanInfo_->setStyleSheet("color:#555");
    showAll_ = new QCheckBox(tx("Mostra tutte le scansioni in grigio"));
    showAll_->setChecked(true);
    auto* sf = new QFormLayout(scanBox);
    sf->addRow(tx("Scansione di lavoro:"), work_);
    sf->addRow(tx("Sottrai (fondo):"), background_);
    sf->addRow(showAll_);
    sf->addRow(scanInfo_);

    auto* baseBox = new QGroupBox(tx("Linea di base e calcolo"));
    linear_ = new QRadioButton(tx("Lineare (2 punti)"));
    spline_ = new QRadioButton(tx("Spline (da 3 a 6 punti)"));
    linear_->setChecked(true);
    auto* grp = new QButtonGroup(this);
    grp->addButton(linear_);
    grp->addButton(spline_);
    pick_ = new QPushButton(tx("▶ Clicca i punti sul grafico"));
    pick_->setCheckable(true);
    anchorInfo_ = new QLabel(tx("Punti: 0"));
    auto* undoPt = new QPushButton(tx("Togli l'ultimo"));
    auto* clearPt = new QPushButton(tx("Cancella tutti"));
    auto* calc = new QPushButton(tx("Calcola area e carica"));
    calc->setStyleSheet("font-weight:bold");
    showHeight_ = new QCheckBox(tx("Mostra l'altezza del picco"));
    showFwhm_ = new QCheckBox(tx("Mostra la FWHM"));
    showHeight_->setChecked(true);
    showFwhm_->setChecked(true);
    auto* logBtn = new QPushButton(tx("Registra nel foglio dei risultati"));
    result_ = new QLabel;
    result_->setWordWrap(true);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* bl = new QVBoxLayout(baseBox);
    auto* r1 = new QHBoxLayout;
    r1->addWidget(linear_);
    r1->addWidget(spline_);
    bl->addLayout(r1);
    bl->addWidget(pick_);
    auto* r2 = new QHBoxLayout;
    r2->addWidget(anchorInfo_, 1);
    r2->addWidget(undoPt);
    r2->addWidget(clearPt);
    bl->addLayout(r2);
    bl->addWidget(showHeight_);
    bl->addWidget(showFwhm_);
    bl->addWidget(calc);
    bl->addWidget(result_);
    bl->addWidget(logBtn);

    auto* left = new QWidget;
    auto* ll = new QVBoxLayout(left);
    ll->addWidget(dataBox);
    ll->addWidget(scanBox);
    ll->addWidget(baseBox);
    ll->addStretch(1);
    auto* scroll = new QScrollArea;
    scroll->setWidget(left);
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(380);

    plot_ = new PlotWidget;
    graph_ = new GraphSpec;
    plot_->setGraph(graph_);
    auto* split = new QSplitter;
    split->addWidget(scroll);
    split->addWidget(plot_);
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
    for (QComboBox* c : {work_, background_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (!loading_) applyScan();
        });
    connect(showAll_, &QCheckBox::toggled, this, &VoltWindow::redraw);
    connect(showHeight_, &QCheckBox::toggled, this, &VoltWindow::redraw);
    connect(showFwhm_, &QCheckBox::toggled, this, &VoltWindow::redraw);
    connect(linear_, &QRadioButton::toggled, this, [this] {
        if (linear_->isChecked() && ax_.size() > 2) {
            ax_.resize(2);
            ay_.resize(2);
        }
        haveResult_ = false;
        redraw();
    });
    connect(pick_, &QPushButton::toggled, this, [this](bool on) {
        plot_->setPickMode(on);
        pick_->setText(on ? tx("■ Clic sul grafico attivo: aggiungi punti") : tx("▶ Clicca i punti sul grafico"));
        plot_->setShowFrameHint(on ? tx("Clic: aggiunge un punto della linea di base (agganciato alla curva)") : "");
    });
    connect(plot_, &PlotWidget::pointPicked, this, [this](int, double x, double y) { addAnchor(x, y); });
    connect(plot_, &PlotWidget::hover, mw_, &MainWindow::status);
    connect(plot_, &PlotWidget::exportRequested, this, [this] {
        ExportDialog::run(plot_, tx("voltammetria"), this);
    });
    connect(undoPt, &QPushButton::clicked, this, [this] {
        if (ax_.empty()) return;
        ax_.pop_back();
        ay_.pop_back();
        haveResult_ = false;
        redraw();
    });
    connect(clearPt, &QPushButton::clicked, this, [this] {
        ax_.clear();
        ay_.clear();
        haveResult_ = false;
        redraw();
    });
    connect(calc, &QPushButton::clicked, this, &VoltWindow::compute);
    connect(logBtn, &QPushButton::clicked, this, &VoltWindow::logResult);
    connect(project_, &Project::structureChanged, this, &VoltWindow::fillSheets);
    connect(project_, &Project::sheetChanged, this, [this](quint64 id) {
        if (id == sheet_->currentData().toULongLong() && id != logSheet_) loadData();
    });

    fillSheets();
    if (sheetId) setSource(sheetId);
}

VoltWindow::~VoltWindow() { delete graph_; }

void VoltWindow::fillSheets() {
    loading_ = true;
    quint64 cur = sheet_->currentData().toULongLong();
    sheet_->clear();
    for (const auto& s : project_->sheets)
        if (s->id != logSheet_) sheet_->addItem(qs(s->name), QVariant::fromValue<quint64>(s->id));
    int i = sheet_->findData(QVariant::fromValue<quint64>(cur));
    sheet_->setCurrentIndex(std::max(i, 0));
    loading_ = false;
    if (i < 0) fillColumns();
}

void VoltWindow::fillColumns() {
    loading_ = true;
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    xCol_->clear();
    yCol_->clear();
    if (w) {
        for (const Column& c : w->columns) {
            xCol_->addItem(QString("%1 — %2").arg(qs(c.name), qs(c.axisLabel())));
            yCol_->addItem(QString("%1 — %2").arg(qs(c.name), qs(c.axisLabel())));
        }
        sing::Dim volt = sing::parseUnit("V").unit.dim, amp = sing::parseUnit("A").unit.dim;
        int xi = -1, yi = -1;
        for (size_t k = 0; k < w->columns.size(); ++k) {
            auto up = w->columns[k].parsedUnit();
            if (!up.ok || w->columns[k].unit.empty()) continue;
            if (xi < 0 && up.unit.dim == volt) xi = static_cast<int>(k);
            else if (yi < 0 && up.unit.dim == amp) yi = static_cast<int>(k);
        }
        xCol_->setCurrentIndex(xi >= 0 ? xi : 0);
        yCol_->setCurrentIndex(yi >= 0 ? yi : std::min<int>(1, static_cast<int>(w->columns.size()) - 1));
    }
    loading_ = false;
    loadData();
}

void VoltWindow::setSource(quint64 sheetId, int xCol, int yCol) {
    int i = sheet_->findData(QVariant::fromValue<quint64>(sheetId));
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
}

void VoltWindow::loadData() {
    x_.clear();
    y_.clear();
    scans_.clear();
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    if (w && xCol_->currentIndex() >= 0 && yCol_->currentIndex() >= 0) {
        const Column& cx = w->columns[static_cast<size_t>(xCol_->currentIndex())];
        const Column& cy = w->columns[static_cast<size_t>(yCol_->currentIndex())];
        xUnit_->setText(qs(cx.unit));
        yUnit_->setText(qs(cy.unit));
        size_t n = std::min(cx.data.size(), cy.data.size());
        for (size_t i = 0; i < n; ++i)
            if (!cx.isOut(i) && !cy.isOut(i) && std::isfinite(cx.data[i]) && std::isfinite(cy.data[i])) {
                x_.push_back(cx.data[i]);
                y_.push_back(cy.data[i]);
            }
        // scan rate from the sheet comment "50 mV/s" is not standard: keep the field
    }
    if (x_.size() >= 2) scans_ = volt::detectScans(x_);
    loading_ = true;
    int keepW = work_->currentIndex(), keepB = background_->currentIndex();
    work_->clear();
    background_->clear();
    background_->addItem(tx("Nessuna"));
    for (const auto& s : scans_) {
        QString t = QString(tx("Scansione %1 (%2, %3 punti: %4 → %5)"))
                        .arg(s.index)
                        .arg(s.up ? tx("andata ↑") : tx("ritorno ↓"))
                        .arg(s.end - s.start + 1)
                        .arg(num(x_[static_cast<size_t>(s.start)]), num(x_[static_cast<size_t>(s.end)]));
        work_->addItem(t);
        background_->addItem(t);
    }
    if (keepW >= 0 && keepW < work_->count()) work_->setCurrentIndex(keepW);
    if (keepB >= 0 && keepB < background_->count()) background_->setCurrentIndex(keepB);
    loading_ = false;
    scanInfo_->setText(scans_.empty() ? tx("Nessun dato") : QString(tx("%1 scansioni trovate in %2 punti")).arg(scans_.size()).arg(x_.size()));
    applyScan();
}

void VoltWindow::applyScan() {
    xw_.clear();
    yw_.clear();
    haveResult_ = false;
    if (!scans_.empty() && work_->currentIndex() >= 0) {
        std::string err;
        if (!volt::getScan(x_, y_, scans_, work_->currentIndex() + 1, background_->currentIndex(), xw_, yw_, &err))
            scanInfo_->setText(tx("<span style='color:#b00'>") + qs(err) + "</span>");
    }
    // anchors follow the new curve
    if (!ax_.empty() && !xw_.empty()) {
        std::vector<double> nx, ny;
        volt::snapAnchors(xw_, yw_, ax_, nx, ny);
        ax_ = nx;
        ay_ = ny;
    }
    plot_->autoscale();
    redraw();
}

void VoltWindow::addAnchor(double x, double) {
    if (xw_.empty()) return;
    std::vector<double> px, py;
    volt::snapAnchors(xw_, yw_, {x}, px, py);
    if (px.empty()) return;
    size_t maxPts = linear_->isChecked() ? 2 : 6;
    if (ax_.size() >= maxPts) {
        if (linear_->isChecked()) {
            size_t k = std::fabs(ax_[0] - px[0]) <= std::fabs(ax_[1] - px[0]) ? 0 : 1;
            ax_[k] = px[0];
            ay_[k] = py[0];
        } else {
            QMessageBox::information(this, tx("Linea di base"), tx("Al massimo 6 punti per la spline."));
            return;
        }
    } else {
        ax_.push_back(px[0]);
        ay_.push_back(py[0]);
    }
    haveResult_ = false;
    redraw();
}

void VoltWindow::setAnchorsX(const std::vector<double>& xs) {
    ax_.clear();
    ay_.clear();
    if (xw_.empty()) return;
    volt::snapAnchors(xw_, yw_, xs, ax_, ay_);
    haveResult_ = false;
    redraw();
}

bool VoltWindow::factors(double& kx, double& ky, double& rate, QString* err) {
    auto f = [&](QLineEdit* e, const char* si, const QString& what, double& k) {
        QString u = e->text().trimmed();
        if (u.isEmpty()) u = si;
        auto p = sing::parseUnit(ss(u)), t = sing::parseUnit(si);
        if (!p.ok || !p.unit.compatible(t.unit)) {
            if (err) *err = QString(tx("Unità %1 non valida: «%2» (serve una unità di %3).")).arg(what, u, qs(sing::quantityName(t.unit.dim)));
            return false;
        }
        k = p.unit.factor / t.unit.factor;
        return true;
    };
    double kr;
    if (!f(xUnit_, "V", tx("del potenziale"), kx) || !f(yUnit_, "A", tx("della corrente"), ky) || !f(rateUnit_, "V/s", tx("della velocità"), kr))
        return false;
    rate = rate_->value() * kr;
    return true;
}

void VoltWindow::compute() {
    QString err;
    if (!calculate(&err)) {
        QMessageBox::warning(this, tx("Calcolo"), err);
        return;
    }
    logResult();
}

bool VoltWindow::run(const std::function<bool(int, int)>&, QString* err) { return calculate(err); }

QVector<QPair<QString, Picture*>> VoltWindow::pictures() const { return {{tx("Grafico"), plot_}}; }

QVector<AnalysisResult> VoltWindow::results() const {
    if (!haveResult_) return {};
    const QString xu = xUnit_->text().isEmpty() ? "V" : xUnit_->text(), yu = yUnit_->text().isEmpty() ? "A" : yUnit_->text();
    const auto& m = res_.metrics;
    return {{tx("Carica"), "C", res_.chargeC},
            {tx("Area"), "V·A", res_.areaVA},
            {tx("Altezza"), yu, m.height},
            {tx("E picco"), xu, m.xPeak},
            {"FWHM", xu, m.fwhm ? *m.fwhm : NAN}};
}

bool VoltWindow::calculate(QString* err) {
    double kx, ky, rate;
    auto fail = [err](const QString& m) {
        *err = m;
        return false;
    };
    if (xw_.empty()) return fail(tx("Nessuna scansione di lavoro."));
    if (!factors(kx, ky, rate, err)) return false;
    if (linear_->isChecked() && ax_.size() != 2) return fail(tx("La linea di base lineare richiede 2 punti."));
    if (ax_.size() < 2)
        return fail(tx("Servono almeno 2 punti della linea di base: attiva «Clicca i punti» e cliccali sul grafico."));
    try {
        res_ = volt::integrate(xw_, yw_, linear_->isChecked() ? volt::BaselineKind::Linear : volt::BaselineKind::Spline, ax_, ay_,
                               kx, ky, rate);
    } catch (const std::exception& e) {
        return fail(QString::fromStdString(e.what()));
    }
    haveResult_ = true;
    QString xu = xUnit_->text().isEmpty() ? "V" : xUnit_->text(), yu = yUnit_->text().isEmpty() ? "A" : yUnit_->text();
    const auto& m = res_.metrics;
    result_->setText(QString(tx("<b>Area = %1 V·A &nbsp; Q = %2</b><br>|Q| = %3<br>Altezza del picco = %4 %5<br>"
                             "E picco = %6 %7<br>FWHM = %8<br>Intervallo: %9 … %10 %7"))
                         .arg(num(res_.areaVA, 6), qs(sing::formatWithPrefix(res_.chargeC, "C", 5)),
                              qs(sing::formatWithPrefix(std::fabs(res_.chargeC), "C", 5)), num(m.height), yu, num(m.xPeak), xu,
                              m.fwhm ? num(*m.fwhm) + " " + xu : QString("n/d"))
                         .arg(num(res_.xLo), num(res_.xHi)));
    redraw();
    return true;
}

void VoltWindow::logResult() {
    if (!haveResult_) {
        mw_->status(tx("Calcola prima l'area."));
        return;
    }
    Worksheet* w = project_->sheet(logSheet_);
    QString xu = xUnit_->text().isEmpty() ? "V" : xUnit_->text(), yu = yUnit_->text().isEmpty() ? "A" : yUnit_->text();
    if (!w) {
        w = project_->addSheet(tx("Picchi voltammetria"));
        logSheet_ = w->id;
        logCount_ = 0;
        using R = sing::ColumnRole;
        struct C {
            R role;
            QString name;
            QString unit;
            bool text;
        };
        for (const C& c : std::initializer_list<C>{{R::X, "N", "", false},
                                                   {R::Label, tx("Ora"), "", true},
                                                   {R::Label, tx("Foglio"), "", true},
                                                   {R::Label, tx("Scansione"), "", true},
                                                   {R::Label, tx("Fondo"), "", true},
                                                   {R::Label, tx("Linea di base"), "", true},
                                                   {R::Y, tx("Punti"), "", false},
                                                   {R::Y, tx("E min"), xu, false},
                                                   {R::Y, tx("E max"), xu, false},
                                                   {R::Y, tx("Area"), "V·A", false},
                                                   {R::Y, tx("Carica"), "C", false},
                                                   {R::Y, tx("Altezza"), yu, false},
                                                   {R::Y, tx("E picco"), xu, false},
                                                   {R::Y, "FWHM", xu, false},
                                                   {R::Label, tx("Velocità"), "", true}}) {
            Column& col = w->addColumn(c.role, ss(c.name), ss(c.unit));
            col.unitAuto = false;
            if (c.text) col.kind = sing::ColumnKind::Text;
        }
        fillSheets();
    }
    project_->beginEdit(w->id);
    size_t r = w->rowCount();
    auto& c = w->columns;
    const auto& m = res_.metrics;
    c[0].setValue(r, ++logCount_);
    c[1].setText(r, ss(QTime::currentTime().toString("HH:mm:ss")));
    c[2].setText(r, ss(sheet_->currentText()));
    c[3].setText(r, ss(QString(tx("Scansione %1")).arg(work_->currentIndex() + 1)));
    c[4].setText(r, background_->currentIndex() > 0 ? ss(QString(tx("Scansione %1")).arg(background_->currentIndex())) : "-");
    c[5].setText(r, linear_->isChecked() ? ss(tx("lineare")) : "spline");
    c[6].setValue(r, static_cast<double>(ax_.size()));
    c[7].setValue(r, res_.xLo);
    c[8].setValue(r, res_.xHi);
    c[9].setValue(r, res_.areaVA);
    c[10].setValue(r, res_.chargeC);
    c[11].setValue(r, m.height);
    c[12].setValue(r, m.xPeak);
    c[13].setValue(r, m.fwhm ? *m.fwhm : NAN);
    c[14].setText(r, ss(QString("%1 %2").arg(rate_->value()).arg(rateUnit_->text())));
    project_->endEdit(w->id);
    mw_->log(tx("Integrazione picco — ") + sheet_->currentText(), result_->text());
    mw_->status(tx("Risultato registrato nel foglio «Picchi voltammetria»."));
}

void VoltWindow::redraw() {
    *graph_ = GraphSpec{};
    LayerSpec& L = graph_->layers[0];
    QString xu = xUnit_->text(), yu = yUnit_->text();
    QString vs;  // the reference electrode of the column
    if (const Worksheet* w = project_->sheet(sheet_->currentData().toULongLong()))
        if (const int k = xCol_->currentIndex(); k >= 0 && k < static_cast<int>(w->columns.size()))
            if (const auto& r = w->columns[static_cast<size_t>(k)].reference) vs = " vs " + qs(r->shown.name);
    L.x.title = xu.isEmpty() ? tx("Potenziale") : QString(tx("Potenziale (%1)")).arg(xu + vs);
    L.y.title = yu.isEmpty() ? tx("Corrente") : QString(tx("Corrente (%1)")).arg(yu);
    L.legend = true;
    if (showAll_->isChecked() && !x_.empty()) {
        SeriesSpec all = line(tx("Tutte le scansioni"), x_, y_, QColor(190, 190, 190), 1.0);
        all.inLegend = false;
        L.series.append(all);
    }
    if (haveResult_) {
        SeriesSpec area = line(tx("Area integrata"), res_.regionX, res_.regionY, QColor(44, 160, 44), 0);
        area.style = SeriesStyle::Line;
        area.pen = Qt::NoPen;
        area.fillTo = 1 + (showAll_->isChecked() && !x_.empty() ? 1 : 0);  // the baseline series, appended next
        area.fillColor = QColor(44, 160, 44, 70);
        L.series.append(area);
        SeriesSpec base = line(tx("Linea di base"), res_.regionX, res_.baselineY, QColor(255, 127, 14), 1.4);
        base.pen = Qt::DashLine;
        L.series.append(base);
    } else if (ax_.size() >= 2 && !xw_.empty()) {
        try {
            std::vector<double> sx = ax_;
            std::sort(sx.begin(), sx.end());
            std::vector<double> xs;
            for (int i = 0; i <= 200; ++i) xs.push_back(sx.front() + (sx.back() - sx.front()) * i / 200.0);
            auto by = volt::baseline(linear_->isChecked() ? volt::BaselineKind::Linear : volt::BaselineKind::Spline, ax_, ay_, xs);
            SeriesSpec base = line(tx("Linea di base"), xs, by, QColor(255, 127, 14), 1.4);
            base.pen = Qt::DashLine;
            L.series.append(base);
        } catch (...) {
        }
    }
    QString wn = work_->currentIndex() >= 0 ? QString(tx("Scansione %1")).arg(work_->currentIndex() + 1) : QString(tx("Dati"));
    if (background_->currentIndex() > 0) wn += QString(tx(" − scansione %1")).arg(background_->currentIndex());
    L.series.append(line(wn, xw_, yw_, QColor(31, 119, 180), 1.8));
    if (!ax_.empty()) {
        SeriesSpec pts = line(tx("Punti della base"), ax_, ay_, QColor(214, 39, 40));
        pts.style = SeriesStyle::Scatter;
        pts.symbol = SymbolShape::Diamond;
        pts.symbolSize = 10;
        L.series.append(pts);
    }
    if (haveResult_) {
        const auto& m = res_.metrics;
        // peak height: vertical segment from the baseline to the curve
        if (showHeight_->isChecked()) {
            size_t k = 0;
            for (size_t i = 0; i < res_.regionX.size(); ++i)
                if (res_.regionX[i] == m.xPeak) k = i;
            if (k < res_.baselineY.size()) {
                SeriesSpec h = line(prefs::inGraph(QString(tx("Altezza %1")).arg(num(m.height))), {m.xPeak, m.xPeak},
                                    {res_.baselineY[k], res_.baselineY[k] + m.height}, QColor(148, 103, 189), 1.6);
                L.series.append(h);
            }
        }
        if (showFwhm_->isChecked() && m.fwhm && m.xLeft && m.xRight) {
            // FWHM drawn at half height above the baseline, between the two crossings
            auto baseAt = [&](double x) {
                for (size_t i = 1; i < res_.regionX.size(); ++i)
                    if ((res_.regionX[i - 1] - x) * (res_.regionX[i] - x) <= 0) {
                        double t = (x - res_.regionX[i - 1]) / (res_.regionX[i] - res_.regionX[i - 1]);
                        if (!std::isfinite(t)) t = 0;
                        return res_.baselineY[i - 1] + t * (res_.baselineY[i] - res_.baselineY[i - 1]);
                    }
                return res_.baselineY.empty() ? 0.0 : res_.baselineY[0];
            };
            SeriesSpec fw = line(prefs::inGraph(QString(tx("FWHM %1")).arg(num(*m.fwhm))), {*m.xLeft, *m.xRight},
                                 {baseAt(*m.xLeft) + m.half, baseAt(*m.xRight) + m.half}, QColor(140, 86, 75), 1.6);
            fw.style = SeriesStyle::LineSymbol;
            fw.symbol = SymbolShape::Plus;
            fw.symbolSize = 9;
            L.series.append(fw);
        }
    }
    anchorInfo_->setText(QString(tx("Punti: %1 di %2")).arg(ax_.size()).arg(linear_->isChecked() ? "2" : "3–6"));
    plot_->update();
    mw_->analysisTouched(this);
}

QJsonObject VoltWindow::state() {
    QJsonObject o;
    const quint64 sid = sheet_->currentData().toULongLong();
    o["sheet"] = QString::number(sid);
    Worksheet* w = project_->sheet(sid);
    auto column = [&](QComboBox* c) {
        int i = c->currentIndex();
        return QString::number(w && i >= 0 && i < static_cast<int>(w->columns.size()) ? w->columns[static_cast<size_t>(i)].id : 0);
    };
    o["x"] = column(xCol_);
    o["y"] = column(yCol_);
    o["xUnit"] = xUnit_->text();
    o["yUnit"] = yUnit_->text();
    o["rate"] = rate_->value();
    o["rateUnit"] = rateUnit_->text();
    o["work"] = work_->currentIndex();
    o["background"] = background_->currentIndex();
    o["spline"] = spline_->isChecked();
    QJsonArray a;
    for (double x : ax_) a.append(x);
    o["anchors"] = a;
    o["showAll"] = showAll_->isChecked();
    o["showHeight"] = showHeight_->isChecked();
    o["showFwhm"] = showFwhm_->isChecked();
    o["computed"] = haveResult_;
    o["logSheet"] = QString::number(logSheet_);
    o["logCount"] = logCount_;
    return o;
}

void VoltWindow::restore(const QJsonObject& o) {
    logSheet_ = o["logSheet"].toString().toULongLong();
    logCount_ = o["logCount"].toInt();
    fillSheets();
    loading_ = true;
    const quint64 sid = o["sheet"].toString().toULongLong();
    sheet_->setCurrentIndex(sheet_->findData(QVariant::fromValue<quint64>(sid)));  // -1: the sheet is gone
    loading_ = false;
    fillColumns();
    loading_ = true;
    if (Worksheet* w = project_->sheet(sid)) {
        auto column = [&](QComboBox* c, const char* key) {
            quint64 id = o[key].toString().toULongLong();
            for (size_t k = 0; k < w->columns.size(); ++k)
                if (w->columns[k].id == id) c->setCurrentIndex(static_cast<int>(k));
        };
        column(xCol_, "x");
        column(yCol_, "y");
    }
    loading_ = false;
    ax_.clear();
    ay_.clear();
    loadData();  // takes the units of the columns: those of the analysis come after
    loading_ = true;
    xUnit_->setText(o["xUnit"].toString());
    yUnit_->setText(o["yUnit"].toString());
    rate_->setValue(o["rate"].toDouble(50));
    rateUnit_->setText(o["rateUnit"].toString());
    if (o["work"].toInt() < work_->count()) work_->setCurrentIndex(o["work"].toInt());
    if (o["background"].toInt() < background_->count()) background_->setCurrentIndex(o["background"].toInt());
    showAll_->setChecked(o["showAll"].toBool(true));
    showHeight_->setChecked(o["showHeight"].toBool(true));
    showFwhm_->setChecked(o["showFwhm"].toBool(true));
    (o["spline"].toBool() ? spline_ : linear_)->setChecked(true);
    loading_ = false;
    applyScan();
    std::vector<double> xs;
    for (const auto& v : o["anchors"].toArray()) xs.push_back(v.toDouble());
    if (!xs.empty()) setAnchorsX(xs);
    QString err;
    if (o["computed"].toBool() && !calculate(&err)) result_->setText(err.toHtmlEscaped());
}

QString VoltWindow::debugState() const {
    QString s;
    QTextStream o(&s);
    o << "sheet \"" << sheet_->currentText() << "\", E " << xCol_->currentText() << " [" << xUnit_->text() << "], i "
      << yCol_->currentText() << " [" << yUnit_->text() << "], rate " << rate_->value() << " " << rateUnit_->text() << "\n";
    o << "data: " << x_.size() << " points, " << scans_.size() << " scans; work \"" << work_->currentText()
      << "\", background \"" << background_->currentText() << "\", work points " << xw_.size() << "\n";
    o << "baseline " << (linear_->isChecked() ? "linear" : "spline") << ", picking " << (pick_->isChecked() ? "on" : "off")
      << ", anchors:";
    for (size_t k = 0; k < ax_.size(); ++k) o << " (" << ax_[k] << ", " << ay_[k] << ")";
    o << "\n";
    if (haveResult_)
        o << "result: area " << res_.area << ", charge " << res_.chargeC << " C, range " << res_.xLo << ".." << res_.xHi;
    else
        o << "result: none";
    return s;
}
