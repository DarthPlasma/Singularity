#include "dsp/dsp.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

#include "core/i18n.h"

namespace sing::dsp {
namespace {
constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<double>;

[[noreturn]] void refuse(const std::string& why) { throw std::invalid_argument(why); }

void powerOfTwo(std::vector<Complex>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    std::vector<Complex> w(n / 2);
    for (size_t k = 0; k < w.size(); ++k) w[k] = std::polar(1.0, (inverse ? 2 : -2) * kPi * static_cast<double>(k) / static_cast<double>(n));
    for (size_t len = 2; len <= n; len <<= 1)
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const Complex v = a[i + k + len / 2] * w[k * (n / len)], u = a[i + k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
}

// periodic, as for a piece of something that goes on
std::vector<double> windowOf(Window w, size_t n) {
    std::vector<double> c;
    switch (w) {
        case Window::Rectangular: c = {1}; break;
        case Window::Hann: c = {0.5, 0.5}; break;
        case Window::Hamming: c = {0.54, 0.46}; break;
        case Window::Blackman: c = {0.42, 0.5, 0.08}; break;
        case Window::FlatTop: c = {0.21557895, 0.41663158, 0.277263158, 0.083578947, 0.006947368}; break;
    }
    std::vector<double> o(n, 0.0);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 0; k < c.size(); ++k) o[i] += (k % 2 ? -1 : 1) * c[k] * std::cos(2 * kPi * static_cast<double>(k * i) / static_cast<double>(n));
    return o;
}

void detrend(std::vector<double>& y, Detrend how) {
    if (how == Detrend::None) return;
    const double n = static_cast<double>(y.size()), mean = std::accumulate(y.begin(), y.end(), 0.0) / n, mid = (n - 1) / 2;
    double slope = 0;
    if (how == Detrend::Line && y.size() > 1) {
        for (size_t i = 0; i < y.size(); ++i) slope += (static_cast<double>(i) - mid) * (y[i] - mean);
        slope /= n * (n * n - 1) / 12;
    }
    for (size_t i = 0; i < y.size(); ++i) y[i] -= mean + slope * (static_cast<double>(i) - mid);
}

Complex responseOf(const Section& s, double w) {
    const Complex z = std::polar(1.0, -w);
    return (s.b0 + z * (s.b1 + z * s.b2)) / (1.0 + z * (s.a1 + z * s.a2));
}

void checkFrequency(double f, double rate) {
    if (!(f > 0)) refuse(loc("La frequenza deve essere maggiore di zero."));
    if (!(f < rate / 2)) refuse(loc("La frequenza deve stare sotto la metà di quella di campionamento."));
    if (f < rate * 1e-5) refuse(loc("La frequenza è troppo bassa per questo campionamento."));
}

std::vector<double> onePass(const Filter& f, const std::vector<double>& y) {
    std::vector<double> o = y;
    double first = y.empty() ? 0 : y[0];
    for (const Section& s : f) {
        // as if the first value had been there forever
        const double level = first * (s.b0 + s.b1 + s.b2) / (1 + s.a1 + s.a2);
        double z1 = level - s.b0 * first, z2 = s.b2 * first - s.a2 * level;
        for (double& v : o) {
            const double x = v;
            v = s.b0 * x + z1;
            z1 = s.b1 * x - s.a1 * v + z2;
            z2 = s.b2 * x - s.a2 * v;
        }
        first = level;
    }
    return o;
}
}  // namespace

void fft(std::vector<Complex>& a, bool inverse) {
    const size_t n = a.size();
    if (n < 2) return;
    if ((n & (n - 1)) == 0) {
        powerOfTwo(a, inverse);
    } else {
        // Bluestein: a convolution, long a power of two
        size_t m = 1;
        while (m < 2 * n) m <<= 1;
        std::vector<Complex> w(n), p(m), q(m);
        for (size_t i = 0; i < n; ++i) {
            const auto square = static_cast<unsigned long long>(i) * i % (2 * n);
            w[i] = std::polar(1.0, (inverse ? 1 : -1) * kPi * static_cast<double>(square) / static_cast<double>(n));
            p[i] = a[i] * w[i];
            q[i] = std::conj(w[i]);
            if (i) q[m - i] = q[i];
        }
        powerOfTwo(p, false);
        powerOfTwo(q, false);
        for (size_t i = 0; i < m; ++i) p[i] *= q[i];
        powerOfTwo(p, true);
        for (size_t i = 0; i < n; ++i) a[i] = p[i] * w[i] / static_cast<double>(m);
    }
    if (inverse)
        for (Complex& v : a) v /= static_cast<double>(n);
}

// ------------------------------------------------------------------ samples

double Samples::at(double x) const {
    const double p = std::clamp((x - start) / step, 0.0, static_cast<double>(y.size() - 1));
    const size_t k = std::min(static_cast<size_t>(p), y.size() - 2);
    const double t = p - static_cast<double>(k);
    return y[k] + t * (y[k + 1] - y[k]);
}

Samples sampled(const std::vector<double>& x0, const std::vector<double>& y0) {
    std::vector<double> x, y;
    for (size_t i = 0; i < std::min(x0.size(), y0.size()); ++i)
        if (std::isfinite(x0[i]) && std::isfinite(y0[i])) x.push_back(x0[i]), y.push_back(y0[i]);
    if (x.size() < 8) refuse(loc("Servono almeno 8 punti."));
    if (x.back() < x.front()) std::reverse(x.begin(), x.end()), std::reverse(y.begin(), y.end());
    std::vector<double> steps;
    for (size_t i = 1; i < x.size(); ++i) {
        if (x[i] < x[i - 1]) refuse(loc("I valori di X vanno avanti e indietro: scegli la colonna del tempo."));
        if (x[i] > x[i - 1]) steps.push_back(x[i] - x[i - 1]);
    }
    if (steps.size() < 7) refuse(loc("I valori di X sono quasi tutti uguali: scegli la colonna del tempo."));
    Samples s;
    s.start = x.front();
    s.step = (x.back() - x.front()) / static_cast<double>(x.size() - 1);
    double off = 0;
    for (size_t i = 0; i < x.size(); ++i) off = std::max(off, std::fabs(x[i] - s.start - s.step * static_cast<double>(i)));
    if (off <= 0.05 * s.step) {
        s.y = std::move(y);
        return s;
    }
    s.resampled = true;
    std::nth_element(steps.begin(), steps.begin() + static_cast<long>(steps.size() / 2), steps.end());
    const double span = x.back() - x.front(), pieces = std::round(span / steps[steps.size() / 2]);
    if (!(pieces < 10.0 * static_cast<double>(x.size()))) refuse(loc("I punti sono troppo irregolari: ci sono pause lunghe rispetto al passo. Usa solo una parte delle righe."));
    s.step = span / std::max(7.0, pieces);
    const size_t n = static_cast<size_t>(std::max(7.0, pieces)) + 1;
    size_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        const double at = std::min(s.start + s.step * static_cast<double>(i), x.back());
        while (k + 2 < x.size() && x[k + 1] < at) ++k;
        const double h = x[k + 1] - x[k];
        s.y.push_back(h > 0 ? y[k] + (at - x[k]) / h * (y[k + 1] - y[k]) : y[k + 1]);
    }
    return s;
}

double aliasOf(double f, double rate) { return std::fabs(f - rate * std::round(f / rate)); }

// ----------------------------------------------------------------- spectrum

Spectrum spectrum(const std::vector<double>& y, double rate, const SpectrumOptions& o) {
    const int pieces = std::max(1, o.segments);
    const size_t n = pieces == 1 ? y.size() : 2 * y.size() / (static_cast<size_t>(pieces) + 1);
    if (n < 8) refuse(pieces == 1 ? loc("Servono almeno 8 punti.") : loc("I tratti sono troppi per questi punti."));
    const auto w = windowOf(o.window, n);
    double sum = 0, squares = 0;
    for (double v : w) sum += v, squares += v * v;
    Spectrum s;
    const size_t half = n / 2 + 1;
    std::vector<double> power(half, 0.0);
    int done = 0;
    for (size_t from = 0; from + n <= y.size(); from += n - n / 2) {
        std::vector<double> part(y.begin() + static_cast<long>(from), y.begin() + static_cast<long>(from + n));
        detrend(part, o.detrend);
        std::vector<Complex> a(n);
        for (size_t i = 0; i < n; ++i) a[i] = part[i] * w[i];
        fft(a);
        for (size_t k = 0; k < half; ++k) power[k] += std::norm(a[k]);
        if (pieces == 1)
            for (size_t k = 0; k < half; ++k) s.phase.push_back(std::arg(a[k]) * 180 / kPi);
        ++done;
        if (pieces == 1) break;
    }
    for (size_t k = 0; k < half; ++k) {
        const double p = power[k] / done;
        const bool alone = k == 0 || 2 * k == n;  // no twin at the negative frequency
        s.f.push_back(static_cast<double>(k) * rate / static_cast<double>(n));
        s.amplitude.push_back((alone ? 1 : 2) * std::sqrt(p) / sum);
        s.density.push_back((alone ? 1 : 2) * p / (rate * squares));
    }
    return s;
}

std::vector<Tone> tones(const Spectrum& s, int most) {
    std::vector<Tone> o;
    const size_t n = s.f.size();
    if (n < 5) return o;
    const auto& a = s.amplitude;
    for (size_t k = 2; k + 1 < n; ++k) {
        if (!(a[k] > a[k - 1] && a[k] >= a[k + 1])) continue;
        // against the usual level near it
        std::vector<double> around(a.begin() + static_cast<long>(std::max<size_t>(1, k > 25 ? k - 25 : 1)), a.begin() + static_cast<long>(std::min(n, k + 26)));
        std::nth_element(around.begin(), around.begin() + static_cast<long>(around.size() / 2), around.end());
        if (a[k] < 5 * around[around.size() / 2]) continue;
        // the top of the parabola through the three
        const double l = std::log(std::max(a[k - 1], 1e-300)), c = std::log(a[k]), r = std::log(std::max(a[k + 1], 1e-300)), bend = l - 2 * c + r;
        const double shift = bend < 0 ? std::clamp(0.5 * (l - r) / bend, -0.5, 0.5) : 0;
        o.push_back({s.f[k] + shift * (s.f[1] - s.f[0]), std::exp(c - 0.25 * (l - r) * shift)});
    }
    std::sort(o.begin(), o.end(), [](const Tone& x, const Tone& y) { return x.amplitude > y.amplitude; });
    if (static_cast<int>(o.size()) > most) o.resize(static_cast<size_t>(most));
    return o;
}

// ------------------------------------------------------------------ filters

Filter butterworth(Pass kind, int order, double f1, double f2, double rate) {
    if (order < 1 || order > 10) refuse(loc("L'ordine va da 1 a 10."));
    checkFrequency(f1, rate);
    const bool two = kind == Pass::Band || kind == Pass::Stop;
    if (two) {
        checkFrequency(f2, rate);
        if (!(f2 > f1)) refuse(loc("La seconda frequenza deve essere maggiore della prima."));
        if (f2 - f1 < rate * 1e-5) refuse(loc("La banda è troppo stretta per questo campionamento."));
    }
    const double w1 = std::tan(kPi * f1 / rate), w2 = two ? std::tan(kPi * f2 / rate) : 0, band = w2 - w1, centre = std::sqrt(w1 * w2);
    std::vector<Complex> poles;  // of the digital filter
    auto digital = [&](Complex p) { poles.push_back((1.0 + p) / (1.0 - p)); };
    for (int k = 0; k < order; ++k) {
        Complex p = std::polar(1.0, kPi * (2 * k + order + 1) / (2.0 * order));
        if (2 * k + 1 == order) p = -1;  // exactly
        if (kind == Pass::Low) digital(p * w1);
        else if (kind == Pass::High) digital(w1 / p);
        else {
            const Complex h = kind == Pass::Band ? p * band / 2.0 : band / 2.0 / p, r = std::sqrt(h * h - centre * centre);
            digital(h + r);
            digital(h - r);
        }
    }
    const double middle = 2 * std::atan(centre), where = kind == Pass::High ? kPi : kind == Pass::Band ? middle : 0;
    Filter out;
    auto add = [&](double a1, double a2, bool single) {
        Section s;
        s.a1 = a1, s.a2 = a2;
        const double side = kind == Pass::High ? -1 : 1;
        if (kind == Pass::Band) s.b1 = 0, s.b2 = -1;
        else if (kind == Pass::Stop) s.b1 = -2 * std::cos(middle), s.b2 = 1;
        else if (single) s.b1 = side;
        else s.b1 = 2 * side, s.b2 = 1;
        const double g = std::abs(responseOf(s, where));
        s.b0 /= g, s.b1 /= g, s.b2 /= g;
        out.push_back(s);
    };
    std::vector<double> real;
    for (const Complex& p : poles) {
        if (std::fabs(p.imag()) < 1e-14) real.push_back(p.real());
        else if (p.imag() > 0) add(-2 * p.real(), std::norm(p), false);
    }
    std::sort(real.begin(), real.end());
    for (size_t i = 0; i + 1 < real.size(); i += 2) add(-real[i] - real[i + 1], real[i] * real[i + 1], false);
    if (real.size() % 2) add(-real.back(), 0, true);
    return out;
}

Filter notch(double f, double width, double rate) {
    checkFrequency(f, rate);
    if (!(width > 0 && width < 2 * f)) refuse(loc("La larghezza del taglio deve essere maggiore di zero e minore del doppio della frequenza."));
    if (width < rate * 1e-5) refuse(loc("Il taglio è troppo stretto per questo campionamento."));
    const double w = 2 * kPi * f / rate, g = 1 / (1 + std::tan(kPi * std::min(width / rate, 0.49)));
    return {{g, -2 * g * std::cos(w), g, -2 * g * std::cos(w), 2 * g - 1}};
}

Filter mains(double f, double width, int harmonics, double rate) {
    Filter o = notch(f, width, rate);
    for (int k = 2; k <= harmonics && k * f < 0.499 * rate; ++k) o.push_back(notch(k * f, width, rate)[0]);
    return o;
}

std::vector<double> filtered(const Filter& f, const std::vector<double>& y, int pad) {
    if (y.size() < 8) refuse(loc("Servono almeno 8 punti."));
    if (pad < 0) {
        double slowest = 0;  // the pole nearest to the circle
        for (const Section& s : f) {
            const double q = s.a1 * s.a1 / 4 - s.a2;
            slowest = std::max(slowest, q > 0 ? std::fabs(s.a1) / 2 + std::sqrt(q) : std::sqrt(s.a2));
        }
        pad = static_cast<int>(std::min(1e8, 6.0 * static_cast<double>(f.size()) + 3 + (slowest < 1 ? 5 / -std::log(std::max(slowest, 1e-3)) : 1e8)));
    }
    const size_t n = y.size(), p = std::min(static_cast<size_t>(pad), n - 1);
    // the signal turned around each of its ends
    std::vector<double> x;
    x.reserve(n + 2 * p);
    for (size_t i = p; i > 0; --i) x.push_back(2 * y[0] - y[i]);
    x.insert(x.end(), y.begin(), y.end());
    for (size_t i = 1; i <= p; ++i) x.push_back(2 * y[n - 1] - y[n - 1 - i]);
    for (int turn = 0; turn < 2; ++turn) {
        x = onePass(f, x);
        std::reverse(x.begin(), x.end());
    }
    return {x.begin() + static_cast<long>(p), x.begin() + static_cast<long>(p + n)};
}

double gain(const Filter& f, double at, double rate) {
    Complex h = 1;
    for (const Section& s : f) h *= responseOf(s, 2 * kPi * at / rate);
    return std::norm(h);
}

}  // namespace sing::dsp
