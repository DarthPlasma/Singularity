// A page with several graphs of the project, each at its size, marked with a
// letter or a number. Lengths in 1/96 inch, as in the graphs.
#pragma once

#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

struct LayoutItem {
    quint64 graph = 0;
    int span = 0;  // columns taken: 1, 2; 0 = as the size of the graph says
    QRectF rect;   // of the free arrangement; empty = still to be placed
    bool clear = false;  // no white under it: what is behind is seen
};

struct LayoutSpec {
    enum Arrangement { SingleColumn, DoubleColumn, Free };
    quint64 id = 0;
    QString name;
    Arrangement arrangement = DoubleColumn;
    int index = 1;  // in layoutIndexNames()
    double indexPt = 12;
    bool indexBold = true;
    double gapMm = 5;  // between a graph and the next
    double gap() const { return gapMm * 96 / 25.4; }
    QVector<LayoutItem> items;
};

QStringList layoutIndexNames();                // for a menu: none, "A, B, C", …
QString layoutIndexText(int style, int item);  // "" for none; after Z comes AA

using GraphSizes = std::function<QSizeF(quint64 graph, int& columns)>;  // columns: 1, 2, 0 = free size
// Where each graph goes. Free ones still to be placed go below the others, as
// in two columns.
QVector<QRectF> arrange(const LayoutSpec& l, const GraphSizes& sizes);
// Free graphs beside each other or one under the other move with it.
void setLayoutGap(LayoutSpec& l, double mm);
double layoutIndexHeight(const LayoutSpec& l);  // the strip above each graph

QJsonObject toJson(const LayoutSpec& l);
LayoutSpec layoutFromJson(const QJsonObject& o);
QJsonObject layoutPreset(const LayoutSpec& l);  // without its graphs
void applyLayoutPreset(LayoutSpec& l, const QJsonObject& preset);
