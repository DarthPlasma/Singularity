// Graph renderer and viewer: white page, layers, linear/log axes, legend,
// error bars, fills; zoom with the wheel, pan by dragging, Shift+drag zooms a
// rectangle, double click rescales. Over an axis, only that axis changes. Export to PNG, JPG, SVG and PDF.
#pragma once

#include <QWidget>
#include <functional>

#include "app/GraphSpec.h"

class PlotWidget : public QWidget {
    Q_OBJECT
public:
    struct Data {
        QVector<double> x, y, err;
        QString xLabel, yLabel, name;
    };
    using Provider = std::function<bool(const SeriesSpec&, Data&)>;

    explicit PlotWidget(QWidget* parent = nullptr);

    void setGraph(GraphSpec* g);
    GraphSpec* graph() const { return graph_; }
    void setProvider(Provider p) { provider_ = std::move(p); update(); }
    void setPickMode(bool on);
    bool pickMode() const { return pick_; }
    void setShowFrameHint(const QString& hint) { hint_ = hint; update(); }

    void render(QPainter& p, const QRectF& target);
    // size in 1/96 inch; dpi counts for PNG and JPG only
    bool exportTo(const QString& path, QSizeF size, double dpi, QString* err = nullptr);
    QImage toImage(QSizeF size, double scale = 2.0);
    void autoscale(int layer = -1);

    // data <-> widget coordinates of the last on-screen render
    bool toData(int layer, QPointF px, double& x, double& y) const;
    int layerAt(QPointF px) const;

    enum Part { None = 0, X = 1, Y = 2, Y2 = 4, All = 7 };
    // What the mouse acts on there: one axis over its numbers, else all of them.
    int partAt(QPointF px, int& layer) const;
    QRectF axisRect(int layer, Part axis) const;
    bool shownRange(int layer, int axis, double& lo, double& hi) const;  // axis: 0 X, 1 Y, 2 right Y

signals:
    void pointPicked(int layer, double x, double y);
    void hover(const QString& text);
    void edited();
    void propertiesRequested(int layer);
    void exportRequested();
    void addSeriesRequested(int layer);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;

public:
    struct Axis {
        double lo = 0, hi = 1;
        bool log = false, reversed = false;
        double a = 0, b = 1;  // pixel range
        double toPix(double v) const;
        double fromPix(double p) const;
    };
    struct Geo {
        QRectF page, plot;
        Axis x, y, y2;
        bool hasY2 = false;
    };

private:
    GraphSpec* graph_ = nullptr;
    Provider provider_;
    QVector<Geo> geo_;
    bool pick_ = false;
    QString hint_;

    // interaction
    enum class Drag { None, Pan, Zoom } drag_ = Drag::None;
    int dragLayer_ = -1, dragPart_ = All;
    int hoverLayer_ = -1, hoverPart_ = None;  // the axis under the mouse, highlighted
    QPointF dragStart_, dragNow_;
    Geo dragGeo_;

    void renderLayer(QPainter& p, const QRectF& page, LayerSpec& L, Geo& g, bool screen);
    void applyRange(int layer, const Geo& g, int parts = All);
    void setHover(int layer, int part);
    void showCursor();
};
