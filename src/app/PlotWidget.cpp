#include "app/Lang.h"
#include "app/Settings.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"
#include "app/CircuitEditor.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QMenu>
#include <QKeyEvent>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>

#include "core/extrema.h"
#include "core/richtext.h"

namespace {

constexpr double kPt = 96 / 72.0;  // a point, in the unit the graph is drawn in

QFont pxFont(double px, bool bold = false) {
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

bool isFiniteValue(double v) { return std::isfinite(v); }

double niceStep(double raw, double* mantissa = nullptr) {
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

Label linearLabel(double v, double step, double maxAbs) {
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

QVector<Tick> makeTicks(const PlotWidget::Axis& ax, double pixLen) {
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

double labelWidth(const Face& f, const Label& l) {
    return f.width(l.base) + (l.sup.isEmpty() ? 0 : f.raised().width(l.sup) + 1);
}

// align: Qt::AlignHCenter|AlignTop below a point, AlignRight|AlignVCenter left of it ...
void drawLabel(QPainter& p, const Face& f, const Label& l, QPointF at, int align) {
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
void drawSymbol(QPainter& p, SymbolShape s, QPointF c, double size) {
    double r = size / 2;
    if (s >= SymbolShape::OpenCircle) {
        p.save();
        p.setPen(QPen(p.pen().color(), 1.3));
        p.setBrush(Qt::white);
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

bool hasLine(SeriesStyle s) { return s == SeriesStyle::Line || s == SeriesStyle::LineSymbol; }
bool hasSymbol(SeriesStyle s) { return s == SeriesStyle::Scatter || s == SeriesStyle::LineSymbol; }

void autoExtent(double& lo, double& hi, bool log, double pixLen) {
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

}  // namespace

// ================================================================ Axis

double PlotWidget::Axis::toPix(double v) const {
    double t;
    if (log) {
        if (!(v > 0)) return std::numeric_limits<double>::quiet_NaN();
        t = (std::log10(v) - std::log10(lo)) / (std::log10(hi) - std::log10(lo));
    } else {
        t = (v - lo) / (hi - lo);
    }
    if (reversed) t = 1 - t;
    double p = a + t * (b - a);
    return std::clamp(p, -1e6, 1e6);
}

double PlotWidget::Axis::fromPix(double p) const {
    double t = (p - a) / (b - a);
    if (reversed) t = 1 - t;
    if (log) return std::pow(10.0, std::log10(lo) + t * (std::log10(hi) - std::log10(lo)));
    return lo + t * (hi - lo);
}

// ============================================================== widget

PlotWidget::PlotWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(150, 110);
    setFocusPolicy(Qt::ClickFocus);
}

void PlotWidget::setGraph(GraphSpec* g) {
    graph_ = g;
    update();
}

QSizeF PlotWidget::pictureSize() const {
    // a maximized window does not change a size on paper
    return graph_ && graph_->sizeMode != GraphSize::Custom && !graph_->size.isEmpty() ? graph_->size : QSizeF(size());
}

bool PlotWidget::ownGraph() const { return isSignalConnected(QMetaMethod::fromSignal(&PlotWidget::axisRequested)); }

void PlotWidget::setPickMode(bool on) {
    pick_ = on;
    if (on) setHover(-1, None);
    showCursor();
}

void PlotWidget::setMaskMode(bool on) {
    if (mask_ == on) return;
    mask_ = on;
    drag_ = Drag::None;
    overCursor_ = false;
    setHover(-1, None);
    if (on) setFocus();
    showCursor();
    update();
    emit maskModeChanged(on);
}

PlotWidget::Pick PlotWidget::pointAt(int li, QPointF px) const {
    Pick best;
    if (!graph_ || li < 0 || li >= graph_->layers.size() || li >= geo_.size() || !geo_[li].plot.adjusted(-6, -6, 6, 6).contains(px)) return best;
    double near_ = 10;
    const Geo& g = geo_[li];
    for (const Drawn& s : collect(graph_->layers[li])) {
        if (s.spec->sheet == 0) continue;
        const Axis& ya = s.spec->y2 ? g.y2 : g.y;
        auto look = [&](double x, double y, int row, bool masked) {
            if (!isFiniteValue(x) || !isFiniteValue(y)) return;
            const double away = std::hypot(g.x.toPix(x) - px.x(), ya.toPix(y) - px.y());
            if (!(away <= near_)) return;  // the same distance: the one drawn above
            near_ = away;
            best = {s.spec->sheet, s.spec->xCol, s.spec->yCol, row, masked};
        };
        for (int i = 0; i < std::min(s.d.x.size(), s.d.y.size()); ++i) look(s.d.x[i], s.d.y[i], s.row(i), false);
        for (int i = 0; i < s.outX.size(); ++i) look(s.outX[i], s.outY[i], s.outRows[i], true);
    }
    return best;
}

QVector<PlotWidget::Pick> PlotWidget::pointsIn(int li, QRectF r, bool masked) const {
    QVector<Pick> out;
    if (!graph_ || li < 0 || li >= graph_->layers.size() || li >= geo_.size()) return out;
    const Geo& g = geo_[li];
    for (const Drawn& s : collect(graph_->layers[li])) {
        if (s.spec->sheet == 0) continue;
        const Axis& ya = s.spec->y2 ? g.y2 : g.y;
        const QVector<double>&x = masked ? s.outX : s.d.x, &y = masked ? s.outY : s.d.y;
        for (int i = 0; i < std::min(x.size(), y.size()); ++i) {
            if (!r.isEmpty()) {
                if (!isFiniteValue(x[i]) || !isFiniteValue(y[i])) continue;
                const QPointF q(g.x.toPix(x[i]), ya.toPix(y[i]));
                if (!isFiniteValue(q.x()) || !isFiniteValue(q.y()) || !r.contains(q) || !g.plot.contains(q)) continue;
            }
            out << Pick{s.spec->sheet, s.spec->xCol, s.spec->yCol, masked ? s.outRows[i] : s.row(i), masked};
        }
    }
    return out;
}

void PlotWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    render(p, rect());
    if (hoverPart_ != None) p.fillRect(axisRect(hoverLayer_, static_cast<Part>(hoverPart_)), QColor(31, 119, 180, 28));
    if (drag_ == Drag::Mask) {
        p.setPen(QPen(QColor(120, 120, 120), 1, Qt::DashLine));
        p.setBrush(QColor(120, 120, 120, 40));
        p.drawRect(QRectF(dragStart_, dragNow_).normalized());
    }
    if (drag_ == Drag::Zoom) {
        p.setPen(QPen(QColor(31, 119, 180), 1, Qt::DashLine));
        p.setBrush(QColor(31, 119, 180, 30));
        p.drawRect(QRectF(dragStart_, dragNow_).normalized());
    }
    if (const CursorGeo c = cursorGeo(cursorLayer_, cursor_); c.shown) {
        p.setPen(QPen(QColor(40, 40, 40), 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(c.label.adjusted(-3, -3, 3, 3));
    }
    if (!hint_.isEmpty()) {
        p.setFont(pxFont(12));
        p.setPen(QColor(90, 90, 90));
        p.drawText(rect().adjusted(8, 4, -8, -4), Qt::AlignBottom | Qt::AlignLeft, hint_);
    }
}

void PlotWidget::render(QPainter& p, const QRectF& target) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.fillRect(target, Qt::white);
    bool screen = p.device() == this;
    QVector<Geo> geo;
    if (graph_) {
        for (LayerSpec& L : graph_->layers) {
            QRectF page(target.x() + L.rect.x() * target.width(), target.y() + L.rect.y() * target.height(),
                        L.rect.width() * target.width(), L.rect.height() * target.height());
            Geo g;
            renderLayer(p, page, L, g, screen);
            geo.append(g);
        }
    }
    if (screen) geo_ = geo;
    p.restore();
}

QVector<int> symbolPoints(const QVector<QPointF>& px, const SeriesSpec& s, double plotWidth) {
    QVector<int> all;
    for (int i = 0; i < px.size(); ++i)
        if (isFiniteValue(px[i].x()) && isFiniteValue(px[i].y())) all << i;
    if (s.symbolEvery == 1) return all;
    QVector<int> some;
    if (s.symbolEvery > 1) {
        for (qsizetype i = 0; i < all.size(); i += s.symbolEvery) some << all[i];
        return some;
    }
    auto apart = [&](double distance) {
        QVector<int> v;
        for (int i : all)
            if (v.isEmpty() || std::hypot(px[i].x() - px[v.last()].x(), px[i].y() - px[v.last()].y()) >= distance) v << i;
        return v;
    };
    if (apart(1.5 * s.symbolSize).size() >= 0.9 * all.size()) return all;
    return apart(std::max(4 * s.symbolSize, plotWidth / 15));
}

QVector<PlotWidget::Drawn> PlotWidget::collect(const LayerSpec& L) const {
    QVector<Drawn> ser;
    for (int k = 0; k < L.series.size(); ++k) {
        const SeriesSpec& s = L.series[k];
        Drawn item{&s, k, {}};
        if (s.sheet == 0) {
            item.d.x = s.x;
            item.d.y = s.y;
            item.d.err = s.err;
            if (item.d.x.isEmpty())
                for (int i = 0; i < item.d.y.size(); ++i) item.d.x.append(i + 1);
        } else if (!provider_ || !provider_(s, item.d)) {
            continue;
        }
        item.firstRow = std::max(s.firstRow - 1, 0);
        if (s.firstRow > 1 || s.lastRow > 0) {
            for (QVector<double>* v : {&item.d.x, &item.d.y, &item.d.err}) {
                if (s.lastRow > 0 && v->size() > s.lastRow) v->resize(s.lastRow);
                if (s.firstRow > 1) v->remove(0, std::min<qsizetype>(s.firstRow - 1, v->size()));
            }
        }
        if (s.negateY)
            for (double& v : item.d.y) v = -v;
        if (!item.d.masked.empty()) {
            // taken away, not made empty: a line goes on from the point before to the one after
            Data& d = item.d;
            const int n = static_cast<int>(std::min(d.x.size(), d.y.size()));
            const bool errors = !d.err.isEmpty();
            d.err.resize(errors ? n : 0, NAN);
            int to = 0;
            for (int i = 0; i < n; ++i) {
                const int row = item.firstRow + i;
                if (d.masked.count(static_cast<size_t>(row))) {
                    item.outX << d.x[i];
                    item.outY << d.y[i];
                    item.outRows << row;
                    continue;
                }
                d.x[to] = d.x[i];
                d.y[to] = d.y[i];
                if (errors) d.err[to] = d.err[i];
                item.rows << row;
                ++to;
            }
            d.x.resize(to);
            d.y.resize(to);
            if (errors) d.err.resize(to);
        }
        if (!s.name.isEmpty()) item.d.name = s.name;
        ser.append(item);
    }
    return ser;
}

void PlotWidget::renderLayer(QPainter& p, const QRectF& page, LayerSpec& L, Geo& g, bool screen) {
    using S = Drawn;
    // the series are looked at, never changed: a plain L.series[k] would make a
    // copy of its own when an image shares them, and the pointers in ser miss it
    const QVector<SeriesSpec>& series = std::as_const(L.series);
    const QVector<S> ser = collect(L);

    // ---- data ranges
    auto range = [&](bool forX, bool y2, bool log, double& lo, double& hi) {
        lo = std::numeric_limits<double>::infinity();
        hi = -lo;
        for (const S& s : ser) {
            if (!forX && s.spec->y2 != y2) continue;
            const QVector<double>& v = forX ? s.d.x : s.d.y;
            for (int i = 0; i < v.size(); ++i) {
                double a = v[i];
                if (!isFiniteValue(a) || (log && a <= 0)) continue;
                if (!forX && (i >= s.d.x.size() || !isFiniteValue(s.d.x[i]))) continue;
                double e = (!forX && i < s.d.err.size() && isFiniteValue(s.d.err[i])) ? std::fabs(s.d.err[i]) : 0;
                double l = a - e, h = a + e;
                if (log && l <= 0) l = a;
                lo = std::min(lo, l);
                hi = std::max(hi, h);
            }
            if (screen && mask_)  // while choosing, those left out stay in view
                for (int i = 0; i < s.outX.size(); ++i) {
                    const double a = forX ? s.outX[i] : s.outY[i];
                    if (!isFiniteValue(s.outX[i]) || !isFiniteValue(s.outY[i]) || (log && a <= 0)) continue;
                    lo = std::min(lo, a);
                    hi = std::max(hi, a);
                }
            if (!forX && s.spec->style == SeriesStyle::Columns && !log) {
                lo = std::min(lo, 0.0);
                hi = std::max(hi, 0.0);
            }
        }
    };
    g.hasY2 = L.hasY2();
    auto setup = [&](Axis& ax, const AxisSpec& spec, bool forX, bool y2, double pixLen) {
        ax.log = spec.log;
        ax.step = spec.step;
        ax.reversed = spec.reversed;
        if (spec.autoRange) {
            range(forX, y2, spec.log, ax.lo, ax.hi);
            autoExtent(ax.lo, ax.hi, spec.log, pixLen);
        } else {
            ax.lo = spec.min;
            ax.hi = spec.max;
            if (spec.log && (ax.lo <= 0 || ax.hi <= 0)) autoExtent(ax.lo = 1, ax.hi = 10, true, pixLen);
            if (ax.hi == ax.lo) ax.hi = ax.lo + 1;
        }
    };

    // numbers and title of each axis; the title of the graph goes with the numbers of X, the legend too unless it has its own font
    const bool paper = graph_ && graph_->id != 0;
    const double numberPt = paper ? kNumberPt : kScreenNumberPt, titlePt = paper ? kTitlePt : kScreenTitlePt;
    const Face xF(L.x.numbers, numberPt), yF(L.y.numbers, numberPt), y2F(L.y2.numbers, numberPt);
    const Face xTF(L.x.titleStyle, titlePt), yTF(L.y.titleStyle, titlePt), y2TF(L.y2.titleStyle, titlePt);
    TextStyle follow;
    follow.family = L.x.numbers.family;
    const Face headF(follow, paper ? 9 : 11.25, true);
    TextStyle inLegend = L.legendStyle;
    if (inLegend.family.isEmpty()) inLegend.family = follow.family;
    const Face legendF(inLegend, paper ? kLegendPt : 9);
    // big numbers need more room: fewer of them; small ones less
    const double usual = kScreenNumberPt * kPt;
    const double kx = std::max(0.7, xF.px() / usual), ky = std::max(0.7, yF.px() / usual), ky2 = std::max(0.7, y2F.px() / usual);

    // first pass with an estimated plot box, to size the margins
    QRectF est = page.adjusted(70, 20, -20, -50);
    setup(g.x, L.x, true, false, est.width() / kx);
    setup(g.y, L.y, false, false, est.height() / ky);
    if (g.hasY2) setup(g.y2, L.y2, false, true, est.height() / ky2);

    // axis titles
    QString xTitle = L.x.title, yTitle = L.y.title, y2Title = L.y2.title;
    // the labels come as "name (unit)"
    auto styled = [&L](const QString& label, const QString& unit) {
        const QString tail = " (" + unit + ")";
        return unit.isEmpty() || !label.endsWith(tail) ? label : titleWithUnit(label.chopped(tail.size()), unit, L.unitStyle);
    };
    if (xTitle.isEmpty())
        for (const S& s : ser)
            if (!s.d.xLabel.isEmpty()) { xTitle = styled(s.d.xLabel, s.d.xUnit); break; }
    // first series' label; others only when their unit differs
    auto autoY = [&](bool y2) {
        QStringList labels, units;
        auto unitOf = [](const QString& l) {
            int k = l.lastIndexOf('(');
            return k >= 0 && l.endsWith(')') ? l.mid(k) : QString();
        };
        for (const S& s : ser)
            if (s.spec->y2 == y2 && !s.d.yLabel.isEmpty()) {
                QString u = unitOf(s.d.yLabel);
                QString l = (s.spec->negateY ? "−" : "") + styled(s.d.yLabel, s.d.yUnit);
                if (labels.contains(l) || (!labels.isEmpty() && units.contains(u))) continue;
                labels << l;
                units << u;
            }
        return labels.join(", ");
    };
    if (yTitle.isEmpty()) yTitle = autoY(false);
    if (y2Title.isEmpty() && g.hasY2) y2Title = autoY(true);

    auto maxLabelW = [&](const Axis& ax, const Face& face, double len) {
        double w = 0;
        for (const Tick& t : makeTicks(ax, len))
            if (t.major) w = std::max(w, labelWidth(face, t.label));
        return w;
    };
    double left = 10 + maxLabelW(g.y, yF, est.height() / ky) + 8 + (yTitle.isEmpty() ? 0 : yTF.height() + 6);
    double right = g.hasY2 ? 10 + maxLabelW(g.y2, y2F, est.height() / ky2) + 8 + (y2Title.isEmpty() ? 0 : y2TF.height() + 6) : 18;
    double top = L.title.isEmpty() ? 14 : headF.height() + 14;
    double bottom = 8 + xF.height() + 6 + (xTitle.isEmpty() ? 0 : xTF.height() + 6);
    // half of the last number of X, and of the first of Y, stick out of the frame
    if (!g.hasY2 && kx > 1) right = std::max(right, xF.height() * 1.4);
    if (ky > 1) top = std::max(top, yF.height() / 2 + 2);
    QRectF plot = page.adjusted(left, top, -right, -bottom);
    if (plot.width() < 20 || plot.height() < 20) plot = page.adjusted(4, 4, -4, -4);

    // final ranges with the real size
    setup(g.x, L.x, true, false, plot.width() / kx);
    setup(g.y, L.y, false, false, plot.height() / ky);
    if (g.hasY2) setup(g.y2, L.y2, false, true, plot.height() / ky2);
    if (L.equalAspect && !g.x.log && !g.y.log) {
        double ux = (g.x.hi - g.x.lo) / plot.width(), uy = (g.y.hi - g.y.lo) / plot.height();
        if (ux > uy) {
            double c = 0.5 * (g.y.lo + g.y.hi), h = ux * plot.height() / 2;
            if (L.y.autoRange && g.y.lo >= 0 && c - h < 0) { g.y.lo = std::min(g.y.lo, 0.0); g.y.hi = g.y.lo + 2 * h; }
            else { g.y.lo = c - h; g.y.hi = c + h; }
        } else {
            double c = 0.5 * (g.x.lo + g.x.hi), h = uy * plot.width() / 2;
            g.x.lo = c - h;
            g.x.hi = c + h;
        }
    }
    g.page = page;
    g.plot = plot;
    g.x.a = plot.left();
    g.x.b = plot.right();
    g.y.a = plot.bottom();
    g.y.b = plot.top();
    g.y2.a = plot.bottom();
    g.y2.b = plot.top();

    QVector<Tick> xt = makeTicks(g.x, plot.width() / kx), yt = makeTicks(g.y, plot.height() / ky);
    QVector<Tick> y2t = g.hasY2 ? makeTicks(g.y2, plot.height() / ky2) : QVector<Tick>{};

    // ---- grid
    if (L.grid) {
        p.setPen(QPen(QColor(225, 225, 225), 1));
        for (const Tick& t : xt)
            if (t.major) { double x = g.x.toPix(t.v); p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom())); }
        for (const Tick& t : yt)
            if (t.major) { double y = g.y.toPix(t.v); p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y)); }
    }

    // ---- series
    p.save();
    p.setClipRect(plot.adjusted(-1, -1, 1, 1));
    auto pts = [&](const S& s) {
        const Axis& ya = s.spec->y2 ? g.y2 : g.y;
        QVector<QPointF> v;
        int n = std::min(s.d.x.size(), s.d.y.size());
        v.reserve(n);
        for (int i = 0; i < n; ++i) {
            double px = g.x.toPix(s.d.x[i]), py = ya.toPix(s.d.y[i]);
            v.append(QPointF(isFiniteValue(s.d.x[i]) && isFiniteValue(s.d.y[i]) ? px : NAN, py));
        }
        return v;
    };
    // fills first
    for (int k = 0; k < ser.size(); ++k) {
        const S& s = ser[k];
        if (s.spec->fillTo == -1) continue;
        QVector<QPointF> a = pts(s);
        QPolygonF poly;
        for (const QPointF& q : a)
            if (isFiniteValue(q.x()) && isFiniteValue(q.y())) poly << q;
        if (poly.size() < 2) continue;
        if (s.spec->fillTo == -2) {
            const Axis& ya = s.spec->y2 ? g.y2 : g.y;
            double y0 = ya.log ? plot.bottom() : ya.toPix(0.0);
            poly << QPointF(poly.last().x(), y0) << QPointF(poly.first().x(), y0);
        } else {
            int target = -1;
            for (int j = 0; j < ser.size(); ++j)
                if (ser[j].spec == &series[std::clamp(s.spec->fillTo, 0, static_cast<int>(series.size()) - 1)]) target = j;
            if (target < 0) continue;
            QVector<QPointF> b = pts(ser[target]);
            for (int i = b.size() - 1; i >= 0; --i)
                if (isFiniteValue(b[i].x()) && isFiniteValue(b[i].y())) poly << b[i];
        }
        p.setPen(Qt::NoPen);
        p.setBrush(s.spec->fillColor);
        p.drawPolygon(poly);
    }
    for (const S& s : ser) {
        const SeriesSpec& sp = *s.spec;
        QVector<QPointF> v = pts(s);
        const Axis& ya = sp.y2 ? g.y2 : g.y;
        if (sp.style == SeriesStyle::Columns) {
            double dx = std::numeric_limits<double>::infinity();
            for (int i = 1; i < v.size(); ++i)
                if (isFiniteValue(v[i].x()) && isFiniteValue(v[i - 1].x())) dx = std::min(dx, std::fabs(v[i].x() - v[i - 1].x()));
            if (!isFiniteValue(dx)) dx = plot.width() / 10;
            double w = dx * 0.9;
            double y0 = ya.log ? plot.bottom() : ya.toPix(0.0);
            p.setPen(QPen(sp.color.darker(130), 1));
            QColor fill = sp.color;
            fill.setAlpha(170);
            p.setBrush(fill);
            for (const QPointF& q : v)
                if (isFiniteValue(q.x()) && isFiniteValue(q.y())) p.drawRect(QRectF(q.x() - w / 2, std::min(q.y(), y0), w, std::fabs(y0 - q.y())));
            continue;
        }
        if (hasLine(sp.style) && sp.pen != Qt::NoPen) {
            p.setPen(QPen(sp.color, sp.width, sp.pen, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            QPolygonF seg;
            for (const QPointF& q : v) {
                if (isFiniteValue(q.x()) && isFiniteValue(q.y())) seg << q;
                else {
                    if (seg.size() > 1) p.drawPolyline(seg);
                    seg.clear();
                }
            }
            if (seg.size() > 1) p.drawPolyline(seg);
        }
        // error bars
        if (!s.d.err.isEmpty()) {
            p.setPen(QPen(sp.color, 1));
            for (int i = 0; i < v.size() && i < s.d.err.size(); ++i) {
                double e = s.d.err[i];
                if (!isFiniteValue(e) || !isFiniteValue(v[i].x())) continue;
                double yv = s.d.y[i];
                double y1 = ya.toPix(yv - std::fabs(e)), y2 = ya.toPix(yv + std::fabs(e));
                if (!isFiniteValue(y1)) y1 = plot.bottom();
                p.drawLine(QPointF(v[i].x(), y1), QPointF(v[i].x(), y2));
                p.drawLine(QPointF(v[i].x() - 3, y1), QPointF(v[i].x() + 3, y1));
                p.drawLine(QPointF(v[i].x() - 3, y2), QPointF(v[i].x() + 3, y2));
            }
        }
        if (hasSymbol(sp.style)) {
            p.setPen(QPen(sp.color.darker(120), 1));
            p.setBrush(sp.color);
            for (int i : symbolPoints(v, sp, plot.width())) drawSymbol(p, sp.symbol, v[i], sp.symbolSize);
        }
    }
    // the points left out: on the screen only, never in a picture
    if (screen) {
        p.setPen(QPen(QColor(165, 165, 165), 1.2));
        p.setBrush(Qt::NoBrush);
        for (const S& s : ser) {
            const Axis& ya = s.spec->y2 ? g.y2 : g.y;
            for (int i = 0; i < s.outX.size(); ++i)
                if (isFiniteValue(s.outX[i]) && isFiniteValue(s.outY[i]))
                    if (const QPointF q(g.x.toPix(s.outX[i]), ya.toPix(s.outY[i])); isFiniteValue(q.x()) && isFiniteValue(q.y())) drawSymbol(p, SymbolShape::Cross, q, 7);
        }
    }
    p.restore();

    // ---- frame, ticks, labels
    p.setPen(QPen(Qt::black, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(plot);
    p.setPen(QPen(Qt::black, 1));
    // A step asked by hand may be too short for the numbers: one every 2, 5, 10...
    // of them is written then, and ticks that would touch are left out.
    auto thin = [](QVector<Tick>& ticks, const Axis& a, auto room) {
        if (a.step <= 0) return;
        double need = 0, apart = 0, last = NAN;
        for (const Tick& t : ticks) {
            if (!t.major) continue;
            need = std::max(need, room(t));
            const double at = a.toPix(t.v);
            if (isFiniteValue(last)) apart = apart > 0 ? std::min(apart, std::fabs(at - last)) : std::fabs(at - last);
            last = at;
        }
        if (apart <= 0) return;
        long long every = 1;
        for (int k = 0; every * apart < need && k < 12; ++k) every = every / (k % 3 == 1 ? 2 : 1) * (k % 3 == 1 ? 5 : 2);
        for (Tick& t : ticks)
            if (t.major) t.written = std::llround((a.log ? std::log10(t.v) : t.v) / a.step) % every == 0;
        const bool crowded = apart < 4;
        const bool noMinor = apart < 10;
        ticks.erase(std::remove_if(ticks.begin(), ticks.end(), [&](const Tick& t) { return t.major ? crowded && !t.written : noMinor; }), ticks.end());
    };
    thin(xt, g.x, [&](const Tick& t) { return labelWidth(xF, t.label) + 6; });
    thin(yt, g.y, [&](const Tick&) { return yF.height() * 0.9; });
    thin(y2t, g.y2, [&](const Tick&) { return y2F.height() * 0.9; });
    for (const Tick& t : xt) {
        double x = g.x.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() - len));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.top() + len));
        if (t.major && t.written) drawLabel(p, xF, t.label, QPointF(x, plot.bottom() + 5), Qt::AlignHCenter | Qt::AlignTop);
    }
    for (const Tick& t : yt) {
        double y = g.y.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.left() + len, y));
        if (!g.hasY2) p.drawLine(QPointF(plot.right(), y), QPointF(plot.right() - len, y));
        if (t.major && t.written) drawLabel(p, yF, t.label, QPointF(plot.left() - 6, y), Qt::AlignRight | Qt::AlignVCenter);
    }
    for (const Tick& t : y2t) {
        double y = g.y2.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(plot.right(), y), QPointF(plot.right() - len, y));
        if (t.major && t.written) drawLabel(p, y2F, t.label, QPointF(plot.right() + 6, y), Qt::AlignLeft | Qt::AlignVCenter);
    }
    if (!xTitle.isEmpty()) xTF.drawCentered(p, plot.center().x(), plot.bottom() + 8 + xF.height(), xTitle);
    if (!yTitle.isEmpty()) {
        p.save();
        p.translate(page.left() + 6, plot.center().y());
        p.rotate(-90);
        yTF.drawCentered(p, 0, 1, yTitle);
        p.restore();
    }
    if (!y2Title.isEmpty()) {
        p.save();
        p.translate(page.right() - 6, plot.center().y());
        p.rotate(90);
        y2TF.drawCentered(p, 0, 1, y2Title);
        p.restore();
    }
    if (!L.title.isEmpty()) {
        headF.drawCentered(p, plot.center().x(), page.top() + 4 + (top - 6 - headF.height()) / 2, L.title);
    }

    // ---- texts, inside the frame
    p.setFont(pxFont(12, true));
    for (const S& s : ser) {
        if (s.spec->text.isEmpty() || s.d.x.isEmpty() || s.d.y.isEmpty()) continue;
        const QPointF at(g.x.toPix(s.d.x[0]), (s.spec->y2 ? g.y2 : g.y).toPix(s.d.y[0]));
        if (!isFiniteValue(at.y()) || at.x() < plot.left() || at.x() > plot.right() || at.y() < plot.top() - 1 || at.y() > plot.bottom() + 1) continue;
        const QFontMetricsF fm(p.font());
        const double w = fm.horizontalAdvance(s.spec->text);
        p.setPen(s.spec->color.darker(130));
        p.drawText(QPointF(std::clamp(at.x() - w / 2, plot.left() + 2, std::max(plot.left() + 2, plot.right() - w - 2)),
                           std::clamp(at.y() - 6, plot.top() + fm.ascent() + 2, plot.bottom() - 3)),
                   s.spec->text);
    }

    // ---- equivalent circuit
    if (const QSizeF size = L.circuit.isEmpty() ? QSizeF() : circuitSize(L.circuit); size.isValid()) {
        double w = L.circuitWidth * plot.width(), h = w * size.height() / size.width();
        if (h > 0.9 * plot.height()) w *= 0.9 * plot.height() / h, h = 0.9 * plot.height();
        const QRectF box(plot.left() + L.circuitAt.x() * (plot.width() - w), plot.top() + L.circuitAt.y() * (plot.height() - h), w, h);
        if (L.circuitFrame) {
            p.setPen(QPen(QColor(160, 160, 160), 0.8));
            p.setBrush(QColor(255, 255, 255, 225));
            p.drawRect(box);
        }
        drawCircuit(p, L.circuit, box, L.x.numbers.family);
        g.circuit = box;
    }

    // ---- legend
    if (L.legend) {
        QVector<const S*> items;
        for (const S& s : ser)
            if (s.spec->inLegend && !s.d.name.isEmpty()) items.append(&s);
        if (!items.isEmpty()) {
            double w = 0;
            for (const S* s : items) w = std::max(w, legendF.richWidth(s->d.name));
            double rowH = legendF.height() + 2, sample = 26 * std::max(1.0, legendF.px() / ((paper ? kLegendPt : 9) * kPt));
            QRectF box(plot.right() - w - sample - 22, plot.top() + 8, w + sample + 14, rowH * items.size() + 8);
            if (L.legendAt)
                box.moveTopLeft({plot.left() + L.legendAt->x() * std::max(0.0, plot.width() - box.width()),
                                 plot.top() + L.legendAt->y() * std::max(0.0, plot.height() - box.height())});
            p.setPen(QPen(QColor(160, 160, 160), 0.8));
            p.setBrush(QColor(255, 255, 255, 225));
            p.drawRect(box);
            g.legend = box;
            for (int k = 0; k < items.size(); ++k) {
                const SeriesSpec& sp = *items[k]->spec;
                double cy = box.top() + 4 + rowH * k + rowH / 2;
                QPointF a(box.left() + 6, cy), b(box.left() + 6 + sample - 4, cy);
                if (sp.style == SeriesStyle::Columns) {
                    QColor fill = sp.color;
                    fill.setAlpha(170);
                    p.setPen(QPen(sp.color.darker(130), 1));
                    p.setBrush(fill);
                    p.drawRect(QRectF(a.x() + 4, cy - 5, sample - 12, 10));
                } else {
                    if (sp.fillTo != -1) {
                        p.setPen(Qt::NoPen);
                        p.setBrush(sp.fillColor);
                        p.drawRect(QRectF(a.x() + 4, cy - 5, sample - 12, 10));
                    }
                    if (hasLine(sp.style) && sp.pen != Qt::NoPen) {
                        p.setPen(QPen(sp.color, sp.width, sp.pen));
                        p.drawLine(a, b);
                    }
                    if (hasSymbol(sp.style)) {
                        p.setPen(QPen(sp.color.darker(120), 1));
                        p.setBrush(sp.color);
                        drawSymbol(p, sp.symbol, (a + b) / 2, sp.symbolSize);
                    }
                }
                p.setPen(Qt::black);
                legendF.drawRich(p, QPointF(box.left() + 6 + sample, cy + legendF.ascent() / 2 - 1), items[k]->d.name);
            }
        }
    }
    if (!L.cursors.isEmpty()) renderCursors(p, L, ser, g);
}

// ============================================================== cursors

namespace {

// 5 digits, a power of ten when needed: 1.2345×10⁻⁵
QString cursorNumber(double v) {
    QString s = QString::number(v, 'g', 5);
    const int e = s.indexOf('e');
    QString power;
    if (e >= 0) {
        static const QString up = QString::fromUtf8("⁰¹²³⁴⁵⁶⁷⁸⁹");
        const int n = s.mid(e + 1).toInt();
        for (QChar c : QString::number(std::abs(n))) power += up[c.digitValue()];
        power = QString::fromUtf8(n < 0 ? "×10⁻" : "×10") + power;
        s = s.left(e);
    }
    return prefs::inGraph(s).replace('-', QChar(0x2212)) + power;
}

// The point of a segment nearest to p.
QPointF segmentPoint(QPointF p, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const double n = QPointF::dotProduct(d, d);
    const double t = n > 0 ? std::clamp(QPointF::dotProduct(p - a, d) / n, 0.0, 1.0) : 0;
    return a + t * d;
}

double segmentDistance(QPointF p, QPointF a, QPointF b) {
    const QPointF q = segmentPoint(p, a, b) - p;
    return std::hypot(q.x(), q.y());
}

// What is drawn in the frame, in cells of 4: how much of it is under a
// rectangle, at once.
class Occupied {
public:
    explicit Occupied(const QRectF& r)
        : r_(r), w_(std::max(1, static_cast<int>(r.width() / kCell) + 1)), h_(std::max(1, static_cast<int>(r.height() / kCell) + 1)),
          cell_(static_cast<size_t>(w_ * h_), 0) {}
    void point(QPointF p) {
        const int x = static_cast<int>((p.x() - r_.left()) / kCell), y = static_cast<int>((p.y() - r_.top()) / kCell);
        if (p.x() >= r_.left() && p.y() >= r_.top() && x < w_ && y < h_) cell_[static_cast<size_t>(y * w_ + x)] = 1;
    }
    void line(QPointF a, QPointF b) {
        const QRectF box = QRectF(a, b).normalized();
        if (box.right() < r_.left() || box.left() > r_.right() || box.bottom() < r_.top() || box.top() > r_.bottom()) return;
        // only the piece inside: a point far away must not cost
        double t0 = 0, t1 = 1;
        const double from[] = {a.x(), a.y()}, d[] = {b.x() - a.x(), b.y() - a.y()};
        const double lo[] = {r_.left(), r_.top()}, hi[] = {r_.right(), r_.bottom()};
        for (int k = 0; k < 2; ++k) {
            if (d[k] == 0) continue;
            double u = (lo[k] - from[k]) / d[k], v = (hi[k] - from[k]) / d[k];
            if (u > v) std::swap(u, v);
            t0 = std::max(t0, u);
            t1 = std::min(t1, v);
        }
        if (t0 > t1) return;
        const QPointF p = a + t0 * (b - a), q = a + t1 * (b - a);
        const int n = static_cast<int>(std::max(std::fabs(q.x() - p.x()), std::fabs(q.y() - p.y())) / (kCell / 2)) + 1;
        for (int i = 0; i <= n; ++i) point(p + (q - p) * (double(i) / n));
    }
    void rect(QRectF q) {
        q = q.normalized() & r_;
        for (double y = q.top(); y < q.bottom() + kCell; y += kCell)
            for (double x = q.left(); x < q.right() + kCell; x += kCell) point({std::min(x, q.right()), std::min(y, q.bottom())});
    }
    void close() {  // to be called before under()
        sum_.assign(static_cast<size_t>((w_ + 1) * (h_ + 1)), 0);
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x)
                sum_[at(x + 1, y + 1)] = cell_[static_cast<size_t>(y * w_ + x)] + sum_[at(x, y + 1)] + sum_[at(x + 1, y)] - sum_[at(x, y)];
    }
    int under(const QRectF& q) const {
        const int x0 = std::clamp(static_cast<int>((q.left() - r_.left()) / kCell), 0, w_), x1 = std::clamp(static_cast<int>((q.right() - r_.left()) / kCell) + 1, 0, w_);
        const int y0 = std::clamp(static_cast<int>((q.top() - r_.top()) / kCell), 0, h_), y1 = std::clamp(static_cast<int>((q.bottom() - r_.top()) / kCell) + 1, 0, h_);
        return sum_[at(x1, y1)] - sum_[at(x0, y1)] - sum_[at(x1, y0)] + sum_[at(x0, y0)];
    }

private:
    static constexpr double kCell = 4;
    QRectF r_;
    int w_, h_;
    std::vector<char> cell_;
    std::vector<int> sum_;
    size_t at(int x, int y) const { return static_cast<size_t>(y * (w_ + 1) + x); }
};

}  // namespace

// Puts a maximum or minimum on the nearest one to px, of the nearest curve or
// of the given one. False if there is none.
bool PlotWidget::snapCursor(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c, QPointF px, int only) {
    const Drawn* on = nullptr;
    double best = std::numeric_limits<double>::infinity();
    auto pixel = [&](const Drawn& s, int i) {
        return QPointF(isFiniteValue(s.d.x[i]) ? g.x.toPix(s.d.x[i]) : NAN, isFiniteValue(s.d.y[i]) ? (s.spec->y2 ? g.y2 : g.y).toPix(s.d.y[i]) : NAN);
    };
    auto good = [](QPointF p) { return isFiniteValue(p.x()) && isFiniteValue(p.y()); };
    for (const Drawn& s : ser) {
        if (only >= 0) {
            if (s.index == only) on = &s;
            continue;
        }
        QPointF before(NAN, NAN);
        for (int i = 0; i < std::min(s.d.x.size(), s.d.y.size()); ++i) {
            const QPointF q = pixel(s, i);
            if (good(q)) {
                const bool joined = good(before) && s.spec->style != SeriesStyle::Scatter && s.spec->style != SeriesStyle::Columns;
                const double d = joined ? segmentDistance(px, before, q) : std::hypot(q.x() - px.x(), q.y() - px.y());
                if (d < best) best = d, on = &s;
            }
            before = q;
        }
    }
    if (!on) return false;
    const int n = std::min(on->d.x.size(), on->d.y.size());
    std::vector<double> y(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) y[static_cast<size_t>(i)] = good(pixel(*on, i)) ? on->d.y[i] : NAN;
    const sing::Extrema e = sing::findExtrema(y);
    const bool top = c.kind == CursorSpec::Maximum;
    const QRectF in = g.plot.adjusted(-1, -1, 1, 1);
    int pick = -1, seen = -1;
    best = std::numeric_limits<double>::infinity();
    double bestSeen = best;
    for (size_t k : top ? e.maxima : e.minima) {
        const QPointF q = pixel(*on, static_cast<int>(k));
        const double d = std::hypot(q.x() - px.x(), q.y() - px.y());
        if (d < best) best = d, pick = static_cast<int>(k);
        if (in.contains(q) && d < bestSeen) bestSeen = d, seen = static_cast<int>(k);
    }
    // zoomed where there is none: the highest (lowest) point in sight
    if (seen < 0 && only < 0)
        for (int i = 0; i < n; ++i)
            if (in.contains(pixel(*on, i)) && (seen < 0 || (top ? on->d.y[i] > on->d.y[seen] : on->d.y[i] < on->d.y[seen]))) seen = i;
    if (seen >= 0) pick = seen;
    if (pick < 0) return false;
    c.series = on->index;
    c.x = on->d.x[pick];
    c.y = on->d.y[pick];
    return true;
}

bool PlotWidget::slideCursor(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c, QPointF px) {
    struct Found {
        const Drawn* on = nullptr;
        QPointF at;
        int point = -1;  // a point of the data, not between two
        double d = std::numeric_limits<double>::infinity();
        bool seen = false;
    };
    const QRectF in = g.plot.adjusted(-0.5, -0.5, 0.5, 0.5);
    Found best, own;
    for (const Drawn& s : ser) {
        const Axis& ya = s.spec->y2 ? g.y2 : g.y;
        Found f;
        QPointF before(NAN, NAN);
        for (int i = 0; i < std::min(s.d.x.size(), s.d.y.size()); ++i) {
            const QPointF q(isFiniteValue(s.d.x[i]) ? g.x.toPix(s.d.x[i]) : NAN, isFiniteValue(s.d.y[i]) ? ya.toPix(s.d.y[i]) : NAN);
            const bool ok = isFiniteValue(q.x()) && isFiniteValue(q.y());
            if (ok) {
                const bool joined = hasLine(s.spec->style) && isFiniteValue(before.x()) && isFiniteValue(before.y());
                const QPointF at = joined ? segmentPoint(px, before, q) : q;
                const double d = std::hypot(at.x() - px.x(), at.y() - px.y());
                const bool seen = in.contains(at);  // what is in sight first
                if ((seen && !f.seen) || (seen == f.seen && d < f.d)) f = {&s, at, at == q ? i : -1, d, seen};
            }
            before = ok ? q : QPointF(NAN, NAN);
        }
        if (!f.on) continue;
        if (s.index == c.series) own = f;
        if (!best.on || (f.seen && !best.seen) || (f.seen == best.seen && f.d < best.d)) best = f;
    }
    if (!best.on) return false;
    // where two curves cross it goes on along its own
    if (own.on && !(best.d < 8 && own.d > 25)) best = own;
    c.series = best.on->index;
    c.x = best.point >= 0 ? best.on->d.x[best.point] : g.x.fromPix(best.at.x());
    c.y = best.point >= 0 ? best.on->d.y[best.point] : (best.on->spec->y2 ? g.y2 : g.y).fromPix(best.at.y());
    return true;
}

bool PlotWidget::followCurve(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c) {
    const Drawn* on = nullptr;
    for (const Drawn& s : ser)
        if (s.index == c.series) on = &s;
    if (!on) return false;
    const Axis& ya = on->spec->y2 ? g.y2 : g.y;
    const double x = g.x.toPix(c.x), was = ya.toPix(c.y);
    double best = std::numeric_limits<double>::infinity(), y = NAN;
    QPointF before(NAN, NAN);
    for (int i = 0; i < std::min(on->d.x.size(), on->d.y.size()); ++i) {
        if (on->d.x[i] == c.x && on->d.y[i] == c.y) return true;
        const QPointF q(isFiniteValue(on->d.x[i]) ? g.x.toPix(on->d.x[i]) : NAN, isFiniteValue(on->d.y[i]) ? ya.toPix(on->d.y[i]) : NAN);
        const bool ok = isFiniteValue(q.x()) && isFiniteValue(q.y());
        // a curve may pass over the same x more than once: the pass it was on
        if (ok && hasLine(on->spec->style) && isFiniteValue(before.x()) && x >= std::min(before.x(), q.x()) && x <= std::max(before.x(), q.x())) {
            const double t = q.x() == before.x() ? 0 : (x - before.x()) / (q.x() - before.x());
            const double at = before.y() + t * (q.y() - before.y());
            const double d = isFiniteValue(was) ? std::fabs(at - was) : 0;
            if (d < best) best = d, y = at;
        }
        before = ok ? q : QPointF(NAN, NAN);
    }
    if (isFiniteValue(y)) {
        if (best > 1e-6) c.y = ya.fromPix(y);
        return true;
    }
    CursorSpec t = c;  // no curve at that x any more: the nearest point of it
    QVector<Drawn> only{*on};
    if (!isFiniteValue(x) || !slideCursor(only, g, t, {x, isFiniteValue(was) ? was : g.plot.center().y()})) return false;
    c = t;
    return true;
}

void PlotWidget::renderCursors(QPainter& p, const LayerSpec& L, const QVector<Drawn>& ser, Geo& g) {
    const QRectF plot = g.plot;
    g.cursors.resize(L.cursors.size());
    QString xUnit, yUnit, y2Unit;
    for (const Drawn& s : ser) {
        if (xUnit.isEmpty()) xUnit = s.d.xUnit;
        QString& u = s.spec->y2 ? y2Unit : yUnit;
        if (u.isEmpty()) u = s.d.yUnit;
    }
    // where they are now: the data may have changed since they were put
    QVector<int> frees;
    for (int k = 0; k < L.cursors.size(); ++k) {
        CursorSpec c = L.cursors[k];
        CursorGeo& out = g.cursors[k];
        bool right = false;
        if (c.kind == CursorSpec::Free) {
            if (c.series >= 0 && !followCurve(ser, g, c)) continue;
            for (const Drawn& s : ser)
                if (s.index == c.series) right = s.spec->y2;
            frees.append(k);
        } else {
            const Drawn* on = nullptr;
            for (const Drawn& s : ser)
                if (s.index == c.series) on = &s;
            if (!on) continue;
            right = on->spec->y2;
            bool still = false;
            for (int i = 0; !still && i < std::min(on->d.x.size(), on->d.y.size()); ++i) still = on->d.x[i] == c.x && on->d.y[i] == c.y;
            if (!still && !snapCursor(ser, g, c, {g.x.toPix(c.x), (right ? g.y2 : g.y).toPix(c.y)}, c.series)) continue;
        }
        out.x = c.x;
        out.y = c.y;
        out.right = right;
        out.at = {g.x.toPix(c.x), (right ? g.y2 : g.y).toPix(c.y)};
        out.shown = isFiniteValue(out.at.x()) && isFiniteValue(out.at.y()) && plot.adjusted(-1, -1, 1, 1).contains(out.at);
    }

    Occupied busy(plot);
    for (const Drawn& s : ser) {
        const Axis& ya = s.spec->y2 ? g.y2 : g.y;
        QPointF before(NAN, NAN);
        QVector<QPointF> px;
        double base = ya.log ? plot.bottom() : ya.toPix(0.0);
        for (int i = 0; i < std::min(s.d.x.size(), s.d.y.size()); ++i) {
            const QPointF q(isFiniteValue(s.d.x[i]) ? g.x.toPix(s.d.x[i]) : NAN, isFiniteValue(s.d.y[i]) ? ya.toPix(s.d.y[i]) : NAN);
            const bool ok = isFiniteValue(q.x()) && isFiniteValue(q.y());
            if (ok) {
                if (s.spec->style == SeriesStyle::Columns) busy.line(q, {q.x(), base});
                else if (hasLine(s.spec->style) && isFiniteValue(before.x()) && isFiniteValue(before.y())) busy.line(before, q);
                if (i < s.d.err.size() && isFiniteValue(s.d.err[i])) {
                    const double a = ya.toPix(s.d.y[i] - s.d.err[i]), b = ya.toPix(s.d.y[i] + s.d.err[i]);
                    if (isFiniteValue(b)) busy.line({q.x(), isFiniteValue(a) ? a : plot.bottom()}, {q.x(), b});
                }
            }
            before = q;
            px.append(q);
        }
        if (hasSymbol(s.spec->style)) {
            const double r = s.spec->symbolSize / 2;
            for (int i : symbolPoints(px, *s.spec, plot.width())) busy.rect({px[i].x() - r, px[i].y() - r, 2 * r, 2 * r});
        }
    }
    if (!g.circuit.isEmpty()) busy.rect(g.circuit.adjusted(-3, -3, 3, 3));
    if (!g.legend.isEmpty()) busy.rect(g.legend.adjusted(-3, -3, 3, 3));
    for (const CursorGeo& c : g.cursors)
        if (c.shown) busy.rect({c.at.x() - 7, c.at.y() - 7, 14, 14});

    TextStyle look;
    look.family = L.x.numbers.family;
    const Face face(look, 6.5);
    const double row = face.height();
    auto withUnit = [](double v, const QString& u) { return cursorNumber(v) + (u.isEmpty() ? QString() : " " + u); };
    // the marks first, no label below them
    for (int k = 0; k < L.cursors.size(); ++k) {
        const CursorGeo& c = g.cursors[k];
        if (!c.shown) continue;
        if (L.cursors[k].kind == CursorSpec::Free) {
            p.setPen(QPen(QColor(130, 130, 130), 0.8, Qt::DashLine));
            p.drawLine(QPointF(plot.left(), c.at.y()), QPointF(plot.right(), c.at.y()));
            p.drawLine(QPointF(c.at.x(), plot.top()), QPointF(c.at.x(), plot.bottom()));
            p.setPen(QPen(Qt::black, 1.2));
            drawSymbol(p, SymbolShape::Plus, c.at, 11);
        } else {
            p.setPen(QPen(Qt::black, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c.at, 4, 4);
        }
    }
    for (int k = 0; k < L.cursors.size(); ++k) {
        CursorGeo& c = g.cursors[k];
        if (!c.shown) continue;
        const CursorSpec& spec = L.cursors[k];
        const bool freeOne = spec.kind == CursorSpec::Free;
        const bool right = c.right;
        QStringList lines;
        const int number = frees.indexOf(k) + 1;
        const QString tag = freeOne && frees.size() > 1 ? QString::number(number) + ":  " : QString();
        lines << tag + "x = " + withUnit(c.x, xUnit) << QString(tag.size(), ' ') + "y = " + withUnit(c.y, right ? y2Unit : yUnit);
        if (freeOne && L.cursorDelta && number > 1) {
            const CursorGeo& o = g.cursors[frees[number - 2]];
            const QString pair = frees.size() > 2 ? QString("(%1−%2)").arg(number).arg(number - 1) : QString();
            lines << "Δx" + pair + " = " + withUnit(c.x - o.x, xUnit) ;
            // between the two axes a difference has no meaning
            if (o.right == right) lines << "Δy" + pair + " = " + withUnit(c.y - o.y, right ? y2Unit : yUnit);
        }
        double w = 0;
        for (const QString& t : lines) w = std::max(w, face.width(t));
        const QSizeF size(w + 8, row * lines.size() + 4);
        // every place in the frame: free ones first, then the nearest
        busy.close();
        const QRectF in = plot.adjusted(9, 9, -9, -9);
        QRectF best(QPointF(std::clamp(c.at.x() + 10, plot.left(), std::max(plot.left(), plot.right() - size.width())),
                            std::clamp(c.at.y() - 10 - size.height(), plot.top(), std::max(plot.top(), plot.bottom() - size.height()))),
                    size);
        double cost = std::numeric_limits<double>::infinity();
        for (double y = in.top(); y + size.height() <= in.bottom(); y += 4)
            for (double x = in.left(); x + size.width() <= in.right(); x += 4) {
                const QRectF r(QPointF(x, y), size);
                const double dx = std::max({r.left() - c.at.x(), c.at.x() - r.right(), 0.0}), dy = std::max({r.top() - c.at.y(), c.at.y() - r.bottom(), 0.0});
                const double far_ = std::hypot(dx, dy) + (r.center().y() > c.at.y() && spec.kind != CursorSpec::Minimum ? 3 : 0) + 0.02 * std::fabs(r.center().x() - c.at.x());
                const double now = 1000.0 * busy.under(r.adjusted(-3, -3, 3, 3)) + far_;
                if (now < cost) cost = now, best = r;
            }
        c.label = best;
        busy.rect(best.adjusted(-3, -3, 3, 3));
        const QPointF to(std::clamp(c.at.x(), best.left(), best.right()), std::clamp(c.at.y(), best.top(), best.bottom()));
        const double away = std::hypot(to.x() - c.at.x(), to.y() - c.at.y());
        p.setPen(QPen(QColor(110, 110, 110), 0.8));
        if (away > 6) p.drawLine(c.at + (to - c.at) * (5 / away), to);
        p.setBrush(QColor(255, 255, 255, 235));
        p.drawRect(best);
        p.setPen(Qt::black);
        for (int i = 0; i < lines.size(); ++i) face.draw(p, {best.left() + 4, best.top() + 2 + row * i + face.ascent()}, lines[i]);
    }
}

PlotWidget::CursorGeo PlotWidget::cursorGeo(int layer, int k) const {
    return layer >= 0 && layer < geo_.size() && k >= 0 && k < geo_[layer].cursors.size() ? geo_[layer].cursors[k] : CursorGeo{};
}

int PlotWidget::cursorAt(QPointF px, int& layer) const {
    if (!graph_) return -1;
    for (int li = 0; li < geo_.size() && li < graph_->layers.size(); ++li) {
        const int n = std::min(geo_[li].cursors.size(), graph_->layers[li].cursors.size());
        for (int pass = 0; pass < 2; ++pass)  // labels are above the marks
            for (int k = n - 1; k >= 0; --k) {
                const CursorGeo& c = geo_[li].cursors[k];
                if (!c.shown) continue;
                if (pass == 0 ? c.label.contains(px) : std::hypot(c.at.x() - px.x(), c.at.y() - px.y()) < 8) {
                    layer = li;
                    return k;
                }
            }
    }
    return -1;
}

bool PlotWidget::addCursor(int li, CursorSpec::Kind kind, QPointF px) {
    if (!graph_ || li < 0 || li >= graph_->layers.size() || li >= geo_.size()) return false;
    LayerSpec& L = graph_->layers[li];
    const Geo& g = geo_[li];
    CursorSpec c;
    c.kind = kind;
    if (kind == CursorSpec::Free) {
        if (!slideCursor(collect(L), g, c, px)) {
            c.x = g.x.fromPix(px.x());
            c.y = g.y.fromPix(px.y());
        }
    } else if (!snapCursor(collect(L), g, c, px, -1)) {
        return false;
    }
    L.cursors.append(c);
    selectCursor(li, L.cursors.size() - 1);
    setFocus();
    emit edited();
    return true;
}

void PlotWidget::selectCursor(int layer, int k) {
    if (k < 0) layer = -1;
    if (layer < 0) k = -1;
    cursorLayer_ = layer;
    cursor_ = k;
    update();
}

bool PlotWidget::removeSelectedCursor() {
    if (!graph_ || cursorLayer_ < 0 || cursorLayer_ >= graph_->layers.size()) return false;
    auto& all = graph_->layers[cursorLayer_].cursors;
    if (cursor_ < 0 || cursor_ >= all.size()) return false;
    all.removeAt(cursor_);
    if (cursorLayer_ < geo_.size()) geo_[cursorLayer_].cursors.clear();  // till the next drawing
    selectCursor(-1, -1);
    drag_ = Drag::None;
    overCursor_ = false;
    showCursor();
    emit edited();
    return true;
}

void PlotWidget::keyPressEvent(QKeyEvent* e) {
    if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && removeSelectedCursor()) return;
    if (e->key() == Qt::Key_Escape && mask_) return setMaskMode(false);
    if (e->key() == Qt::Key_Escape && cursor_ >= 0) return selectCursor(-1, -1);
    QWidget::keyPressEvent(e);
}

void PlotWidget::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    emit resized();
}

// ============================================================== export

QImage Picture::toImage(QSizeF size, double scale) {
    const QSize px(std::max(1, static_cast<int>(std::lround(size.width() * scale))),
                   std::max(1, static_cast<int>(std::lround(size.height() * scale))));
    QImage img(px, QImage::Format_RGB32);  // the page is white: no transparency
    if (img.isNull()) return img;
    img.setDevicePixelRatio(scale);
    img.fill(Qt::white);
    QPainter p(&img);
    render(p, QRectF(0, 0, px.width() / scale, px.height() / scale));
    return img;
}

bool Picture::exportTo(const QString& path, QSizeF size, double dpi, QString* err) {
    const double w = size.width(), h = size.height();
    auto failed = [&] {
        if (err) *err = tx("Impossibile scrivere ") + path;
        return false;
    };
    QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "svg") {
        QSvgGenerator gen;
        gen.setFileName(path);
        gen.setResolution(96);
        gen.setSize(size.toSize());
        gen.setViewBox(QRectF(0, 0, w, h));
        gen.setTitle(pictureName());
        QPainter p;
        if (!p.begin(&gen)) return failed();
        render(p, QRectF(0, 0, w, h));
        return true;
    }
    if (ext == "pdf") {
        QPdfWriter pdf(path);
        pdf.setResolution(300);
        pdf.setPageSize(QPageSize(QSizeF(w * 25.4 / 96.0, h * 25.4 / 96.0), QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
        QPainter p;
        if (!p.begin(&pdf)) return failed();
        double s = pdf.width() / w;
        p.scale(s, s);
        render(p, QRectF(0, 0, w, h));
        return true;
    }
    QImage img = toImage(size, dpi / 96);
    if (img.isNull()) return failed();
    img.setDevicePixelRatio(1);
    img.setDotsPerMeterX(static_cast<int>(std::lround(dpi / 0.0254)));
    img.setDotsPerMeterY(img.dotsPerMeterX());
    if (!img.save(path, nullptr, ext == "png" ? -1 : 95)) return failed();
    return true;
}

// ========================================================= interaction

int PlotWidget::layerAt(QPointF px) const {
    for (int i = 0; i < geo_.size(); ++i)
        if (geo_[i].plot.contains(px)) return i;
    for (int i = 0; i < geo_.size(); ++i)
        if (geo_[i].page.contains(px)) return i;
    for (int i = 0; i < geo_.size(); ++i)
        if (geo_[i].plot.adjusted(-30, -10, 30, 30).contains(px)) return i;
    return geo_.isEmpty() ? -1 : 0;
}

QRectF PlotWidget::axisRect(int layer, Part axis) const {
    if (layer < 0 || layer >= geo_.size()) return {};
    const Geo& g = geo_[layer];
    if (axis == X) return QRectF(QPointF(g.plot.left(), g.plot.bottom()), QPointF(g.plot.right(), g.page.bottom()));
    if (axis == Y) return QRectF(QPointF(g.page.left(), g.plot.top()), QPointF(g.plot.left(), g.plot.bottom()));
    if (axis == Y2 && g.hasY2) return QRectF(QPointF(g.plot.right(), g.plot.top()), QPointF(g.page.right(), g.plot.bottom()));
    return {};
}

int PlotWidget::partAt(QPointF px, int& layer) const {
    layer = layerAt(px);
    if (layer < 0 || geo_[layer].plot.contains(px)) return All;
    for (Part a : {X, Y, Y2})
        if (axisRect(layer, a).contains(px)) return a;
    return All;
}

bool PlotWidget::shownRange(int layer, int axis, double& lo, double& hi) const {
    if (layer < 0 || layer >= geo_.size() || (axis == 2 && !geo_[layer].hasY2)) return false;
    const Axis& a = axis == 0 ? geo_[layer].x : axis == 1 ? geo_[layer].y : geo_[layer].y2;
    lo = a.lo;
    hi = a.hi;
    return true;
}

void PlotWidget::setHover(int layer, int part) {
    if (part == All) part = None;
    if (part == None) layer = -1;
    if (layer == hoverLayer_ && part == hoverPart_) return;
    hoverLayer_ = layer;
    hoverPart_ = part;
    showCursor();
    update();
}

void PlotWidget::showCursor() {
    if ((drag_ == Drag::Pan && dragPart_ == All) || drag_ == Drag::Cursor || drag_ == Drag::Legend) setCursor(Qt::ClosedHandCursor);
    else if (overCursor_) setCursor(Qt::OpenHandCursor);
    else if (pick_ || mask_) setCursor(Qt::CrossCursor);
    else if (hoverPart_ == X) setCursor(Qt::SizeHorCursor);
    else if (hoverPart_ == Y || hoverPart_ == Y2) setCursor(Qt::SizeVerCursor);
    else setCursor(Qt::ArrowCursor);
}

void PlotWidget::leaveEvent(QEvent*) {
    if (drag_ == Drag::None) setHover(-1, None);
}

bool PlotWidget::toData(int layer, QPointF px, double& x, double& y) const {
    if (layer < 0 || layer >= geo_.size()) return false;
    x = geo_[layer].x.fromPix(px.x());
    y = geo_[layer].y.fromPix(px.y());
    return true;
}

void PlotWidget::applyRange(int li, const Geo& g, int parts) {
    if (!graph_ || li < 0 || li >= graph_->layers.size()) return;
    LayerSpec& L = graph_->layers[li];
    for (const Axis* a : {&g.x, &g.y, &g.y2})
        if (!isFiniteValue(a->lo) || !isFiniteValue(a->hi) || a->lo == a->hi) return;  // zoomed beyond the numbers
    if (L.equalAspect && parts != All) {
        // one axis on its own cannot keep the same scale: the other stays as it is shown
        L.equalAspect = false;
        parts = All;
        emit hover(tx("Stessa scala su X e Y disattivata: si riattiva con il tasto destro sul grafico."));
    }
    auto set = [](AxisSpec& a, const Axis& ax) {
        a.autoRange = false;
        a.min = ax.lo;
        a.max = ax.hi;
    };
    if (parts & X) set(L.x, g.x);
    if (parts & Y) set(L.y, g.y);
    if (g.hasY2 && (parts & Y2)) set(L.y2, g.y2);
    update();
    emit edited();
}

void PlotWidget::autoscale(int layer) {
    if (!graph_) return;
    for (int i = 0; i < graph_->layers.size(); ++i) {
        if (layer >= 0 && i != layer) continue;
        LayerSpec& L = graph_->layers[i];
        L.x.autoRange = L.y.autoRange = L.y2.autoRange = true;
    }
    update();
    emit edited();
}

int PlotWidget::circuitUnder(QPointF px) const {
    if (!ownGraph() || !graph_) return -1;
    const int li = layerAt(px);
    return li >= 0 && li < graph_->layers.size() && !graph_->layers[li].circuit.isEmpty() && circuitRect(li).contains(px) ? li : -1;
}

int PlotWidget::legendUnder(QPointF px) const {
    if (!ownGraph() || !graph_) return -1;
    const int li = layerAt(px);
    return li >= 0 && li < graph_->layers.size() && graph_->layers[li].legend && legendRect(li).contains(px) ? li : -1;
}

void PlotWidget::mousePressEvent(QMouseEvent* e) {
    QPointF pos = e->position();
    int li = layerAt(pos);
    if (li < 0 || e->button() != Qt::LeftButton) return;
    if (pick_) {
        double x, y;
        if (toData(li, pos, x, y)) emit pointPicked(li, x, y);
        return;
    }
    setFocus();
    if (mask_) {
        drag_ = Drag::Mask;
        dragLayer_ = li;
        dragStart_ = dragNow_ = pos;
        return;
    }
    int at = -1;
    if (const int c = cursorAt(pos, at); c >= 0) {
        selectCursor(at, c);
        drag_ = Drag::Cursor;
        dragStart_ = dragNow_ = pos;
        cursorStart_ = geo_[at].cursors[c].at;
        showCursor();
        return;
    }
    selectCursor(-1, -1);
    dragLayer_ = li;
    circuitDrag_ = legendUnder(pos) != li && circuitUnder(pos) == li;  // the legend is above
    if ((circuitDrag_ || legendUnder(pos) == li) && !(e->modifiers() & Qt::ShiftModifier)) {
        drag_ = Drag::Legend;
        dragStart_ = dragNow_ = pos;
        legendStart_ = circuitDrag_ ? circuitRect(li) : legendRect(li);
        showCursor();
        return;
    }
    dragPart_ = partAt(pos, li);
    dragStart_ = dragNow_ = pos;
    dragGeo_ = geo_[li];
    drag_ = (e->modifiers() & Qt::ShiftModifier) && dragPart_ == All ? Drag::Zoom : Drag::Pan;
    showCursor();
}

void PlotWidget::mouseMoveEvent(QMouseEvent* e) {
    QPointF pos = e->position();
    int li = layerAt(pos);
    if (li >= 0 && li < geo_.size() && geo_[li].plot.contains(pos)) {
        double x = geo_[li].x.fromPix(pos.x()), y = geo_[li].y.fromPix(pos.y());
        QString t = QString("x = %1   y = %2").arg(x, 0, 'g', 6).arg(y, 0, 'g', 6);
        if (geo_[li].hasY2) t += QString("   y₂ = %1").arg(geo_[li].y2.fromPix(pos.y()), 0, 'g', 6);
        t = prefs::inGraph(t);
        emit hover(t);
    }
    if (drag_ == Drag::None) {
        int at = -1;
        if (const bool over = !pick_ && !mask_ && (cursorAt(pos, at) >= 0 || legendUnder(pos) >= 0 || circuitUnder(pos) >= 0); over != overCursor_) {
            overCursor_ = over;
            showCursor();
        }
        const int part = overCursor_ ? static_cast<int>(None) : partAt(pos, at);
        if (!pick_ && !mask_) setHover(at, part);
        return;
    }
    if (pos == dragNow_) return;
    dragNow_ = pos;
    if (drag_ == Drag::Cursor) {
        if (!graph_ || cursorLayer_ < 0 || cursorLayer_ >= graph_->layers.size() || cursorLayer_ >= geo_.size()) return;
        LayerSpec& L = graph_->layers[cursorLayer_];
        if (cursor_ < 0 || cursor_ >= L.cursors.size()) return;
        CursorSpec& c = L.cursors[cursor_];
        const Geo& g = geo_[cursorLayer_];
        QPointF to = cursorStart_ + pos - dragStart_;
        to = {std::clamp(to.x(), g.plot.left(), g.plot.right()), std::clamp(to.y(), g.plot.top(), g.plot.bottom())};
        if (c.kind == CursorSpec::Free) {
            if (!slideCursor(collect(L), g, c, to)) {
                c.x = g.x.fromPix(to.x());
                c.y = g.y.fromPix(to.y());
            }
        } else {
            snapCursor(collect(L), g, c, to, -1);
        }
        update();
        emit edited();
        return;
    }
    if (drag_ == Drag::Legend) {
        if (!graph_ || dragLayer_ >= graph_->layers.size() || dragLayer_ >= geo_.size()) return;
        LayerSpec& L = graph_->layers[dragLayer_];
        const QRectF in = geo_[dragLayer_].plot;
        const QPointF to = legendStart_.topLeft() + pos - dragStart_;
        auto part = [](double at, double room) { return room > 0 ? std::clamp(at / room, 0.0, 1.0) : 0.0; };
        const QPointF place(part(to.x() - in.left(), in.width() - legendStart_.width()), part(to.y() - in.top(), in.height() - legendStart_.height()));
        if (circuitDrag_) L.circuitAt = place;
        else L.legendAt = place;
        update();
        emit edited();
        return;
    }
    if (drag_ == Drag::Pan) {
        Geo g = dragGeo_;
        auto shift = [](Axis& ax, double d0, double d1) {
            double v0 = ax.fromPix(d0), v1 = ax.fromPix(d1);
            if (ax.log) {
                double f = v0 / v1;
                ax.lo *= f;
                ax.hi *= f;
            } else {
                ax.lo += v0 - v1;
                ax.hi += v0 - v1;
            }
        };
        if (dragPart_ & X) shift(g.x, dragStart_.x(), pos.x());
        if (dragPart_ & Y) shift(g.y, dragStart_.y(), pos.y());
        if (g.hasY2 && (dragPart_ & Y2)) shift(g.y2, dragStart_.y(), pos.y());
        applyRange(dragLayer_, g, dragPart_);
    } else {
        update();
    }
}

void PlotWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (drag_ == Drag::Mask) {
        drag_ = Drag::None;
        const QRectF r = QRectF(dragStart_, e->position()).normalized();
        const bool in = e->modifiers() & Qt::ShiftModifier;
        QVector<Pick> points;
        bool on = !in;
        if (r.width() > 4 || r.height() > 4) {
            points = pointsIn(dragLayer_, r.adjusted(-0.5, -0.5, 0.5, 0.5), in);
        } else if (const Pick p = pointAt(dragLayer_, e->position()); p.row >= 0) {
            points << p;
            on = !p.masked;
        }
        update();
        if (!points.isEmpty()) emit maskRequested(points, on);
        return;
    }
    if (drag_ == Drag::Zoom && dragLayer_ >= 0) {
        QRectF r = QRectF(dragStart_, dragNow_).normalized();
        if (r.width() > 4 && r.height() > 4) {
            Geo g = dragGeo_;
            auto sub = [](Axis& ax, double p0, double p1) {
                double v0 = ax.fromPix(p0), v1 = ax.fromPix(p1);
                ax.lo = std::min(v0, v1);
                ax.hi = std::max(v0, v1);
            };
            sub(g.x, r.left(), r.right());
            sub(g.y, r.bottom(), r.top());
            if (g.hasY2) sub(g.y2, r.bottom(), r.top());
            applyRange(dragLayer_, g);
        }
    }
    drag_ = Drag::None;
    showCursor();
    update();
}

void PlotWidget::mouseDoubleClickEvent(QMouseEvent* e) {
    if (mask_) return mousePressEvent(e);  // two quick clicks
    if (pick_) return;
    int li = -1;
    if (cursorAt(e->position(), li) >= 0) return;
    if (const int at = legendUnder(e->position()); at >= 0) {
        drag_ = Drag::None;
        showCursor();
        emit legendRequested(at);
        return;
    }
    if (const int at = circuitUnder(e->position()); at >= 0) {
        drag_ = Drag::None;
        showCursor();
        emit circuitRequested(at);
        return;
    }
    int part = partAt(e->position(), li);
    if (ownGraph() && graph_ && li >= 0 && li < graph_->layers.size()) {
        // on the line of the axis itself too
        const QRectF in = geo_[li].plot;
        const QPointF q = e->position();
        if (part == All && in.contains(q)) {
            if (in.bottom() - q.y() < 5) part = X;
            else if (q.x() - in.left() < 5) part = Y;
            else if (geo_[li].hasY2 && in.right() - q.x() < 5) part = Y2;
        }
        if (part != All) {
            setHover(-1, None);
            emit axisRequested(li, part == X ? 0 : part == Y ? 1 : 2);
            return;
        }
    }
    if (part == All || !graph_ || li < 0) return autoscale(li);
    LayerSpec& L = graph_->layers[li];
    (part == X ? L.x : part == Y ? L.y : L.y2).autoRange = true;
    update();
    emit edited();
}

void PlotWidget::wheelEvent(QWheelEvent* e) {
    QPointF pos = e->position();
    int li = -1;
    int part = partAt(pos, li);
    if (li < 0 || li >= geo_.size()) return;
    double delta = e->angleDelta().y();
    if (delta == 0) delta = e->angleDelta().x();
    if (delta == 0) return;
    double f = std::pow(0.9985, delta);  // < 1 zooms in
    Geo g = geo_[li];
    if (part == All) {
        if (e->modifiers() & Qt::ShiftModifier) part = X;
        else if (e->modifiers() & Qt::AltModifier) part = Y | Y2;
    }
    auto zoom = [f](Axis& ax, double pix) {
        double c = ax.fromPix(pix);
        if (ax.log) {
            double lc = std::log10(c);
            ax.lo = std::pow(10.0, lc + (std::log10(ax.lo) - lc) * f);
            ax.hi = std::pow(10.0, lc + (std::log10(ax.hi) - lc) * f);
        } else {
            ax.lo = c + (ax.lo - c) * f;
            ax.hi = c + (ax.hi - c) * f;
        }
    };
    if (part & X) zoom(g.x, pos.x());
    if (part & Y) zoom(g.y, pos.y());
    if (g.hasY2 && (part & Y2)) zoom(g.y2, pos.y());
    applyRange(li, g, part);
    e->accept();
}

void PlotWidget::contextMenuEvent(QContextMenuEvent* e) {
    int li = -1;
    if (const int c = cursorAt(e->pos(), li); c >= 0) selectCursor(li, c);
    QMenu m(this);
    fillMenu(m, e->pos());
    m.exec(e->globalPos());
}

void PlotWidget::fillMenu(QMenu& m, QPoint at) {
    int li = layerAt(at);
    const bool own = ownGraph();
    if (own && graph_ && li >= 0 && li < graph_->layers.size() && li < geo_.size()) {
        LayerSpec& L = graph_->layers[li];
        int axisLayer = -1;
        const int part = partAt(at, axisLayer);
        if (part != All) {
            const int k = part == X ? 0 : part == Y ? 1 : 2;
            m.addAction(tx("Caratteri dell'asse…"), this, [this, li, k] { emit axisRequested(li, k); });
            m.addAction(tx("Scala automatica di quest'asse"), this, [this, li, k] {
                LayerSpec& l = graph_->layers[li];
                (k == 0 ? l.x : k == 1 ? l.y : l.y2).autoRange = true;
                update();
                emit edited();
            });
            m.addSeparator();
        }
        m.addAction(tx("Circuito equivalente…"), this, [this, li] { emit circuitRequested(li); });
        if (L.legend) {
            m.addAction(tx("Caratteri della legenda…"), this, [this, li] { emit legendRequested(li); });
            QAction* home = m.addAction(tx("Riporta la legenda in alto a destra"), this, [this, li] {
                graph_->layers[li].legendAt.reset();
                update();
                emit edited();
            });
            home->setEnabled(L.legendAt.has_value());
            m.addSeparator();
        }
        QMenu* cur = m.addMenu(tx("Cursori"));
        const QRectF in = geo_[li].plot;
        const QPointF px(std::clamp<double>(at.x(), in.left(), in.right()), std::clamp<double>(at.y(), in.top(), in.bottom()));
        const std::pair<CursorSpec::Kind, QString> kinds[] = {{CursorSpec::Maximum, tx("Massimo più vicino")},
                                                              {CursorSpec::Minimum, tx("Minimo più vicino")},
                                                              {CursorSpec::Free, tx("Cursore libero")}};
        for (const auto& k : kinds) {
            const CursorSpec::Kind kind = k.first;
            QAction* a = cur->addAction(k.second, this, [this, li, kind, px] { addCursor(li, kind, px); });
            a->setEnabled(kind == CursorSpec::Free || !L.series.isEmpty());
        }
        cur->addSeparator();
        QAction* delta = cur->addAction(tx("Mostra Δx e Δy fra i cursori liberi"));
        delta->setCheckable(true);
        delta->setChecked(L.cursorDelta);
        connect(delta, &QAction::triggered, this, [this, li](bool on) {
            graph_->layers[li].cursorDelta = on;
            update();
            emit edited();
        });
        cur->addSeparator();
        cur->addAction(tx("Elimina il cursore selezionato"), this, [this] { removeSelectedCursor(); })->setEnabled(cursor_ >= 0);
        cur->addAction(tx("Elimina tutti i cursori"), this, [this, li] {
            selectCursor(-1, -1);
            graph_->layers[li].cursors.clear();
            update();
            emit edited();
        })->setEnabled(!L.cursors.isEmpty());
        QMenu* out = m.addMenu(tx("Punti esclusi"));
        const Pick here = pointAt(li, at);
        QAction* one = out->addAction(here.masked ? tx("Includi di nuovo questo punto") : tx("Escludi questo punto"), this,
                                      [this, here] { emit maskRequested({here}, !here.masked); });
        one->setEnabled(here.row >= 0);
        QAction* mode = out->addAction(tx("Escludi con il mouse"));
        mode->setCheckable(true);
        mode->setChecked(mask_);
        connect(mode, &QAction::triggered, this, &PlotWidget::setMaskMode);
        const QVector<Pick> all = pointsIn(li, {}, true);
        out->addAction(tx("Includi di nuovo tutti"), this, [this, all] { emit maskRequested(all, false); })->setEnabled(!all.isEmpty());
        m.addSeparator();
    }
    m.addAction(tx("Ridimensiona automaticamente"), this, [this, li] { autoscale(li); });
    m.addAction(tx("Ridimensiona tutti gli strati"), this, [this] { autoscale(-1); });
    if (graph_ && li >= 0 && li < graph_->layers.size()) {
        m.addAction(tx("Intervallo degli assi…"), this, [this, li] { AxisRangeDialog(this, li, this).exec(); });
        QAction* same = m.addAction(tx("Stessa scala su X e Y"));
        same->setCheckable(true);
        same->setChecked(graph_->layers[li].equalAspect);
        connect(same, &QAction::triggered, this, [this, li](bool on) {
            LayerSpec& L = graph_->layers[li];
            L.equalAspect = on;
            if (on) L.x.autoRange = L.y.autoRange = true;
            update();
            emit edited();
        });
    }
    if (menuExtra_) {
        m.addSeparator();
        menuExtra_(m, li);
    }
    m.addSeparator();
    // only the graphs of the project have these: an analysis draws its own
    if (isSignalConnected(QMetaMethod::fromSignal(&PlotWidget::addSeriesRequested)))
        m.addAction(tx("Aggiungi serie…"), this, [this, li] { emit addSeriesRequested(std::max(li, 0)); });
    if (isSignalConnected(QMetaMethod::fromSignal(&PlotWidget::propertiesRequested)))
        m.addAction(tx("Proprietà del grafico…"), this, [this, li] { emit propertiesRequested(std::max(li, 0)); });
    m.addAction(tx("Esporta immagine…"), this, [this] { emit exportRequested(); });
    m.addAction(tx("Copia immagine"), this, [this] {
        QApplication::clipboard()->setImage(toImage(pictureSize(), 2.0));
    });
}
