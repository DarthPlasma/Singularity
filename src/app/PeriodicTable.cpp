#include "app/PeriodicTable.h"
#include "app/Theme.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "app/Lang.h"
#include "app/Project.h"
#include "app/Settings.h"
#include "core/elements.h"

using sing::Element;
using sing::ElementKind;
using sing::ElementState;

namespace {

QColor kindColor(ElementKind k) {
    static const QColor c[] = {QColor(255, 160, 150), QColor(255, 210, 150), QColor(250, 235, 150), QColor(185, 205, 220), QColor(165, 215, 195),
                               QColor(190, 230, 150), QColor(150, 225, 235), QColor(205, 185, 240), QColor(250, 190, 220), QColor(230, 170, 200),
                               QColor(222, 222, 222)};
    return c[static_cast<int>(k)];
}

QColor stateColor(ElementState s) {
    return s == ElementState::Liquid ? QColor(0, 70, 210) : s == ElementState::Gas ? QColor(190, 30, 30) : s == ElementState::Unknown ? QColor(120, 120, 120) : QColor(25, 25, 25);
}

QString massText(const Element& e) {
    QString m = prefs::inSheet(QString::number(e.mass, 'f', e.massNumber ? 0 : e.mass < 10 ? 4 : e.mass < 100 ? 3 : 2));
    if (!e.massNumber)
        while (m.contains(prefs::sheetDecimal()) && m.endsWith('0')) m.chop(1);
    return e.massNumber ? "[" + m + "]" : m;
}

void drop(QPainter& p, QPointF at, double r) {
    QPainterPath d;
    d.moveTo(at.x(), at.y() - 1.6 * r);
    d.cubicTo(at.x() + 0.3 * r, at.y() - 0.7 * r, at.x() + r, at.y() - 0.4 * r, at.x() + r, at.y() + 0.2 * r);
    d.arcTo(QRectF(at.x() - r, at.y() - 0.8 * r, 2 * r, 2 * r), 0, -180);
    d.cubicTo(at.x() - r, at.y() - 0.4 * r, at.x() - 0.3 * r, at.y() - 0.7 * r, at.x(), at.y() - 1.6 * r);
    p.setPen(Qt::NoPen);
    p.setBrush(stateColor(ElementState::Liquid));
    p.drawPath(d);
}

QFont sized(const QFont& base, double px, bool bold = false) {
    QFont f = base;
    f.setPixelSize(std::max(6, static_cast<int>(px)));
    f.setBold(bold);
    return f;
}

}  // namespace

ElementGrid::ElementGrid(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(18 * 38, 400);
}

QRectF ElementGrid::cell(int z) const {
    const Element& e = sing::elements()[static_cast<size_t>(z - 1)];
    const double w = width() / 18.0, h = height() / 9.4;
    int col = e.group() - 1;
    double row = e.period() - 1;
    if (e.group() == 0) {
        col = 2 + z - (e.kind == ElementKind::Lanthanide ? 57 : 89);
        row = e.kind == ElementKind::Lanthanide ? 7.4 : 8.4;
    }
    return QRectF(col * w, row * h, w, h).adjusted(1, 1, -1, -1);
}

int ElementGrid::elementAt(QPointF p) const {
    for (const Element& e : sing::elements())
        if (cell(e.z).contains(p)) return e.z;
    return 0;
}

void ElementGrid::mark(const QList<int>& z) {
    marked_ = z;
    update();
}

void ElementGrid::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    for (const Element& e : sing::elements()) {
        const QRectF r = cell(e.z);
        const bool on = marked_.contains(e.z);
        p.setPen(e.z == now_ || on ? QPen(on ? QColor(20, 20, 20) : QColor(31, 119, 180), 2) : QPen(QColor(140, 140, 140), 0.8));
        p.setBrush(kindColor(e.kind));
        p.drawRoundedRect(r, 3, 3);
        p.setPen(QColor(60, 60, 60));
        p.setFont(sized(font(), r.height() * 0.19));
        p.drawText(r.adjusted(4, 2, -4, 0), Qt::AlignLeft | Qt::AlignTop, QString::number(e.z));
        p.setFont(sized(font(), std::min(r.height() * 0.19, r.width() * 0.22)));
        p.drawText(r.adjusted(0, 0, 0, -3), Qt::AlignHCenter | Qt::AlignBottom, massText(e));
        p.setPen(stateColor(e.state));
        p.setFont(sized(font(), r.height() * 0.36, true));
        p.drawText(r, Qt::AlignCenter, e.symbol);
        if (e.state == ElementState::Liquid) drop(p, {r.right() - 9, r.top() + 10}, 4);
    }
    // where the two rows below belong
    const double w = width() / 18.0, h = height() / 9.4;
    p.setFont(sized(font(), h * 0.19));
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRectF(2 * w, 5 * h, w, h), Qt::AlignCenter, "57–71");
    p.drawText(QRectF(2 * w, 6 * h, w, h), Qt::AlignCenter, "89–103");
}

void ElementGrid::mouseMoveEvent(QMouseEvent* e) {
    const int z = elementAt(e->position());
    if (!z || z == now_) return;
    now_ = z;
    update();
    emit hovered(z);
}

void ElementGrid::mousePressEvent(QMouseEvent* e) { mouseMoveEvent(e); }

void ElementGrid::mouseDoubleClickEvent(QMouseEvent* e) {
    if (const int z = elementAt(e->position())) emit chosen(z);
}

// ----------------------------------------------------------------- dialog

PeriodicTable::PeriodicTable(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tx("Tavola periodica"));
    grid_ = new ElementGrid;
    info_ = new QLabel;
    info_->setTextFormat(Qt::RichText);
    info_->setMinimumHeight(QFontMetrics(font()).height() * 2 + 8);
    formula_ = new QLineEdit;
    formula_->setPlaceholderText(tx("per esempio H2SO4, Ca(OH)2, CuSO4.5H2O"));
    formula_->setToolTip(tx("I pedici si mettono da soli. Doppio clic su un elemento: lo aggiunge alla formula."));
    formula_->setClearButtonEnabled(true);
    QFont big = font();
    big.setPointSizeF(big.pointSizeF() * 1.25);
    formula_->setFont(big);
    formula_->setMaximumWidth(360);
    mass_ = new QLabel;
    big.setBold(true);
    mass_->setFont(big);
    mass_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    parts_ = new QLabel;
    parts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    parts_->setWordWrap(true);
    parts_->setMinimumHeight(QFontMetrics(font()).height() * 2 + 4);
    parts_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    told_ = new QLabel;
    add_ = new QPushButton(tx("Aggiungi alle costanti"));
    add_->setAutoDefault(false);

    // the colours
    QString kinds, states;
    for (int k = 0; k <= static_cast<int>(ElementKind::Unknown); ++k) {
        const auto kind = static_cast<ElementKind>(k);
        kinds += QString("<span style='background:%1; color:#222'>&nbsp;&nbsp;%2&nbsp;&nbsp;</span> ").arg(kindColor(kind).name(), tx(sing::kindName(kind)).toHtmlEscaped().replace(' ', "&nbsp;"));
    }
    for (int k = 0; k <= static_cast<int>(ElementState::Unknown); ++k) {
        const auto s = static_cast<ElementState>(k);
        states += QString("<span style='background:#eeeeee; color:%1'>&nbsp;&nbsp;<b>%2</b>&nbsp;&nbsp;</span> ").arg(stateColor(s).name(), tx(sing::stateName(s)).toHtmlEscaped().replace(' ', "&nbsp;"));
    }
    auto* legend = new QLabel(kinds + "<br>" + states + tx("(simbolo, a 25 °C)"));
    legend->setWordWrap(true);
    theme::keepColours(legend);
    legend->setMinimumHeight(QFontMetrics(font()).lineSpacing() * 3 + 6);
    legend->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tx("Massa molare di:")));
    row->addWidget(formula_, 1);
    row->addWidget(mass_, 1);
    row->addWidget(add_);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(grid_, 1);
    lay->addWidget(legend);
    lay->addWidget(info_);
    lay->addLayout(row);
    lay->addWidget(parts_);
    lay->addWidget(told_);
    connect(add_, &QPushButton::clicked, this, [this] {
        const sing::MolarMass m = sing::molarMass(ss(formula_->text()));
        // rounded: no 98.07200000000001 from the sum
        if (m.ok) emit constantAsked(qs(sing::molarMassName(ss(formula_->text()))), std::round(m.mass * 1e6) / 1e6);
    });
    connect(grid_, &ElementGrid::hovered, this, &PeriodicTable::showElement);
    connect(grid_, &ElementGrid::chosen, this, [this](int z) { type(sing::elements()[static_cast<size_t>(z - 1)].symbol); });
    connect(formula_, &QLineEdit::textEdited, this, [this](const QString& t) {
        // digits become subscripts as they are typed; the cursor stays after what was typed
        const QString now = qs(sing::prettyFormula(ss(t)));
        if (now != t) {
            const int at = qs(sing::prettyFormula(ss(t.left(formula_->cursorPosition())))).size();
            formula_->setText(now);
            formula_->setCursorPosition(std::min<int>(at, now.size()));
        }
        showMass();
    });
    connect(formula_, &QLineEdit::textChanged, this, [this] { showMass(); });
    resize(1020, 780);
    showElement(1);
    showMass();
    formula_->setFocus();
}

void PeriodicTable::tell(const QString& t) { told_->setText(t); }

QString PeriodicTable::formula() const { return formula_->text(); }
QString PeriodicTable::result() const { return mass_->text(); }

void PeriodicTable::type(const QString& t) {
    formula_->insert(t);
    emit formula_->textEdited(formula_->text());
    formula_->setFocus();
}

void PeriodicTable::showElement(int z) {
    const Element& e = sing::elements()[static_cast<size_t>(z - 1)];
    const QString where = e.group() ? QString(tx("gruppo %1, periodo %2")).arg(e.group()).arg(e.period()) : QString(tx("periodo %1")).arg(e.period());
    info_->setText(QString("<b>%1 — %2</b> &nbsp; Z = %3 &nbsp; %4 = %5 g/mol<br>%6 · %7 · %8")
                       .arg(QString(e.symbol), tx(e.name)).arg(e.z)
                       .arg(e.massNumber ? tx("isotopo più stabile, A") : tx("massa atomica"), massText(e), tx(sing::kindName(e.kind)), where, tx(sing::stateName(e.state))));
}

void PeriodicTable::showMass() {
    QList<int> on;
    told_->clear();
    add_->setEnabled(false);
    add_->setToolTip(tx("Mette la massa molare nel foglio Costanti: il nome è M seguito dalla formula."));
    if (formula_->text().trimmed().isEmpty()) {
        mass_->clear();
        parts_->clear();
        grid_->mark({});
        return;
    }
    const sing::MolarMass m = sing::molarMass(ss(formula_->text()));
    mass_->setStyleSheet(m.ok ? "" : "color:#888;");
    if (!m.ok) {
        mass_->setText("…");
        parts_->setText(qs(m.error));
        grid_->mark({});
        return;
    }
    mass_->setText(prefs::inSheet(QString::number(m.mass, 'f', 3)) + " g/mol");
    add_->setEnabled(true);
    add_->setToolTip(tx("Nel foglio Costanti, con il nome %1. Nelle formule: $%1").arg(qs(sing::molarMassName(ss(formula_->text())))));
    QStringList rows;
    for (const auto& p : m.parts) {
        const Element& e = sing::elements()[static_cast<size_t>(p.z - 1)];
        on << p.z;
        rows << QString("%1: %2 × %3 = %4 (%5 %)")
                    .arg(QString(e.symbol), prefs::inSheet(QString::number(p.count, 'g', 6)), massText(e), prefs::inSheet(QString::number(p.count * e.mass, 'f', 3)),
                         prefs::inSheet(QString::number(m.mass > 0 ? 100 * p.count * e.mass / m.mass : 0, 'f', 2)));
    }
    parts_->setText(rows.join("   ·   ") + (m.uncertain ? "\n" + tx("Fra parentesi quadre: elementi senza massa standard, conta l'isotopo più stabile.") : QString()));
    grid_->mark(on);
}
