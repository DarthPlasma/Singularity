// Graph model: pages with layers (each with X, Y and optional right Y axis)
// holding series bound to worksheet columns or carrying their own data.
#pragma once

#include <QColor>
#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QVector>

struct AxisSpec {
    QString title;          // empty = automatic from the columns
    bool autoRange = true;
    double min = 0, max = 1;
    bool log = false;
    bool reversed = false;
};

enum class SeriesStyle { Line, Scatter, LineSymbol, Columns };
enum class SymbolShape { Circle, Square, Triangle, Diamond, Cross, Plus };

struct SeriesSpec {
    quint64 sheet = 0;  // 0 = inline data below
    quint64 xCol = 0;   // 0 = row index
    quint64 yCol = 0;
    quint64 errCol = 0;
    int firstRow = 0, lastRow = 0;  // rows drawn, from 1; 0 = from the first, to the last
    QVector<double> x, y, err;

    QString name;  // empty = column name
    QString text;  // written above its first point (analyses only, not saved)
    SeriesStyle style = SeriesStyle::Line;
    QColor color = QColor(31, 119, 180);
    double width = 1.5;
    Qt::PenStyle pen = Qt::SolidLine;
    SymbolShape symbol = SymbolShape::Circle;
    double symbolSize = 6;
    bool y2 = false;       // right axis
    bool negateY = false;  // plot -y (Nyquist)
    bool inLegend = true;
    int fillTo = -1;       // fill towards series index (-1 none, -2 zero line)
    QColor fillColor = QColor(44, 160, 44, 64);
};

struct LayerSpec {
    QRectF rect{0, 0, 1, 1};  // fraction of the page
    QString title;
    AxisSpec x, y, y2;
    bool equalAspect = false;
    bool legend = true;
    bool grid = false;
    QVector<SeriesSpec> series;
    bool hasY2() const {
        for (const auto& s : series)
            if (s.y2) return true;
        return false;
    }
};

struct GraphSpec {
    quint64 id = 0;
    QString name;
    QVector<LayerSpec> layers{LayerSpec{}};
};

QColor seriesColor(int index);

QJsonObject toJson(const GraphSpec& g);
GraphSpec graphFromJson(const QJsonObject& o);
