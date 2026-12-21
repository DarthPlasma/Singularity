// Segnala: a report for whoever works on the code, written in a "debug"
// folder beside the program: a plain-text description of the program's
// state (.dmp), the project as it is (.sgp) and a picture of the window (.png).
#pragma once

#include <QIcon>
#include <QString>

class QApplication;
class MainWindow;

namespace report {

// Records message boxes shown and Qt warnings, to list the last ones.
void install(QApplication& app);

// Writes the report; returns the base path (no extension) or "" on failure.
// `where` gets the folder it went to.
QString write(MainWindow& mw, QString* where = nullptr);

// The button's icon: an exclamation mark in a red square.
QIcon icon();

}  // namespace report
