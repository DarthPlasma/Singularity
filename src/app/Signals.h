// Analisi › Segnale: the frequencies in a signal, and filters that take some
// of them away. Windows with a preview; results in sheets and graphs.
#pragma once

#include <QList>

#include "app/Results.h"
#include "dsp/dsp.h"

namespace analysis {

struct SignalOf {
    quint64 sheet = 0;
    QList<int> y;     // the first one only for a spectrum
    int x = -1;       // the time, or another even X; -1: every step seconds
    double step = 1;
};

struct SpectrumChoices {
    sing::dsp::SpectrumOptions options;
    bool density = false;  // the graph: power per hertz on log axes, not the amplitude
};
Done spectrumOf(MainWindow& mw, const SignalOf& s, const SpectrumChoices& c);
void spectrumAsking(MainWindow& mw);

struct FilterChoices {
    enum Kind { Low, High, Band, Stop, Mains } kind = Low;
    double f1 = 0, f2 = 0;  // Hz, or 1 / the unit of X; Mains: f1 and its multiples
    int order = 4;
    double width = 5;
    int harmonics = 5;  // how many of them, the first counted
    bool graph = true;
};
Done filterSignal(MainWindow& mw, const SignalOf& s, const FilterChoices& c);
void filterAsking(MainWindow& mw);

}  // namespace analysis
