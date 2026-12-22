// Scripted demo used to check the interface: builds an example project and
// saves screenshots of the main window (singularity --demo-shots <dir>).
#pragma once

#include <QString>

class MainWindow;

namespace demo {
void run(MainWindow& mw, const QString& dir, const QString& dataDir);
// The figures: fonts, sizes, cursors, presets, layouts, notes (--demo-figures <dir>).
void figures(MainWindow& mw, const QString& dir);

}
