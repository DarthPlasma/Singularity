#include "app/Theme.h"

#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QRegularExpression>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOption>
#include <QTableWidget>
#include <QTimer>
#include <cmath>
#include <utility>
#include <vector>

namespace theme {
namespace {

Mode chosen = Mode::System;
bool dark_ = false;
bool graphs_ = false;      // dark graphs too
bool painting_ = false;    // inside a Screen
bool systemDark = false;   // when the program started
bool own_ = false;         // the palette is ours: the platform does not change by itself
QString firstStyle;

using Pairs = std::vector<std::pair<QRgb, QRgb>>;  // light, dark; no dark one twice
// texts, and what is drawn thin
const Pairs& inks() {
    static const Pairs p{{0xff555555, 0xffb4b4b6}, {0xff808080, 0xffa2a2a4}, {0xff888888, 0xff9c9c9e}, {0xffaa6600, 0xffe0a546}, {0xffbb0000, 0xffff7b72},
                         {0xffc62828, 0xffff7d74}, {0xffcc2222, 0xffff8a80}, {0xff664d03, 0xffffe08a}, {0xff084298, 0xff9ec5fe}, {0xffaa5a00, 0xffeba550},
                         {0xff787878, 0xffa5a5a8}, {0xff969696, 0xff8c8c8f}, {0xff145ab4, 0xff78afff}, {0xff828282, 0xffa0a0a3}, {0xff3c3c3c, 0xffcdcdcf},
                         {0xffaaaaaa, 0xff737376}, {0xff000000, 0xffebebec}};
    return p;
}
const Pairs& papers() {
    static const Pairs p{{0xffecf1f8, 0xff2d3440}, {0xfffddede, 0xff5c282a}, {0xfffffae6, 0xff3a3522}, {0xffffcd8c, 0xff704814}, {0xffcdf0cd, 0xff244a2a},
                         {0xffe8e8e8, 0xff424244}, {0xfff6f7f9, 0xff323438}, {0xffffecaa, 0xff5c4c18}, {0xfff2f2f2, 0xff303032}, {0xffd6dbe2, 0xff26292e},
                         {0xffc9ced6, 0xff272a2f}, {0xffe6effb, 0xff24374f}, {0xffffdddd, 0xff5a2a2c}, {0xfffff3cd, 0xff4a3c12}, {0xffcfe2ff, 0xff12304f},
                         {0xffffffff, 0xff1e1e1f}};
    return p;
}

QColor other(const Pairs& pairs, const QColor& c, bool toDark) {
    for (const auto& [light, dark] : pairs)
        if (c.rgb() == (toDark ? light : dark)) return QColor::fromRgb(toDark ? dark : light);
    return c;
}

QPalette darkPalette() {
    QPalette p;
    const QColor text(235, 235, 236), window(43, 43, 45), base(30, 30, 31), button(58, 58, 61), off(125, 125, 128);
    for (auto g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const QColor t = g == QPalette::Disabled ? off : text;
        p.setColor(g, QPalette::Window, window);
        p.setColor(g, QPalette::Base, base);
        p.setColor(g, QPalette::AlternateBase, QColor(38, 38, 40));
        p.setColor(g, QPalette::Button, button);
        p.setColor(g, QPalette::ToolTipBase, QColor(58, 58, 61));
        p.setColor(g, QPalette::ToolTipText, text);
        p.setColor(g, QPalette::WindowText, t);
        p.setColor(g, QPalette::Text, t);
        p.setColor(g, QPalette::ButtonText, t);
        p.setColor(g, QPalette::PlaceholderText, off);
        p.setColor(g, QPalette::BrightText, QColor(255, 123, 114));
        p.setColor(g, QPalette::Link, QColor(110, 170, 255));
        p.setColor(g, QPalette::LinkVisited, QColor(180, 150, 255));
        p.setColor(g, QPalette::Highlight, g == QPalette::Disabled ? QColor(70, 70, 74) : QColor(38, 100, 170));
        p.setColor(g, QPalette::HighlightedText, g == QPalette::Disabled ? off : QColor(255, 255, 255));
        p.setColor(g, QPalette::Light, QColor(82, 82, 86));
        p.setColor(g, QPalette::Midlight, QColor(70, 70, 74));
        p.setColor(g, QPalette::Mid, QColor(36, 36, 38));
        p.setColor(g, QPalette::Dark, QColor(24, 24, 25));
        p.setColor(g, QPalette::Shadow, QColor(10, 10, 10));
    }
    return p;
}

// Fusion with its boxes and round buttons outlined: in the dark theme an
// empty one could not be seen.
class DarkStyle : public QProxyStyle {
public:
    DarkStyle() : QProxyStyle("Fusion") {}
    void drawPrimitive(PrimitiveElement e, const QStyleOption* o, QPainter* p, const QWidget* w) const override {
        QProxyStyle::drawPrimitive(e, o, p, w);
        const bool round = e == PE_IndicatorRadioButton;
        if (!o || (!round && e != PE_IndicatorCheckBox && e != PE_IndicatorItemViewItemCheck)) return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(o->state & State_Enabled ? QColor(135, 135, 140) : QColor(85, 85, 88), 1));
        const QRectF r = QRectF(o->rect).adjusted(0.5, 0.5, -0.5, -0.5);
        if (round) p->drawEllipse(r);
        else p->drawRoundedRect(r, 2, 2);
        p->restore();
    }
};

#ifdef Q_OS_MACOS
// The lines of the tables of macOS are white in the dark theme.
class MacStyle : public QProxyStyle {
public:
    int styleHint(StyleHint h, const QStyleOption* o, const QWidget* w, QStyleHintReturn* r) const override {
        if (h == SH_Table_GridLineColor && dark_) return static_cast<int>(QColor(62, 62, 65).rgba());
        return QProxyStyle::styleHint(h, o, w, r);
    }
    void drawControl(ControlElement e, const QStyleOption* o, QPainter* p, const QWidget* w) const override {
        if (e != CE_HeaderSection || !dark_ || !o) return QProxyStyle::drawControl(e, o, p, w);
        const QBrush own = o->palette.brush(QPalette::Button);  // the one given by the model
        p->fillRect(o->rect, w && own != w->palette().brush(QPalette::Button) ? own : QBrush(QColor(38, 38, 40)));
        p->save();
        p->setPen(QColor(78, 78, 82));
        p->drawLine(o->rect.topRight(), o->rect.bottomRight());
        p->drawLine(o->rect.bottomLeft(), o->rect.bottomRight());
        p->restore();
    }
};
#endif

const char* const kKeep = "ownColours";

void recolour(QWidget* w) {
    if (w->property(kKeep).toBool()) return;
    if (const QString s = w->styleSheet(); !s.isEmpty())
        if (const QString t = html(s); t != s) w->setStyleSheet(t);
    if (auto* l = qobject_cast<QLabel*>(w)) {
        const QString s = l->text();
        if (s.contains(QLatin1String("color:")))
            if (const QString t = html(s); t != s) l->setText(t);
    }
}

void recolourItems(QTableWidget* t) {
    const QSignalBlocker quiet(t);
    for (int r = 0; r < t->rowCount(); ++r)
        for (int c = 0; c < t->columnCount(); ++c)
            if (QTableWidgetItem* i = t->item(r, c)) {
                if (i->background().style() != Qt::NoBrush) i->setBackground(other(papers(), i->background().color(), dark_));
                if (i->foreground().style() != Qt::NoBrush) i->setForeground(other(inks(), i->foreground().color(), dark_));
            }
    t->viewport()->update();
}

void refresh() {
    const bool now = QApplication::palette().color(QPalette::Window).lightness() < 128;
    if (now == dark_) return;
    dark_ = now;
    for (QWidget* w : QApplication::allWidgets()) {
        recolour(w);
        if (auto* t = qobject_cast<QTableWidget*>(w)) recolourItems(t);
        w->update();
    }
    emit notifier()->changed();
}

// In the dark theme a text set with the colours of the light one is changed
// at once if it is a style sheet, else just before it is drawn.
class Watch : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if ((e->type() == QEvent::Paint || e->type() == QEvent::StyleChange) && dark_ && o->isWidgetType()) recolour(static_cast<QWidget*>(o));
        else if (e->type() == QEvent::ApplicationPaletteChange && o == qApp) QTimer::singleShot(0, this, [] { refresh(); });
        return false;
    }
};

void apply() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(chosen == Mode::Dark ? Qt::ColorScheme::Dark : chosen == Mode::Light ? Qt::ColorScheme::Light : Qt::ColorScheme::Unknown);
#endif
#ifdef Q_OS_WIN
    // the style of Windows 10 has no dark side
    const bool need = firstStyle.compare("windowsvista", Qt::CaseInsensitive) == 0 && chosen == Mode::Dark;
#elif defined(Q_OS_MACOS)
    const bool need = QGuiApplication::platformName() != "cocoa" && chosen == Mode::Dark;
#else
    const bool need = chosen == Mode::Dark || (chosen == Mode::Light && systemDark);
#endif
    if (need) {
        if (chosen == Mode::Dark) QApplication::setStyle(new DarkStyle);
        else QApplication::setStyle("Fusion");
        QApplication::setPalette(chosen == Mode::Dark ? darkPalette() : QPalette(QColor(239, 239, 239)));
        own_ = true;
    } else if (own_) {
        QApplication::setStyle(firstStyle);
        QApplication::setPalette(QPalette());
        own_ = false;
    }
    refresh();
    QTimer::singleShot(0, qApp, [] { refresh(); });  // where the system tells it later
}

}  // namespace

void install(QApplication& app, bool plain) {
    firstStyle = app.style()->name();
    systemDark = QApplication::palette().color(QPalette::Window).lightness() < 128;
    const QString s = plain ? "light" : QSettings().value("theme").toString();
    graphs_ = !plain && QSettings().value("darkGraphs", false).toBool();
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == "cocoa") QApplication::setStyle(new MacStyle);
#endif
    chosen = s == "dark" ? Mode::Dark : s == "light" ? Mode::Light : Mode::System;
    app.installEventFilter(new Watch(&app));
    apply();
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app, [] { QTimer::singleShot(0, qApp, [] { refresh(); }); });
}

Mode mode() { return chosen; }

void setMode(Mode m, bool remember) {
    if (remember) QSettings().setValue("theme", m == Mode::Dark ? "dark" : m == Mode::Light ? "light" : "system");
    if (m == chosen) return;
    chosen = m;
    apply();
}

bool dark() { return dark_; }

bool darkGraphs() { return graphs_; }

void setDarkGraphs(bool on, bool remember) {
    if (remember) QSettings().setValue("darkGraphs", on);
    if (on == graphs_) return;
    graphs_ = on;
    for (QWidget* w : QApplication::allWidgets()) w->update();
}

Screen::Screen() : was_(painting_) { painting_ = dark_ && graphs_; }
Screen::~Screen() { painting_ = was_; }

// Greys are turned over, black on white to white on black; colours keep their
// hue and are made light enough to be seen.
QColor page(const QColor& c) {
    if (!painting_) return c;
    float h, s, l, a;
    c.getHslF(&h, &s, &l, &a);
    const float chroma = (1 - std::abs(2 * l - 1)) * s;
    if (chroma < 0.12f) l = 0.13f + 0.80f * (1 - l);
    else if (l < 0.58f) l = 0.58f + 0.1f * (l / 0.58f - 1);
    return QColor::fromHslF(h, s, l, a);
}

QColor tint(const QColor& light) {
    if (!dark_) return light;
    const QColor c = other(papers(), light, true);
    return c != light ? c : other(inks(), light, true);
}

namespace {
QString changed(const QString& text, bool toDark) {
    static const QRegularExpression colour(R"((?<![\w-])(color|background|background-color)(:\s*)(#[0-9a-fA-F]{6}|#[0-9a-fA-F]{3}|gray)(?![0-9a-zA-Z]))");
    QString o;
    qsizetype from = 0;
    for (auto it = colour.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QColor was = QColor::fromString(m.captured(3)), now = other(m.captured(1) == "color" ? inks() : papers(), was, toDark);
        if (now == was) continue;
        o += QStringView(text).mid(from, m.capturedStart(3) - from);
        o += now.name();
        from = m.capturedEnd(3);
    }
    return from ? o + QStringView(text).mid(from) : text;
}
}  // namespace

QString html(const QString& text) { return changed(text, dark_); }
QString plain(const QString& text) { return changed(text, false); }
void keepColours(QObject* w) { w->setProperty(kKeep, true); }

Notifier* notifier() {
    static Notifier n;
    return &n;
}

}  // namespace theme
