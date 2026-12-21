// Quick analyses on the selected columns: statistics, fits, signal
// processing, impedance and voltammetry; results go to new sheets and graphs.
#pragma once

class MainWindow;
class QMenuBar;

namespace analysis {
void buildMenus(MainWindow& mw, QMenuBar* bar);
// for scripted runs: an analysis by a short key
void run(MainWindow& mw, const char* action);
}
