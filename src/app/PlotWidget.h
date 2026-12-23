// Graph renderer and viewer: white page, layers, linear/log axes, legend,
// error bars, fills; zoom with the wheel, pan by dragging, Shift+drag zooms a
// rectangle, double click rescales. Over an axis, only that axis changes. Export to PNG, JPG, SVG and PDF.
#pragma once

#include <QWidget>
#include <functional>
#include <set>

class QMenu;

#include "app/GraphSpec.h"

// Something drawn on a white page: shown, exported and copied the same way.
class Picture {
public:
    virtual ~Picture() = default;
    virtual void render(QPainter& p, const QRectF& target) = 0;
    virtual QSizeF pictureSize() const = 0;  // in 1/96 inch
    virtual QString pictureName() const = 0;
    virtual bool fixedShape() const { return false; }  // only its scale changes

    // size in 1/96 inch; dpi counts for PNG and JPG only
    bool exportTo(const QString& path, QSizeF size, double dpi, QString* err = nullptr);
    QImage toImage(QSizeF size, double scale = 2.0);
};

// Which points of a curve, given in pixels, get a symbol. The automatic choice
// draws them all if they don't crowd, or else one at a time as the curve moves
// far enough on the page; it starts from the first point, seen or not, so that
// the symbols don't jump while the view is dragged.
QVector<int> symbolPoints(const QVector<QPointF>& px, const SeriesSpec& s, double plotWidth);

class PlotWidget : public QWidget, public Picture {
    Q_OBJECT
public:
    struct Data {
        QVector<double> x, y, err;
        QString xLabel, yLabel, name;
        QString xUnit, yUnit;
        std::set<size_t> masked;  // indices of points left out; collect() takes them away
    };
    // A point of a curve, as the cells it comes from.
    struct Pick {
        quint64 sheet = 0, xCol = 0, yCol = 0;
        int row = -1;
        bool masked = false;
    };
    using Provider = std::function<bool(const SeriesSpec&, Data&)>;

    explicit PlotWidget(QWidget* parent = nullptr);

    void setGraph(GraphSpec* g);
    GraphSpec* graph() const { return graph_; }
    void setProvider(Provider p) { provider_ = std::move(p); update(); }
    void setPickMode(bool on);
    bool pickMode() const { return pick_; }
    // Points left out with the mouse: a click on one leaves it out or takes it
    // in again, a rectangle leaves out all those inside (with Shift: takes in).
    void setMaskMode(bool on);
    bool maskMode() const { return mask_; }
    Pick pointAt(int layer, QPointF px) const;  // row -1: none there
    QVector<Pick> pointsIn(int layer, QRectF r, bool masked) const;  // r empty: all
    void setShowFrameHint(const QString& hint) { hint_ = hint; update(); }

    void render(QPainter& p, const QRectF& target) override;
    QSizeF pictureSize() const override;
    QString pictureName() const override { return graph_ ? graph_->name : QString(); }
    void autoscale(int layer = -1);

    // data <-> widget coordinates of the last on-screen render
    bool toData(int layer, QPointF px, double& x, double& y) const;
    int layerAt(QPointF px) const;

    enum Part { None = 0, X = 1, Y = 2, Y2 = 4, All = 7 };
    // What the mouse acts on there: one axis over its numbers, else all of them.
    int partAt(QPointF px, int& layer) const;
    QRectF axisRect(int layer, Part axis) const;
    // Cursors. A maximum or minimum goes to the nearest one of the nearest curve.
    bool addCursor(int layer, CursorSpec::Kind kind, QPointF px);
    void selectCursor(int layer, int index);  // -1: none
    bool removeSelectedCursor();
    int cursorAt(QPointF px, int& layer) const;  // -1: none
    struct CursorGeo {
        bool shown = false;
        QPointF at;
        QRectF label;
        double x = 0, y = 0;  // of the point of the curve it is on
        bool right = false;   // on the right axis
    };
    CursorGeo cursorGeo(int layer, int index) const;
    QRectF legendRect(int layer) const { return layer >= 0 && layer < geo_.size() ? geo_[layer].legend : QRectF(); }

    QRectF circuitRect(int layer) const { return layer >= 0 && layer < geo_.size() ? geo_[layer].circuit : QRectF(); }
    // What a right click there offers; more is added by the window of the graph.
    void fillMenu(QMenu& m, QPoint at);
    void setMenuExtra(std::function<void(QMenu&, int layer)> f) { menuExtra_ = std::move(f); }

    bool shownRange(int layer, int axis, double& lo, double& hi) const;  // axis: 0 X, 1 Y, 2 right Y

signals:
    void pointPicked(int layer, double x, double y);
    void hover(const QString& text);
    void edited();
    void maskRequested(const QVector<PlotWidget::Pick>& points, bool on);
    void maskModeChanged(bool on);
    void propertiesRequested(int layer);
    void exportRequested();
    void addSeriesRequested(int layer);
    void axisRequested(int layer, int axis);  // 0 X, 1 Y, 2 right Y: a double click on it
    void legendRequested(int layer);  // a double click on it
    void circuitRequested(int layer);  // a double click on it
    void resized();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void resizeEvent(QResizeEvent*) override;

public:
    struct Axis {
        double lo = 0, hi = 1;
        double step = 0;  // of the numbers, 0 = automatic
        bool log = false, reversed = false;
        double a = 0, b = 1;  // pixel range
        double toPix(double v) const;
        double fromPix(double p) const;
    };
    struct Geo {
        QRectF page, plot;
        Axis x, y, y2;
        bool hasY2 = false;
        QRectF legend, circuit;
        QVector<CursorGeo> cursors;
    };

private:
    GraphSpec* graph_ = nullptr;
    Provider provider_;
    QVector<Geo> geo_;
    bool pick_ = false, mask_ = false;
    QString hint_;

    // interaction
    enum class Drag { None, Pan, Zoom, Cursor, Legend, Mask } drag_ = Drag::None;
    int dragLayer_ = -1, dragPart_ = All;
    int hoverLayer_ = -1, hoverPart_ = None;  // the axis under the mouse, highlighted
    QPointF dragStart_, dragNow_;
    Geo dragGeo_;
    int cursorLayer_ = -1, cursor_ = -1;  // the selected one
    bool overCursor_ = false;  // or over the legend: something to drag
    QPointF cursorStart_;
    QRectF legendStart_;
    bool circuitDrag_ = false;  // Drag::Legend moves the circuit
    int circuitUnder(QPointF px) const;
    int legendUnder(QPointF px) const;  // the layer whose legend can be dragged from there, -1: none
    std::function<void(QMenu&, int)> menuExtra_;

    // The series that can be drawn, with their data as it is drawn.
    struct Drawn {
        const SeriesSpec* spec;
        int index;
        Data d;
        int firstRow = 0;       // in the sheet, of the first point
        QVector<int> rows;      // of each point, when some are left out
        QVector<double> outX, outY;  // those left out
        QVector<int> outRows;
        int row(int i) const { return rows.isEmpty() ? firstRow + i : rows[i]; }
    };
    QVector<Drawn> collect(const LayerSpec& L) const;
    static bool snapCursor(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c, QPointF px, int only);
    // Puts a free one on the point of a curve nearest to px. It stays on the
    // curve it has, unless px is upon another one.
    static bool slideCursor(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c, QPointF px);
    static bool followCurve(const QVector<Drawn>& ser, const Geo& g, CursorSpec& c);  // same x, the data may have changed
    void renderCursors(QPainter& p, const LayerSpec& L, const QVector<Drawn>& ser, Geo& g);
    bool ownGraph() const;  // of the project, not of an analysis

    void renderLayer(QPainter& p, const QRectF& page, LayerSpec& L, Geo& g, bool screen);
    void applyRange(int layer, const Geo& g, int parts = All);
    void setHover(int layer, int part);
    void showCursor();
};
