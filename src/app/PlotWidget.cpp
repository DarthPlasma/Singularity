#include "app/Lang.h"
#include "app/Settings.h"
#include "app/PlotDialogs.h"
#include "app/PlotWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QMenu>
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

namespace {

constexpr double kTickFont = 12.5;
constexpr double kTitleFont = 14.0;

QFont pxFont(double px, bool bold = false) {
    QFont f = QApplication::font();
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    f.setBold(bold);
    return f;
}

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
    int dec = std::max(0, static_cast<int>(std::ceil(-std::log10(step) - 1e-9)));
    QString s = prefs::inGraph(QString::number(v, 'f', std::min(dec, 10)));
    return {s.replace('-', QChar(0x2212)), {}};
}

struct Tick {
    double v;
    bool major;
    Label label;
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
        if (std::count_if(t.begin(), t.end(), [](const Tick& x) { return x.major; }) < 2) {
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

double labelWidth(const QFont& f, const Label& l) {
    QFontMetricsF fm(f);
    double w = fm.horizontalAdvance(l.base);
    if (!l.sup.isEmpty()) {
        QFont s = f;
        s.setPixelSize(std::max(1, static_cast<int>(f.pixelSize() * 0.72)));
        w += QFontMetricsF(s).horizontalAdvance(l.sup) + 1;
    }
    return w;
}

// align: Qt::AlignHCenter|AlignTop below a point, AlignRight|AlignVCenter left of it ...
void drawLabel(QPainter& p, const QFont& f, const Label& l, QPointF at, int align) {
    QFontMetricsF fm(f);
    double w = labelWidth(f, l), h = fm.height();
    double x = at.x(), y = at.y();
    if (align & Qt::AlignHCenter) x -= w / 2;
    else if (align & Qt::AlignRight) x -= w;
    if (align & Qt::AlignVCenter) y -= h / 2;
    else if (align & Qt::AlignBottom) y -= h;
    p.setFont(f);
    p.drawText(QPointF(x, y + fm.ascent()), l.base);
    if (!l.sup.isEmpty()) {
        QFont s = f;
        s.setPixelSize(std::max(1, static_cast<int>(f.pixelSize() * 0.72)));
        p.setFont(s);
        p.drawText(QPointF(x + fm.horizontalAdvance(l.base) + 1, y + fm.ascent() * 0.55), l.sup);
        p.setFont(f);
    }
}

void drawSymbol(QPainter& p, SymbolShape s, QPointF c, double size) {
    double r = size / 2;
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
    if (hi <= lo) {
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
    setMinimumSize(240, 180);
    setFocusPolicy(Qt::ClickFocus);
}

void PlotWidget::setGraph(GraphSpec* g) {
    graph_ = g;
    update();
}

void PlotWidget::setPickMode(bool on) {
    pick_ = on;
    if (on) setHover(-1, None);
    showCursor();
}

void PlotWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    render(p, rect());
    if (hoverPart_ != None) p.fillRect(axisRect(hoverLayer_, static_cast<Part>(hoverPart_)), QColor(31, 119, 180, 28));
    if (drag_ == Drag::Zoom) {
        p.setPen(QPen(QColor(31, 119, 180), 1, Qt::DashLine));
        p.setBrush(QColor(31, 119, 180, 30));
        p.drawRect(QRectF(dragStart_, dragNow_).normalized());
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

void PlotWidget::renderLayer(QPainter& p, const QRectF& page, LayerSpec& L, Geo& g, bool) {
    // ---- data
    struct S {
        const SeriesSpec* spec;
        Data d;
    };
    QVector<S> ser;
    for (const SeriesSpec& s : L.series) {
        S item{&s, {}};
        if (s.sheet == 0) {
            item.d.x = s.x;
            item.d.y = s.y;
            item.d.err = s.err;
            if (item.d.x.isEmpty())
                for (int i = 0; i < item.d.y.size(); ++i) item.d.x.append(i + 1);
        } else if (!provider_ || !provider_(s, item.d)) {
            continue;
        }
        if (s.firstRow > 1 || s.lastRow > 0) {
            for (QVector<double>* v : {&item.d.x, &item.d.y, &item.d.err}) {
                if (s.lastRow > 0 && v->size() > s.lastRow) v->resize(s.lastRow);
                if (s.firstRow > 1) v->remove(0, std::min<qsizetype>(s.firstRow - 1, v->size()));
            }
        }
        if (s.negateY)
            for (double& v : item.d.y) v = -v;
        if (!s.name.isEmpty()) item.d.name = s.name;
        ser.append(item);
    }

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
            if (!forX && s.spec->style == SeriesStyle::Columns && !log) {
                lo = std::min(lo, 0.0);
                hi = std::max(hi, 0.0);
            }
        }
    };
    g.hasY2 = L.hasY2();
    auto setup = [&](Axis& ax, const AxisSpec& spec, bool forX, bool y2, double pixLen) {
        ax.log = spec.log;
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

    QFont tf = pxFont(kTickFont), titleF = pxFont(kTitleFont), headF = pxFont(kTitleFont + 1, true);
    QFontMetricsF tfm(tf), ttm(titleF);

    // first pass with an estimated plot box, to size the margins
    QRectF est = page.adjusted(70, 20, -20, -50);
    setup(g.x, L.x, true, false, est.width());
    setup(g.y, L.y, false, false, est.height());
    if (g.hasY2) setup(g.y2, L.y2, false, true, est.height());

    // axis titles
    QString xTitle = L.x.title, yTitle = L.y.title, y2Title = L.y2.title;
    if (xTitle.isEmpty())
        for (const S& s : ser)
            if (!s.d.xLabel.isEmpty()) { xTitle = s.d.xLabel; break; }
    // first series' label; others only when their unit differs
    auto autoY = [&](bool y2) {
        QStringList labels, units;
        auto unitOf = [](const QString& l) {
            int k = l.lastIndexOf('(');
            return k >= 0 && l.endsWith(')') ? l.mid(k) : QString();
        };
        for (const S& s : ser)
            if (s.spec->y2 == y2 && !s.d.yLabel.isEmpty()) {
                QString l = s.spec->negateY ? "−" + s.d.yLabel : s.d.yLabel;
                QString u = unitOf(l);
                if (labels.contains(l) || (!labels.isEmpty() && units.contains(u))) continue;
                labels << l;
                units << u;
            }
        return labels.join(", ");
    };
    if (yTitle.isEmpty()) yTitle = autoY(false);
    if (y2Title.isEmpty() && g.hasY2) y2Title = autoY(true);

    auto maxLabelW = [&](const Axis& ax, double len) {
        double w = 0;
        for (const Tick& t : makeTicks(ax, len))
            if (t.major) w = std::max(w, labelWidth(tf, t.label));
        return w;
    };
    double left = 10 + maxLabelW(g.y, est.height()) + 8 + (yTitle.isEmpty() ? 0 : ttm.height() + 6);
    double right = g.hasY2 ? 10 + maxLabelW(g.y2, est.height()) + 8 + (y2Title.isEmpty() ? 0 : ttm.height() + 6) : 18;
    double top = L.title.isEmpty() ? 14 : QFontMetricsF(headF).height() + 14;
    double bottom = 8 + tfm.height() + 6 + (xTitle.isEmpty() ? 0 : ttm.height() + 6);
    QRectF plot = page.adjusted(left, top, -right, -bottom);
    if (plot.width() < 20 || plot.height() < 20) plot = page.adjusted(4, 4, -4, -4);

    // final ranges with the real size
    setup(g.x, L.x, true, false, plot.width());
    setup(g.y, L.y, false, false, plot.height());
    if (g.hasY2) setup(g.y2, L.y2, false, true, plot.height());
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

    QVector<Tick> xt = makeTicks(g.x, plot.width()), yt = makeTicks(g.y, plot.height());
    QVector<Tick> y2t = g.hasY2 ? makeTicks(g.y2, plot.height()) : QVector<Tick>{};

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
                if (ser[j].spec == &L.series[std::clamp(s.spec->fillTo, 0, static_cast<int>(L.series.size()) - 1)]) target = j;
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
            for (const QPointF& q : v)
                if (isFiniteValue(q.x()) && isFiniteValue(q.y())) drawSymbol(p, sp.symbol, q, sp.symbolSize);
        }
    }
    p.restore();

    // ---- frame, ticks, labels
    p.setPen(QPen(Qt::black, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(plot);
    p.setPen(QPen(Qt::black, 1));
    for (const Tick& t : xt) {
        double x = g.x.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() - len));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.top() + len));
        if (t.major) drawLabel(p, tf, t.label, QPointF(x, plot.bottom() + 5), Qt::AlignHCenter | Qt::AlignTop);
    }
    for (const Tick& t : yt) {
        double y = g.y.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.left() + len, y));
        if (!g.hasY2) p.drawLine(QPointF(plot.right(), y), QPointF(plot.right() - len, y));
        if (t.major) drawLabel(p, tf, t.label, QPointF(plot.left() - 6, y), Qt::AlignRight | Qt::AlignVCenter);
    }
    for (const Tick& t : y2t) {
        double y = g.y2.toPix(t.v);
        double len = t.major ? 6 : 3;
        p.drawLine(QPointF(plot.right(), y), QPointF(plot.right() - len, y));
        if (t.major) drawLabel(p, tf, t.label, QPointF(plot.right() + 6, y), Qt::AlignLeft | Qt::AlignVCenter);
    }
    p.setFont(titleF);
    if (!xTitle.isEmpty())
        p.drawText(QRectF(plot.left(), plot.bottom() + 8 + tfm.height(), plot.width(), ttm.height() + 4),
                   Qt::AlignHCenter | Qt::AlignTop, xTitle);
    if (!yTitle.isEmpty()) {
        p.save();
        p.translate(page.left() + 6, plot.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-plot.height() / 2, 0, plot.height(), ttm.height() + 2), Qt::AlignCenter, yTitle);
        p.restore();
    }
    if (!y2Title.isEmpty()) {
        p.save();
        p.translate(page.right() - 6, plot.center().y());
        p.rotate(90);
        p.drawText(QRectF(-plot.height() / 2, 0, plot.height(), ttm.height() + 2), Qt::AlignCenter, y2Title);
        p.restore();
    }
    if (!L.title.isEmpty()) {
        p.setFont(headF);
        p.drawText(QRectF(plot.left(), page.top() + 4, plot.width(), top - 6), Qt::AlignHCenter | Qt::AlignVCenter, L.title);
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

    // ---- legend
    if (L.legend) {
        QVector<const S*> items;
        for (const S& s : ser)
            if (s.spec->inLegend && !s.d.name.isEmpty()) items.append(&s);
        if (!items.isEmpty()) {
            QFont lf = pxFont(12);
            QFontMetricsF lm(lf);
            double w = 0;
            for (const S* s : items) w = std::max(w, lm.horizontalAdvance(s->d.name));
            double rowH = lm.height() + 2, sample = 26;
            QRectF box(plot.right() - w - sample - 22, plot.top() + 8, w + sample + 14, rowH * items.size() + 8);
            p.setPen(QPen(QColor(160, 160, 160), 0.8));
            p.setBrush(QColor(255, 255, 255, 225));
            p.drawRect(box);
            p.setFont(lf);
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
                p.drawText(QPointF(box.left() + 6 + sample, cy + lm.ascent() / 2 - 1), items[k]->d.name);
            }
        }
    }
}

// ============================================================== export

QImage PlotWidget::toImage(QSizeF size, double scale) {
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

bool PlotWidget::exportTo(const QString& path, QSizeF size, double dpi, QString* err) {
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
        gen.setTitle(graph_ ? graph_->name : QString());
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
    if (drag_ == Drag::Pan && dragPart_ == All) setCursor(Qt::ClosedHandCursor);
    else if (pick_) setCursor(Qt::CrossCursor);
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

void PlotWidget::mousePressEvent(QMouseEvent* e) {
    QPointF pos = e->position();
    int li = layerAt(pos);
    if (li < 0 || e->button() != Qt::LeftButton) return;
    if (pick_) {
        double x, y;
        if (toData(li, pos, x, y)) emit pointPicked(li, x, y);
        return;
    }
    dragLayer_ = li;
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
        const int part = partAt(pos, at);
        if (!pick_) setHover(at, part);
        return;
    }
    if (pos == dragNow_) return;
    dragNow_ = pos;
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

void PlotWidget::mouseReleaseEvent(QMouseEvent*) {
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
    if (pick_) return;
    int li = -1;
    const int part = partAt(e->position(), li);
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
    int li = layerAt(e->pos());
    QMenu m(this);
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
    m.addSeparator();
    // only the graphs of the project have these: an analysis draws its own
    if (isSignalConnected(QMetaMethod::fromSignal(&PlotWidget::addSeriesRequested)))
        m.addAction(tx("Aggiungi serie…"), this, [this, li] { emit addSeriesRequested(std::max(li, 0)); });
    if (isSignalConnected(QMetaMethod::fromSignal(&PlotWidget::propertiesRequested)))
        m.addAction(tx("Proprietà del grafico…"), this, [this, li] { emit propertiesRequested(std::max(li, 0)); });
    m.addAction(tx("Esporta immagine…"), this, [this] { emit exportRequested(); });
    m.addAction(tx("Copia immagine"), this, [this] {
        QApplication::clipboard()->setImage(toImage(size(), 2.0));
    });
    m.exec(e->globalPos());
}
