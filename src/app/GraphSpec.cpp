#include "app/GraphSpec.h"

#include <QJsonArray>

#include <cmath>

QColor seriesColor(int i) {
    static const QColor k[] = {QColor(31, 119, 180), QColor(214, 39, 40),  QColor(44, 160, 44),
                               QColor(255, 127, 14), QColor(148, 103, 189), QColor(140, 86, 75),
                               QColor(227, 119, 194), QColor(127, 127, 127), QColor(188, 189, 34),
                               QColor(23, 190, 207)};
    return k[((i % 10) + 10) % 10];
}

namespace {

QJsonObject axisJson(const AxisSpec& a) {
    return {{"title", a.title}, {"auto", a.autoRange}, {"min", a.min}, {"max", a.max},
            {"log", a.log},     {"reversed", a.reversed}};
}

AxisSpec axisFrom(const QJsonObject& o) {
    AxisSpec a;
    a.title = o["title"].toString();
    a.autoRange = o["auto"].toBool(true);
    a.min = o["min"].toDouble(0);
    a.max = o["max"].toDouble(1);
    a.log = o["log"].toBool();
    a.reversed = o["reversed"].toBool();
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
        layers.append(QJsonObject{{"rect", QJsonArray{l.rect.x(), l.rect.y(), l.rect.width(), l.rect.height()}},
                                  {"title", l.title},
                                  {"x", axisJson(l.x)},
                                  {"y", axisJson(l.y)},
                                  {"y2", axisJson(l.y2)},
                                  {"equal", l.equalAspect},
                                  {"legend", l.legend},
                                  {"grid", l.grid},
                                  {"series", series}});
    }
    return {{"id", QString::number(g.id)}, {"name", g.name}, {"layers", layers}};
}

GraphSpec graphFromJson(const QJsonObject& o) {
    GraphSpec g;
    g.id = o["id"].toString().toULongLong();
    g.name = o["name"].toString();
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
        l.grid = lo["grid"].toBool();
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
            s.symbol = static_cast<SymbolShape>(so["symbol"].toInt());
            s.symbolSize = so["symbolSize"].toDouble(6);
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
        g.layers.append(l);
    }
    if (g.layers.isEmpty()) g.layers.append(LayerSpec{});
    return g;
}
