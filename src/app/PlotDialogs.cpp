#include "app/PlotDialogs.h"
#include "app/Theme.h"

#include <QApplication>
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
#include <QColorDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/ColorMap.h"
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
    grid->addWidget(new QLabel(tx("Interruzione da")), 0, 5);
    grid->addWidget(new QLabel(tx("a")), 0, 6);
    grid->addWidget(new QLabel(tx("Prima parte")), 0, 7);
    const AxisSpec* specs[] = {&L.x, &L.y, &L.y2};
    const QString names[] = {"X", "Y", L.space.on ? QString("Z") : tx("Y destra")};
    for (int k = 0; k < (L.hasY2() ? 3 : 2); ++k) {
        Row& r = rows_[k];
        double lo = specs[k]->min, hi = specs[k]->max;
        plot->shownRange(layer, k, lo, hi);
        r.automatic = new QCheckBox;
        r.automatic->setChecked(specs[k]->autoRange);
        r.from = new QLineEdit(prefs::inGraph(QString::number(lo, 'g', 6)));
        r.to = new QLineEdit(prefs::inGraph(QString::number(hi, 'g', 6)));
        for (QLineEdit* e : {r.from, r.to}) {
            e->setMinimumWidth(90);
            connect(e, &QLineEdit::textEdited, this, [c = r.automatic] { c->setChecked(false); });
        }
        grid->addWidget(new QLabel(names[k]), k + 1, 0);
        grid->addWidget(r.automatic, k + 1, 1, Qt::AlignCenter);
        grid->addWidget(r.from, k + 1, 2);
        grid->addWidget(r.to, k + 1, 3);
        r.step = new QLineEdit(specs[k]->step > 0 ? prefs::inGraph(QString::number(specs[k]->step, 'g', 8)) : QString());
        r.step->setPlaceholderText(tx("automatico"));
        r.step->setToolTip(tx("La distanza fra un numero e il successivo, nell'unità dell'asse. Su un asse logaritmico: quante decadi. Vuoto: automatico."));
        grid->addWidget(r.step, k + 1, 4);
        const bool cut = specs[k]->hasBreak();
        r.cutFrom = new QLineEdit(cut ? prefs::inGraph(QString::number(specs[k]->breakFrom, 'g', 8)) : QString());
        r.cutTo = new QLineEdit(cut ? prefs::inGraph(QString::number(specs[k]->breakTo, 'g', 8)) : QString());
        for (QLineEdit* e : {r.cutFrom, r.cutTo}) {
            e->setPlaceholderText(tx("nessuna"));
            e->setMinimumWidth(90);
            e->setToolTip(tx("Il tratto da saltare: l'asse si interrompe con due barrette e riprende dopo. Vuoto: asse intero."));
        }
        r.share = new QSpinBox;
        r.share->setRange(0, 95);
        r.share->setSpecialValueText(tx("Auto"));
        r.share->setSuffix(" %");
        r.share->setValue(static_cast<int>(std::lround(specs[k]->breakShare * 100)));
        r.share->setToolTip(tx("Quanto dell'asse occupa la parte prima dell'interruzione."));
        grid->addWidget(r.cutFrom, k + 1, 5);
        grid->addWidget(r.cutTo, k + 1, 6);
        grid->addWidget(r.share, k + 1, 7);
        for (QWidget* w : std::initializer_list<QWidget*>{r.cutFrom, r.cutTo, r.share}) w->setEnabled(!L.space.on);  // an axis in space is whole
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
        const QString c1 = r.cutFrom->text().trimmed().replace(',', '.'), c2 = r.cutTo->text().trimmed().replace(',', '.');
        now[k].breakFrom = now[k].breakTo = now[k].breakShare = 0;
        if (!c1.isEmpty() || !c2.isEmpty()) {
            bool ok1 = false, ok2 = false;
            const double u = c1.toDouble(&ok1), v = c2.toDouble(&ok2);
            if (!ok1 || !ok2 || !std::isfinite(u) || !std::isfinite(v) || u >= v || (now[k].log && u <= 0)) {
                QMessageBox::warning(this, windowTitle(), tx("Per l'interruzione servono due numeri, il primo minore del secondo (e maggiore di zero su un asse logaritmico)."));
                (ok1 ? r.cutTo : r.cutFrom)->setFocus();
                return;
            }
            now[k].breakFrom = u;
            now[k].breakTo = v;
            now[k].breakShare = r.share->value() / 100.0;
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
    if (L.equalAspect && (L.x.hasBreak() || L.y.hasBreak() || L.y2.hasBreak())) L.equalAspect = false;  // the two do not go together
    plot_->update();
    emit plot_->edited();
    QDialog::accept();
}

// ================================================================= FontRow

void FontRow::build(QFormLayout* form, const TextStyle& now, double usual, const QString& automatic, const std::function<void()>& changed) {
    usual_ = usual;
    family = new QComboBox;
    family->addItem(automatic, QString());
    QStringList fonts = paperFonts();
    if (!now.family.isEmpty() && !fonts.contains(now.family)) fonts << now.family;
    for (const QString& f : fonts) {
        family->addItem(f, f);
        QFont shown = QApplication::font();
        shown.setFamilies(fontWithSubstitutes(f));
        family->setItemData(family->count() - 1, shown, Qt::FontRole);
    }
    family->setCurrentIndex(std::max(0, family->findData(now.family)));
    size = new QDoubleSpinBox;
    size->setRange(4, 72);
    size->setDecimals(2);
    size->setSingleStep(0.5);
    size->setSuffix(" pt");
    size->setValue(now.size > 0 ? now.size : usual);
    bold = new QCheckBox(tx("Grassetto"));
    italic = new QCheckBox(tx("Corsivo"));
    bold->setChecked(now.bold);
    italic->setChecked(now.italic);
    form->addRow(tx("Carattere:"), family);
    form->addRow(tx("Dimensione:"), size);
    auto* style = new QHBoxLayout;
    style->addWidget(bold);
    style->addWidget(italic);
    style->addStretch(1);
    form->addRow("", style);
    QObject::connect(family, &QComboBox::currentIndexChanged, family, [changed] { changed(); });
    QObject::connect(size, &QDoubleSpinBox::valueChanged, size, [changed] { changed(); });
    QObject::connect(bold, &QCheckBox::toggled, bold, [changed] { changed(); });
    QObject::connect(italic, &QCheckBox::toggled, italic, [changed] { changed(); });
}

TextStyle FontRow::style() const {
    TextStyle t;
    t.family = family->currentData().toString();
    t.size = size->value() == usual_ ? 0 : size->value();
    t.bold = bold->isChecked();
    t.italic = italic->isChecked();
    return t;
}

// ========================================================= AxisStyleDialog

AxisStyleDialog::AxisStyleDialog(PlotWidget* plot, int layer, int axis, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer), axis_(axis) {
    const LayerSpec& L = plot->graph()->layers[layer];
    before_[0] = L.x;
    before_[1] = L.y;
    before_[2] = L.y2;
    const QString names[] = {"X", "Y", L.space.on ? QString("Z") : tx("Y destra")};
    setWindowTitle(QString(tx("Asse %1")).arg(names[axis]));
    title_ = new QLineEdit(before_[axis].title);
    title_->setPlaceholderText(tx("dal nome della colonna"));
    title_->setToolTip(tx("Pedice: H/d2/dO. Apice: cm/u-2/u. Grassetto /b…/b, corsivo /i…/i, lettere greche /g…/g."));
    const TextStyle now[] = {before_[axis].numbers, before_[axis].titleStyle};
    const double usual[] = {kNumberPt, kTitlePt};
    const QString groups[] = {tx("Numeri dell'asse"), tx("Titolo dell'asse")};
    auto* lay = new QVBoxLayout(this);
    for (int k = 0; k < 2; ++k) {
        auto* box = new QGroupBox(groups[k]);
        auto* form = new QFormLayout(box);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        if (k == 1) form->addRow(tx("Testo:"), title_);
        rows_[k].build(form, now[k], usual[k], tx("Quello del programma"), [this] { apply(); });
        lay->addWidget(box);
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
    const TextStyle now[] = {rows_[0].style(), rows_[1].style()};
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

// ======================================================= LegendStyleDialog

LegendStyleDialog::LegendStyleDialog(PlotWidget* plot, int layer, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer) {
    before_ = plot->graph()->layers[layer].legendStyle;
    setWindowTitle(tx("Caratteri della legenda"));
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    row_.build(form, before_, kLegendPt, tx("Quello dell'asse X"), [this] { preview(row_.style()); });
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(bb);
    setMinimumWidth(340);
}

void LegendStyleDialog::preview(const TextStyle& t) {
    if (!plot_->graph() || layer_ >= plot_->graph()->layers.size()) return;
    plot_->graph()->layers[layer_].legendStyle = t;
    plot_->update();
    emit plot_->edited();
}

void LegendStyleDialog::reject() {
    preview(before_);
    QDialog::reject();
}

// ======================================================== AnnotationDialog

namespace {
QDialogButtonBox* buttonsOf(QDialog* d) {
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return bb;
}
void showColor(QPushButton* b, const QColor& c) {
    theme::keepColours(b);
    b->setStyleSheet(QString("background:%1; color:%2").arg(c.name(), c.lightness() > 140 ? "black" : "white"));
}
double number(const QLineEdit* e, bool* ok) {
    const double v = e->text().trimmed().replace(',', '.').toDouble(ok);
    *ok = *ok && std::isfinite(v);
    return v;
}
}  // namespace

AnnotationDialog::AnnotationDialog(PlotWidget* plot, int layer, int index, const AnnotationSpec& start, QWidget* parent)
    : QDialog(parent), plot_(plot), layer_(layer), index_(index), new_(index < 0), before_(start), now_(start) {
    setWindowTitle(tx("Testo e freccia"));
    text_ = new QPlainTextEdit(start.text);
    text_->setTabChangesFocus(true);
    text_->setFixedHeight(70);
    text_->setToolTip(tx("Pedice: H/d2/dO. Apice: cm/u-2/u. Grassetto /b…/b, corsivo /i…/i, lettere greche /g…/g."));
    arrow_ = new QComboBox;
    arrow_->addItems({tx("Nessuna"), tx("Una punta"), tx("Due punte"), tx("Linea senza punta")});
    arrow_->setCurrentIndex(start.arrow);
    where_ = new QComboBox;
    where_->addItems({tx("Sui dati: si sposta con zoom e assi"), tx("Fermo nel riquadro")});
    where_->setObjectName("place");
    where_->setCurrentIndex(start.fixed ? 1 : 0);
    where_->setEnabled(!plot->inSpace(layer));
    color_ = new QPushButton(tx("Colore…"));
    showColor(color_, start.color);
    width_ = new QDoubleSpinBox;
    width_->setRange(0.1, 20);
    width_->setSingleStep(0.5);
    width_->setValue(start.width);
    frame_ = new QCheckBox(tx("Bordo attorno al testo, su fondo bianco"));
    frame_->setChecked(start.frame);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Testo:"), text_);
    form->addRow(tx("Freccia:"), arrow_);
    form->addRow(tx("Posizione:"), where_);
    form->addRow(tx("Colore:"), color_);
    form->addRow(tx("Spessore linea:"), width_);
    font_.build(form, start.style, kLegendPt, tx("Quello dell'asse X"), [this] { change(); });
    form->addRow("", frame_);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(buttonsOf(this));
    setMinimumWidth(420);
    if (new_) {
        auto& all = plot_->graph()->layers[layer_].annotations;
        index_ = static_cast<int>(all.size());
        all.append(now_);
    }
    show(&now_);
    connect(text_, &QPlainTextEdit::textChanged, this, &AnnotationDialog::change);
    connect(arrow_, &QComboBox::activated, this, &AnnotationDialog::change);
    connect(where_, &QComboBox::activated, this, &AnnotationDialog::change);
    connect(width_, &QDoubleSpinBox::valueChanged, this, &AnnotationDialog::change);
    connect(frame_, &QCheckBox::toggled, this, &AnnotationDialog::change);
    connect(color_, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(now_.color, this, tx("Colore"));
        if (!c.isValid()) return;
        now_.color = c;
        showColor(color_, c);
        change();
    });
    text_->setFocus();
}

void AnnotationDialog::show(const AnnotationSpec* a) {
    GraphSpec* g = plot_->graph();
    if (!g || layer_ >= g->layers.size() || index_ >= g->layers[layer_].annotations.size()) return;
    if (a) g->layers[layer_].annotations[index_] = *a;
    else g->layers[layer_].annotations.removeAt(index_);
    plot_->selectAnnotation(a ? layer_ : -1, a ? index_ : -1);
    plot_->update();
    emit plot_->edited();
}

void AnnotationDialog::change() {
    now_.text = text_->toPlainText();
    const auto arrow = static_cast<AnnotationSpec::Arrow>(arrow_->currentIndex());
    if (arrow != AnnotationSpec::NoArrow && now_.arrow == AnnotationSpec::NoArrow) {
        // the place of a text alone is not where an arrow would end
        const auto g = plot_->annotationGeo(layer_, index_);
        if (g.shown) {
            AnnotationSpec a = plot_->newAnnotation(layer_, g.at, true);
            const bool fixed = now_.fixed;
            plot_->anchor(layer_, a, fixed);
            now_.tip = a.at;
        }
    }
    now_.arrow = arrow;
    plot_->anchor(layer_, now_, where_->currentIndex() == 1);
    now_.width = width_->value();
    now_.frame = frame_->isChecked();
    now_.style = font_.style();
    show(&now_);
}

void AnnotationDialog::accept() {
    change();
    if (now_.text.trimmed().isEmpty() && now_.arrow == AnnotationSpec::NoArrow) {
        QMessageBox::warning(this, windowTitle(), tx("Scrivi un testo o scegli una freccia."));
        return text_->setFocus();
    }
    QDialog::accept();
}

void AnnotationDialog::reject() {
    show(new_ ? nullptr : &before_);
    QDialog::reject();
}

// ============================================================= InsetDialog

InsetDialog::InsetDialog(PlotWidget* plot, int layer, int index, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer), index_(index) {
    setWindowTitle(tx("Riquadro ingrandito"));
    const InsetSpec& i = plot->graph()->layers[layer].insets[index];
    const double v[] = {i.x0, i.x1, i.y0, i.y1};
    auto* grid = new QGridLayout;
    grid->addWidget(new QLabel(tx("Da")), 0, 1);
    grid->addWidget(new QLabel(tx("A")), 0, 2);
    grid->addWidget(new QLabel("X"), 1, 0);
    grid->addWidget(new QLabel("Y"), 2, 0);
    for (int k = 0; k < 4; ++k) {
        ends_[k] = new QLineEdit(prefs::inGraph(QString::number(v[k], 'g', 6)));
        ends_[k]->setObjectName(QString("end%1").arg(k));
        grid->addWidget(ends_[k], 1 + k / 2, 1 + k % 2);
    }
    auto side = [](double part) {
        auto* b = new QSpinBox;
        b->setRange(10, 100);
        b->setSuffix(" %");
        b->setValue(static_cast<int>(std::lround(part * 100)));
        return b;
    };
    width_ = side(i.place.width());
    height_ = side(i.place.height());
    region_ = new QCheckBox(tx("Segna la zona sul grafico"));
    links_ = new QCheckBox(tx("Linee fra la zona e il riquadro"));
    numbers_ = new QCheckBox(tx("Numeri sugli assi"));
    region_->setChecked(i.region);
    links_->setChecked(i.links);
    links_->setEnabled(i.region);
    numbers_->setChecked(i.numbers);
    connect(region_, &QCheckBox::toggled, links_, &QWidget::setEnabled);
    auto* form = new QFormLayout;
    form->addRow(tx("Larghezza, del grafico:"), width_);
    form->addRow(tx("Altezza, del grafico:"), height_);
    form->addRow("", region_);
    form->addRow("", links_);
    form->addRow("", numbers_);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(new QLabel(tx("Zona ingrandita:")));
    lay->addLayout(grid);
    lay->addLayout(form);
    lay->addWidget(buttonsOf(this));
}

void InsetDialog::accept() {
    GraphSpec* g = plot_->graph();
    if (!g || layer_ >= g->layers.size() || index_ >= g->layers[layer_].insets.size()) return QDialog::reject();
    LayerSpec& L = g->layers[layer_];
    InsetSpec now = L.insets[index_];
    double* to[] = {&now.x0, &now.x1, &now.y0, &now.y1};
    const QString kept[] = {prefs::inGraph(QString::number(now.x0, 'g', 6)), prefs::inGraph(QString::number(now.x1, 'g', 6)),
                            prefs::inGraph(QString::number(now.y0, 'g', 6)), prefs::inGraph(QString::number(now.y1, 'g', 6))};
    bool good = true;
    for (int k = 0; k < 4; ++k) {
        if (ends_[k]->text() == kept[k]) continue;  // not rounded to what is shown
        bool ok = false;
        *to[k] = number(ends_[k], &ok);
        good = good && ok;
    }
    if (!good || now.x0 >= now.x1 || now.y0 >= now.y1 || (L.x.log && now.x0 <= 0) || (L.y.log && now.y0 <= 0)) {
        QMessageBox::warning(this, windowTitle(), tx("Per la zona servono due numeri su ogni asse, il primo minore del secondo (e maggiore di zero su un asse logaritmico)."));
        return;
    }
    now.place.setWidth(width_->value() / 100.0);
    now.place.setHeight(height_->value() / 100.0);
    now.region = region_->isChecked();
    now.links = links_->isChecked();
    now.numbers = numbers_->isChecked();
    L.insets[index_] = now;
    plot_->update();
    emit plot_->edited();
    QDialog::accept();
}

// ======================================================== ColorScaleDialog

ColorScaleDialog::ColorScaleDialog(PlotWidget* plot, int layer, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer) {
    before_ = plot->graph()->layers[layer].scale;
    setWindowTitle(tx("Scala di colori"));
    map_ = new QComboBox;
    map_->setIconSize(QSize(90, 14));
    const QStringList names = colormap::names();
    for (int k = 0; k < names.size(); ++k) {
        QImage strip(90, 14, QImage::Format_RGB32);
        for (int x = 0; x < 90; ++x)
            for (int y = 0; y < 14; ++y) strip.setPixel(x, y, colormap::color(k, x / 89.0));
        map_->addItem(QIcon(QPixmap::fromImage(strip)), names[k]);
    }
    map_->setCurrentIndex(std::min(before_.map, map_->count() - 1));
    reversed_ = new QCheckBox(tx("Invertita"));
    log_ = new QCheckBox(tx("Logaritmica"));
    auto_ = new QCheckBox(tx("Automatico"));
    reversed_->setChecked(before_.reversed);
    log_->setChecked(before_.log);
    auto_->setChecked(before_.autoRange);
    double lo = before_.min, hi = before_.max;
    if (before_.autoRange) plot->colorRange(layer, lo, hi);
    min_ = new QLineEdit(prefs::inGraph(QString::number(lo, 'g', 6)));
    max_ = new QLineEdit(prefs::inGraph(QString::number(hi, 'g', 6)));
    title_ = new QLineEdit(before_.title);
    title_->setPlaceholderText(tx("dalla colonna Z"));
    bar_ = new QCheckBox(tx("Barra dei colori accanto al grafico"));
    bar_->setChecked(before_.bar);
    smooth_ = new QCheckBox(tx("Colori sfumati fra un punto e l'altro"));
    smooth_->setChecked(before_.smooth);
    smooth_->setToolTip(tx("Senza: una cella di colore uniforme per ogni punto. Vale per i punti su una griglia; quelli sparsi sono sempre sfumati."));
    contours_ = new QSpinBox;
    contours_->setRange(0, 50);
    contours_->setSpecialValueText(tx("nessuna"));
    contours_->setValue(before_.contours);
    auto* two = new QHBoxLayout;
    two->addWidget(reversed_);
    two->addWidget(log_);
    two->addStretch(1);
    auto* ends = new QHBoxLayout;
    ends->addWidget(auto_);
    ends->addWidget(min_);
    ends->addWidget(new QLabel("–"));
    ends->addWidget(max_);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tx("Colori:"), map_);
    form->addRow("", two);
    form->addRow(tx("Intervallo:"), ends);
    form->addRow(tx("Titolo:"), title_);
    form->addRow(tx("Curve di livello:"), contours_);
    form->addRow("", smooth_);
    form->addRow("", bar_);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(buttonsOf(this));
    setMinimumWidth(420);
    auto changed = [this] {
        QString why;
        const ColorScaleSpec c = chosen(&why);
        if (why.isEmpty()) preview(c);
    };
    connect(map_, &QComboBox::activated, this, changed);
    connect(contours_, &QSpinBox::valueChanged, this, changed);
    connect(title_, &QLineEdit::textEdited, this, changed);
    for (QCheckBox* b : {reversed_, log_, auto_, bar_, smooth_}) connect(b, &QCheckBox::toggled, this, changed);
    for (QLineEdit* e : {min_, max_})
        connect(e, &QLineEdit::textEdited, this, [this, changed] {
            const QSignalBlocker quiet(auto_);
            auto_->setChecked(false);
            changed();
        });
}

ColorScaleSpec ColorScaleDialog::chosen(QString* why) const {
    ColorScaleSpec c = before_;
    c.map = map_->currentIndex();
    c.reversed = reversed_->isChecked();
    c.log = log_->isChecked();
    c.autoRange = auto_->isChecked();
    c.title = title_->text();
    c.bar = bar_->isChecked();
    c.smooth = smooth_->isChecked();
    c.contours = contours_->value();
    if (c.autoRange) return c;
    bool ok1 = false, ok2 = false;
    c.min = number(min_, &ok1);
    c.max = number(max_, &ok2);
    if (why && (!ok1 || !ok2)) *why = tx("Scrivi i due numeri dell'intervallo dei colori.");
    else if (why && c.min >= c.max) *why = tx("Il primo numero dell'intervallo deve essere minore del secondo.");
    else if (why && c.log && c.min <= 0) *why = tx("Su una scala logaritmica l'intervallo deve essere maggiore di zero.");
    return c;
}

void ColorScaleDialog::preview(const ColorScaleSpec& c) {
    if (!plot_->graph() || layer_ >= plot_->graph()->layers.size()) return;
    plot_->graph()->layers[layer_].scale = c;
    plot_->update();
    emit plot_->edited();
}

void ColorScaleDialog::accept() {
    QString why;
    const ColorScaleSpec c = chosen(&why);
    if (!why.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), why);
        return min_->setFocus();
    }
    preview(c);
    QDialog::accept();
}

void ColorScaleDialog::reject() {
    preview(before_);
    QDialog::reject();
}

// ============================================================= SpaceDialog

SpaceDialog::SpaceDialog(PlotWidget* plot, int layer, QWidget* parent) : QDialog(parent), plot_(plot), layer_(layer) {
    const LayerSpec& L = plot->graph()->layers[layer];
    before_ = L.space;
    setWindowTitle(tx("Aspetto 3D"));
    auto spin = [](double lo, double hi, double step, const QString& suffix, double v) {
        auto* b = new QDoubleSpinBox;
        b->setRange(lo, hi);
        b->setDecimals(0);
        b->setSingleStep(step);
        b->setSuffix(suffix);
        b->setValue(v);
        return b;
    };
    azimuth_ = spin(-180, 180, 5, "°", before_.azimuth);
    azimuth_->setWrapping(true);
    elevation_ = spin(-90, 90, 5, "°", before_.elevation);
    zoom_ = spin(20, 2000, 10, " %", before_.zoom * 100);
    depth_ = spin(10, 1000, 10, " %", before_.depth * 100);
    height_ = spin(10, 1000, 10, " %", before_.height * 100);
    depth_->setEnabled(!L.equalAspect);
    if (L.equalAspect) depth_->setToolTip(tx("X e Y hanno la stessa scala: la lunghezza viene dai loro intervalli."));
    bool surface = false, line = false;
    for (const SeriesSpec& s : L.series) {
        if (s.style == SeriesStyle::Map) surface = true;
        else if (s.style != SeriesStyle::Scatter && s.style != SeriesStyle::Columns) line = true;
    }
    colour_ = new QComboBox;
    colour_->addItems({tx("Secondo Z"), tx("Secondo Y"), tx("Quello della serie")});
    colour_->setCurrentIndex(before_.colour);
    surface_ = new QComboBox;
    surface_->addItems({tx("Piena"), tx("Piena con il reticolo"), tx("Solo il reticolo")});
    surface_->setCurrentIndex(before_.surface);
    lines_ = new QSpinBox;
    lines_->setRange(2, 200);
    lines_->setValue(before_.meshLines);
    lines_->setToolTip(tx("Circa quante linee per lato: con più punti il reticolo ne salta alcuni, la superficie li usa tutti."));
    light_ = new QCheckBox(tx("Luce: le pendenze sono più chiare o più scure"));
    light_->setChecked(before_.light);
    floor_ = new QCheckBox(tx("Mappa di colore anche sul piano"));
    floor_->setChecked(before_.floorMap);
    curtain_ = new QCheckBox(tx("Curve chiuse fino al piano: nascondono quelle dietro"));
    curtain_->setChecked(before_.curtain);
    apart_ = new QCheckBox(tx("Una curva separata per ogni valore di Y"));
    apart_->setChecked(before_.perY);
    walls_ = new QCheckBox(tx("Griglia sul piano e sulle pareti"));
    walls_->setChecked(before_.walls);
    auto* view = new QGroupBox(tx("Vista"));
    auto* f1 = new QFormLayout(view);
    f1->addRow(tx("Rotazione:"), azimuth_);
    f1->addRow(tx("Altezza dello sguardo:"), elevation_);
    f1->addRow(tx("Ingrandimento:"), zoom_);
    auto* box = new QGroupBox(tx("Proporzioni, rispetto a X"));
    auto* f2 = new QFormLayout(box);
    f2->addRow(tx("Lunghezza di Y:"), depth_);
    f2->addRow(tx("Lunghezza di Z:"), height_);
    f2->addRow("", walls_);
    auto* look = new QGroupBox(tx("Colori e forme"));
    auto* f3 = new QFormLayout(look);
    f3->addRow(tx("Colore:"), colour_);
    if (surface) {
        f3->addRow(tx("Superficie:"), surface_);
        f3->addRow(tx("Linee del reticolo:"), lines_);
        f3->addRow("", light_);
        f3->addRow("", floor_);
    }
    if (line) {
        f3->addRow("", apart_);
        f3->addRow("", curtain_);
    }
    for (QWidget* w : std::initializer_list<QWidget*>{surface_, lines_, light_, floor_, apart_, curtain_})
        if (!w->parentWidget()) w->setParent(this), w->hide();
    auto* lay = new QVBoxLayout(this);
    for (QWidget* w : {view, box, look}) lay->addWidget(w);
    lay->addWidget(buttonsOf(this));
    setMinimumWidth(400);
    auto changed = [this] { preview(chosen()); };
    for (QDoubleSpinBox* b : {azimuth_, elevation_, zoom_, depth_, height_}) connect(b, &QDoubleSpinBox::valueChanged, this, changed);
    for (QComboBox* b : {colour_, surface_}) connect(b, &QComboBox::activated, this, changed);
    connect(lines_, &QSpinBox::valueChanged, this, changed);
    for (QCheckBox* b : {light_, floor_, curtain_, apart_, walls_}) connect(b, &QCheckBox::toggled, this, changed);
}

SpaceSpec SpaceDialog::chosen() const {
    SpaceSpec s = before_;
    // what was not touched keeps its decimals
    auto take = [](double& v, const QDoubleSpinBox* b, double unit) {
        if (std::fabs(b->value() - std::round(v / unit)) > 0.5) v = b->value() * unit;
    };
    take(s.azimuth, azimuth_, 1);
    take(s.elevation, elevation_, 1);
    take(s.zoom, zoom_, 0.01);
    take(s.depth, depth_, 0.01);
    take(s.height, height_, 0.01);
    s.colour = static_cast<SpaceSpec::Colour>(colour_->currentIndex());
    s.surface = static_cast<SpaceSpec::Surface>(surface_->currentIndex());
    s.meshLines = lines_->value();
    s.light = light_->isChecked();
    s.floorMap = floor_->isChecked();
    s.curtain = curtain_->isChecked();
    s.perY = apart_->isChecked();
    s.walls = walls_->isChecked();
    return s;
}

void SpaceDialog::preview(const SpaceSpec& s) {
    if (!plot_->graph() || layer_ >= plot_->graph()->layers.size()) return;
    plot_->graph()->layers[layer_].space = s;
    plot_->update();
    emit plot_->edited();
}

void SpaceDialog::reject() {
    preview(before_);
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
