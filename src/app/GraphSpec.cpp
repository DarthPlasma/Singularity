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
            if (s.sheet == 0) {
                o["xd"] = vec(s.x);
                o["yd"] = vec(s.y);
                o["ed"] = vec(s.err);
            }
            series.append(o);
        }
        QJsonArray cursors;
        for (const CursorSpec& c : l.cursors)
            cursors.append(QJsonObject{{"kind", static_cast<int>(c.kind)}, {"series", c.series}, {"x", c.x}, {"y", c.y}});
        QJsonArray legendAt;
        if (l.legendAt) legendAt = {l.legendAt->x(), l.legendAt->y()};
        QJsonObject circuit;
        if (!l.circuit.isEmpty())
            circuit = {{"text", l.circuit}, {"x", l.circuitAt.x()}, {"y", l.circuitAt.y()}, {"width", l.circuitWidth}, {"frame", l.circuitFrame}};
        layers.append(QJsonObject{{"legendAt", legendAt},
                                  {"circuit", circuit},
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
            s.style = static_cast<SeriesStyle>(so["style"].toInt());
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
        for (const char* k : {"equal", "legend", "legendStyle", "grid", "unitStyle"}) to[k] = from[k];
        for (const char* k : {"x", "y", "y2"}) {
            QJsonObject a = from[k].toObject();
            for (const char* data : {"title", "auto", "min", "max", "step"}) a.remove(data);
            to[k] = a;
        }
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
        for (int k = 0; k < L.series.size() && !P.series.isEmpty(); ++k) {
            SeriesSpec& s = L.series[k];
            const SeriesSpec& q = P.series[std::min<int>(k, P.series.size() - 1)];
            const bool own = k < P.series.size();  // more curves than the preset: like its last one, in other colours
            s.style = q.style;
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
