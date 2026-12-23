#include "app/MapDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/Batch.h"
#include "app/Lang.h"
#include "app/Settings.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;

namespace {
QString shown(const Column& c) {
    return QString::fromStdString(c.name) + (c.longName.empty() ? QString() : " — " + QString::fromStdString(c.longName)) +
           (c.unit.empty() ? QString() : " (" + QString::fromStdString(c.unit) + ")");
}
bool isValue(const Column& c) {
    return c.kind == ColumnKind::Number && c.role != ColumnRole::XErr && c.role != ColumnRole::YErr && c.role != ColumnRole::Label;
}
}  // namespace

MapDialog::MapDialog(const sing::Worksheet& w, const QList<int>& selected, QWidget* parent, bool space) : QDialog(parent), w_(w), space_(space) {
    setWindowTitle((space ? tx("Grafico 3D — ") : tx("Mappa di colore — ")) + QString::fromStdString(w.name));
    form_ = new QComboBox(this);
    form_->setObjectName("form");
    form_->addItems({tx("Superficie"), tx("Reticolo"), tx("Punti"), tx("Linea"), tx("Linea + simboli"), tx("Curve affiancate"), tx("Steli")});
    form_->setVisible(space);
    kind_ = new QComboBox;
    kind_->addItems({tx("Tre colonne: X, Y e Z"), tx("Tabella: una colonna per ogni valore di Y")});
    x_ = new QComboBox;
    y_ = new QComboBox;
    z_ = new QComboBox;
    x_->addItem(tx("numero di riga"), -1);
    columns_ = new QListWidget;
    columns_->setMinimumHeight(140);

    // the columns to start from: those selected, or all
    QList<int> use;
    for (int c : selected)
        if (c >= 0 && c < static_cast<int>(w.columns.size()) && isValue(w.columns[static_cast<size_t>(c)])) use << c;
    if (use.size() < 2) {
        use.clear();
        for (int c = 0; c < static_cast<int>(w.columns.size()); ++c)
            if (isValue(w.columns[static_cast<size_t>(c)])) use << c;
    }
    std::sort(use.begin(), use.end());
    int x = -1, z = -1;
    for (int c : use) {
        const ColumnRole r = w.columns[static_cast<size_t>(c)].role;
        if (r == ColumnRole::X && x < 0) x = c;
        if (r == ColumnRole::Z && z < 0) z = c;
    }
    if (x < 0 && !use.isEmpty()) x = w.xFor(use.first());
    QList<int> rest;
    for (int c : use)
        if (c != x) rest << c;
    if (z < 0 && rest.size() == 2) z = rest[1];
    const bool three = z >= 0 || rest.size() < 3;
    for (int c = 0; c < static_cast<int>(w.columns.size()); ++c) {
        const Column& col = w.columns[static_cast<size_t>(c)];
        if (col.kind != ColumnKind::Number) continue;
        for (QComboBox* b : {x_, y_, z_}) b->addItem(shown(col), c);
        auto* it = new QListWidgetItem(shown(col), columns_);
        it->setData(Qt::UserRole, c);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(rest.contains(c) && c != z ? Qt::Checked : Qt::Unchecked);
    }
    x_->setCurrentIndex(std::max(0, x_->findData(x)));
    for (int c : rest)
        if (c != z) {
            y_->setCurrentIndex(y_->findData(c));
            break;
        }
    z_->setCurrentIndex(z_->findData(z >= 0 ? z : rest.isEmpty() ? -1 : rest.last()));

    auto* a = new QWidget;
    auto* fa = new QFormLayout(a);
    fa->setContentsMargins(0, 0, 0, 0);
    fa->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    fa->addRow("Y:", y_);
    fa->addRow(space ? tx("Z (altezza):") : tx("Z (colore):"), z_);
    auto* note = new QLabel(space ? tx("Una superficie si fa anche con punti sparsi: fra l'uno e l'altro è interpolata. Le curve affiancate sono una per ogni valore di Y.") : tx("I punti possono stare su una griglia o essere sparsi: in questo caso il colore fra l'uno e l'altro è interpolato."));
    note->setWordWrap(true);
    fa->addRow(note);
    values_ = new QLineEdit;
    title_ = new QLineEdit;
    title_->setPlaceholderText(tx("per esempio Temperatura [°C]"));
    auto* b = new QWidget;
    auto* fb = new QFormLayout(b);
    fb->setContentsMargins(0, 0, 0, 0);
    fb->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    fb->addRow(tx("Colonne Z:"), columns_);
    fb->addRow(tx("Y di ogni colonna:"), values_);
    fb->addRow(tx("Titolo asse Y:"), title_);
    colors_ = new QLineEdit;
    colors_->setPlaceholderText(space ? tx("per esempio Assorbanza") : tx("quello della barra, per esempio Assorbanza"));
    fb->addRow(space ? tx("Titolo asse Z:") : tx("Titolo dei colori:"), colors_);
    values_->setToolTip(tx("Un numero per ogni colonna spuntata, separati da spazi. Se i nomi delle colonne contengono un numero è proposto quello."));
    pages_ = new QStackedWidget;
    pages_->addWidget(a);
    pages_->addWidget(b);
    contours_ = new QSpinBox;
    contours_->setRange(0, 50);
    contours_->setSpecialValueText(tx("nessuna"));

    auto* top = new QFormLayout;
    top->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    if (space) top->addRow(tx("Tipo:"), form_);
    top->addRow(tx("Dati:"), kind_);
    top->addRow("X:", x_);
    auto* end = new QFormLayout;
    end->addRow(tx("Curve di livello:"), contours_);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(pages_, 1);
    lay->addLayout(end);
    lay->addWidget(bb);
    connect(form_, &QComboBox::currentIndexChanged, this, [this](int form) { contours_->setEnabled(form < 2); });
    connect(kind_, &QComboBox::currentIndexChanged, pages_, &QStackedWidget::setCurrentIndex);
    connect(columns_, &QListWidget::itemChanged, this, [this] { guess(); });
    connect(values_, &QLineEdit::textEdited, this, [this] { byHand_ = true; });
    guess();
    kind_->setCurrentIndex(three ? 0 : 1);
    resize(480, 430);
}

QList<int> MapDialog::checked() const {
    QList<int> out;
    for (int k = 0; k < columns_->count(); ++k)
        if (columns_->item(k)->checkState() == Qt::Checked) out << columns_->item(k)->data(Qt::UserRole).toInt();
    return out;
}

void MapDialog::guess() {
    if (byHand_) return;
    const QList<int> cols = checked();
    std::vector<double> v;
    for (auto text : {&Column::longName, &Column::comment}) {
        QStringList names;
        for (int c : cols) names << QString::fromStdString(w_.columns[static_cast<size_t>(c)].*text);
        if (v.empty()) v = batch::numbersIn(names);
    }
    QStringList shownNumbers;
    for (int k = 0; k < cols.size(); ++k) shownNumbers << prefs::inGraph(v.empty() ? QString::number(k + 1) : QString::number(v[static_cast<size_t>(k)], 'g', 10));
    values_->setText(shownNumbers.join(' '));
}

std::vector<double> MapDialog::written(bool* ok) const {
    std::vector<double> v;
    *ok = true;
    for (QString t : values_->text().split(QRegularExpression("[\\s;]+"), Qt::SkipEmptyParts)) {
        bool good = false;
        v.push_back(t.replace(',', '.').toDouble(&good));
        *ok = *ok && good && std::isfinite(v.back());
    }
    return v;
}

void MapDialog::accept() {
    if (kind_->currentIndex() == 1) {
        bool ok = false;
        std::vector<double> v = written(&ok);
        const auto n = static_cast<size_t>(checked().size());
        QString why;
        if (n < 2) why = tx("Spunta almeno due colonne Z.");
        else if (!ok || v.size() != n) why = QString(tx("Servono %1 numeri, uno per ogni colonna spuntata, separati da spazi.")).arg(n);
        else {
            std::sort(v.begin(), v.end());
            if (std::adjacent_find(v.begin(), v.end()) != v.end()) why = tx("Due colonne hanno lo stesso valore di Y.");
        }
        if (!why.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), why);
            return;
        }
    } else if (y_->currentIndex() < 0 || z_->currentIndex() < 0) {
        QMessageBox::warning(this, windowTitle(), tx("Servono almeno una colonna Y e una Z con dei numeri."));
        return;
    }
    QDialog::accept();
}

LayerSpec MapDialog::layer() const {
    LayerSpec L;
    L.legend = false;
    L.grid = false;
    SeriesSpec s;
    s.style = SeriesStyle::Map;
    s.sheet = w_.id;
    auto id = [this](int c) { return c >= 0 ? w_.columns[static_cast<size_t>(c)].id : 0; };
    s.xCol = id(x_->currentData().toInt());
    if (kind_->currentIndex() == 0) {
        s.yCol = id(y_->currentData().toInt());
        s.zCol = id(z_->currentData().toInt());
    } else {
        for (int c : checked()) s.zCols << id(c);
        bool ok;
        for (double v : written(&ok)) s.zAt << v;
        L.y.title = title_->text();
        (space_ ? L.y2.title : L.scale.title) = colors_->text();
    }
    const int form = form_->currentIndex();
    if (!space_ || form < 2) L.scale.contours = contours_->value();
    if (space_) {
        L.space.on = true;
        const SeriesStyle styles[] = {SeriesStyle::Map, SeriesStyle::Map, SeriesStyle::Scatter, SeriesStyle::Line, SeriesStyle::LineSymbol, SeriesStyle::Line, SeriesStyle::Columns};
        s.style = styles[std::clamp(form, 0, 6)];
        if (form == 1) L.space.surface = SpaceSpec::Mesh;
        if (form == 5) L.space.perY = L.space.curtain = true, L.space.colour = SpaceSpec::ByY;
    }
    L.series.append(s);
    return L;
}
