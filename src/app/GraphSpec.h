// Graph model: pages with layers (each with X, Y and optional right Y axis)
// holding series bound to worksheet columns or carrying their own data.
#pragma once

#include <optional>
#include <QColor>
#include <QJsonObject>
#include <QRectF>
#include <QSizeF>
#include <QStringList>
#include <QString>
#include <QVector>

// The look of a text. Sizes in points; empty family and size 0: the usual ones.
struct TextStyle {
    QString family;
    double size = 0;
    bool bold = false, italic = false;
    bool operator==(const TextStyle&) const = default;
};
// The usual sizes: of the graphs of the project, made for a column of a paper,
// and of the ones drawn by the analyses, only looked at on the screen.
constexpr double kNumberPt = 7, kTitlePt = 8, kLegendPt = 7;
constexpr double kScreenNumberPt = 9.75, kScreenTitlePt = 10.5;

struct AxisSpec {
    TextStyle numbers, titleStyle;
    QString title;          // empty = automatic from the columns
    bool autoRange = true;
    double min = 0, max = 1;
    double step = 0;  // from one number to the next, 0 = automatic; on a log axis, decades
    bool log = false;
    bool reversed = false;
    // The part left out of the axis, that goes on after two small bars. Its
    // first piece takes breakShare of the length, 0 = in proportion.
    double breakFrom = 0, breakTo = 0, breakShare = 0;
    bool hasBreak() const { return breakTo > breakFrom; }
};

enum class SeriesStyle { Line, Scatter, LineSymbol, Columns, Map };
// saved as numbers: new ones go last
enum class SymbolShape { Circle, Square, Triangle, Diamond, Cross, Plus, OpenCircle, OpenSquare, OpenTriangle, OpenDiamond };

struct SeriesSpec {
    quint64 sheet = 0;  // 0 = inline data below
    quint64 xCol = 0;   // 0 = row index
    quint64 yCol = 0;
    quint64 errCol = 0, errXCol = 0;
    // The number that gives the colour: of a map, or of each symbol.
    quint64 zCol = 0;
    // A map from a table: the numbers are in many columns, each at its own Y
    // (yCol is not used).
    QVector<quint64> zCols;
    QVector<double> zAt;
    int firstRow = 0, lastRow = 0;  // rows drawn, from 1; 0 = from the first, to the last
    QVector<double> x, y, err, errX, z;

    QString name;  // empty = column name
    QString text;  // written above its first point (analyses only, not saved)
    SeriesStyle style = SeriesStyle::Line;
    QColor color = QColor(31, 119, 180);
    double width = 1.5;
    Qt::PenStyle pen = Qt::SolidLine;
    SymbolShape symbol = SymbolShape::Circle;
    double symbolSize = 6;
    int symbolEvery = 1;   // one symbol every so many points, 0 = automatic
    bool y2 = false;       // right axis
    bool negateY = false;  // plot -y (Nyquist)
    bool inLegend = true;
    int fillTo = -1;       // fill towards series index (-1 none, -2 zero line)
    QColor fillColor = QColor(44, 160, 44, 64);
};

// A mark on the graph with its x and y: on the nearest maximum or minimum of
// a curve, or on any point along it.
struct CursorSpec {
    enum Kind { Maximum, Minimum, Free } kind = Free;
    int series = -1;  // its curve; -1: a free one put where there was none, on the left axis
    double x = 0, y = 0;
};

// A text, an arrow, or a text with an arrow that starts from it. Placed on the
// data (left axis), so that it follows them, or fixed: 0..1 of the frame, left
// to right and top to bottom.
struct AnnotationSpec {
    enum Arrow { NoArrow, ToTip, Both, Line } arrow = NoArrow;
    QString text;  // may have more lines, and subscripts as the titles
    bool fixed = false;
    QPointF at, tip;  // centre of the text, or start of the arrow; its end
    TextStyle style;
    QColor color = Qt::black;
    double width = 1;
    bool frame = false;
};

// A part of the graph drawn again, larger, in a box inside the frame.
struct InsetSpec {
    double x0 = 0, x1 = 1, y0 = 0, y1 = 1;  // the part, on the left axis
    QRectF place{1, 0, 0.42, 0.42};  // position as legendAt, size as a part of the plot's
    bool region = true;   // the part is marked on the graph
    bool links = true;    // and joined to the box
    bool numbers = true;  // on its axes
};

// The colours of the maps and of the symbols that have a number of their own.
struct ColorScaleSpec {
    int map = 0;  // colormap::names()
    bool reversed = false, log = false;
    bool autoRange = true;
    double min = 0, max = 1;
    QString title;  // empty: from the column
    bool bar = true;
    bool smooth = true;  // between the points, or a cell for each
    int contours = 0;    // about how many lines, 0 = none
};

// A graph in space: X and Y on the floor, the number (zCol, zCols) for height.
// Its axis is y2: a graph is either flat or in space, never with both. A Map
// is a surface; lines and symbols are where their three numbers say.
struct SpaceSpec {
    bool on = false;
    double azimuth = -35, elevation = 28;  // degrees, see sing::Camera
    double zoom = 1;
    QPointF shift;                      // of the box, as a part of the page
    double depth = 1, height = 0.7;     // of the box: Y and Z, for an X of 1
    enum Colour { ByZ, ByY, Single } colour = ByZ;
    enum Surface { Filled, FilledMesh, Mesh } surface = FilledMesh;
    int meshLines = 25;    // about how many a side
    bool light = true;     // the slopes are lighter or darker
    bool floorMap = false; // the surface as a flat map, on the floor
    bool perY = false;     // a curve of its own for each Y
    bool curtain = false;  // closed down to the floor: what is behind is hidden
    bool walls = true;     // lines on the floor and on the two walls behind
};

// How the automatic titles of the axes write the unit: E (V), E [V], E / V.
enum class UnitStyle { Round, Square, Slash };
QString titleWithUnit(const QString& name, const QString& unit, UnitStyle s);

struct LayerSpec {
    QRectF rect{0, 0, 1, 1};  // fraction of the page
    QString title;
    AxisSpec x, y, y2;
    bool equalAspect = false;
    bool legend = true;
    // Where it was dragged: 0..1 of the room it has in the plot, left to right
    // and top to bottom, so that it stays inside at every size. Unset: top right.
    std::optional<QPointF> legendAt;
    TextStyle legendStyle;  // empty family: the one of the numbers of X
    // An equivalent circuit in a box, "R0-p(R1,CPE1)"; empty: none. Its place is
    // as legendAt, its width a part of the plot's.
    QString circuit;
    QPointF circuitAt{0.03, 0.04};
    double circuitWidth = 0.36;
    bool circuitFrame = true;
    bool grid = false;
    UnitStyle unitStyle = UnitStyle::Round;
    QVector<SeriesSpec> series;
    QVector<CursorSpec> cursors;
    QVector<AnnotationSpec> annotations;
    QVector<InsetSpec> insets;
    ColorScaleSpec scale;
    SpaceSpec space;
    bool cursorDelta = true;  // Δx and Δy between the free cursors
    void removeSeries(int index);  // with its cursors
    bool hasColors() const {  // there is a scale to show
        for (const auto& s : series)
            if (s.zCol || !s.zCols.isEmpty() || !s.z.isEmpty()) return true;
        return false;
    }
    bool hasY2() const {
        if (space.on) return true;  // it is Z
        for (const auto& s : series)
            if (s.y2) return true;
        return false;
    }
};

// Lengths on paper are in 1/96 inch, the unit the graphs are drawn in.
constexpr double kMm = 96 / 25.4;
constexpr double kColumnGap = 5 * kMm;

// The size of a graph: its window's, or a column of an A4 paper.
enum class GraphSize { Custom, SingleColumn, DoubleColumn };
QSizeF presetSize(GraphSize s);  // 85 × 65 mm, 175 × 110 mm; empty for Custom

struct GraphSpec {
    quint64 id = 0;  // 0: of an analysis, not of the project
    QString name;
    QVector<LayerSpec> layers{LayerSpec{}};
    GraphSize sizeMode = GraphSize::Custom;
    QSizeF size;             // empty: never shown yet
    bool keepRatio = false;  // in the window that asks the size
    QSizeF pageSize() const { return size.isEmpty() ? QSizeF(680, 470) : size; }
};

QColor seriesColor(int index);

// The fonts usual in scientific papers that this computer has, by themselves
// or as the free ones of the same measures; and one with those in its place.
QStringList paperFonts();
QStringList fontWithSubstitutes(const QString& family);

QJsonObject toJson(const GraphSpec& g);
GraphSpec graphFromJson(const QJsonObject& o);

// A preset is the look of a graph without its data, titles and intervals:
// size, texts, kind of axes, legend, grid, and the style of each series.
QJsonObject graphPreset(const GraphSpec& g);
void applyGraphPreset(GraphSpec& g, const QJsonObject& preset);
