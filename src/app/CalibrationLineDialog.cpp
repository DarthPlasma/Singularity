#include "app/CalibrationLineDialog.h"

#include <QApplication>
#include <QCheckBox>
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
    c_.timeUnit = c.timeUnit;
    c_.height = c.height;
    c_.inverse = c.inverse;
    setWindowTitle(k.name.empty() ? tx("Retta di taratura") : tx("Retta di taratura") + " — " + qs(k.name));
    resize(820, 480);

    table_ = new QTableWidget(0, 2);
    table_->setHorizontalHeaderLabels({withUnit(tx("Concentrazione\no volume"), k.concUnit), withUnit((c.height ? tx("Altezza") : tx("Area")) + "\n", k.signalUnit)});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->verticalHeader()->setDefaultSectionSize(24);
    table_->setMinimumWidth(340);
    table_->installEventFilter(this);
    zero_ = new QCheckBox(tx("Forza il passaggio per lo zero"));
    zero_->setChecked(k.throughZero);
    result_ = new QLabel;
    result_->setWordWrap(true);
    result_->setMinimumHeight(70);
    result_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* hint = new QLabel(tx("Scrivi gli standard, uno per riga, o incolla due colonne da Excel."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#555");
    plot_ = new PlotWidget;
    plot_->setMinimumSize(380, 300);
    plot_->setGraph(graph_);

    auto* left = new QVBoxLayout;
    left->addWidget(hint);
    left->addWidget(table_, 1);
    left->addWidget(zero_);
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
        table_->item(static_cast<int>(r), 0)->setText(shown(k.standards[r].conc, 12));
        table_->item(static_cast<int>(r), 1)->setText(shown(k.standards[r].signal, 12));
    }
    loading_ = false;
    connect(table_, &QTableWidget::itemChanged, this, [this] {
        if (!loading_) refresh();
    });
    connect(zero_, &QCheckBox::toggled, this, [this] { refresh(); });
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
        for (int c = 0; c < 2; ++c) table_->setItem(r, c, new QTableWidgetItem);
    }
    loading_ = was;
}

QString CalibrationLineDialog::read(chrom::Compound& k, sing::stats::LinearFit* fit) const {
    k = k_;
    k.standards.clear();
    k.throughZero = zero_->isChecked();
    for (int r = 0; r < table_->rowCount(); ++r) {
        double v[2];
        int written = 0;
        for (int c = 0; c < 2; ++c) {
            const QString cell = table_->item(r, c)->text().trimmed();
            if (cell.isEmpty()) continue;
            ++written;
            bool ok = false;
            QString t = cell;
            v[c] = t.replace(',', '.').replace(QChar(0x2212), '-').toDouble(&ok);
            if (!ok || !std::isfinite(v[c])) return QString(tx("Riga %1: «%2» non è un numero.")).arg(r + 1).arg(cell);
        }
        if (written == 1) return QString(tx("Riga %1: servono entrambi i valori.")).arg(r + 1);
        if (written == 2) k.standards.push_back({v[0], v[1]});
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
    if (table_->rowCount() && !(table_->item(table_->rowCount() - 1, 0)->text() + table_->item(table_->rowCount() - 1, 1)->text()).trimmed().isEmpty()) addRows(5);
    chrom::Compound k;
    sing::stats::LinearFit f;
    const QString err = read(k, &f);
    const bool line = err.isEmpty() && !k.standards.empty();

    LayerSpec& L = graph_->layers[0];
    L.series.clear();
    const QString conc = withUnit("C", k.concUnit), signal = withUnit(c_.height ? tx("Altezza") : tx("Area"), k.signalUnit);
    L.x.title = c_.inverse ? signal : conc;
    L.y.title = c_.inverse ? conc : signal;
    SeriesSpec points;
    points.style = SeriesStyle::Scatter;
    points.symbolSize = 7;
    for (const chrom::Standard& s : k.standards) {
        points.x.append(c_.inverse ? s.signal : s.conc);
        points.y.append(c_.inverse ? s.conc : s.signal);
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
            for (const QModelIndex& i : table_->selectionModel()->selectedIndexes()) table_->item(i.row(), i.column())->setText("");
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
        for (int j = 0; j < cells.size() && c0 + j < 2; ++j) table_->item(r0 + i, c0 + j)->setText(cells[j].trimmed());
    }
    loading_ = false;
    refresh();
}
