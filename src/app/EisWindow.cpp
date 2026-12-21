#include "app/Lang.h"
#include "app/EisWindow.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QTextStream>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/CircuitEditor.h"
#include "app/MainWindow.h"
#include "app/PlotWidget.h"

using sing::Column;
using sing::Worksheet;
namespace eis = sing::eis;
using cd = std::complex<double>;

namespace {

// "S·s^n" -> "S·sⁿ", "Ω·s^-1/2" -> "Ω·s⁻¹ᐟ²"
QString prettyUnit(const std::string& u) {
    QString t = QString::fromStdString(u);
    t.replace("^-1/2", "⁻¹ᐟ²").replace("^n", "ⁿ").replace("^-1", "⁻¹");
    return t;
}

QString capitalized(QString s) {
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

QString num(double v, int prec = 5) {
    if (!std::isfinite(v)) return "—";
    return QString::number(v, 'g', prec);
}

GraphSpec* makeGraph(PlotWidget* w) {
    auto* g = new GraphSpec;
    w->setGraph(g);
    return g;
}

SeriesSpec inlineSeries(const QString& name, const std::vector<double>& x, const std::vector<double>& y, SeriesStyle st,
                        QColor c) {
    SeriesSpec s;
    s.name = name;
    s.x = QVector<double>(x.begin(), x.end());
    s.y = QVector<double>(y.begin(), y.end());
    s.style = st;
    s.color = c;
    s.symbolSize = 5;
    s.width = 1.8;
    return s;
}

const QColor kData(31, 119, 180), kFit(214, 39, 40), kAlt(44, 160, 44), kGrey(120, 120, 120);

// column whose unit has the dimension of the target, or whose name matches
int guessColumn(const Worksheet& w, const sing::Dim& dim, const QStringList& names, int skip = -1) {
    for (size_t k = 0; k < w.columns.size(); ++k) {
        if (static_cast<int>(k) == skip) continue;
        auto up = w.columns[k].parsedUnit();
        if (up.ok && !w.columns[k].unit.empty() && up.unit.dim == dim) return static_cast<int>(k);
    }
    for (size_t k = 0; k < w.columns.size(); ++k) {
        if (static_cast<int>(k) == skip) continue;
        QString n = QString::fromStdString(w.columns[k].displayName()).toLower();
        for (const QString& m : names)
            if (n.contains(m)) return static_cast<int>(k);
    }
    return -1;
}

}  // namespace

EisWindow::EisWindow(MainWindow* mw, quint64 sheetId, QWidget* parent)
    : QWidget(parent), mw_(mw), project_(mw->project()) {
    // ---- left panel
    auto* dataBox = new QGroupBox(tx("Dati"));
    sheet_ = new QComboBox;
    fCol_ = new QComboBox;
    reCol_ = new QComboBox;
    imCol_ = new QComboBox;
    sign_ = new QComboBox;
    sign_->addItems({tx("Automatico"), tx("La colonna è Z''"), tx("La colonna è −Z''")});
    dataInfo_ = new QLabel;
    dataInfo_->setWordWrap(true);
    dataInfo_->setStyleSheet("color:#555");
    auto* df = new QFormLayout(dataBox);
    df->addRow(tx("Foglio:"), sheet_);
    df->addRow(tx("Frequenza:"), fCol_);
    df->addRow(tx("Z' (reale):"), reCol_);
    df->addRow(tx("Z'' (immag.):"), imCol_);
    df->addRow(tx("Segno:"), sign_);
    df->addRow(dataInfo_);

    auto* circBox = new QGroupBox(tx("Circuito equivalente"));
    preset_ = new QComboBox;
    preset_->addItem(tx("Modelli pronti…"));
    for (const auto& p : eis::presets()) preset_->addItem(QString("%1   %2").arg(tx(p.name), p.circuit), QString(p.circuit));
    circuitText_ = new QLineEdit;
    circuitText_->setPlaceholderText(tx("es. R0-p(R1,CPE1)"));
    QFont mono(tx("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    circuitText_->setFont(mono);
    editor_ = new CircuitEditor;
    editor_->setMinimumHeight(230);
    auto* cl = new QVBoxLayout(circBox);
    cl->addWidget(preset_);
    cl->addWidget(circuitText_);
    cl->addWidget(editor_, 1);

    auto* parBox = new QGroupBox(tx("Parametri"));
    params_ = new QTableWidget(0, 7);
    params_->setHorizontalHeaderLabels({tx("Parametro"), tx("Valore"), tx("Unità"), tx("Fisso"), tx("Min"), tx("Max"), tx("Errore std")});
    params_->verticalHeader()->hide();
    params_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    params_->horizontalHeader()->setStretchLastSection(true);
    params_->setMinimumHeight(250);
    auto* pl = new QVBoxLayout(parBox);
    pl->addWidget(params_);

    auto* fitBox = new QGroupBox(tx("Fit"));
    weight_ = new QComboBox;
    weight_->addItems({tx("Modulo (1/|Z|)"), tx("Proporzionale"), tx("Unitario")});
    target_ = new QComboBox;
    target_->addItems({tx("Complesso (Z', Z'')"), tx("Bode (log|Z|, fase)"), tx("Solo Z'"), tx("Solo Z''")});
    starts_ = new QSpinBox;
    starts_->setRange(1, 200);
    starts_->setValue(1);
    starts_->setToolTip(tx("Avvii multipli da valori iniziali casuali: aiuta a non fermarsi in un minimo locale"));
    spread_ = new QDoubleSpinBox;
    spread_->setRange(0.1, 6);
    spread_->setValue(2);
    spread_->setSuffix(" decadi");
    auto* ff = new QFormLayout(fitBox);
    ff->addRow(tx("Pesi:"), weight_);
    ff->addRow(tx("Obiettivo:"), target_);
    auto* ms = new QHBoxLayout;
    ms->addWidget(starts_);
    ms->addWidget(new QLabel("± "));
    ms->addWidget(spread_);
    ff->addRow(tx("Avvii:"), ms);
    simFrom_ = new QLineEdit("0.01");
    simTo_ = new QLineEdit("100000");
    for (QLineEdit* e : {simFrom_, simTo_}) {
        e->setToolTip(tx("Usate da Simula quando il foglio non ha dati di impedenza; con i dati vale il loro intervallo"));
        connect(e, &QLineEdit::editingFinished, this, [this] {
            if (simulated_ && f_.empty()) redraw();
        });
    }
    auto* sf = new QHBoxLayout;
    sf->addWidget(simFrom_);
    sf->addWidget(new QLabel("–"));
    sf->addWidget(simTo_);
    sf->addWidget(new QLabel("Hz"));
    ff->addRow(tx("Frequenze senza dati:"), sf);
    auto* b1 = new QHBoxLayout;
    auto button = [this](const QString& t, auto slot) {
        auto* b = new QPushButton(t);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };
    b1->addWidget(button(tx("Stima iniziale"), [this] { guess(); }));
    b1->addWidget(button(tx("Simula"), [this] { simulate(); }));
    auto* fitBtn = button(tx("Fit"), [this] { runFit(); });
    fitBtn->setDefault(true);
    fitBtn->setStyleSheet("font-weight:bold");
    b1->addWidget(fitBtn);
    auto* b2 = new QHBoxLayout;
    b2->addWidget(button(tx("Kramers-Kronig"), [this] { runKK(); }));
    b2->addWidget(button(tx("Esporta in un foglio"), [this] { exportToSheet(); }));
    ff->addRow(b1);
    ff->addRow(b2);
    result_ = new QLabel;
    result_->setWordWrap(true);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ff->addRow(result_);

    auto* left = new QWidget;
    auto* ll = new QVBoxLayout(left);
    ll->addWidget(dataBox);
    ll->addWidget(circBox, 1);
    ll->addWidget(parBox);
    ll->addWidget(fitBox);
    auto* scroll = new QScrollArea;
    scroll->setWidget(left);
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(560);

    // ---- plots
    tabs_ = new QTabWidget;
    nyq_ = new PlotWidget;
    bode_ = new PlotWidget;
    res_ = new PlotWidget;
    kkPlot_ = new PlotWidget;
    gNyq_ = makeGraph(nyq_);
    gBode_ = makeGraph(bode_);
    gRes_ = makeGraph(res_);
    gKK_ = makeGraph(kkPlot_);
    tabs_->addTab(nyq_, tx("Nyquist"));
    tabs_->addTab(bode_, tx("Bode"));
    tabs_->addTab(res_, tx("Residui"));
    tabs_->addTab(kkPlot_, tx("Kramers-Kronig"));
    for (PlotWidget* p : {nyq_, bode_, res_, kkPlot_}) {
        connect(p, &PlotWidget::hover, mw_, &MainWindow::status);
        connect(p, &PlotWidget::exportRequested, this, [this, p] {
            QString path = QFileDialog::getSaveFileName(this, tx("Esporta grafico"), "impedenza.png",
                                                        tx("PNG (*.png);;SVG (*.svg);;PDF (*.pdf);;JPEG (*.jpg)"));
            if (!path.isEmpty()) p->exportTo(path, std::max(p->width(), 640), std::max(p->height(), 480));
        });
    }

    auto* split = new QSplitter;
    split->addWidget(scroll);
    split->addWidget(tabs_);
    split->setStretchFactor(1, 1);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->addWidget(split);

    // ---- wiring
    connect(sheet_, &QComboBox::currentIndexChanged, this, [this] {
        if (!loading_) fillColumns();
    });
    for (QComboBox* c : {fCol_, reCol_, imCol_, sign_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            if (loading_) return;
            haveFit_ = haveKK_ = false;
            loadData();
            redraw();
        });
    connect(preset_, &QComboBox::activated, this, [this](int i) {
        if (i > 0) setCircuitText(preset_->itemData(i).toString());
        preset_->setCurrentIndex(0);
    });
    connect(circuitText_, &QLineEdit::editingFinished, this, [this] {
        if (circuitText_->text() != editor_->text()) setCircuitText(circuitText_->text());
    });
    connect(editor_, &CircuitEditor::circuitChanged, this, [this](const QString& t) {
        circuitText_->setText(t);
        parseCircuit(t);
    });
    connect(project_, &Project::structureChanged, this, &EisWindow::fillSheets);
    connect(params_, &QTableWidget::itemChanged, this, [this] {
        if (!loading_) mw_->analysisTouched(this);
    });

    fillSheets();
    if (sheetId) setSource(sheetId);
    setCircuitText("R0-p(R1,CPE1)");
}

EisWindow::~EisWindow() {
    for (GraphSpec* g : {gNyq_, gBode_, gRes_, gKK_}) delete g;
}

void EisWindow::fillSheets() {
    loading_ = true;
    quint64 cur = sheet_->currentData().toULongLong();
    sheet_->clear();
    for (const auto& s : project_->sheets) sheet_->addItem(qs(s->name), QVariant::fromValue<quint64>(s->id));
    int i = sheet_->findData(QVariant::fromValue<quint64>(cur));
    sheet_->setCurrentIndex(std::max(i, 0));
    loading_ = false;
    if (i < 0) fillColumns();
}

void EisWindow::fillColumns() {
    loading_ = true;
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    for (QComboBox* c : {fCol_, reCol_, imCol_}) {
        c->clear();
        if (!w) continue;
        for (const Column& col : w->columns) c->addItem(QString("%1 — %2").arg(qs(col.name), qs(col.axisLabel())));
    }
    if (w) {
        sing::Dim hz = sing::parseUnit("Hz").unit.dim, ohm = sing::parseUnit("Ω").unit.dim;
        int f = guessColumn(*w, hz, {"freq", "f "});
        int re = guessColumn(*w, ohm, {"re", "z'"}, f);
        int im = -1;
        for (size_t k = 0; k < w->columns.size(); ++k) {
            if (static_cast<int>(k) == f || static_cast<int>(k) == re) continue;
            auto up = w->columns[k].parsedUnit();
            QString n = qs(w->columns[k].displayName()).toLower();
            if ((up.ok && !w->columns[k].unit.empty() && up.unit.dim == ohm) || n.contains("im") || n.contains("z''")) {
                im = static_cast<int>(k);
                break;
            }
        }
        int n = static_cast<int>(w->columns.size());
        fCol_->setCurrentIndex(f >= 0 ? f : 0);
        reCol_->setCurrentIndex(re >= 0 ? re : std::min(1, n - 1));
        imCol_->setCurrentIndex(im >= 0 ? im : std::min(2, n - 1));
    }
    loading_ = false;
    haveFit_ = haveKK_ = false;
    loadData();
    redraw();
}

void EisWindow::setSource(quint64 sheetId, int fCol, int reCol, int imCol) {
    int i = sheet_->findData(QVariant::fromValue<quint64>(sheetId));
    if (i < 0) return;
    loading_ = true;
    sheet_->setCurrentIndex(i);
    loading_ = false;
    fillColumns();
    if (fCol >= 0 && reCol >= 0 && imCol >= 0) {
        loading_ = true;
        fCol_->setCurrentIndex(fCol);
        reCol_->setCurrentIndex(reCol);
        imCol_->setCurrentIndex(imCol);
        loading_ = false;
        loadData();
        redraw();
    }
}

bool EisWindow::loadData(QString* err) {
    f_.clear();
    z_.clear();
    Worksheet* w = project_->sheet(sheet_->currentData().toULongLong());
    auto fail = [&](const QString& m) {
        dataInfo_->setText(tx("<span style='color:#b00'>") + m + "</span>");
        if (err) *err = m;
        return false;
    };
    if (!w || w->columns.size() < 3) return fail(tx("Servono tre colonne: frequenza, Z' e Z''."));
    const Column &cf = w->columns[static_cast<size_t>(std::max(0, fCol_->currentIndex()))],
                 &cr = w->columns[static_cast<size_t>(std::max(0, reCol_->currentIndex()))],
                 &ci = w->columns[static_cast<size_t>(std::max(0, imCol_->currentIndex()))];
    // unit factors to Hz and Ω
    auto factor = [](const Column& c, const char* to, double& k, QString& note) {
        k = 1;
        if (c.unit.empty()) return true;
        auto from = c.parsedUnit(), t = sing::parseUnit(to);
        if (!from.ok) return true;
        if (!from.unit.compatible(t.unit)) return false;
        k = from.unit.factor / t.unit.factor;
        if (k != 1) note += QString(" %1 → %2;").arg(qs(from.unit.pretty()), to);
        return true;
    };
    double kf, kr, ki;
    QString note;
    if (!factor(cf, "Hz", kf, note)) return fail(tx("La colonna della frequenza non è una frequenza (") + qs(cf.unit) + ").");
    if (!factor(cr, "Ω", kr, note) || !factor(ci, "Ω", ki, note)) return fail(tx("Z' e Z'' devono essere impedenze (Ω, kΩ…)."));
    size_t n = std::min({cf.data.size(), cr.data.size(), ci.data.size()});
    std::vector<double> im;
    for (size_t i = 0; i < n; ++i) {
        double f = cf.data[i] * kf, a = cr.data[i] * kr, b = ci.data[i] * ki;
        if (!std::isfinite(f) || !std::isfinite(a) || !std::isfinite(b) || f <= 0) continue;
        f_.push_back(f);
        z_.push_back({a, b});
        im.push_back(b);
    }
    if (f_.size() < 3) return fail(tx("Troppi pochi punti validi."));
    bool negate;
    if (sign_->currentIndex() == 0) {
        std::vector<double> s = im;
        std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
        negate = s[s.size() / 2] > 0;  // capacitive data stored as -Z''
    } else {
        negate = sign_->currentIndex() == 2;
    }
    if (negate)
        for (cd& z : z_) z = std::conj(z);
    auto [mn, mx] = std::minmax_element(f_.begin(), f_.end());
    dataInfo_->setText(QString(tx("%1 punti, %2 – %3 Hz%4%5"))
                           .arg(f_.size())
                           .arg(num(*mn, 3), num(*mx, 3))
                           .arg(negate ? tx("; Z'' letto come −Z''") : "")
                           .arg(note.isEmpty() ? "" : tx("; convertiti:") + note));
    return true;
}

void EisWindow::setCircuitText(const QString& t) {
    circuitText_->setText(t);
    editor_->setCircuit(t);
    parseCircuit(t);
}

void EisWindow::parseCircuit(const QString& text) {
    haveFit_ = false;
    std::vector<eis::Parameter> old;
    if (circuit_) {
        readParams();
        old = circuit_->parameters;
    }
    if (text.trimmed().isEmpty()) {
        circuit_.reset();
        fillParams();
        redraw();
        return;
    }
    try {
        circuit_ = std::make_unique<eis::Circuit>(text.toStdString());
        circuitText_->setStyleSheet("");
        circuitText_->setToolTip("");
    } catch (const eis::CircuitError& e) {
        circuitText_->setStyleSheet("background:#fdd");
        circuitText_->setToolTip(QString::fromStdString(e.what()));
        result_->setText(tx("<span style='color:#b00'>") + QString::fromStdString(e.what()).toHtmlEscaped() + "</span>");
        return;
    }
    // keep values of parameters with the same name
    for (auto& p : circuit_->parameters)
        for (const auto& o : old)
            if (o.name == p.name) {
                p.value = o.value;
                p.fixed = o.fixed;
                p.lower = o.lower;
                p.upper = o.upper;
            }
    if (old.empty() && !f_.empty()) eis::guessInitial(*circuit_, f_, z_);
    fillParams();
    redraw();
}

void EisWindow::fillParams() {
    loading_ = true;
    params_->setRowCount(0);
    if (!circuit_) {
        loading_ = false;
        return;
    }
    params_->setRowCount(static_cast<int>(circuit_->parameters.size()));
    for (int r = 0; r < params_->rowCount(); ++r) {
        const auto& p = circuit_->parameters[static_cast<size_t>(r)];
        auto ro = [](const QString& t) {
            auto* it = new QTableWidgetItem(t);
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            return it;
        };
        params_->setItem(r, 0, ro(qs(p.name)));
        params_->setItem(r, 1, new QTableWidgetItem(num(p.value, 6)));
        params_->setItem(r, 2, ro(prettyUnit(p.unit)));
        auto* fx = new QTableWidgetItem;
        fx->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        fx->setCheckState(p.fixed ? Qt::Checked : Qt::Unchecked);
        params_->setItem(r, 3, fx);
        params_->setItem(r, 4, new QTableWidgetItem(num(p.lower, 4)));
        params_->setItem(r, 5, new QTableWidgetItem(num(p.upper, 4)));
        QString se = "—";
        if (haveFit_ && r < static_cast<int>(fit_.stderr_.size()) && std::isfinite(fit_.stderr_[static_cast<size_t>(r)])) {
            double s = fit_.stderr_[static_cast<size_t>(r)];
            se = QString("%1 (%2%)").arg(num(s, 3), num(100 * s / std::fabs(p.value), 3));
        }
        params_->setItem(r, 6, ro(se));
    }
    loading_ = false;
}

void EisWindow::readParams() {
    if (!circuit_) return;
    for (int r = 0; r < params_->rowCount() && r < static_cast<int>(circuit_->parameters.size()); ++r) {
        auto& p = circuit_->parameters[static_cast<size_t>(r)];
        auto val = [&](int c, double& out) {
            if (!params_->item(r, c)) return;
            bool ok = false;
            QString t = params_->item(r, c)->text();
            if (t == num(out, c == 1 ? 6 : 4)) return;  // not edited: keep all its digits
            double v = t.replace(',', '.').toDouble(&ok);
            if (ok) out = v;
        };
        val(1, p.value);
        val(4, p.lower);
        val(5, p.upper);
        if (params_->item(r, 3)) p.fixed = params_->item(r, 3)->checkState() == Qt::Checked;
    }
}

void EisWindow::guess() {
    QString err;
    if (!circuit_) {
        QMessageBox::information(this, tx("Stima iniziale"), tx("Scrivi o disegna prima un circuito."));
        return;
    }
    if (!loadData(&err)) {
        QMessageBox::warning(this, tx("Stima iniziale"), err);
        return;
    }
    readParams();
    eis::guessInitial(*circuit_, f_, z_);
    haveFit_ = false;
    fillParams();
    redraw();
}

bool EisWindow::simRange(double& lo, double& hi) const {
    bool a = false, b = false;
    lo = simFrom_->text().trimmed().replace(',', '.').toDouble(&a);
    hi = simTo_->text().trimmed().replace(',', '.').toDouble(&b);
    return a && b && std::isfinite(lo) && std::isfinite(hi) && lo > 0 && hi > lo;
}

std::vector<double> EisWindow::simFrequencies(int perDecade) const {
    double lo, hi;
    std::vector<double> f;
    if (!simRange(lo, hi)) return f;
    double a = std::log10(lo), d = std::log10(hi) - a;
    int n = std::max(2, static_cast<int>(std::ceil(d * perDecade)));
    for (int i = 0; i <= n; ++i) f.push_back(std::pow(10.0, a + d * i / n));
    return f;
}

void EisWindow::simulate() {
    if (!circuit_) {
        QMessageBox::information(this, tx("Simula"), tx("Scrivi o disegna prima un circuito."));
        return;
    }
    double lo, hi;
    if (f_.empty() && !simRange(lo, hi)) {
        QMessageBox::warning(this, tx("Simula"), tx("Intervallo di frequenze non valido: servono due numeri positivi, il secondo più grande."));
        return;
    }
    readParams();
    haveFit_ = false;
    simulated_ = true;
    result_->setText(f_.empty() ? QString(tx("Simulazione senza dati, %1 – %2 Hz.")).arg(num(lo), num(hi)) : QString());
    redraw();
    tabs_->setCurrentIndex(0);
}

void EisWindow::runFit() {
    QString err;
    if (!circuit_) {
        QMessageBox::information(this, tx("Fit"), tx("Scrivi o disegna prima un circuito."));
        return;
    }
    if (!loadData(&err)) {
        QMessageBox::warning(this, tx("Fit"), err);
        return;
    }
    readParams();
    eis::FitOptions o;
    o.weighting = static_cast<eis::Weighting>(weight_->currentIndex());
    o.target = static_cast<eis::Target>(target_->currentIndex());
    o.nStarts = starts_->value();
    o.spread = spread_->value();
    QProgressDialog prog(tx("Fit in corso…"), tx("Interrompi"), 0, o.nStarts, this);
    prog.setWindowModality(Qt::WindowModal);
    prog.setMinimumDuration(400);
    o.progress = [&prog](int i, int n) {
        prog.setMaximum(n);
        prog.setValue(i);
        QApplication::processEvents();
        return !prog.wasCanceled();
    };
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        fit_ = eis::fitCircuit(*circuit_, f_, z_, o);
    } catch (const eis::FitCancelled&) {
        QApplication::restoreOverrideCursor();
        result_->setText(tx("Fit interrotto."));
        return;
    } catch (const std::exception& e) {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning(this, tx("Fit"), QString::fromStdString(e.what()));
        return;
    }
    QApplication::restoreOverrideCursor();
    prog.close();
    for (size_t k = 0; k < circuit_->parameters.size(); ++k) circuit_->parameters[k].value = fit_.values[k];
    haveFit_ = true;
    fillParams();
    redraw();
    QString r = QString(tx("<b>χ² ridotto = %1</b> · χ² = %2 · %3 punti, %4 parametri liberi"))
                    .arg(num(fit_.chi2Reduced, 4), num(fit_.chi2, 4))
                    .arg(fit_.nPoints)
                    .arg(fit_.nFree);
    if (fit_.nStarts > 1)
        r += QString(tx("<br>Migliore avvio: %1 di %2")).arg(fit_.bestStart == 0 ? QString(tx("valori iniziali")) : QString::number(fit_.bestStart)).arg(fit_.nStarts);
    if (!fit_.success) r += tx("<br><span style='color:#a60'>") + QString::fromStdString(fit_.message).toHtmlEscaped() + "</span>";
    result_->setText(r);
    // results log
    QString html = QString(tx("Circuito <b>%1</b>, χ²<sub>rid</sub> = %2<br><table cellspacing=6>"))
                       .arg(qs(circuit_->text()), num(fit_.chi2Reduced, 4));
    for (size_t k = 0; k < circuit_->parameters.size(); ++k) {
        const auto& p = circuit_->parameters[k];
        double s = k < fit_.stderr_.size() ? fit_.stderr_[k] : NAN;
        html += QString(tx("<tr><td>%1</td><td align=right>%2</td><td>%3</td><td>± %4</td></tr>"))
                    .arg(qs(p.name), num(p.value, 6), prettyUnit(p.unit), p.fixed ? QString("fisso") : num(s, 3));
    }
    html += "</table>";
    mw_->log(tx("Fit di impedenza — ") + sheet_->currentText(), html);
    tabs_->setCurrentIndex(0);
}

void EisWindow::runKK() {
    QString err;
    if (!loadData(&err)) {
        QMessageBox::warning(this, tx("Kramers-Kronig"), err);
        return;
    }
    try {
        kk_ = eis::linKK(f_, z_);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tx("Kramers-Kronig"), QString::fromStdString(e.what()));
        return;
    }
    haveKK_ = true;
    auto [v, text] = kk_.verdict();
    QString col = v == "ok" ? "#2a7" : v == "warn" ? "#c80" : "#c22";
    QString html = QString(tx("<span style='color:%1'><b>%2</b></span><br>M = %3 elementi RC, µ = %4; residuo max %5%, "
                           "rms %6%, rumore %7%, rapporto andamento/rumore %8"))
                       .arg(col, capitalized(qs(text)).toHtmlEscaped())
                       .arg(kk_.M)
                       .arg(num(kk_.mu, 3), num(kk_.maxResidualPct(), 3), num(kk_.rmsResidualPct(), 3),
                            num(kk_.noisePct(), 3), num(kk_.trendRatio(), 3));
    result_->setText(html);
    mw_->log(tx("Kramers-Kronig — ") + sheet_->currentText(), html);
    redraw();
    tabs_->setCurrentIndex(3);
}

void EisWindow::redraw() {
    // data series
    std::vector<double> re, mim, mag, ph;
    for (const cd& z : z_) {
        re.push_back(z.real());
        mim.push_back(-z.imag());
        mag.push_back(std::abs(z));
        ph.push_back(-std::arg(z) * 180 / M_PI);
    }
    *gNyq_ = GraphSpec{};
    LayerSpec& N = gNyq_->layers[0];
    N.equalAspect = true;
    N.x.title = "Z' (Ω)";
    N.y.title = "−Z'' (Ω)";
    const bool data = !f_.empty();
    if (data) N.series.append(inlineSeries(tx("Dati"), re, mim, SeriesStyle::Scatter, kData));

    *gBode_ = GraphSpec{};
    gBode_->layers.resize(2);
    LayerSpec &B1 = gBode_->layers[0], &B2 = gBode_->layers[1];
    B1.rect = QRectF(0, 0, 1, 0.5);
    B2.rect = QRectF(0, 0.5, 1, 0.5);
    B1.x.log = B2.x.log = true;
    B1.y.log = true;
    B1.x.title = B2.x.title = tx("Frequenza (Hz)");
    B1.y.title = "|Z| (Ω)";
    B2.y.title = tx("−fase (°)");
    if (data) B1.series.append(inlineSeries(tx("Dati"), f_, mag, SeriesStyle::Scatter, kData));
    if (data) B2.series.append(inlineSeries(tx("Dati"), f_, ph, SeriesStyle::Scatter, kData));
    B2.legend = false;

    *gRes_ = GraphSpec{};
    LayerSpec& R = gRes_->layers[0];
    R.x.log = true;
    R.x.title = tx("Frequenza (Hz)");
    R.y.title = tx("Residuo (% di |Z|)");
    R.grid = true;

    // model curve: fitted, or simulated with the current values
    std::vector<double> fs;
    if (data) {
        double f0 = *std::min_element(f_.begin(), f_.end()), f1 = *std::max_element(f_.begin(), f_.end());
        for (int i = 0; i <= 300; ++i) fs.push_back(std::pow(10.0, std::log10(f0) + (std::log10(f1) - std::log10(f0)) * i / 300.0));
    } else if (simulated_) {
        fs = simFrequencies(50);
    }
    if (circuit_ && !fs.empty()) {
        std::vector<double> vals;
        for (const auto& p : circuit_->parameters) vals.push_back(p.value);
        std::vector<double> mre, mmim, mmag, mph;
        for (double f : fs) {
            cd z = circuit_->impedance(f, vals);
            mre.push_back(z.real());
            mmim.push_back(-z.imag());
            mmag.push_back(std::abs(z));
            mph.push_back(-std::arg(z) * 180 / M_PI);
        }
        QString nm = haveFit_ ? tx("Fit ") + qs(circuit_->text()) : tx("Simulazione ") + qs(circuit_->text());
        N.series.append(inlineSeries(nm, mre, mmim, SeriesStyle::Line, kFit));
        B1.series.append(inlineSeries(nm, fs, mmag, SeriesStyle::Line, kFit));
        B2.series.append(inlineSeries(nm, fs, mph, SeriesStyle::Line, kFit));
        std::vector<double> rr, ri;
        for (size_t i = 0; i < f_.size(); ++i) {
            cd zm = circuit_->impedance(f_[i], vals);
            double m = std::abs(z_[i]);
            rr.push_back(100 * (z_[i].real() - zm.real()) / m);
            ri.push_back(100 * (z_[i].imag() - zm.imag()) / m);
        }
        if (data) {
            R.series.append(inlineSeries("Δ Z'", f_, rr, SeriesStyle::LineSymbol, kData));
            R.series.append(inlineSeries("Δ Z''", f_, ri, SeriesStyle::LineSymbol, kFit));
            R.series[1].symbol = SymbolShape::Square;
        }
    }

    *gKK_ = GraphSpec{};
    LayerSpec& K = gKK_->layers[0];
    K.x.log = true;
    K.x.title = tx("Frequenza (Hz)");
    K.y.title = tx("Residuo Kramers-Kronig (%)");
    K.grid = true;
    if (haveKK_ && kk_.resReal.size() == f_.size()) {
        std::vector<double> a, b;
        for (double v : kk_.resReal) a.push_back(100 * v);
        for (double v : kk_.resImag) b.push_back(100 * v);
        K.series.append(inlineSeries(tx("Δ reale"), f_, a, SeriesStyle::LineSymbol, kData));
        K.series.append(inlineSeries(tx("Δ immaginario"), f_, b, SeriesStyle::LineSymbol, kFit));
        K.series[1].symbol = SymbolShape::Square;
        auto [ta, tb] = kk_.trend();
        K.series.append(inlineSeries(tx("Andamento reale"), f_, ta, SeriesStyle::Line, kData.lighter(130)));
        K.series.append(inlineSeries(tx("Andamento immag."), f_, tb, SeriesStyle::Line, kFit.lighter(130)));
        K.series[2].pen = K.series[3].pen = Qt::DashLine;
        // noise band
        double n = kk_.noisePct();
        std::vector<double> up(f_.size(), n), dn(f_.size(), -n);
        SeriesSpec band = inlineSeries(QString(tx("Rumore ±%1%")).arg(num(n, 2)), f_, up, SeriesStyle::Line, kGrey);
        band.width = 0.8;
        band.pen = Qt::DotLine;
        K.series.append(band);
        SeriesSpec band2 = inlineSeries("", f_, dn, SeriesStyle::Line, kGrey);
        band2.width = 0.8;
        band2.pen = Qt::DotLine;
        band2.inLegend = false;
        K.series.append(band2);
        K.title = capitalized(qs(kk_.verdict().second));
    }
    for (PlotWidget* p : {nyq_, bode_, res_, kkPlot_}) p->update();
    mw_->analysisTouched(this);
}

QString EisWindow::dataKey() const {
    QCryptographicHash h(QCryptographicHash::Md5);
    h.addData(QByteArray(reinterpret_cast<const char*>(f_.data()), static_cast<qsizetype>(f_.size() * sizeof(double))));
    h.addData(QByteArray(reinterpret_cast<const char*>(z_.data()), static_cast<qsizetype>(z_.size() * sizeof(cd))));
    return QString::fromLatin1(h.result().toHex());
}

QJsonObject EisWindow::state() {
    readParams();
    QJsonObject o;
    const quint64 sid = sheet_->currentData().toULongLong();
    o["sheet"] = QString::number(sid);
    Worksheet* w = project_->sheet(sid);
    auto column = [&](QComboBox* c) {
        int i = c->currentIndex();
        return QString::number(w && i >= 0 && i < static_cast<int>(w->columns.size()) ? w->columns[static_cast<size_t>(i)].id : 0);
    };
    o["f"] = column(fCol_);
    o["re"] = column(reCol_);
    o["im"] = column(imCol_);
    o["sign"] = sign_->currentIndex();
    o["circuit"] = circuit_ ? qs(circuit_->text()) : QString();
    QJsonArray ps;
    if (circuit_)
        for (const auto& p : circuit_->parameters)
            ps.append(QJsonObject{{"name", qs(p.name)}, {"value", p.value}, {"fixed", p.fixed}, {"min", p.lower}, {"max", p.upper}});
    o["parameters"] = ps;
    o["weights"] = weight_->currentIndex();
    o["target"] = target_->currentIndex();
    o["starts"] = starts_->value();
    o["spread"] = spread_->value();
    o["simFrom"] = simFrom_->text();
    o["simTo"] = simTo_->text();
    o["simulated"] = simulated_;
    o["data"] = dataKey();
    o["kk"] = haveKK_;
    o["result"] = result_->text();
    if (haveFit_) {
        QJsonArray se;
        for (double v : fit_.stderr_) se.append(std::isfinite(v) ? QJsonValue(v) : QJsonValue());
        o["stderr"] = se;
    }
    return o;
}

void EisWindow::restore(const QJsonObject& o) {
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
        column(fCol_, "f");
        column(reCol_, "re");
        column(imCol_, "im");
    }
    sign_->setCurrentIndex(o["sign"].toInt());
    weight_->setCurrentIndex(o["weights"].toInt());
    target_->setCurrentIndex(o["target"].toInt());
    starts_->setValue(o["starts"].toInt(1));
    spread_->setValue(o["spread"].toDouble(2));
    simFrom_->setText(o["simFrom"].toString());
    simTo_->setText(o["simTo"].toString());
    simulated_ = o["simulated"].toBool();
    loading_ = false;
    loadData();
    setCircuitText(o["circuit"].toString());
    if (circuit_)
        for (const auto& v : o["parameters"].toArray()) {
            QJsonObject q = v.toObject();
            for (auto& p : circuit_->parameters)
                if (qs(p.name) == q["name"].toString()) {
                    p.value = q["value"].toDouble(p.value);
                    p.fixed = q["fixed"].toBool();
                    p.lower = q["min"].toDouble(p.lower);
                    p.upper = q["max"].toDouble(p.upper);
                }
        }
    // results: only if the sheet still has the data they came from
    const bool same = o["data"].toString() == dataKey();
    const bool hadFit = o.contains("stderr"), hadKK = o["kk"].toBool();
    result_->setText(same ? o["result"].toString() : QString());
    if (same && hadFit && circuit_) {
        fit_ = eis::FitResult{};
        for (const auto& v : o["stderr"].toArray()) fit_.stderr_.push_back(v.toDouble(NAN));
        haveFit_ = true;
    }
    if (same && hadKK) {
        try {
            kk_ = eis::linKK(f_, z_);
            haveKK_ = true;
        } catch (const std::exception&) {
        }
    }
    if (!same && (hadFit || hadKK)) result_->setText(tx("I dati del foglio sono cambiati: ripeti il fit o la verifica."));
    fillParams();
    redraw();
}

void EisWindow::exportToSheet() {
    const bool data = !f_.empty();
    std::vector<double> freq = f_;
    if (!data && simulated_ && circuit_) {
        readParams();
        freq = simFrequencies(10);
    }
    if (freq.empty()) {
        QMessageBox::information(this, tx("Esporta in un foglio"),
                                 tx("Non c'è niente da esportare: scegli colonne con dati di impedenza, oppure premi Simula."));
        return;
    }
    Worksheet* w = project_->addSheet(tx("Impedenza ") + (circuit_ ? qs(circuit_->text()) : QString("dati")));
    auto add = [&](sing::ColumnRole role, const QString& name, const char* unit, const std::vector<double>& v) {
        Column& c = w->addColumn(role, ss(name), unit);
        c.data = v;
        c.unitAuto = false;
    };
    std::vector<double> re, mim;
    for (const cd& z : z_) {
        re.push_back(z.real());
        mim.push_back(-z.imag());
    }
    add(sing::ColumnRole::X, tx("Frequenza"), "Hz", freq);
    if (data) {
        add(sing::ColumnRole::Y, tx("Z' dati"), "Ω", re);
        add(sing::ColumnRole::Y, tx("−Z'' dati"), "Ω", mim);
    }
    if (circuit_) {
        std::vector<double> vals, fr, fi, rr, ri;
        for (const auto& p : circuit_->parameters) vals.push_back(p.value);
        for (size_t i = 0; i < freq.size(); ++i) {
            cd zm = circuit_->impedance(freq[i], vals);
            fr.push_back(zm.real());
            fi.push_back(-zm.imag());
            if (!data) continue;
            double m = std::abs(z_[i]);
            rr.push_back(100 * (z_[i].real() - zm.real()) / m);
            ri.push_back(100 * (z_[i].imag() - zm.imag()) / m);
        }
        add(sing::ColumnRole::Y, haveFit_ ? tx("Z' fit") : tx("Z' simulata"), "Ω", fr);
        add(sing::ColumnRole::Y, haveFit_ ? tx("−Z'' fit") : tx("−Z'' simulata"), "Ω", fi);
        if (data) {
            add(sing::ColumnRole::Y, tx("Residuo Z'"), "%", rr);
            add(sing::ColumnRole::Y, tx("Residuo Z''"), "%", ri);
        }
        // parameters
        Column& pn = w->addColumn(sing::ColumnRole::Label, ss(tx("Parametro")));
        pn.kind = sing::ColumnKind::Text;
        Column& pv = w->addColumn(sing::ColumnRole::Y, ss(tx("Valore")));
        pv.unitAuto = false;
        Column& pu = w->addColumn(sing::ColumnRole::Label, ss(tx("Unità")));
        pu.kind = sing::ColumnKind::Text;
        Column& ps = w->addColumn(sing::ColumnRole::YErr, ss(tx("Errore std")));
        ps.unitAuto = false;
        size_t base = w->columns.size() - 4;
        for (size_t k = 0; k < circuit_->parameters.size(); ++k) {
            const auto& p = circuit_->parameters[k];
            w->columns[base].text.push_back(p.name);
            w->columns[base + 1].data.push_back(p.value);
            w->columns[base + 2].text.push_back(prettyUnit(p.unit).toStdString());
            w->columns[base + 3].data.push_back(haveFit_ && k < fit_.stderr_.size() ? fit_.stderr_[k] : NAN);
        }
    }
    if (data && haveKK_ && kk_.resReal.size() == f_.size()) {
        std::vector<double> a, b;
        for (double v : kk_.resReal) a.push_back(100 * v);
        for (double v : kk_.resImag) b.push_back(100 * v);
        add(sing::ColumnRole::Y, tx("Residuo KK reale"), "%", a);
        add(sing::ColumnRole::Y, tx("Residuo KK immag."), "%", b);
    }
    w->recalc();
    project_->setModified();
    mw_->openSheet(w->id);
}

void EisWindow::showTab(int i) { tabs_->setCurrentIndex(i); }

QString EisWindow::debugState() const {
    QString s;
    QTextStream o(&s);
    o << "sheet \"" << sheet_->currentText() << "\", f " << fCol_->currentText() << ", Re " << reCol_->currentText()
      << ", Im " << imCol_->currentText() << ", sign " << sign_->currentText() << "\n";
    o << "data: " << f_.size() << " points (" << dataInfo_->text() << ")\n";
    o << "simulated: " << (simulated_ ? "yes" : "no") << ", range without data " << simFrom_->text() << " - "
      << simTo_->text() << " Hz\n";
    o << "circuit text: " << circuitText_->text() << " (parsed: " << (circuit_ ? qs(circuit_->text()) : QString("no"))
      << ")\n";
    o << "weights " << weight_->currentText() << ", target " << target_->currentText() << ", starts " << starts_->value()
      << ", spread " << spread_->value() << "\n";
    if (circuit_)
        for (const auto& p : circuit_->parameters)
            o << "  " << qs(p.name) << " = " << QString::number(p.value, 'g', 8) << " " << qs(p.unit)
              << (p.fixed ? " fixed" : "") << " [" << p.lower << ", " << p.upper << "]\n";
    if (haveFit_)
        o << "fit: " << (fit_.success ? "ok" : "FAILED") << ", chi2 " << fit_.chi2 << ", reduced " << fit_.chi2Reduced
          << ", points " << fit_.nPoints << ", free " << fit_.nFree << ", best start " << fit_.bestStart << "/"
          << fit_.nStarts << ", message: " << qs(fit_.message) << "\n";
    if (haveKK_)
        o << "Kramers-Kronig: M " << kk_.M << ", mu " << kk_.mu << ", rms " << kk_.rmsResidualPct() << "%, verdict "
          << qs(kk_.verdict().first) << "\n";
    o << "tab: " << tabs_->tabText(tabs_->currentIndex());
    return s;
}
