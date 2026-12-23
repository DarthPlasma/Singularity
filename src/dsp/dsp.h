// Signals sampled in time: Fourier transform, spectra and filters that do not
// shift what they leave. Functions throw std::invalid_argument, in Italian.
#pragma once

#include <complex>
#include <vector>

namespace sing::dsp {

void fft(std::vector<std::complex<double>>& a, bool inverse = false);  // any length; the inverse divides by it

// ----------------------------------------------------------------- samples
// Values at equal steps, from points that may be uneven or have gaps.
struct Samples {
    double start = 0, step = 0;
    std::vector<double> y;
    bool resampled = false;  // the points were not at equal steps
    double rate() const { return 1 / step; }
    double at(double x) const;  // between two samples: on the line that joins them
};
// x may go up or down, not both. Points without a number are skipped.
Samples sampled(const std::vector<double>& x, const std::vector<double>& y);

// Where a frequency beyond half the sampling one is seen.
double aliasOf(double f, double rate);

// ---------------------------------------------------------------- spectrum
enum class Window { Rectangular, Hann, Hamming, Blackman, FlatTop };
enum class Detrend { None, Mean, Line };
struct SpectrumOptions {
    Window window = Window::Hann;
    Detrend detrend = Detrend::Mean;
    int segments = 1;  // averaged, half over one another (Welch)
};
struct Spectrum {
    std::vector<double> f;
    std::vector<double> amplitude;  // of the sine there, from zero to its top
    std::vector<double> phase;      // degrees, of a cosine from the start; empty for more segments
    std::vector<double> density;    // y^2 / Hz
};
Spectrum spectrum(const std::vector<double>& y, double rate, const SpectrumOptions& o);

struct Tone {
    double f = 0, amplitude = 0;
};
// The highest maxima, that stand well above what is around; highest first.
std::vector<Tone> tones(const Spectrum& s, int most);

// ----------------------------------------------------------------- filters
struct Section {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};
using Filter = std::vector<Section>;

enum class Pass { Low, High, Band, Stop };
Filter butterworth(Pass kind, int order, double f1, double f2, double rate);  // f2: for Band and Stop
Filter notch(double f, double width, double rate);
Filter mains(double f, double width, int harmonics, double rate);  // f and its multiples, those that can be seen

// Forward and back: no delay, and the attenuation of the filter twice.
// pad: points added at the ends, -1 = as many as the filter remembers.
std::vector<double> filtered(const Filter& f, const std::vector<double>& y, int pad = -1);
double gain(const Filter& f, double at, double rate);  // of the two passes, 0..1

}  // namespace sing::dsp
