// Scripted demo used to check the interface: builds an example project and
// saves screenshots of the main window (singularity --demo-shots <dir>).
#pragma once

#include <QString>

class MainWindow;

namespace demo {
void run(MainWindow& mw, const QString& dir, const QString& dataDir);
// The figures: fonts, sizes, cursors, presets, layouts, notes (--demo-figures <dir>).
void figures(MainWindow& mw, const QString& dir);
// Changes a project, keeps its copy in the folder and dies: used by figures().
[[noreturn]] void crash(MainWindow& mw, const QString& folder);
// The example projects, made, opened again and checked (--make-examples <dir>).
bool examples(MainWindow& mw, const QString& dir);
// The MCP server, through its bridge (--demo-mcp <dir>).
bool mcp(MainWindow& mw, const QString& dir);

// Batteries, electrochemistry on columns and the richer fits (--demo-methods <dir>).
bool methods(MainWindow& mw, const QString& dir);

// What a graph has besides its curves (--demo-graphs <dir>).
bool graphs(MainWindow& mw, const QString& dir);

// Peaks of spectra and diffractograms (--demo-peaks <dir>).
bool peaks(MainWindow& mw, const QString& dir);
// Filters, find and replace, joins and pivot tables (--demo-sheets <dir>).
bool sheets(MainWindow& mw, const QString& dir);
// The report in PDF, from the example projects (--demo-report <dir> <examples>).
bool pdfReport(MainWindow& mw, const QString& dir, const QString& examples);
// Python scripts, with the Python of this computer (--demo-scripts <dir>).
bool scripts(MainWindow& mw, const QString& dir);

}
