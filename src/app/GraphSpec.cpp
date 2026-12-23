#include "app/GraphSpec.h"

#include <QFontDatabase>
#include <QJsonArray>

#include <algorithm>
#include <cmath>

QColor seriesColor(int i) {
    static const QColor k[] = {QColor(31, 119, 180), QColor(214, 39, 40),  QColor(44, 160, 44),
                               QColor(255, 127, 14), QColor(148, 103, 189), QColor(140, 86, 75),
                               QColor(227, 119, 194), QColor(127, 127, 127), QColor(188, 189, 34),
                               QColor(23, 190, 207)};
    return k[((i % 10) + 10) % 10];
}

static const QList<QStringList>& fontTable() {
    static const QList<QStringList> k = {{"Arial", "Liberation Sans", "Arimo", "Helvetica"},
                                         {"Helvetica", "Nimbus Sans", "Arial", "Liberation Sans"},
                                         {"Times New Roman", "Times", "Liberation Serif", "Tinos", "Nimbus Roman"},
                                         {"Palatino", "Palatino Linotype", "Book Antiqua", "TeX Gyre Pagella", "P052"},
                                         {"Cambria", "Caladea"},
                                         {"Calibri", "Carlito"},
                                         {"Georgia", "Gelasio"},
                                         {"Verdana", "DejaVu Sans"},
                                         {"Courier New", "Courier", "Liberation Mono", "Cousine"}};
    return k;
}

QStringList fontWithSubstitutes(const QString& family) {
    for (const QStringList& f : fontTable())
        if (f.first() == family) return f;
    return {family};
}

QStringList paperFonts() {
    const QStringList have = QFontDatabase::families();
    QStringList out;
    for (const QStringList& f : fontTable())
        if (std::any_of(f.begin(), f.end(), [&](const QString& n) { return have.contains(n); })) out << f.first();
    return out;
}

namespace {

QJsonObject styleJson(const TextStyle& t) {
    return {{"family", t.family}, {"size", t.size}, {"bold", t.bold}, {"italic", t.italic}};
}

TextStyle styleFrom(const QJsonObject& o) {
    TextStyle t;
    t.family = o["family"].toString();
    t.size = o["size"].toDouble(0);
    if (t.size != 0) t.size = std::clamp(t.size, 3.0, 96.0);
    t.bold = o["bold"].toBool();
    t.italic = o["italic"].toBool();
    return t;
}

QJsonObject axisJson(const AxisSpec& a) {
    QJsonObject o{{"title", a.title}, {"auto", a.autoRange}, {"min", a.min}, {"max", a.max},
                  {"log", a.log},     {"reversed", a.reversed}};
    if (a.step > 0) o["step"] = a.step;
    if (a.hasBreak()) o["break"] = QJsonArray{a.breakFrom, a.breakTo, a.breakShare};
    if (a.numbers != TextStyle{}) o["numbers"] = styleJson(a.numbers);
    if (a.titleStyle != TextStyle{}) o["titleStyle"] = styleJson(a.titleStyle);
    return o;
}

AxisSpec axisFrom(const QJsonObject& o) {
    AxisSpec a;
    a.title = o["title"].toString();
    a.autoRange = o["auto"].toBool(true);
    a.min = o["min"].toDouble(0);
    a.max = o["max"].toDouble(1);
    a.log = o["log"].toBool();
    a.reversed = o["reversed"].toBool();
    a.step = std::max(0.0, o["step"].toDouble(0));
    if (const QJsonArray b = o["break"].toArray(); b.size() == 3 && b[1].toDouble() > b[0].toDouble()) {
        a.breakFrom = b[0].toDouble();
        a.breakTo = b[1].toDouble();
        a.breakShare = std::clamp(b[2].toDouble(), 0.0, 0.95);
    }
    a.numbers = styleFrom(o["numbers"].toObject());
    a.titleStyle = styleFrom(o["titleStyle"].toObject());
    return a;
}

QJsonArray vec(const QVector<double>& v) {
    QJsonArray a;
    for (double x : v) a.append(std::isfinite(x) ? QJsonValue(x) : QJsonValue());
    return a;
}

QVector<double> vecFrom(const QJsonValue& v) {
    QVector<double> o;
    for (const auto& x : v.toArray()) o.append(x.isNull() ? std::nan("") : x.toDouble());
    return o;
}

QJsonObject spaceJson(const SpaceSpec& s) {
    if (!s.on) return {};
    return {{"azimuth", s.azimuth}, {"elevation", s.elevation}, {"zoom", s.zoom}, {"shiftX", s.shift.x()}, {"shiftY", s.shift.y()},
            {"depth", s.depth}, {"height", s.height}, {"colour", s.colour}, {"surface", s.surface}, {"meshLines", s.meshLines},
            {"light", s.light}, {"floorMap", s.floorMap}, {"perY", s.perY}, {"curtain", s.curtain}, {"walls", s.walls}};
}

SpaceSpec spaceFrom(const QJsonObject& o) {
    SpaceSpec s;
    if (o.isEmpty()) return s;
    s.on = true;
    s.azimuth = std::remainder(o["azimuth"].toDouble(s.azimuth), 360);
    s.elevation = std::clamp(o["elevation"].toDouble(s.elevation), -90.0, 90.0);
    s.zoom = std::clamp(o["zoom"].toDouble(1), 0.2, 20.0);
    s.shift = {std::clamp(o["shiftX"].toDouble(), -5.0, 5.0), std::clamp(o["shiftY"].toDouble(), -5.0, 5.0)};
    s.depth = std::clamp(o["depth"].toDouble(s.depth), 0.1, 10.0);
    s.height = std::clamp(o["height"].toDouble(s.height), 0.1, 10.0);
    s.colour = static_cast<SpaceSpec::Colour>(std::clamp(o["colour"].toInt(), 0, 2));
    s.surface = static_cast<SpaceSpec::Surface>(std::clamp(o["surface"].toInt(1), 0, 2));
    s.meshLines = std::clamp(o["meshLines"].toInt(s.meshLines), 2, 200);
    s.light = o["light"].toBool(true);
    s.floorMap = o["floorMap"].toBool();
    s.perY = o["perY"].toBool();
    s.curtain = o["curtain"].toBool();
    s.walls = o["walls"].toBool(true);
    return s;
}

}  // namespace

QJsonObject toJson(const GraphSpec& g) {
    QJsonArray layers;
    for (const LayerSpec& l : g.layers) {
        QJsonArray series;
        for (const SeriesSpec& s : l.series) {
            QJsonObject o{{"sheet", QString::number(s.sheet)},
                          {"x", QString::number(s.xCol)},
                          {"y", QString::number(s.yCol)},
                          {"err", QString::number(s.errCol)},
                          {"from", s.firstRow},
                          {"to", s.lastRow},
                          {"name", s.name},
                          {"style", static_cast<int>(s.style)},
                          {"color", s.color.name(QColor::HexArgb)},
                          {"width", s.width},
                          {"pen", static_cast<int>(s.pen)},
                          {"symbol", static_cast<int>(s.symbol)},
                          {"symbolSize", s.symbolSize},
                          {"symbolEvery", s.symbolEvery},
                          {"y2", s.y2},
                          {"negateY", s.negateY},
                          {"legend", s.inLegend},
                          {"fillTo", s.fillTo},
                          {"fillColor", s.fillColor.name(QColor::HexArgb)}};
            if (s.errXCol) o["errX"] = QString::number(s.errXCol);
            if (s.zCol) o["z"] = QString::number(s.zCol);
            if (!s.zCols.isEmpty()) {
                QJsonArray ids;
                for (quint64 id : s.zCols) ids.append(QString::number(id));
                o["zs"] = ids;
                o["zAt"] = vec(s.zAt);
            }
            if (s.sheet == 0) {
                if (!s.errX.isEmpty()) o["exd"] = vec(s.errX);
                if (!s.z.isEmpty()) o["zd"] = vec(s.z);
                o["xd"] = vec(s.x);
                o["yd"] = vec(s.y);
                o["ed"] = vec(s.err);
            }
            series.append(o);
        }
        QJsonArray cursors;
        for (const CursorSpec& c : l.cursors)
            cursors.append(QJsonObject{{"kind", static_cast<int>(c.kind)}, {"series", c.series}, {"x", c.x}, {"y", c.y}});
        QJsonArray annotations;
        for (const AnnotationSpec& a : l.annotations)
            annotations.append(QJsonObject{{"text", a.text}, {"arrow", a.arrow}, {"fixed", a.fixed}, {"x", a.at.x()}, {"y", a.at.y()}, {"tipX", a.tip.x()}, {"tipY", a.tip.y()},
                                           {"style", styleJson(a.style)}, {"color", a.color.name(QColor::HexArgb)}, {"width", a.width}, {"frame", a.frame}});
        QJsonArray insets;
        for (const InsetSpec& i : l.insets)
            insets.append(QJsonObject{{"part", QJsonArray{i.x0, i.x1, i.y0, i.y1}},
                                      {"place", QJsonArray{i.place.x(), i.place.y(), i.place.width(), i.place.height()}},
                                      {"region", i.region}, {"links", i.links}, {"numbers", i.numbers}});
        const ColorScaleSpec& c = l.scale;
        const QJsonObject scale{{"map", c.map}, {"reversed", c.reversed}, {"log", c.log}, {"auto", c.autoRange}, {"min", c.min}, {"max", c.max},
                                {"title", c.title}, {"bar", c.bar}, {"smooth", c.smooth}, {"contours", c.contours}};
        QJsonArray legendAt;
        if (l.legendAt) legendAt = {l.legendAt->x(), l.legendAt->y()};
        QJsonObject circuit;
        if (!l.circuit.isEmpty())
            circuit = {{"text", l.circuit}, {"x", l.circuitAt.x()}, {"y", l.circuitAt.y()}, {"width", l.circuitWidth}, {"frame", l.circuitFrame}};
        layers.append(QJsonObject{{"legendAt", legendAt},
                                  {"circuit", circuit},
                                  {"annotations", annotations},
                                  {"insets", insets},
                                  {"scale", scale},
                                  {"space", spaceJson(l.space)},
                                  {"legendStyle", styleJson(l.legendStyle)},
                                  {"cursors", cursors},
                                  {"cursorDelta", l.cursorDelta},
                                  {"rect", QJsonArray{l.rect.x(), l.rect.y(), l.rect.width(), l.rect.height()}},
                                  {"title", l.title},
                                  {"x", axisJson(l.x)},
                                  {"y", axisJson(l.y)},
                                  {"y2", axisJson(l.y2)},
                                  {"equal", l.equalAspect},
                                  {"legend", l.legend},
                                  {"grid", l.grid},
                                  {"unitStyle", static_cast<int>(l.unitStyle)},
                                  {"series", series}});
    }
    return {{"id", QString::number(g.id)}, {"name", g.name}, {"layers", layers},
            {"sizeMode", static_cast<int>(g.sizeMode)}, {"width", g.size.width()}, {"height", g.size.height()}, {"keepRatio", g.keepRatio}};
}

GraphSpec graphFromJson(const QJsonObject& o) {
    GraphSpec g;
    g.id = o["id"].toString().toULongLong();
    g.name = o["name"].toString();
    g.sizeMode = static_cast<GraphSize>(std::clamp(o["sizeMode"].toInt(), 0, 2));
    g.size = QSizeF(o["width"].toDouble(), o["height"].toDouble());
    if (!(g.size.width() >= 1 && g.size.height() >= 1)) g.size = QSizeF();
    g.keepRatio = o["keepRatio"].toBool();
    g.layers.clear();
    for (const auto& lv : o["layers"].toArray()) {
        QJsonObject lo = lv.toObject();
        LayerSpec l;
        QJsonArray r = lo["rect"].toArray();
        if (r.size() == 4) l.rect = QRectF(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble());
        l.title = lo["title"].toString();
        l.x = axisFrom(lo["x"].toObject());
        l.y = axisFrom(lo["y"].toObject());
        l.y2 = axisFrom(lo["y2"].toObject());
        l.equalAspect = lo["equal"].toBool();
        l.legend = lo["legend"].toBool(true);
        l.legendStyle = styleFrom(lo["legendStyle"].toObject());
        if (const QJsonArray at = lo["legendAt"].toArray(); at.size() == 2)
            l.legendAt = QPointF(std::clamp(at[0].toDouble(), 0.0, 1.0), std::clamp(at[1].toDouble(), 0.0, 1.0));
        if (const QJsonObject c = lo["circuit"].toObject(); !c.isEmpty()) {
            l.circuit = c["text"].toString();
            l.circuitAt = QPointF(std::clamp(c["x"].toDouble(), 0.0, 1.0), std::clamp(c["y"].toDouble(), 0.0, 1.0));
            l.circuitWidth = std::clamp(c["width"].toDouble(0.36), 0.1, 1.0);
            l.circuitFrame = c["frame"].toBool(true);
        }
        l.grid = lo["grid"].toBool();
        l.unitStyle = static_cast<UnitStyle>(std::clamp(lo["unitStyle"].toInt(), 0, 2));
        for (const auto& sv : lo["series"].toArray()) {
            QJsonObject so = sv.toObject();
            SeriesSpec s;
            s.sheet = so["sheet"].toString().toULongLong();
            s.xCol = so["x"].toString().toULongLong();
            s.yCol = so["y"].toString().toULongLong();
            s.errCol = so["err"].toString().toULongLong();
            s.firstRow = so["from"].toInt();
            s.lastRow = so["to"].toInt();
            s.name = so["name"].toString();
            s.errXCol = so["errX"].toString().toULongLong();
            s.zCol = so["z"].toString().toULongLong();
            for (const auto& id : so["zs"].toArray()) s.zCols.append(id.toString().toULongLong());
            s.zAt = vecFrom(so["zAt"]);
            s.zAt.resize(s.zCols.size());
            s.style = static_cast<SeriesStyle>(std::clamp(so["style"].toInt(), 0, static_cast<int>(SeriesStyle::Map)));
            s.color = QColor(so["color"].toString());
            s.width = so["width"].toDouble(1.5);
            s.pen = static_cast<Qt::PenStyle>(so["pen"].toInt(1));
            s.symbol = static_cast<SymbolShape>(std::clamp(so["symbol"].toInt(), 0, static_cast<int>(SymbolShape::OpenDiamond)));
            s.symbolSize = so["symbolSize"].toDouble(6);
            s.symbolEvery = std::max(0, so["symbolEvery"].toInt(1));
            s.y2 = so["y2"].toBool();
            s.negateY = so["negateY"].toBool();
            s.inLegend = so["legend"].toBool(true);
            s.fillTo = so["fillTo"].toInt(-1);
            s.fillColor = QColor(so["fillColor"].toString());
            if (s.sheet == 0) {
                s.x = vecFrom(so["xd"]);
                s.y = vecFrom(so["yd"]);
                s.err = vecFrom(so["ed"]);
                s.errX = vecFrom(so["exd"]);
                s.z = vecFrom(so["zd"]);
            }
            l.series.append(s);
        }
        l.cursorDelta = lo["cursorDelta"].toBool(true);
        for (const auto& cv : lo["cursors"].toArray()) {
            const QJsonObject co = cv.toObject();
            CursorSpec c;
            c.kind = static_cast<CursorSpec::Kind>(std::clamp(co["kind"].toInt(2), 0, 2));
            c.series = co["series"].toInt(-1);
            c.x = co["x"].toDouble();
            c.y = co["y"].toDouble();
            l.cursors.append(c);
        }
        for (const auto& av : lo["annotations"].toArray()) {
            const QJsonObject ao = av.toObject();
            AnnotationSpec a;
            a.text = ao["text"].toString();
            a.arrow = static_cast<AnnotationSpec::Arrow>(std::clamp(ao["arrow"].toInt(), 0, 3));
            a.fixed = ao["fixed"].toBool();
            a.at = {ao["x"].toDouble(), ao["y"].toDouble()};
            a.tip = {ao["tipX"].toDouble(), ao["tipY"].toDouble()};
            a.style = styleFrom(ao["style"].toObject());
            if (const QColor c(ao["color"].toString()); c.isValid()) a.color = c;
            a.width = std::clamp(ao["width"].toDouble(1), 0.1, 20.0);
            a.frame = ao["frame"].toBool();
            if (!a.text.isEmpty() || a.arrow != AnnotationSpec::NoArrow) l.annotations.append(a);
        }
        for (const auto& iv : lo["insets"].toArray()) {
            const QJsonObject io = iv.toObject();
            const QJsonArray p = io["part"].toArray(), r = io["place"].toArray();
            InsetSpec i;
            if (p.size() != 4 || r.size() != 4) continue;
            i.x0 = p[0].toDouble(), i.x1 = p[1].toDouble(), i.y0 = p[2].toDouble(), i.y1 = p[3].toDouble();
            if (!(i.x1 > i.x0) || !(i.y1 > i.y0)) continue;
            i.place = {std::clamp(r[0].toDouble(), 0.0, 1.0), std::clamp(r[1].toDouble(), 0.0, 1.0), std::clamp(r[2].toDouble(), 0.1, 1.0), std::clamp(r[3].toDouble(), 0.1, 1.0)};
            i.region = io["region"].toBool(true);
            i.links = io["links"].toBool(true);
            i.numbers = io["numbers"].toBool(true);
            l.insets.append(i);
        }
        if (const QJsonObject c = lo["scale"].toObject(); !c.isEmpty()) {
            l.scale.map = std::max(0, c["map"].toInt());
            l.scale.reversed = c["reversed"].toBool();
            l.scale.log = c["log"].toBool();
            l.scale.autoRange = c["auto"].toBool(true);
            l.scale.min = c["min"].toDouble(0);
            l.scale.max = c["max"].toDouble(1);
            l.scale.title = c["title"].toString();
            l.scale.bar = c["bar"].toBool(true);
            l.scale.smooth = c["smooth"].toBool(true);
            l.scale.contours = std::clamp(c["contours"].toInt(), 0, 100);
        }
        l.space = spaceFrom(lo["space"].toObject());
        g.layers.append(l);
    }
    if (g.layers.isEmpty()) g.layers.append(LayerSpec{});
    return g;
}

QString titleWithUnit(const QString& name, const QString& unit, UnitStyle s) {
    if (unit.isEmpty()) return name;
    if (s == UnitStyle::Square) return name + " [" + unit + "]";
    // a unit that is itself a ratio keeps its brackets: j / (mA/cm²)
    if (s == UnitStyle::Slash) return name + " / " + (unit.contains('/') ? "(" + unit + ")" : unit);
    return name + " (" + unit + ")";
}

QSizeF presetSize(GraphSize s) {
    if (s == GraphSize::SingleColumn) return QSizeF(85, 65) * kMm;
    if (s == GraphSize::DoubleColumn) return QSizeF(175, 110) * kMm;
    return {};
}

void LayerSpec::removeSeries(int i) {
    if (i < 0 || i >= series.size()) return;
    series.removeAt(i);
    cursors.removeIf([i](const CursorSpec& c) { return c.series == i; });
    for (CursorSpec& c : cursors)
        if (c.series > i) --c.series;
}

QJsonObject graphPreset(const GraphSpec& g) {
    static const char* const look[] = {"style", "color", "width", "pen", "symbol", "symbolSize", "symbolEvery", "legend", "fillColor"};
    QJsonObject all = toJson(g);
    QJsonArray layers;
    for (const auto& lv : all["layers"].toArray()) {
        const QJsonObject from = lv.toObject();
        QJsonObject to;
        for (const char* k : {"equal", "legend", "legendStyle", "grid", "unitStyle", "space"}) to[k] = from[k];
        for (const char* k : {"x", "y", "y2"}) {
            QJsonObject a = from[k].toObject();
            for (const char* data : {"title", "auto", "min", "max", "step", "break"}) a.remove(data);
            to[k] = a;
        }
        QJsonObject scale = from["scale"].toObject();
        for (const char* data : {"title", "auto", "min", "max", "log"}) scale.remove(data);
        to["scale"] = scale;
        QJsonArray series;
        for (const auto& sv : from["series"].toArray()) {
            const QJsonObject s = sv.toObject();
            QJsonObject t;
            for (const char* k : look) t[k] = s[k];
            series.append(t);
        }
        to["series"] = series;
        layers.append(to);
    }
    return {{"layers", layers}, {"sizeMode", all["sizeMode"]}, {"width", all["width"]}, {"height", all["height"]}, {"keepRatio", all["keepRatio"]}};
}

void applyGraphPreset(GraphSpec& g, const QJsonObject& preset) {
    // read as a graph, so that what is wrong or missing becomes the usual value
    const GraphSpec p = graphFromJson(preset);
    if (preset["layers"].toArray().isEmpty()) return;
    g.sizeMode = p.sizeMode;
    if (p.sizeMode != GraphSize::Custom) g.size = presetSize(p.sizeMode);
    else if (!p.size.isEmpty()) g.size = p.size;
    g.keepRatio = p.keepRatio;
    for (int i = 0; i < g.layers.size(); ++i) {
        LayerSpec& L = g.layers[i];
        const LayerSpec& P = p.layers[std::min<int>(i, p.layers.size() - 1)];
        auto axis = [](AxisSpec& a, const AxisSpec& b) {
            a.numbers = b.numbers;
            a.titleStyle = b.titleStyle;
            a.reversed = b.reversed;
            if (a.log != b.log) a.autoRange = true, a.step = 0;  // an interval of the other kind may not fit
            a.log = b.log;
        };
        axis(L.x, P.x);
        axis(L.y, P.y);
        axis(L.y2, P.y2);
        L.equalAspect = P.equalAspect;
        L.legend = P.legend;
        L.legendStyle = P.legendStyle;
        L.grid = P.grid;
        L.unitStyle = P.unitStyle;
        if (L.space.on && P.space.on) {  // not what kind of graph it is
            const SpaceSpec was = L.space;
            L.space = P.space;
            L.space.perY = was.perY;
        }
        if (L.hasColors()) {  // the look, not what belongs to the numbers
            L.scale.map = P.scale.map;
            L.scale.reversed = P.scale.reversed;
            L.scale.bar = P.scale.bar;
            L.scale.smooth = P.scale.smooth;
            L.scale.contours = P.scale.contours;
        }
        for (int k = 0; k < L.series.size() && !P.series.isEmpty(); ++k) {
            SeriesSpec& s = L.series[k];
            const SeriesSpec& q = P.series[std::min<int>(k, P.series.size() - 1)];
            const bool own = k < P.series.size();  // more curves than the preset: like its last one, in other colours
            if (s.style != SeriesStyle::Map && q.style != SeriesStyle::Map) s.style = q.style;
            s.width = q.width;
            s.pen = q.pen;
            s.symbol = own ? q.symbol : static_cast<SymbolShape>(k % 6);
            s.symbolSize = q.symbolSize;
            s.symbolEvery = q.symbolEvery;
            s.color = own && q.color.isValid() ? q.color : seriesColor(k);
            s.inLegend = q.inLegend;
            if (own && q.fillColor.isValid()) s.fillColor = q.fillColor;
        }
    }
}
