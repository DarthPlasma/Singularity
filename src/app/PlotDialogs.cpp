#include "app/PlotDialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/Lang.h"
#include "app/PlotWidget.h"
#include "app/Settings.h"

namespace {
constexpr int kMaxSide = 30000;             // the painter stops at 32767
constexpr double kMaxPixels = 200e6;        // 800 MB while it is drawn
}  // namespace

ExportDialog::ExportDialog(Picture* plot, QWidget* parent) : QDialog(parent), plot_(plot) {
    setWindowTitle(tx("Esporta immagine"));
    width_ = std::max(plot->pictureSize().width(), 100.0);
    height_ = std::max(plot->pictureSize().height(), 75.0);
    ratio_ = width_ / height_;
    QSettings st;

    format_ = new QComboBox;
    format_->addItem("PNG", "png");
    format_->addItem("JPEG", "jpg");
    format_->addItem(tx("SVG (vettoriale)"), "svg");
    format_->addItem(tx("PDF (vettoriale)"), "pdf");
    format_->setCurrentIndex(std::max(0, format_->findData(st.value("export/format", "png"))));
    unit_ = new QComboBox;
    unit_->addItem("cm", "cm");
    unit_->addItem("mm", "mm");
    unit_->addItem(tx("pollici"), "in");
    unit_->addItem("pixel", "px");
    unit_->setCurrentIndex(std::max(0, unit_->findData(st.value("export/unit", "cm"))));
    dpi_ = new QComboBox;
    dpi_->setEditable(true);
    dpi_->setInsertPolicy(QComboBox::NoInsert);
    dpi_->addItems({"96", "150", "300", "600", "1200"});
    dpi_->setCurrentText(st.value("export/dpi", "300").toString());
    w_ = new QDoubleSpinBox;
    h_ = new QDoubleSpinBox;
    keep_ = new QCheckBox(tx("Mantieni le proporzioni"));
    keep_->setChecked(true);
    keep_->setEnabled(!plot->fixedShape());
    info_ = new QLabel;
    preview_ = new QLabel;
    preview_->setFixedSize(420, 300);
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setStyleSheet("background:#d6dbe2;");

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Formato:"), format_);
    form->addRow(tx("Misure in:"), unit_);
    form->addRow(tx("Larghezza:"), w_);
    form->addRow(tx("Altezza:"), h_);
    form->addRow("", keep_);
    form->addRow(tx("Risoluzione (dpi):"), dpi_);
    form->addRow(tx("Immagine:"), info_);
    auto* mid = new QHBoxLayout;
    mid->addLayout(form, 1);
    mid->addWidget(preview_);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(tx("Esporta…"));
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(mid);
    lay->addWidget(bb);

    connect(w_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_) return;
        width_ = v * perUnit();
        if (keep_->isChecked()) height_ = width_ / ratio_;
        showSize();
        refresh();
    });
    connect(h_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_) return;
        height_ = v * perUnit();
        if (keep_->isChecked()) width_ = height_ * ratio_;
        showSize();
        refresh();
    });
    connect(keep_, &QCheckBox::toggled, this, [this](bool on) {
        if (on) ratio_ = width_ / height_;
    });
    connect(unit_, &QComboBox::currentIndexChanged, this, [this] { showSize(); refresh(); });
    connect(format_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(dpi_, &QComboBox::currentTextChanged, this, [this] {
        // a size in pixels stays: it is the size on paper that changes
        if (unit_->currentData() == "px" && !loading_) {
            width_ = w_->value() * perUnit();
            height_ = h_->value() * perUnit();
        }
        refresh();
    });
    showSize();
    refresh();
}

QString ExportDialog::suffix() const { return format_->currentData().toString(); }
QSizeF ExportDialog::size() const { return {width_, height_}; }

double ExportDialog::dpi() const {
    bool ok = false;
    const double v = dpi_->currentText().trimmed().replace(',', '.').toDouble(&ok);
    return ok && v >= 20 && v <= 4800 ? v : 0;
}

QSize ExportDialog::pixels() const {
    return {static_cast<int>(std::lround(width_ * dpi() / 96)), static_cast<int>(std::lround(height_ * dpi() / 96))};
}

double ExportDialog::perUnit() const {
    const QString u = unit_->currentData().toString();
    if (u == "px") return 96 / (dpi() > 0 ? dpi() : 300);
    return u == "in" ? 96 : u == "mm" ? 96 / 25.4 : 96 / 2.54;
}

void ExportDialog::showSize() {
    loading_ = true;
    const QString u = unit_->currentData().toString();
    for (QDoubleSpinBox* b : {w_, h_}) {
        b->setDecimals(u == "px" ? 0 : u == "mm" ? 1 : 2);
        b->setRange(48 / perUnit(), 96 * 100 / perUnit());
        b->setSingleStep(u == "px" ? 100 : u == "mm" ? 5 : 0.5);
    }
    w_->setValue(width_ / perUnit());
    h_->setValue(height_ / perUnit());
    loading_ = false;
}

void ExportDialog::refresh() {
    const bool raster = suffix() == "png" || suffix() == "jpg";
    dpi_->setEnabled(raster);
    const QSize px = pixels();
    const bool wrong = raster && dpi() <= 0;
    const bool big = raster && (std::max(px.width(), px.height()) > kMaxSide || double(px.width()) * px.height() > kMaxPixels);
    info_->setText(!raster ? tx("vettoriale: nitida a ogni ingrandimento")
                   : wrong ? tx("scrivi una risoluzione da 20 a 4800")
                   : big   ? QString(tx("%1 × %2 pixel: troppo grande")).arg(px.width()).arg(px.height())
                           : QString(tx("%1 × %2 pixel")).arg(px.width()).arg(px.height()));
    info_->setStyleSheet(wrong || big ? "color:#c62828;" : "");
    if (auto* bb = findChild<QDialogButtonBox*>()) bb->button(QDialogButtonBox::Ok)->setEnabled(!wrong && !big);
    // the real layout at this size, shrunk to fit
    const double k = std::min({(preview_->width() - 12) / width_, (preview_->height() - 12) / height_, 1.0});
    QPixmap pm = QPixmap::fromImage(plot_->toImage(size(), std::min(4.0, k * 2)).scaled(
        QSizeF(width_ * k * 2, height_ * k * 2).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    pm.setDevicePixelRatio(2);
    preview_->setPixmap(pm);
}

void ExportDialog::run(Picture* plot, const QString& name, QWidget* parent) {
    ExportDialog dlg(plot, parent);
    if (dlg.exec() != QDialog::Accepted) return;
    QSettings st;
    st.setValue("export/format", dlg.suffix());
    st.setValue("export/unit", dlg.unit_->currentData());
    if (dlg.dpi() > 0) st.setValue("export/dpi", dlg.dpi_->currentText());
    const QString ext = "." + dlg.suffix();
    QString path = QFileDialog::getSaveFileName(parent, tx("Esporta grafico"), st.value("exportDir").toString() + "/" + name + ext,
                                                dlg.suffix().toUpper() + " (*" + ext + ")");
    if (path.isEmpty()) return;
    // The format is the one chosen here, whatever is typed as the name.
    if (QFileInfo(path).suffix().toLower() != dlg.suffix() && !(ext == ".jpg" && path.endsWith(".jpeg", Qt::CaseInsensitive))) {
        path += ext;
        if (QFileInfo::exists(path) &&
            QMessageBox::question(parent, tx("Esporta grafico"), QString(tx("«%1» esiste già. Vuoi sostituirlo?")).arg(QFileInfo(path).fileName())) !=
                QMessageBox::Yes)
            return;
    }
    st.setValue("exportDir", QFileInfo(path).absolutePath());
    QString err;
    if (!plot->exportTo(path, dlg.size(), dlg.dpi(), &err)) QMessageBox::warning(parent, tx("Esporta grafico"), err);
}

// ========================================================= AxisRangeDialog

AxisRangeDialog::AxisRangeDialog(PlotWidget* plot, int layer, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer) {
    setWindowTitle(tx("Intervallo degli assi"));
    const LayerSpec& L = plot->graph()->layers[layer];
    auto* grid = new QGridLayout;
    grid->addWidget(new QLabel(tx("Automatico")), 0, 1);
    grid->addWidget(new QLabel(tx("Da")), 0, 2);
    grid->addWidget(new QLabel(tx("A")), 0, 3);
    grid->addWidget(new QLabel(tx("Un numero ogni")), 0, 4);
    const AxisSpec* specs[] = {&L.x, &L.y, &L.y2};
    const QString names[] = {"X", "Y", tx("Y destra")};
    for (int k = 0; k < (L.hasY2() ? 3 : 2); ++k) {
        Row& r = rows_[k];
        double lo = specs[k]->min, hi = specs[k]->max;
        plot->shownRange(layer, k, lo, hi);
        r.automatic = new QCheckBox;
        r.automatic->setChecked(specs[k]->autoRange);
        r.from = new QLineEdit(prefs::inGraph(QString::number(lo, 'g', 6)));
        r.to = new QLineEdit(prefs::inGraph(QString::number(hi, 'g', 6)));
        for (QLineEdit* e : {r.from, r.to}) connect(e, &QLineEdit::textEdited, this, [c = r.automatic] { c->setChecked(false); });
        grid->addWidget(new QLabel(names[k]), k + 1, 0);
        grid->addWidget(r.automatic, k + 1, 1, Qt::AlignCenter);
        grid->addWidget(r.from, k + 1, 2);
        grid->addWidget(r.to, k + 1, 3);
        r.step = new QLineEdit(specs[k]->step > 0 ? prefs::inGraph(QString::number(specs[k]->step, 'g', 8)) : QString());
        r.step->setPlaceholderText(tx("automatico"));
        r.step->setToolTip(tx("La distanza fra un numero e il successivo, nell'unità dell'asse. Su un asse logaritmico: quante decadi. Vuoto: automatico."));
        grid->addWidget(r.step, k + 1, 4);
    }
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(grid);
    lay->addWidget(bb);
}

void AxisRangeDialog::accept() {
    if (!plot_->graph() || layer_ >= plot_->graph()->layers.size()) return QDialog::reject();
    LayerSpec& L = plot_->graph()->layers[layer_];
    AxisSpec* specs[] = {&L.x, &L.y, &L.y2};
    AxisSpec now[] = {L.x, L.y, L.y2};
    for (int k = 0; k < 3; ++k) {
        const Row& r = rows_[k];
        if (!r.automatic) continue;
        const QString every = r.step->text().trimmed().replace(',', '.');
        bool ok = true;
        now[k].step = every.isEmpty() ? 0 : every.toDouble(&ok);
        if (!ok || !std::isfinite(now[k].step) || (now[k].step <= 0 && !every.isEmpty())) {
            QMessageBox::warning(this, windowTitle(), tx("«Un numero ogni» deve essere maggiore di zero, o vuoto."));
            r.step->setFocus();
            return;
        }
        now[k].autoRange = r.automatic->isChecked();
        if (now[k].autoRange) continue;
        bool ok1 = false, ok2 = false;
        const double a = r.from->text().trimmed().replace(',', '.').toDouble(&ok1);
        const double b = r.to->text().trimmed().replace(',', '.').toDouble(&ok2);
        QString why;
        if (!ok1 || !ok2 || !std::isfinite(a) || !std::isfinite(b)) why = tx("Scrivi due numeri, «Da» e «A».");
        else if (a >= b) why = tx("«Da» deve essere minore di «A».");
        else if (now[k].log && a <= 0) why = tx("Su un asse logaritmico l'intervallo deve essere maggiore di zero.");
        if (!why.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), why);
            (ok1 ? r.to : r.from)->setFocus();
            return;
        }
        now[k].min = a;
        now[k].max = b;
    }
    for (int k = 0; k < 3; ++k) *specs[k] = now[k];
    plot_->update();
    emit plot_->edited();
    QDialog::accept();
}

// ========================================================= AxisStyleDialog

AxisStyleDialog::AxisStyleDialog(PlotWidget* plot, int layer, int axis, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer), axis_(axis) {
    const LayerSpec& L = plot->graph()->layers[layer];
    before_[0] = L.x;
    before_[1] = L.y;
    before_[2] = L.y2;
    const QString names[] = {"X", "Y", tx("Y destra")};
    setWindowTitle(QString(tx("Asse %1")).arg(names[axis]));
    title_ = new QLineEdit(before_[axis].title);
    title_->setPlaceholderText(tx("dal nome della colonna"));
    title_->setToolTip(tx("Pedice: H/d2/dO. Apice: cm/u-2/u. Grassetto /b…/b, corsivo /i…/i, lettere greche /g…/g."));
    const TextStyle now[] = {before_[axis].numbers, before_[axis].titleStyle};
    const double usual[] = {kNumberPt, kTitlePt};
    const QString groups[] = {tx("Numeri dell'asse"), tx("Titolo dell'asse")};
    auto* lay = new QVBoxLayout(this);
    for (int k = 0; k < 2; ++k) {
        Row& r = rows_[k];
        r.family = new QComboBox;
        r.family->addItem(tx("Quello del programma"), QString());
        QStringList fonts = paperFonts();
        if (!now[k].family.isEmpty() && !fonts.contains(now[k].family)) fonts << now[k].family;
        for (const QString& f : fonts) {
            r.family->addItem(f, f);
            QFont shown = font();
            shown.setFamilies(fontWithSubstitutes(f));
            r.family->setItemData(r.family->count() - 1, shown, Qt::FontRole);
        }
        r.family->setCurrentIndex(std::max(0, r.family->findData(now[k].family)));
        r.size = new QDoubleSpinBox;
        r.size->setRange(4, 72);
        r.size->setDecimals(2);
        r.size->setSingleStep(0.5);
        r.size->setSuffix(" pt");
        r.size->setValue(now[k].size > 0 ? now[k].size : usual[k]);
        r.bold = new QCheckBox(tx("Grassetto"));
        r.italic = new QCheckBox(tx("Corsivo"));
        r.bold->setChecked(now[k].bold);
        r.italic->setChecked(now[k].italic);
        auto* box = new QGroupBox(groups[k]);
        auto* form = new QFormLayout(box);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        if (k == 1) form->addRow(tx("Testo:"), title_);
        form->addRow(tx("Carattere:"), r.family);
        form->addRow(tx("Dimensione:"), r.size);
        auto* style = new QHBoxLayout;
        style->addWidget(r.bold);
        style->addWidget(r.italic);
        style->addStretch(1);
        form->addRow("", style);
        lay->addWidget(box);
        connect(r.family, &QComboBox::currentIndexChanged, this, &AxisStyleDialog::apply);
        connect(r.size, &QDoubleSpinBox::valueChanged, this, &AxisStyleDialog::apply);
        connect(r.bold, &QCheckBox::toggled, this, &AxisStyleDialog::apply);
        connect(r.italic, &QCheckBox::toggled, this, &AxisStyleDialog::apply);
    }
    // the axes are usually alike: together as long as they are
    all_ = new QCheckBox(tx("Stessi caratteri su tutti gli assi"));
    auto like = [](const AxisSpec& a, const AxisSpec& b) { return a.numbers == b.numbers && a.titleStyle == b.titleStyle; };
    all_->setChecked(like(L.x, L.y) && (!L.hasY2() || like(L.x, L.y2)));
    lay->addWidget(all_);
    connect(all_, &QCheckBox::toggled, this, &AxisStyleDialog::apply);
    connect(title_, &QLineEdit::textEdited, this, &AxisStyleDialog::apply);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    setMinimumWidth(360);
}

void AxisStyleDialog::apply() {
    if (!plot_->graph() || layer_ >= plot_->graph()->layers.size()) return;
    LayerSpec& L = plot_->graph()->layers[layer_];
    AxisSpec* axes[] = {&L.x, &L.y, &L.y2};
    TextStyle now[2];
    const double usual[] = {kNumberPt, kTitlePt};
    for (int k = 0; k < 2; ++k) {
        now[k].family = rows_[k].family->currentData().toString();
        now[k].size = rows_[k].size->value() == usual[k] ? 0 : rows_[k].size->value();
        now[k].bold = rows_[k].bold->isChecked();
        now[k].italic = rows_[k].italic->isChecked();
    }
    for (int k = 0; k < 3; ++k) {
        const bool mine = k == axis_ || all_->isChecked();
        axes[k]->numbers = mine ? now[0] : before_[k].numbers;
        axes[k]->titleStyle = mine ? now[1] : before_[k].titleStyle;
    }
    axes[axis_]->title = title_->text();
    plot_->update();
    emit plot_->edited();
}

void AxisStyleDialog::reject() {
    if (plot_->graph() && layer_ < plot_->graph()->layers.size()) {
        LayerSpec& L = plot_->graph()->layers[layer_];
        L.x = before_[0];
        L.y = before_[1];
        L.y2 = before_[2];
        plot_->update();
        emit plot_->edited();
    }
    QDialog::reject();
}

// ========================================================= GraphSizeDialog

GraphSizeDialog::GraphSizeDialog(QSizeF size, bool keepRatio, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tx("Dimensioni del grafico"));
    w_ = new QDoubleSpinBox;
    h_ = new QDoubleSpinBox;
    for (QDoubleSpinBox* b : {w_, h_}) {
        b->setDecimals(2);
        b->setSingleStep(0.5);
        b->setSuffix(" cm");
    }
    w_->setRange(4.5, 100);
    h_->setRange(3.5, 100);
    w_->setValue(size.width() / kMm / 10);
    h_->setValue(size.height() / kMm / 10);
    ratio_ = size.width() / size.height();
    keep_ = new QCheckBox(tx("Mantieni le proporzioni"));
    keep_->setChecked(keepRatio);
    connect(keep_, &QCheckBox::toggled, this, [this] { ratio_ = w_->value() / h_->value(); });
    connect(w_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_ || !keep_->isChecked()) return;
        loading_ = true;
        h_->setValue(v / ratio_);
        loading_ = false;
    });
    connect(h_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (loading_ || !keep_->isChecked()) return;
        loading_ = true;
        w_->setValue(v * ratio_);
        loading_ = false;
    });
    auto* form = new QFormLayout;
    form->addRow(tx("Larghezza:"), w_);
    form->addRow(tx("Altezza:"), h_);
    form->addRow("", keep_);
    form->addRow(new QLabel(tx("Un foglio A4 è largo 21 cm.")));
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(bb);
}

QSizeF GraphSizeDialog::size() const { return QSizeF(w_->value(), h_->value()) * 10 * kMm; }
bool GraphSizeDialog::keepRatio() const { return keep_->isChecked(); }
