#include "app/CalibrationLineDialog.h"
#include "app/Theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/Lang.h"
#include "app/PlotWidget.h"
#include "app/Project.h"
#include "app/Settings.h"

namespace chrom = sing::chrom;

namespace {
QString withUnit(const QString& name, const std::string& unit) {
    const sing::UnitParse u = sing::parseUnit(unit);
    return unit.empty() ? name : name + " (" + (u.ok ? qs(u.unit.pretty()) : qs(unit)) + ")";
}
QString shown(double v, int digits = 5) { return prefs::inSheet(QString::number(v, 'g', digits)); }
}  // namespace

CalibrationLineDialog::CalibrationLineDialog(const chrom::Calibration& c, const chrom::Compound& k, QWidget* parent)
    : QDialog(parent), k_(k), graph_(new GraphSpec) {
    c_ = c;
    const bool internal = !c.internal.empty();
    // what is there stays in sight, also with the internal standard turned off
    inputs_ = internal || std::any_of(k.standards.begin(), k.standards.end(), [](const chrom::Standard& s) { return std::isfinite(s.isSignal) || std::isfinite(s.isConc); }) ? 4 : 2;
    setWindowTitle(k.name.empty() ? tx("Retta di taratura") : tx("Retta di taratura") + " — " + qs(k.name));
    resize(inputs_ > 2 ? 1000 : 880, 560);

    table_ = new QTableWidget(0, inputs_ + 1);
    const QString signalName = c.height ? tx("Altezza") : tx("Area");
    QStringList heads{inputs_ > 2 ? withUnit("C\n", k.concUnit) : withUnit(tx("Concentrazione\no volume"), k.concUnit), withUnit(signalName + "\n", k.signalUnit)};
    if (inputs_ > 2) {
        const int is = c.internalIndex();
        const chrom::Compound s = is >= 0 ? c.compounds[static_cast<size_t>(is)] : chrom::Compound{};
        heads << withUnit(signalName + " IS\n", s.signalUnit) << withUnit(tx("Conc. IS") + "\n", s.concUnit);
    }
    heads << tx("Scarto\n(%)");
    table_->setHorizontalHeaderLabels(heads);
    if (inputs_ > 2) table_->horizontalHeaderItem(3)->setToolTip(QString(tx("Vuota: quella della taratura (%1)")).arg(shown(c.internalConc)));
    table_->horizontalHeaderItem(inputs_)->setToolTip(tx("La concentrazione che la retta restituisce, rispetto a quella scritta. Con il peso giusto gli scarti sono simili dal primo all'ultimo standard."));
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->verticalHeader()->setDefaultSectionSize(24);
    table_->setMinimumWidth(inputs_ > 2 ? 460 : 360);
    table_->installEventFilter(this);
    zero_ = new QCheckBox(tx("Forza il passaggio per lo zero"));
    zero_->setChecked(k.throughZero);
    weight_ = new QComboBox;  // as chrom::Weight
    const QString s = c.height ? tx("Altezza") : tx("Area");
    weight_->addItems({tx("Nessuno: tutti uguali"), "1/C", "1/C²", "1/" + s, "1/" + s + "²"});
    weight_->setCurrentIndex(static_cast<int>(k.weight));
    weight_->setToolTip(tx("Senza peso contano di più gli standard concentrati. Con 1/C o 1/C² contano anche quelli diluiti: serve se l'errore cresce con la concentrazione."));
    noise_ = new QComboBox;  // as chrom::Noise
    noise_->addItems({tx("Residui della retta"), tx("Errore dell'intercetta"), tx("Bianco (dev. standard)"), tx("Scritti a mano")});
    noise_->setCurrentIndex(static_cast<int>(k.noise));
    noise_->setToolTip(tx("La deviazione standard s delle formule LOD = 3,3 s/m e LOQ = 10 s/m (ICH Q2)"));
    blank_ = new QLineEdit(std::isfinite(k.blankSd) ? shown(k.blankSd, 12) : QString());
    blank_->setMaximumWidth(110);
    blank_->setPlaceholderText(internal ? s + "/" + s + " IS" : withUnit(s, k.signalUnit));
    blank_->setToolTip(internal ? tx("Deviazione standard del rapporto fra il segnale del bianco e quello dello standard interno") : tx("Deviazione standard del segnale di più bianchi"));
    auto* noiseRow = new QHBoxLayout;
    noiseRow->addWidget(noise_, 1);
    noiseRow->addWidget(blank_);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Peso:"), weight_);
    form->addRow(tx("LOD e LOQ da:"), noiseRow);
    result_ = new QLabel;
    result_->setWordWrap(true);
    result_->setMinimumHeight(110);
    result_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* hint = new QLabel(tx("Scrivi gli standard, uno per riga, o incolla le colonne da Excel."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    plot_ = new PlotWidget;
    plot_->setMinimumSize(380, 300);
    plot_->setGraph(graph_);

    auto* left = new QVBoxLayout;
    left->addWidget(hint);
    left->addWidget(table_, 1);
    left->addWidget(zero_);
    left->addLayout(form);
    auto* right = new QVBoxLayout;
    right->addWidget(plot_, 1);
    right->addWidget(result_);
    auto* mid = new QHBoxLayout;
    mid->addLayout(left, 2);
    mid->addLayout(right, 3);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    for (QAbstractButton* b : bb->buttons())
        if (auto* pb = qobject_cast<QPushButton*>(b)) pb->setAutoDefault(false), pb->setDefault(false);  // Enter belongs to the table
    connect(bb, &QDialogButtonBox::accepted, this, &CalibrationLineDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(mid, 1);
    lay->addWidget(bb);

    addRows(std::max<int>(10, static_cast<int>(k.standards.size()) + 3));
    loading_ = true;
    for (size_t r = 0; r < k.standards.size(); ++r) {
        const chrom::Standard& st = k.standards[r];
        const double v[4] = {st.conc, st.signal, st.isSignal, st.isConc};
        for (int col = 0; col < inputs_; ++col)
            if (std::isfinite(v[col])) table_->item(static_cast<int>(r), col)->setText(shown(v[col], 12));
    }
    loading_ = false;
    connect(table_, &QTableWidget::itemChanged, this, [this] {
        if (!loading_) refresh();
    });
    connect(zero_, &QCheckBox::toggled, this, [this] { refresh(); });
    for (QComboBox* b : {weight_, noise_}) connect(b, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(blank_, &QLineEdit::textChanged, this, [this] { refresh(); });
    refresh();
}

CalibrationLineDialog::~CalibrationLineDialog() {
    plot_->setGraph(nullptr);
    delete graph_;
}

void CalibrationLineDialog::setCell(int row, int column, const QString& text) { table_->item(row, column)->setText(text); }

void CalibrationLineDialog::addRows(int n) {
    const bool was = loading_;
    loading_ = true;
    for (int i = 0; i < n; ++i) {
        const int r = table_->rowCount();
        table_->insertRow(r);
        for (int c = 0; c <= inputs_; ++c) table_->setItem(r, c, new QTableWidgetItem);
        table_->item(r, inputs_)->setFlags(Qt::ItemIsEnabled);
        table_->item(r, inputs_)->setBackground(theme::tint(QColor(246, 247, 249)));
        table_->item(r, inputs_)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    loading_ = was;
}

QString CalibrationLineDialog::read(chrom::Compound& k, sing::stats::LinearFit* fit) const {
    k = k_;
    k.standards.clear();
    k.throughZero = zero_->isChecked();
    k.weight = static_cast<chrom::Weight>(weight_->currentIndex());
    k.noise = static_cast<chrom::Noise>(noise_->currentIndex());
    auto number = [](QString t, double& v) {
        bool ok = false;
        v = t.replace(',', '.').replace(QChar(0x2212), '-').toDouble(&ok);
        return ok && std::isfinite(v);
    };
    k.blankSd = NAN;
    if (const QString b = blank_->text().trimmed(); !b.isEmpty() && (!number(b, k.blankSd) || k.blankSd <= 0))
        return QString(tx("Bianco: «%1» non è un numero maggiore di zero.")).arg(b);
    const bool internal = !c_.internal.empty();
    for (int r = 0; r < table_->rowCount(); ++r) {
        double v[4] = {NAN, NAN, NAN, NAN};
        for (int c = 0; c < inputs_; ++c) {
            const QString cell = table_->item(r, c)->text().trimmed();
            if (cell.isEmpty()) continue;
            if (!number(cell, v[c])) return QString(tx("Riga %1: «%2» non è un numero.")).arg(r + 1).arg(cell);
        }
        if (std::all_of(v, v + 4, [](double d) { return std::isnan(d); })) continue;
        if (std::isnan(v[0]) || std::isnan(v[1])) return QString(tx("Riga %1: servono concentrazione e segnale.")).arg(r + 1);
        if (internal && !(v[2] > 0)) return QString(tx("Riga %1: manca il segnale dello standard interno.")).arg(r + 1);
        if (std::isfinite(v[3]) && v[3] <= 0) return QString(tx("Riga %1: la concentrazione dello standard interno deve essere maggiore di zero.")).arg(r + 1);
        k.standards.push_back({v[0], v[1], v[2], v[3]});
    }
    if (k.standards.empty()) return {};
    try {
        const sing::stats::LinearFit f = chrom::fitLine(c_, k);
        if (fit) *fit = f;
    } catch (const std::invalid_argument& e) {
        return qs(e.what());
    }
    return {};
}

void CalibrationLineDialog::refresh() {
    if (const int last = table_->rowCount() - 1; last >= 0)
        for (int c = 0; c < inputs_; ++c)
            if (!table_->item(last, c)->text().trimmed().isEmpty()) {
                addRows(5);
                break;
            }
    blank_->setVisible(noise_->currentIndex() == static_cast<int>(chrom::Noise::Blank));
    chrom::Compound k;
    sing::stats::LinearFit f;
    const QString err = read(k, &f);
    const bool line = err.isEmpty() && !k.standards.empty(), internal = !c_.internal.empty();
    loading_ = true;
    for (int r = 0, i = 0; r < table_->rowCount(); ++r) {
        QString t;
        if (line && !table_->item(r, 0)->text().trimmed().isEmpty()) {
            const double e = chrom::backError(c_, k.standards[static_cast<size_t>(i++)], f);
            t = std::isfinite(e) ? (e > 0 ? "+" : "") + prefs::inSheet(QString::number(100 * e, 'f', 1)) : QString("—");
        }
        table_->item(r, inputs_)->setText(t);
    }
    loading_ = false;

    LayerSpec& L = graph_->layers[0];
    L.series.clear();
    const QString sn = c_.height ? tx("Altezza") : tx("Area");
    const QString conc = internal ? QString("C/C IS") : withUnit("C", k.concUnit), signal = internal ? sn + "/" + sn + " IS" : withUnit(sn, k.signalUnit);
    L.x.title = c_.inverse ? signal : conc;
    L.y.title = c_.inverse ? conc : signal;
    SeriesSpec points;
    points.style = SeriesStyle::Scatter;
    points.symbolSize = 7;
    for (const chrom::Standard& s : k.standards) {
        const double cis = !internal ? 1 : std::isfinite(s.isConc) ? s.isConc : c_.internalConc, sis = internal ? s.isSignal : 1;
        if (!(cis > 0) || !(sis > 0)) continue;
        points.x.append(c_.inverse ? s.signal / sis : s.conc / cis);
        points.y.append(c_.inverse ? s.conc / cis : s.signal / sis);
    }
    if (line) {
        SeriesSpec l;
        l.color = QColor(214, 39, 40);
        const auto [lo, hi] = std::minmax_element(points.x.begin(), points.x.end());
        for (double x : {k.throughZero ? std::min(0.0, *lo) : *lo, k.throughZero ? std::max(0.0, *hi) : *hi}) {
            l.x.append(x);
            l.y.append(f.slope * x + f.intercept);
        }
        L.series.append(l);
    }
    if (!points.x.isEmpty()) L.series.append(points);
    plot_->update();

    if (line) {
        QString t = "<b>" + prefs::inSheet(qs(chrom::lineText(c_, k))).toHtmlEscaped() + "</b><br>m = " + shown(f.slope);
        if (f.dof > 0) t += " ± " + shown(f.seSlope, 2);
        if (!k.throughZero) {
            t += "; q = " + shown(f.intercept);
            if (f.dof > 0) t += " ± " + shown(f.seIntercept, 2);
        }
        if (std::isfinite(f.r2)) t += "<br>R² = " + prefs::inSheet(QString::number(f.r2, 'f', 5));
        t += QString(tx("; %1 punti")).arg(f.n);
        if (k.weight != chrom::Weight::None) t += "; " + tx("peso") + " " + weight_->currentText();
        if (std::isfinite(k.lod))
            t += QString("<br>LOD = %1; LOQ = %2 %3").arg(shown(k.lod, 3), shown(k.loq, 3), qs(sing::parseUnit(k.concUnit).unit.pretty()).toHtmlEscaped());
        else if (const std::string why = chrom::limitsProblem(k, f); !why.empty())
            t += "<br><span style='color:#a60'>" + (tx("LOD e LOQ non calcolati: ") + qs(why)).toHtmlEscaped() + "</span>";
        result_->setText(t);
    } else {
        result_->setText(err.isEmpty() ? QString() : "<span style='color:#c62828'>" + err.toHtmlEscaped() + "</span>");
    }
}

void CalibrationLineDialog::accept() {
    setFocus();  // ends the cell being written
    chrom::Compound k;
    const QString err = read(k, nullptr);
    if (!err.isEmpty()) {
        QMessageBox::warning(this, tx("Retta di taratura"), err);
        return;
    }
    k_ = k;
    QDialog::accept();
}

bool CalibrationLineDialog::eventFilter(QObject* o, QEvent* e) {
    if (o == table_ && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->matches(QKeySequence::Paste)) {
            paste();
            return true;
        }
        if (k->key() == Qt::Key_Delete || k->key() == Qt::Key_Backspace) {
            loading_ = true;
            for (const QModelIndex& i : table_->selectionModel()->selectedIndexes())
                if (i.column() < inputs_) table_->item(i.row(), i.column())->setText("");
            loading_ = false;
            refresh();
            return true;
        }
    }
    return QDialog::eventFilter(o, e);
}

void CalibrationLineDialog::paste() {
    QString t = QApplication::clipboard()->text();
    while (t.endsWith('\n') || t.endsWith('\r')) t.chop(1);
    if (t.isEmpty()) return;
    const int r0 = std::max(0, table_->currentRow()), c0 = std::max(0, table_->currentColumn());
    const QStringList lines = t.split('\n');
    if (const int need = r0 + static_cast<int>(lines.size()) - table_->rowCount(); need > 0) addRows(need);
    loading_ = true;
    for (int i = 0; i < lines.size(); ++i) {
        const QStringList cells = lines[i].split('\t');
        for (int j = 0; j < cells.size() && c0 + j < inputs_; ++j) table_->item(r0 + i, c0 + j)->setText(cells[j].trimmed());
    }
    loading_ = false;
    refresh();
}
