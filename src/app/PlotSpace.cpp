// Graphs in space: surfaces, points and lines in a box that turns.
//
// What has a face (surfaces, curtains) is painted in a picture that knows how
// near each of its points is; lines, symbols and texts are drawn over it as in
// the flat graphs, sharp at every size, without the parts that are behind.
#include <QApplication>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <limits>

#include "app/ColorMap.h"
#include "app/PlotParts.h"
#include "app/PlotWidget.h"
#include "core/space.h"

using namespace plotparts;
using sing::P3;

namespace {

QPointF flat(const P3& p) { return {p.x, p.y}; }
bool finite3(const P3& p) { return isFiniteValue(p.x) && isFiniteValue(p.y) && isFiniteValue(p.z); }

QRgb darkened(QRgb c, double k) {
    k = std::clamp(k, 0.0, 1.0);
    return qRgb(static_cast<int>(qRed(c) * k), static_cast<int>(qGreen(c) * k), static_cast<int>(qBlue(c) * k));
}

QColor between(const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t), static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

// Lines without what is hidden: they are walked in short steps, and what is
// seen is drawn as a whole.
class SeenLines {
public:
    SeenLines(QPainter& p, const sing::Camera& cam, const sing::DepthPicture& picture, double slack) : p_(p), cam_(cam), picture_(picture), slack_(slack) {}
    void to(P3 a, P3 b) {  // in the box; the next one goes on if it starts where this ends
        const P3 end = b;
        if (!sing::clipToBox(a, b)) return flush();
        const P3 u = cam_.project(a), v = cam_.project(b);
        if (!run_.isEmpty() && std::hypot(run_.last().x() - u.x, run_.last().y() - u.y) > 0.05) flush();
        const double len = std::hypot(v.x - u.x, v.y - u.y);
        const int n = picture_.drawn() ? std::clamp(static_cast<int>(std::ceil(len / 1.5)), 1, 4000) : 1;
        for (int k = 0; k <= n; ++k) {
            const double t = static_cast<double>(k) / n;
            const P3 q{u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t, u.z + (v.z - u.z) * t};
            if (!picture_.visible(q, slack_)) {
                flush();
                continue;
            }
            if (k == 0 && !run_.isEmpty()) continue;
            // a straight piece needs its two ends only
            if (k > 1 && run_.size() > 1 && straight_) run_.last() = flat(q);
            else run_ << flat(q);
            straight_ = k > 0;
        }
        straight_ = false;
        if (std::fabs(end.x - b.x) + std::fabs(end.y - b.y) + std::fabs(end.z - b.z) > 1e-9) flush();  // it went out
    }
    void flush() {
        if (run_.size() > 1) p_.drawPolyline(run_);
        run_.clear();
        straight_ = false;
    }

private:
    QPainter& p_;
    const sing::Camera& cam_;
    const sing::DepthPicture& picture_;
    double slack_;
    QPolygonF run_;
    bool straight_ = false;
};

// A surface over the grid of its points, in the box.
struct Sheet {
    std::vector<double> x, y, z;  // in the box; z by rows as in the field
    std::vector<double> light;
    size_t nx() const { return x.size(); }
    P3 at(size_t i, size_t j) const { return {x[i], y[j], z[j * nx() + i]}; }
};

Sheet sheetOf(const sing::Field& f, const PlotWidget::Axis& ax, const PlotWidget::Axis& ay, const PlotWidget::Axis& az, const sing::Camera& cam, bool lit) {
    Sheet s;
    for (double v : f.x) s.x.push_back(ax.toPix(v));
    for (double v : f.y) s.y.push_back(ay.toPix(v));
    for (double v : f.z) s.z.push_back(std::isfinite(v) ? az.toPix(v) : NAN);
    s.light.assign(s.z.size(), 1);
    if (!lit) return s;
    const size_t nx = s.x.size(), ny = s.y.size();
    for (size_t j = 0; j < ny; ++j)
        for (size_t i = 0; i < nx; ++i) {
            auto slope = [&](size_t a, size_t b, size_t at0, size_t at1, const std::vector<double>& c, double side) {
                const double d = (c[b] - c[a]) * side, h = (s.z[at1] - s.z[at0]) * cam.size.z;
                return std::isfinite(h) && std::isfinite(d) && d != 0 ? h / d : 0.0;
            };
            const size_t i0 = i ? i - 1 : 0, i1 = std::min(i + 1, nx - 1), j0 = j ? j - 1 : 0, j1 = std::min(j + 1, ny - 1);
            const double gx = slope(i0, i1, j * nx + i0, j * nx + i1, s.x, cam.size.x), gy = slope(j0, j1, j0 * nx + i, j1 * nx + i, s.y, cam.size.y);
            const double n = std::sqrt(gx * gx + gy * gy + 1), side = cam.elevation < 0 ? -1 : 1;
            const P3 t = cam.turned({-gx / n * side, -gy / n * side, side / n});
            // from above, on the left of who looks
            const double dot = (-0.45 * t.x - 0.6 * t.y + 0.66 * t.z);
            s.light[j * nx + i] = 0.58 + 0.42 * std::clamp(dot * 1.12, 0.0, 1.0);
        }
    return s;
}

}  // namespace

void PlotWidget::renderSpace(QPainter& p, const QRectF& page, const LayerSpec& L, Geo& g, bool screen) {
    const SpaceSpec& S = L.space;
    const QVector<Drawn> ser = collect(L);
    g.hasY2 = true;

    // ---- intervals
    auto extent = [&](int axis, bool log, double& lo, double& hi) {
        lo = std::numeric_limits<double>::infinity(), hi = -lo;
        bool exact = false;
        for (const Drawn& s : ser) {
            if (s.d.z.isEmpty()) continue;
            if (s.field && axis < 2) {
                if (s.field->empty()) continue;
                const std::vector<double>& c = axis == 0 ? s.field->x : s.field->y;
                lo = std::min(lo, log && c.front() <= 0 ? *std::upper_bound(c.begin(), c.end() - 1, 0.0) : c.front());
                hi = std::max(hi, c.back());
                exact = true;
                continue;
            }
            const qsizetype n = std::min({s.d.x.size(), s.d.y.size(), s.d.z.size()});
            for (qsizetype i = 0; i < n; ++i) {
                const P3 v{s.d.x[i], s.d.y[i], s.d.z[i]};
                const double q = axis == 0 ? v.x : axis == 1 ? v.y : v.z;
                if (finite3(v) && (!log || q > 0)) lo = std::min(lo, q), hi = std::max(hi, q);
            }
            // side by side they fill the depth as they are
            if (axis < 2 && S.perY) exact = true;
            if (axis == 2 && s.spec->style == SeriesStyle::Columns && !log) lo = std::min(lo, 0.0), hi = std::max(hi, 0.0);
        }
        return exact;
    };
    auto setup = [&](Axis& ax, const AxisSpec& spec, int axis) {
        ax = Axis();
        ax.log = spec.log, ax.step = spec.step, ax.reversed = spec.reversed;
        if (spec.autoRange) {
            const bool exact = extent(axis, spec.log, ax.lo, ax.hi);
            if (!exact || !(ax.hi > ax.lo) || (spec.log && ax.lo <= 0)) autoExtent(ax.lo, ax.hi, spec.log, 300);
        } else {
            ax.lo = spec.min, ax.hi = spec.max;
            if (spec.log && (ax.lo <= 0 || ax.hi <= 0)) autoExtent(ax.lo = 1, ax.hi = 10, true, 300);
            if (ax.hi == ax.lo) ax.hi = ax.lo + 1;
        }
    };
    setup(g.x, L.x, 0);
    setup(g.y, L.y, 1);
    setup(g.y2, L.y2, 2);
    auto unit = [&](double x, double y, double z) { return P3{g.x.toPix(x), g.y.toPix(y), g.y2.toPix(z)}; };

    // ---- colours
    Paint paint;
    const Drawn* coloured = nullptr;
    {
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (const Drawn& s : ser) {
            if (s.d.z.isEmpty()) continue;
            if (!coloured) coloured = &s;
            for (double v : s.d.z)
                if (isFiniteValue(v) && (!L.scale.log || v > 0)) lo = std::min(lo, v), hi = std::max(hi, v);
        }
        paint.log = L.scale.log;
        if (S.colour == SpaceSpec::ByY) lo = std::min(g.y.lo, g.y.hi), hi = std::max(g.y.lo, g.y.hi), paint.log = g.y.log;
        else if (!L.scale.autoRange && L.scale.max > L.scale.min && (!L.scale.log || L.scale.min > 0)) lo = L.scale.min, hi = L.scale.max;
        // as the axis, when nothing else was asked: the two say the same numbers
        else if (S.colour == SpaceSpec::ByZ && L.scale.log == g.y2.log && hi >= lo) lo = std::min(g.y2.lo, g.y2.hi), hi = std::max(g.y2.lo, g.y2.hi);
        if (!(hi >= lo)) lo = paint.log ? 1 : 0, hi = paint.log ? 10 : 1;
        if (hi == lo) paint.log ? (lo /= 2, hi *= 2) : (lo -= lo ? std::fabs(lo) * 0.1 : 1, hi += hi ? std::fabs(hi) * 0.1 : 1);
        g.zLo = lo, g.zHi = hi;
        paint.on = coloured && S.colour != SpaceSpec::Single;
        paint.lo = lo, paint.hi = hi;
        paint.table = colormap::table(L.scale.map, L.scale.reversed);
    }
    // the colour of a point, or the one of its series
    auto colourOf = [&](const Drawn& s, double y, double z) {
        const double v = S.colour == SpaceSpec::ByY ? y : z;
        return paint.on && paint.has(v) ? QColor(paint.of(v)) : theme::page(s.spec->color);
    };

    // ---- texts
    const bool paper = graph_ && graph_->id != 0;
    const double numberPt = paper ? kNumberPt : kScreenNumberPt, titlePt = paper ? kTitlePt : kScreenTitlePt;
    const AxisSpec* specs[3] = {&L.x, &L.y, &L.y2};
    const Axis* axes[3] = {&g.x, &g.y, &g.y2};
    const Face numbers[3] = {Face(L.x.numbers, numberPt), Face(L.y.numbers, numberPt), Face(L.y2.numbers, numberPt)};
    const Face titles[3] = {Face(L.x.titleStyle, titlePt), Face(L.y.titleStyle, titlePt), Face(L.y2.titleStyle, titlePt)};
    TextStyle follow;
    follow.family = L.x.numbers.family;
    const Face headF(follow, paper ? 9 : 11.25, true);
    auto styled = [&L](const QString& label, const QString& u) {
        const QString tail = " (" + u + ")";
        return u.isEmpty() || !label.endsWith(tail) ? label : titleWithUnit(label.chopped(tail.size()), u, L.unitStyle);
    };
    QString words[3];
    for (int k = 0; k < 3; ++k) {
        words[k] = specs[k]->title;
        for (const Drawn& s : ser) {
            if (!words[k].isEmpty()) break;
            if (k == 0) words[k] = styled(s.d.xLabel, s.d.xUnit);
            else if (k == 1) words[k] = (s.spec->negateY && !s.d.yLabel.isEmpty() ? "−" : "") + styled(s.d.yLabel, s.d.yUnit);
            else words[k] = s.d.zLabel.isEmpty() ? s.d.zUnit : styled(s.d.zLabel, s.d.zUnit);
        }
    }

    // ---- where the box goes: the same size whatever side is looked at
    const double usual = kScreenNumberPt * kPt;
    const double top = L.title.isEmpty() ? 10 : headF.height() + 14;
    const bool bar = paint.on && S.colour == SpaceSpec::ByZ && L.scale.bar;
    QString zTitle = L.scale.title;
    if (bar && zTitle.isEmpty() && L.scale.log != L.y2.log) zTitle = words[2];  // else it is the axis: said once
    Axis scale;
    scale.lo = paint.lo, scale.hi = paint.hi, scale.log = paint.log;
    double widest = 0;
    for (const Tick& t : makeTicks(scale, 200))
        if (t.major) widest = std::max(widest, labelWidth(numbers[2], t.label));
    const double barRoom = bar ? 12 + 12 + 6 + widest + (zTitle.isEmpty() ? 0 : titles[2].height() + 6) : 0;
    g.page = page;
    g.plot = page.adjusted(6, top, -6 - barRoom, -6);
    if (g.plot.width() < 40 || g.plot.height() < 40) g.plot = page.adjusted(4, 4, -4, -4);

    auto space = std::make_shared<Geo::Space>();
    sing::Camera& cam = space->camera;
    cam.azimuth = S.azimuth;
    cam.elevation = S.elevation;
    cam.size = {1, S.depth, S.height};
    if (L.equalAspect && !g.x.log && !g.y.log) cam.size.y = std::clamp(std::fabs((g.y.hi - g.y.lo) / (g.x.hi - g.x.lo)), 0.05, 20.0);
    {
        double side = 0, below = 0;
        for (int k = 0; k < 3; ++k) {
            double w = 0;
            for (const Tick& t : makeTicks(*axes[k], 200))
                if (t.major) w = std::max(w, labelWidth(numbers[k], t.label));
            const double title = words[k].isEmpty() ? 0 : titles[k].height() + 4;
            side = std::max(side, 10 + w + title);
            if (k < 2) below = std::max(below, 10 + std::max(numbers[k].height(), 0.6 * w) + title);
        }
        side = std::min(side, g.plot.width() * 0.3), below = std::min(below, g.plot.height() * 0.35);
        const QRectF in = g.plot.adjusted(side, 6, -side, -below);
        const double fit = std::min(in.width() / (2 * cam.halfWidth()), in.height() / (2 * cam.halfHeight()));
        cam.scale = std::max(5.0, fit * S.zoom);
        cam.cx = in.center().x() + S.shift.x() * page.width();
        cam.cy = in.center().y() + S.shift.y() * page.height();
    }
    const double whole = std::sqrt(1 + cam.size.y * cam.size.y + cam.size.z * cam.size.z) * cam.scale;  // the diagonal

    p.save();
    p.setClipRect(QRectF(page.left(), page.top(), page.width() - barRoom, page.height()));
    p.setBrush(Qt::NoBrush);

    // ---- floor and the two walls behind
    const bool under = S.elevation < 0;
    const double floorZ = under ? 1 : 0;
    auto nearer = [&](const P3& a, const P3& b) { return cam.project(a).z > cam.project(b).z; };
    const double backX = nearer({0, 0.5, 0.5}, {1, 0.5, 0.5}) ? 1 : 0, backY = nearer({0.5, 0, 0.5}, {0.5, 1, 0.5}) ? 1 : 0;
    auto edgeLength = [&](const P3& a, const P3& b) {
        const P3 u = cam.project(a), v = cam.project(b);
        return std::hypot(u.x - v.x, u.y - v.y);
    };
    const double lengths[3] = {edgeLength({0, 0, 0}, {1, 0, 0}), edgeLength({0, 0, 0}, {0, 1, 0}), edgeLength({0, 0, 0}, {0, 0, 1})};
    QVector<Tick> ticks[3];
    for (int k = 0; k < 3; ++k) ticks[k] = makeTicks(*axes[k], std::max(90.0, lengths[k] * 1.7) / std::max(0.7, numbers[k].px() / usual));
    auto line = [&](const P3& a, const P3& b) { p.drawLine(flat(cam.project(a)), flat(cam.project(b))); };
    if (S.walls) {
        p.setPen(QPen(theme::page(QColor(222, 222, 222)), 0.8));
        for (const Tick& t : ticks[0])
            if (const double v = g.x.toPix(t.v); t.major) line({v, 0, floorZ}, {v, 1, floorZ}), line({v, backY, 0}, {v, backY, 1});
        for (const Tick& t : ticks[1])
            if (const double v = g.y.toPix(t.v); t.major) line({0, v, floorZ}, {1, v, floorZ}), line({backX, v, 0}, {backX, v, 1});
        for (const Tick& t : ticks[2])
            if (const double v = g.y2.toPix(t.v); t.major) line({backX, 0, v}, {backX, 1, v}), line({0, backY, v}, {1, backY, v});
    }
    p.setPen(QPen(theme::page(QColor(120, 120, 120)), 0.9));
    line({0, 0, floorZ}, {1, 0, floorZ}), line({0, 1, floorZ}, {1, 1, floorZ}), line({0, 0, floorZ}, {0, 1, floorZ}), line({1, 0, floorZ}, {1, 1, floorZ});
    line({backX, 0, 0}, {backX, 0, 1}), line({backX, 1, 0}, {backX, 1, 1}), line({0, backY, 0}, {0, backY, 1}), line({1, backY, 0}, {1, backY, 1});
    line({backX, 0, 1 - floorZ}, {backX, 1, 1 - floorZ}), line({0, backY, 1 - floorZ}, {1, backY, 1 - floorZ});

    // ---- what has a face
    const QRectF seen = QRectF(cam.cx - cam.halfWidth() * cam.scale - 2, cam.cy - cam.halfHeight() * cam.scale - 2, 2 * cam.halfWidth() * cam.scale + 4, 2 * cam.halfHeight() * cam.scale + 4) & page;
    double density = screen ? (drag_ == Drag::Turn ? 1.0 : std::max(2.0, devicePixelRatioF())) : 4;
    if (!seen.isEmpty()) density = std::min(density, std::sqrt(6e6 / (seen.width() * seen.height())));
    const bool faces = std::any_of(ser.begin(), ser.end(), [&](const Drawn& s) { return (s.field && !s.field->empty()) || (S.curtain && hasLine(s.spec->style)); });
    if (faces && !seen.isEmpty()) space->picture = sing::DepthPicture(seen.left(), seen.top(), seen.width(), seen.height(), density);
    sing::DepthPicture& picture = space->picture;
    using V = sing::DepthPicture::Vertex;
    const QRgb blank = theme::page(Qt::white).rgb();

    std::vector<Sheet> sheets;
    QVector<const Drawn*> sheetSeries;
    for (const Drawn& s : ser) {
        if (!s.field || s.field->empty() || seen.isEmpty()) continue;
        sheets.push_back(sheetOf(*s.field, g.x, g.y, g.y2, cam, S.light && S.surface != SpaceSpec::Mesh));
        sheetSeries.append(&s);
        g.fields.append(s.field);
        const Sheet& q = sheets.back();
        const bool smooth = L.scale.smooth || !s.field->regular;
        const QRgb own = theme::page(s.spec->color).rgb();
        auto rgb = [&](double v) { return paint.on ? (paint.has(v) ? paint.of(v) | 0xff000000u : 0u) : own; };
        auto shade = [&](double v, double light) -> uint32_t {
            if (S.surface == SpaceSpec::Mesh) return blank;
            const QRgb c = rgb(v);
            return c ? darkened(c, light) : 0;
        };
        auto flatShade = [&](double v, double) -> uint32_t { return rgb(v); };
        const size_t nx = q.nx(), ny = q.y.size();
        for (int pass = 0; pass < (S.floorMap ? 2 : 1); ++pass) {
            std::vector<V> v(nx * ny);
            for (size_t j = 0; j < ny; ++j)
                for (size_t i = 0; i < nx; ++i) {
                    V& w = v[j * nx + i];
                    w.unit = q.at(i, j);
                    if (pass == 1 && std::isfinite(w.unit.z)) w.unit.z = floorZ;
                    w.at = cam.project(w.unit);
                    w.value = S.colour == SpaceSpec::ByY ? s.field->y[j] : s.field->cell(i, j);
                    w.light = q.light[j * nx + i];
                }
            for (size_t j = 0; j + 1 < ny; ++j)
                for (size_t i = 0; i + 1 < nx; ++i) {
                    V c[4] = {v[j * nx + i], v[j * nx + i + 1], v[(j + 1) * nx + i + 1], v[(j + 1) * nx + i]};
                    int good = 0;
                    double mean = 0;
                    for (const V& w : c)
                        if (finite3(w.at)) ++good, mean += w.value;
                    if (good < 3) continue;
                    if (!smooth)
                        for (V& w : c) w.value = mean / good;
                    auto three = [&](const V& a, const V& b, const V& d) { pass ? picture.triangle(a, b, d, flatShade) : picture.triangle(a, b, d, shade); };
                    if (good == 3) {
                        int k = 0;
                        while (finite3(c[k].at)) ++k;
                        three(c[(k + 1) % 4], c[(k + 2) % 4], c[(k + 3) % 4]);
                    } else {
                        three(c[0], c[1], c[2]);
                        three(c[0], c[2], c[3]);
                    }
                }
        }
    }

    // ---- the curves, in the box
    struct Curve {
        const Drawn* s;
        QVector<P3> at;
        QVector<double> y, z;  // as in the sheet: for the colours
        double nearness = 0;
    };
    QVector<Curve> curves;
    for (const Drawn& s : ser) {
        if (s.field || s.d.z.isEmpty()) continue;
        const qsizetype n = std::min({s.d.x.size(), s.d.y.size(), s.d.z.size()});
        const bool apart = S.perY || !s.spec->zCols.isEmpty();
        Curve c{&s, {}, {}, {}, 0};
        auto end = [&] {
            if (!c.at.isEmpty()) curves.append(c);
            c = Curve{&s, {}, {}, {}, 0};
        };
        for (qsizetype i = 0; i < n; ++i) {
            if (apart && !c.y.isEmpty() && s.d.y[i] != c.y.last() && isFiniteValue(s.d.y[i])) end();
            c.at << unit(s.d.x[i], s.d.y[i], s.d.z[i]);
            if (!isFiniteValue(s.d.x[i]) || !isFiniteValue(s.d.y[i]) || !isFiniteValue(s.d.z[i])) c.at.last().z = NAN;
            c.y << s.d.y[i];
            c.z << s.d.z[i];
        }
        end();
    }
    for (Curve& c : curves) {
        double sum = 0;
        int n = 0;
        for (const P3& q : c.at)
            if (finite3(q)) sum += cam.project(q).z, ++n;
        c.nearness = n ? sum / n : 0;
        if (!S.curtain || !hasLine(c.s->spec->style) || seen.isEmpty()) continue;
        for (qsizetype i = 0; i + 1 < c.at.size(); ++i) {
            if (!finite3(c.at[i]) || !finite3(c.at[i + 1])) continue;
            const QColor tint = between(colourOf(*c.s, c.y[i], c.z[i]), theme::page(Qt::white), 0.72);
            V a, b, d, e;
            a.unit = c.at[i], b.unit = c.at[i + 1];
            d.unit = {b.unit.x, b.unit.y, 0}, e.unit = {a.unit.x, a.unit.y, 0};
            for (V* w : {&a, &b, &d, &e}) w->at = cam.project(w->unit);
            auto shade = [rgb = tint.rgb()](double, double) -> uint32_t { return rgb; };
            picture.triangle(a, b, d, shade);
            picture.triangle(a, d, e, shade);
        }
    }
    std::stable_sort(curves.begin(), curves.end(), [](const Curve& a, const Curve& b) { return a.nearness < b.nearness; });
    if (picture.drawn()) {
        const QImage im(reinterpret_cast<const uchar*>(picture.colours().data()), picture.width(), picture.height(), picture.width() * 4, QImage::Format_ARGB32);
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(seen.left(), seen.top(), picture.width() / picture.density(), picture.height() / picture.density()), im.copy());
        p.restore();
    }
    const double slack = 0.012 * whole;

    // ---- on the surfaces: mesh and lines of the same height
    for (size_t k = 0; k < sheets.size(); ++k) {
        const Sheet& q = sheets[k];
        const Drawn& s = *sheetSeries[static_cast<qsizetype>(k)];
        SeenLines draw(p, cam, picture, slack);
        const size_t nx = q.nx(), ny = q.y.size();
        if (S.surface != SpaceSpec::Filled) {
            const bool alone = S.surface == SpaceSpec::Mesh;
            QColor ink = theme::page(QColor(30, 30, 30));
            ink.setAlpha(150);
            p.setPen(QPen(ink, 0.5));
            auto piece = [&](size_t i0, size_t j0, size_t i1, size_t j1) {
                const P3 a = q.at(i0, j0), b = q.at(i1, j1);
                if (!finite3(a) || !finite3(b)) return draw.flush();
                if (alone) {
                    draw.flush();
                    p.setPen(QPen(colourOf(s, (s.field->y[j0] + s.field->y[j1]) / 2, (s.field->cell(i0, j0) + s.field->cell(i1, j1)) / 2), 0.9, Qt::SolidLine, Qt::RoundCap));
                }
                draw.to(a, b);
            };
            const size_t ex = std::max<size_t>(1, (nx - 1 + static_cast<size_t>(S.meshLines) / 2) / static_cast<size_t>(S.meshLines)), ey = std::max<size_t>(1, (ny - 1 + static_cast<size_t>(S.meshLines) / 2) / static_cast<size_t>(S.meshLines));
            for (size_t j = 0;; j = std::min(j + ey, ny - 1)) {
                for (size_t i = 0; i + 1 < nx; ++i) piece(i, j, i + 1, j);
                draw.flush();
                if (j == ny - 1) break;
            }
            for (size_t i = 0;; i = std::min(i + ex, nx - 1)) {
                for (size_t j = 0; j + 1 < ny; ++j) piece(i, j, i, j + 1);
                draw.flush();
                if (i == nx - 1) break;
            }
        }
        if (L.scale.contours <= 0) continue;
        const double lo = L.scale.autoRange || S.colour != SpaceSpec::ByZ ? std::min(g.y2.lo, g.y2.hi) : paint.lo, hi = L.scale.autoRange || S.colour != SpaceSpec::ByZ ? std::max(g.y2.lo, g.y2.hi) : paint.hi;
        const std::vector<double> levels = g.y2.log && lo > 0 ? sing::roundLevels(std::log10(lo), std::log10(hi), L.scale.contours) : sing::roundLevels(lo, hi, L.scale.contours);
        p.setPen(QPen(theme::page(QColor(25, 25, 25)), 0.9, Qt::SolidLine, Qt::RoundCap));
        for (double level : levels) {
            const double v = g.y2.log && lo > 0 ? std::pow(10.0, level) : level;
            for (const sing::Segment& e : sing::contour(*s.field, v)) {
                P3 a = unit(e.x0, e.y0, v), b = unit(e.x1, e.y1, v);
                draw.to(a, b);
                draw.flush();
                if (!S.floorMap) continue;
                a.z = b.z = floorZ;
                draw.to(a, b);
                draw.flush();
            }
        }
    }

    // ---- lines and symbols, from the farthest
    for (const Curve& c : curves) {
        const SeriesSpec& sp = *c.s->spec;
        if (hasLine(sp.style) && sp.pen != Qt::NoPen) {
            SeenLines draw(p, cam, picture, slack * 0.6);
            QColor now;
            for (qsizetype i = 0; i + 1 < c.at.size(); ++i) {
                const P3 a = c.at[i], b = c.at[i + 1];
                if (!finite3(a) || !finite3(b)) {
                    draw.flush();
                    continue;
                }
                // a long piece takes the colours it goes through
                const P3 u = cam.project(a), v = cam.project(b);
                const bool changing = paint.on && S.colour == SpaceSpec::ByZ;
                const int n = changing ? std::clamp(static_cast<int>(std::hypot(u.x - v.x, u.y - v.y) / 4), 1, 60) : 1;
                for (int k = 0; k < n; ++k) {
                    const double t0 = static_cast<double>(k) / n, t1 = static_cast<double>(k + 1) / n, tm = (t0 + t1) / 2;
                    const QColor ink = colourOf(*c.s, c.y[i] + (c.y[i + 1] - c.y[i]) * tm, g.y2.fromPix(a.z + (b.z - a.z) * tm));
                    if (ink != now) {
                        draw.flush();
                        now = ink;
                        p.setPen(QPen(ink, sp.width, sp.pen, Qt::RoundCap, Qt::RoundJoin));
                    }
                    draw.to({a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0, a.z + (b.z - a.z) * t0}, {a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1, a.z + (b.z - a.z) * t1});
                }
            }
            draw.flush();
        }
        if (sp.style == SeriesStyle::Columns) {  // a stem from zero, or from the floor
            const double zero = g.y2.log || g.y2.lo > 0 || g.y2.hi < 0 ? 0 : std::clamp(g.y2.toPix(0), 0.0, 1.0);
            for (qsizetype i = 0; i < c.at.size(); ++i) {
                if (!finite3(c.at[i])) continue;
                p.setPen(QPen(colourOf(*c.s, c.y[i], c.z[i]), std::max(2.0, sp.width * 1.3), Qt::SolidLine, Qt::FlatCap));
                SeenLines draw(p, cam, picture, slack * 0.6);
                draw.to({c.at[i].x, c.at[i].y, zero}, c.at[i]);
                draw.flush();
            }
        }
        if (!hasSymbol(sp.style)) continue;
        QVector<QPointF> px;
        QVector<P3> where;
        for (const P3& q : c.at) {
            auto inside = [](double t) { return t >= -1e-9 && t <= 1 + 1e-9; };
            const bool in = finite3(q) && inside(q.x) && inside(q.y) && inside(q.z);
            where << (in ? cam.project(q) : P3{NAN, NAN, NAN});
            px << (in && picture.visible(where.last(), slack * 0.6) ? flat(where.last()) : QPointF(NAN, NAN));
        }
        QVector<int> some = symbolPoints(px, sp, g.plot.width());
        std::stable_sort(some.begin(), some.end(), [&](int a, int b) { return where[a].z < where[b].z; });
        for (int i : some) {
            const QColor fill = colourOf(*c.s, c.y[i], c.z[i]);
            p.setPen(QPen(sp.symbol >= SymbolShape::Cross ? fill : fill.darker(130), 0.8));
            p.setBrush(fill);
            drawSymbol(p, sp.symbol, px[i], sp.symbolSize);
        }
        p.setBrush(Qt::NoBrush);
    }

    // ---- the three axes, on the edges at the outside
    const QPointF middle = flat(cam.project({0.5, 0.5, 0.5}));
    QVector<QRectF> written;  // two axes share a corner: one number there
    for (int k = 0; k < 3; ++k) {
        P3 from, to;
        if (k == 2) {
            double best = std::numeric_limits<double>::infinity();
            for (const P3& c : {P3{0, 0, 0}, P3{1, 0, 0}, P3{0, 1, 0}, P3{1, 1, 0}})
                if (const double x = cam.project({c.x, c.y, 0.5}).x; x < best - 0.5) best = x, from = c;
            to = {from.x, from.y, 1};
        } else {
            double best = -std::numeric_limits<double>::infinity();
            for (const P3& c : {P3{0, 0, 0}, k == 0 ? P3{0, 1, 0} : P3{1, 0, 0}})
                if (const double y = cam.project(k == 0 ? P3{0.5, c.y, 0} : P3{c.x, 0.5, 0}).y; y > best + 0.5) best = y, from = c;
            to = from;
            (k == 0 ? to.x : to.y) = 1;
        }
        const QPointF a = flat(cam.project(from)), b = flat(cam.project(to));
        const double len = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (len < 24) continue;  // looked at along itself
        p.setPen(QPen(theme::page(Qt::black), 1.2));
        p.drawLine(a, b);
        const QPointF along = (b - a) / len;
        QPointF n(-along.y(), along.x());
        if (QPointF::dotProduct(n, (a + b) / 2 - middle) < 0) n = -n;
        const Face& f = numbers[k];
        double reach = 0, before = -1e9;
        p.setPen(QPen(theme::page(Qt::black), 1));
        for (const Tick& t : ticks[k]) {
            const double u = axes[k]->toPix(t.v);
            if (!(u >= -1e-6 && u <= 1 + 1e-6)) continue;
            const QPointF at = a + (b - a) * u;
            p.drawLine(at, at + n * (t.major ? 5 : 2.5));
            if (!t.major) continue;
            const double w = labelWidth(f, t.label), h = f.height();
            const double half = std::fabs(n.x()) * w / 2 + std::fabs(n.y()) * h * 0.42;
            // along the edge the numbers must not touch
            const double need = std::min(std::fabs(along.x()) > 1e-6 ? w / std::fabs(along.x()) : 1e9, std::fabs(along.y()) > 1e-6 ? h * 0.85 / std::fabs(along.y()) : 1e9) + 2;
            if (std::fabs(u * len - before) < need) continue;
            const QPointF c = at + n * (8 + half);
            const QRectF room(c.x() - w / 2 - 2, c.y() - h * 0.38, w + 4, h * 0.76);
            if (std::any_of(written.begin(), written.end(), [&](const QRectF& r) { return r.intersects(room); })) continue;
            written << room;
            before = u * len;
            drawLabel(p, f, t.label, c, Qt::AlignHCenter | Qt::AlignVCenter);
            reach = std::max(reach, 8 + 2 * half);
        }
        double out = reach + 3;
        if (!words[k].isEmpty()) {
            const Face& tf = titles[k];
            double angle = std::atan2(along.y(), along.x()) * 57.29577951308232;
            if (angle > 90) angle -= 180;
            else if (angle <= -90) angle += 180;
            if (angle > (k == 2 ? 0 : 65)) angle -= 180;  // read upwards, as in the flat graphs
            p.save();
            p.translate((a + b) / 2 + n * (reach + 5 + tf.height() / 2));
            p.rotate(angle);
            tf.drawCentered(p, 0, -tf.height() / 2, words[k]);
            p.restore();
            out = reach + 7 + tf.height();
        }
        space->axis[k] = QPolygonF{a, b, b + n * out, a + n * out};
    }
    p.restore();
    p.setPen(QPen(theme::page(Qt::black), 1));

    if (bar) {
        const double h = g.plot.height() * 0.72;
        g.bar = drawBar(p, paint, QRectF(page.right() - 6 - barRoom + 12, g.plot.top() + (g.plot.height() - h) / 2, 12, h), numbers[2], titles[2], std::max(0.7, numbers[2].px() / usual), zTitle);
    }
    if (!L.title.isEmpty()) headF.drawCentered(p, g.plot.center().x(), page.top() + 4, L.title);
    g.space = space;
    if (!L.annotations.isEmpty()) renderAnnotations(p, L, g);
    if (L.legend) drawLegend(p, L, ser, g);
}
