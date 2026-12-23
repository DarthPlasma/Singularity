// The colours a number becomes in the maps.
#pragma once

#include <QColor>
#include <QStringList>
#include <QVector>

namespace colormap {

QStringList names();  // translated, in the order of ColorScaleSpec::map
QRgb color(int map, double t, bool reversed = false);  // t from 0 to 1
QVector<QRgb> table(int map, bool reversed, int n = 1024);

}  // namespace colormap
