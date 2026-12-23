// How the texts, the numbers and the symbols of a graph are drawn: shared by
// the flat graphs (PlotWidget.cpp) and by those in space (PlotSpace.cpp).
#pragma once

#include <QApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <algorithm>
#include <cmath>

#include "app/PlotWidget.h"
#include "app/Settings.h"
#include "app/Theme.h"
#include "core/richtext.h"

namespace plotparts {

constexpr double kPt = 96 / 72.0;  // a point, in the unit the graph is drawn in

inline QFont pxFont(double px, bool bold = false) {
    QFont f = QApplication::font();
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    f.setBold(bold);
    return f;
}

// A text with its look. Fonts have whole pixel sizes: k is what is missing to
// the size asked, given by the painter.
struct Face {
    QFont f;
    double k = 1;

    Face(const TextStyle& s, double usualPt, bool bold = false) {
        const double px = (s.size > 0 ? s.size : usualPt) * kPt;
        f = pxFont(px, s.bold || bold);
        if (!s.family.isEmpty()) f.setFamilies(fontWithSubstitutes(s.family));
        f.setItalic(s.italic);
        k = px / f.pixelSize();
    }
    Face raised() const {
        Face r = *this;
        const double px = f.pixelSize() * k * 0.72;
        r.f.setPixelSize(std::max(1, static_cast<int>(px)));
        r.k = k == 1 ? 1 : px / r.f.pixelSize();
        return r;
    }
    double px() const { return f.pixelSize() * k; }
    double width(const QString& t) const { return QFontMetricsF(f).horizontalAdvance(t) * k; }
    double height() const { return QFontMetricsF(f).height() * k; }
    double ascent() const { return QFontMetricsF(f).ascent() * k; }
    void draw(QPainter& p, QPointF at, const QString& t) const {  // at: start of the baseline
        p.setFont(f);
        if (k == 1) return p.drawText(at, t);
        p.save();
        p.translate(at);
        p.scale(k, k);
        p.drawText(QPointF(0, 0), t);
        p.restore();
    }
    // With subscripts and the like (core/richtext.h): titles and legend.
    double richWidth(const QString& t) const { return rich(nullptr, {}, t); }
    void drawRich(QPainter& p, QPointF at, const QString& t) const { rich(&p, at, t); }
    // centred on x, its top at y
    void drawCentered(QPainter& p, double x, double y, const QString& t) const { drawRich(p, {x - richWidth(t) / 2, y + ascent()}, t); }

private:
    double rich(QPainter* p, QPointF at, const QString& t) const {
        double w = 0;
        for (const sing::TextRun& r : sing::richText(t.toStdString())) {
            Face face = r.level ? raised() : *this;
            if (r.bold) face.f.setBold(true);
            if (r.italic) face.f.setItalic(true);
            const QString text = QString::fromStdString(r.text);
            const double down = r.level < 0 ? 0.18 * px() : r.level > 0 ? -0.34 * px() : 0;
            if (p) face.draw(*p, at + QPointF(w, down), text);
            w += face.width(text);
        }
        return w;
    }
};

inline bool isFiniteValue(double v) { return std::isfinite(v); }

inline double niceStep(double raw, double* mantissa = nullptr) {
    if (!(raw > 0) || !isFiniteValue(raw)) return 1.0;
    double e = std::floor(std::log10(raw));
    double f = raw / std::pow(10.0, e);
    double n = f < 1.5 ? 1 : f < 3 ? 2 : f < 7 ? 5 : 10;
    if (mantissa) *mantissa = n == 10 ? 1 : n;
    return n * std::pow(10.0, e);
}

// Tick label: plain text plus optional power-of-ten exponent drawn raised.
struct Label {
    QString base, sup;
};

inline Label linearLabel(double v, double step, double maxAbs) {
    if (std::fabs(v) < step * 1e-6) return {"0", {}};
    if (maxAbs >= 1e6 || maxAbs < 1e-3) {
        int e = static_cast<int>(std::floor(std::log10(std::fabs(v))));
        double m = v / std::pow(10.0, e);
        QString ms = prefs::inGraph(QString::number(m, 'g', 3));
        if (ms == "1") return {"10", QString::number(e)};
        if (ms == "-1") return {"−10", QString::number(e)};
        return {ms.replace('-', QChar(0x2212)) + "×10", QString::number(e)};
    }
    // the decimals the step needs: 1 for 0.2, 2 for 0.25
    int dec = 0;
    for (double s = step; dec < 10 && std::fabs(s - std::round(s)) > 1e-4 * s; s *= 10) ++dec;
    QString s = prefs::inGraph(QString::number(v, 'f', std::min(dec, 10)));
    return {s.replace('-', QChar(0x2212)), {}};
}

struct Tick {
    double v;
    bool major;
    Label label;
    bool written = true;  // its number has room
};

inline QVector<Tick> makeTicks(const PlotWidget::Axis& ax, double pixLen) {
    QVector<Tick> t;
    double lo = std::min(ax.lo, ax.hi), hi = std::max(ax.lo, ax.hi);
    if (!(hi > lo)) return t;
    if (ax.log) {
        int e0 = static_cast<int>(std::floor(std::log10(lo) + 1e-9));
        int e1 = static_cast<int>(std::ceil(std::log10(hi) - 1e-9));
        int decades = std::max(1, e1 - e0);
        int every = std::max(1, static_cast<int>(std::ceil(decades / std::max(2.0, pixLen / 45.0))));
        if (ax.step > 0) every = static_cast<int>(std::clamp(std::round(ax.step), 1.0, 300.0));
        for (int e = e0; e <= e1; ++e) {
            double v = std::pow(10.0, e);
            if (v >= lo * (1 - 1e-9) && v <= hi * (1 + 1e-9) && (e - e0) % every == 0)
                t.append({v, true, {"10", QString::number(e)}});
            if (decades <= 6)
                for (int k = 2; k <= 9; ++k) {
                    double m = k * v;
                    if (m > lo && m < hi) t.append({m, false, {}});
                }
        }
        if (ax.step <= 0 && std::count_if(t.begin(), t.end(), [](const Tick& x) { return x.major; }) < 2) {
            // narrow range: label some minor ticks too
            for (Tick& x : t)
                if (!x.major) {
                    x.major = true;
                    x.label = {prefs::inGraph(QString::number(x.v, 'g', 3)), {}};
                }
        }
        return t;
    }
    double mant = 1;
    double step = niceStep((hi - lo) / std::max(2.0, pixLen / 75.0), &mant);
    double minor = step / (mant == 2 ? 4 : 5);
    // the step asked, unless it would fill the axis with ticks
    if (ax.step > 0 && (hi - lo) / ax.step <= 250) {
        step = ax.step;
        const double m = step / std::pow(10.0, std::floor(std::log10(step) + 1e-9));
        int parts = 2;
        for (const auto& [value, n] : std::initializer_list<std::pair<double, int>>{{1, 5}, {1.5, 3}, {2, 4}, {2.5, 5}, {3, 3}, {4, 4}, {5, 5}, {6, 3}, {8, 4}})
            if (std::fabs(m - value) < 1e-6) parts = n;
        minor = step / parts;
    }
    double maxAbs = std::max(std::fabs(lo), std::fabs(hi));
    double first = std::ceil(lo / minor - 1e-9) * minor;
    for (int k = 0; k < 2000; ++k) {
        double v = first + k * minor;
        if (v > hi + minor * 1e-6) break;
        double r = v / step;
        bool major = std::fabs(r - std::round(r)) < 1e-6;
        if (major) v = std::round(r) * step;
        t.append({v, major, major ? linearLabel(v, step, maxAbs) : Label{}});
    }
    return t;
}

inline double labelWidth(const Face& f, const Label& l) {
    return f.width(l.base) + (l.sup.isEmpty() ? 0 : f.raised().width(l.sup) + 1);
}

// align: Qt::AlignHCenter|AlignTop below a point, AlignRight|AlignVCenter left of it ...
inline void drawLabel(QPainter& p, const Face& f, const Label& l, QPointF at, int align) {
    double w = labelWidth(f, l), h = f.height();
    double x = at.x(), y = at.y();
    if (align & Qt::AlignHCenter) x -= w / 2;
    else if (align & Qt::AlignRight) x -= w;
    if (align & Qt::AlignVCenter) y -= h / 2;
    else if (align & Qt::AlignBottom) y -= h;
    f.draw(p, QPointF(x, y + f.ascent()), l.base);
    if (!l.sup.isEmpty()) f.raised().draw(p, QPointF(x + f.width(l.base) + 1, y + f.ascent() * 0.55), l.sup);
}

// Open ones are white inside, so that the line doesn't cross them.
inline void drawSymbol(QPainter& p, SymbolShape s, QPointF c, double size) {
    double r = size / 2;
    if (s >= SymbolShape::OpenCircle) {
        p.save();
        p.setPen(QPen(p.pen().color(), 1.3));
        p.setBrush(theme::page(Qt::white));
        drawSymbol(p, static_cast<SymbolShape>(static_cast<int>(s) - static_cast<int>(SymbolShape::OpenCircle)), c, size);
        p.restore();
        return;
    }
    switch (s) {
    case SymbolShape::Circle: p.drawEllipse(c, r, r); break;
    case SymbolShape::Square: p.drawRect(QRectF(c.x() - r, c.y() - r, size, size)); break;
    case SymbolShape::Triangle: {
        QPolygonF t{{c.x(), c.y() - r * 1.15}, {c.x() - r, c.y() + r * 0.8}, {c.x() + r, c.y() + r * 0.8}};
        p.drawPolygon(t);
        break;
    }
    case SymbolShape::Diamond: {
        QPolygonF d{{c.x(), c.y() - r * 1.2}, {c.x() + r, c.y()}, {c.x(), c.y() + r * 1.2}, {c.x() - r, c.y()}};
        p.drawPolygon(d);
        break;
    }
    case SymbolShape::Cross:
        p.drawLine(QPointF(c.x() - r, c.y() - r), QPointF(c.x() + r, c.y() + r));
        p.drawLine(QPointF(c.x() - r, c.y() + r), QPointF(c.x() + r, c.y() - r));
        break;
    case SymbolShape::Plus:
        p.drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
        p.drawLine(QPointF(c.x(), c.y() - r), QPointF(c.x(), c.y() + r));
        break;
    default: break;
    }
}

// The ticks of the two pieces of a broken axis, each with its own step.
inline QVector<Tick> ticksOf(const PlotWidget::Axis& ax, double pixLen) {
    if (!ax.broken()) return makeTicks(ax, pixLen);
    PlotWidget::Axis one = ax, two = ax;
    one.hi = ax.breakFrom;
    two.lo = ax.breakTo;
    const double s = ax.firstPart();
    QVector<Tick> t = makeTicks(one, pixLen * s);
    t += makeTicks(two, pixLen * (1 - s));
    return t;
}

inline bool hasLine(SeriesStyle s) { return s == SeriesStyle::Line || s == SeriesStyle::LineSymbol; }
inline bool hasSymbol(SeriesStyle s) { return s == SeriesStyle::Scatter || s == SeriesStyle::LineSymbol; }

inline void autoExtent(double& lo, double& hi, bool log, double pixLen) {
    if (!isFiniteValue(lo) || !isFiniteValue(hi)) { lo = log ? 1 : 0; hi = log ? 10 : 1; return; }
    if (log) {
        if (hi <= lo) { lo /= 10; hi *= 10; }
        lo = std::pow(10.0, std::floor(std::log10(lo) + 1e-9));
        hi = std::pow(10.0, std::ceil(std::log10(hi) - 1e-9));
        if (hi <= lo) hi = lo * 10;
        return;
    }
    // equal but for the rounding of a calculation: flat, not a scale of its noise
    if (hi - lo <= 1e-12 * std::max(std::fabs(lo), std::fabs(hi))) {
        double d = lo == 0 ? 1 : std::fabs(lo) * 0.1;
        lo -= d;
        hi += d;
    }
    double d0 = lo, d1 = hi;
    double pad = (hi - lo) * 0.03;
    double mant = 1;
    double step = niceStep((hi - lo + 2 * pad) / std::max(2.0, pixLen / 75.0), &mant);
    // round to major ticks when that wastes little room, else to minor ticks
    auto round = [&](double s) {
        lo = std::floor((d0 - pad) / s + 1e-9) * s;
        hi = std::ceil((d1 + pad) / s - 1e-9) * s;
    };
    round(step);
    if ((hi - lo) > 1.25 * (d1 - d0 + 2 * pad)) round(step / (mant == 2 ? 4 : 5));
    // data starting at zero (or above) never gets a negative axis
    if (d0 >= 0 && lo < 0) lo = 0;
    if (d1 <= 0 && hi > 0) hi = 0;
}


// A colour for each number, as the scale of the layer says.
struct Paint {
    bool on = false;
    double lo = 0, hi = 1;
    bool log = false;
    QVector<QRgb> table;
    double part(double v) const { return log ? (std::log10(v) - std::log10(lo)) / (std::log10(hi) - std::log10(lo)) : (v - lo) / (hi - lo); }
    bool has(double v) const { return std::isfinite(v) && (!log || v > 0); }
    QRgb of(double v) const { return table[static_cast<int>(std::clamp(part(v), 0.0, 1.0) * static_cast<double>(table.size() - 1) + 0.5)]; }
};

// The scale of the colours in r, with its numbers and title on the right.
// Returns the room it took.
inline QRectF drawBar(QPainter& p, const Paint& paint, const QRectF& r, const Face& yF, const Face& yTF, double ky, const QString& zTitle) {
    QImage strip(1, 256, QImage::Format_RGB32);
    for (int k = 0; k < 256; ++k) strip.setPixel(0, k, paint.table[(255 - k) * (static_cast<int>(paint.table.size()) - 1) / 255]);
    p.drawImage(r, strip);
    p.setPen(QPen(theme::page(Qt::black), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
    PlotWidget::Axis scale;
    scale.lo = paint.lo, scale.hi = paint.hi, scale.log = paint.log;
    scale.a = r.bottom(), scale.b = r.top();
    double end = r.right();
    for (const Tick& t : ticksOf(scale, r.height() / ky)) {
        const double y = scale.toPix(t.v);
        p.drawLine(QPointF(r.right(), y), QPointF(r.right() - (t.major ? 4 : 2), y));
        if (!t.major) continue;
        drawLabel(p, yF, t.label, QPointF(r.right() + 5, y), Qt::AlignLeft | Qt::AlignVCenter);
        end = std::max(end, r.right() + 5 + labelWidth(yF, t.label));
    }
    if (!zTitle.isEmpty()) {
        p.save();
        p.translate(end + 6 + yTF.height(), r.center().y());
        p.rotate(90);
        p.translate(0, -yTF.height());
        yTF.drawCentered(p, 0, yTF.height(), zTitle);
        p.restore();
        end += 6 + yTF.height();
    }
    return QRectF(r.topLeft(), QPointF(end, r.bottom()));
}

}  // namespace plotparts
