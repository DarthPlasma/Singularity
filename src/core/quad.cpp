#include "core/quad.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "core/ascii.h"

namespace sing {

namespace {

const Quad kPi{3.141592653589793116e+00, 1.224646799147353207e-16};
const Quad kHalfPi{1.570796326794896558e+00, 6.123233995736766036e-17};
constexpr double kHalfPi3 = -1.497384904859169777e-33;  // third part, for the reduction of angles
const Quad kE{2.718281828459045091e+00, 1.445646891729250158e-16};
const Quad kLn2{6.931471805599452862e-01, 2.319046813846299558e-17};
const Quad kLn10{2.302585092994045901e+00, -2.170756223382249351e-16};
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

Quad twoSum(double a, double b) {
    const double s = a + b, t = s - a;
    return {s, (a - (s - t)) + (b - t)};
}
Quad quickSum(double a, double b) {  // |a| >= |b|
    const double s = a + b;
    return {s, b - (s - a)};
}
Quad twoProd(double a, double b) {
    const double p = a * b;
    return {p, std::fma(a, b, -p)};
}
Quad scale(const Quad& x, int k) { return {std::ldexp(x.hi, k), std::ldexp(x.lo, k)}; }

bool isInt(const Quad& x) { return isfinite(x) && floor(x) == x; }

Quad powInt(Quad b, long long n) {
    const bool neg = n < 0;
    unsigned long long k = neg ? 0ULL - static_cast<unsigned long long>(n) : static_cast<unsigned long long>(n);
    Quad r = 1.0;
    while (k) {
        if (k & 1) r *= b;
        k >>= 1;
        if (k) b *= b;
    }
    return neg ? Quad(1.0) / r : r;
}

// e^x - 1 for |x| < 0.4
Quad expm1Small(const Quad& x) {
    const Quad r = scale(x, -8);
    Quad term = r, s = r;
    for (int k = 2; k < 30; ++k) {
        term = term * r / Quad(static_cast<double>(k));
        s += term;
        if (std::fabs(term.hi) <= 1e-34 * std::fabs(s.hi)) break;
    }
    for (int k = 0; k < 8; ++k) s = s * (s + 2.0);
    return s;
}

// log((1 + s)/(1 - s)) for small s
Quad logSeries(const Quad& s) {
    const Quad s2 = s * s;
    Quad p = s, sum = s;
    for (int k = 3; k < 80; k += 2) {
        p *= s2;
        const Quad t = p / Quad(static_cast<double>(k));
        sum += t;
        if (std::fabs(t.hi) <= 1e-34 * std::fabs(sum.hi)) break;
    }
    return scale(sum, 1);
}

// sin and cos after taking away k quarter turns
void sinCos(const Quad& x, Quad& s, Quad& c) {
    const double k = std::nearbyint(x.hi / kHalfPi.hi);
    Quad r = x - kHalfPi * Quad(k);
    r -= twoProd(k, kHalfPi3);
    const Quad r2 = r * r;
    Quad ts = r, tc = 1.0, ss = r, cc = 1.0;
    for (int n = 1; n < 25; ++n) {
        tc = -(tc * r2) / Quad(static_cast<double>((2 * n - 1) * (2 * n)));
        ts = -(ts * r2) / Quad(static_cast<double>((2 * n) * (2 * n + 1)));
        cc += tc;
        ss += ts;
        if (std::fabs(tc.hi) < 1e-35) break;
    }
    switch (static_cast<int>(std::fmod(std::fmod(k, 4.0) + 4.0, 4.0))) {
    case 0: s = ss; c = cc; break;
    case 1: s = cc; c = -ss; break;
    case 2: s = -ss; c = -cc; break;
    default: s = -cc; c = ss; break;
    }
}

// log(gamma(x)), x > 0: Stirling, after moving x above 40
Quad lgammaPositive(Quad x) {
    Quad shift = 1.0;
    while (x.hi < 40) {
        shift *= x;
        x += 1.0;
    }
    // B(2k) / (2k (2k-1))
    static const double kNum[] = {1, -1, 1, -1, 1, -691, 1, -3617, 43867, -174611, 77683, -236364091, 657931, -3392780147.0, 1723168255201.0};
    static const double kDen[] = {12, 360, 1260, 1680, 1188, 360360, 156, 122400, 244188, 125400, 5796, 1506960, 300, 93960, 2492028};
    const Quad inv = Quad(1.0) / x, inv2 = inv * inv;
    Quad p = inv, s = 0.0;
    for (int k = 0; k < 15; ++k) {
        s += p * Quad(kNum[k]) / Quad(kDen[k]);
        p *= inv2;
    }
    const Quad halfLog2Pi = scale(log(scale(kPi, 1)), -1);
    return (x - 0.5) * log(x) - x + halfLog2Pi + s - log(shift);
}

}  // namespace

// ============================================================ arithmetic

Quad operator+(const Quad& a, const Quad& b) {
    Quad s = twoSum(a.hi, b.hi);
    if (!std::isfinite(s.hi)) return s.hi;
    const Quad t = twoSum(a.lo, b.lo);
    s = quickSum(s.hi, s.lo + t.hi);
    return quickSum(s.hi, s.lo + t.lo);
}
Quad operator-(const Quad& a, const Quad& b) { return a + (-b); }
Quad operator*(const Quad& a, const Quad& b) {
    const Quad p = twoProd(a.hi, b.hi);
    if (!std::isfinite(p.hi)) return p.hi;
    const double cross = a.hi * b.lo + a.lo * b.hi;
    return quickSum(p.hi, p.lo + cross);
}
Quad operator/(const Quad& a, const Quad& b) {
    const double q1 = a.hi / b.hi;
    if (!std::isfinite(q1) || q1 == 0 || !std::isfinite(b.hi)) return q1;
    Quad r = a - b * Quad(q1);
    const double q2 = r.hi / b.hi;
    r = r - b * Quad(q2);
    const double q3 = r.hi / b.hi;
    return quickSum(q1, q2) + Quad(q3);
}
Quad& Quad::operator+=(const Quad& o) { return *this = *this + o; }
Quad& Quad::operator-=(const Quad& o) { return *this = *this - o; }
Quad& Quad::operator*=(const Quad& o) { return *this = *this * o; }
Quad& Quad::operator/=(const Quad& o) { return *this = *this / o; }

Quad fabs(const Quad& x) { return x.hi < 0 || (x.hi == 0 && std::signbit(x.hi)) ? -x : x; }
Quad floor(const Quad& x) {
    const double h = std::floor(x.hi);
    return h == x.hi ? quickSum(h, std::floor(x.lo)) : Quad(h);
}
Quad ceil(const Quad& x) { return -floor(-x); }
Quad trunc(const Quad& x) { return x.hi < 0 ? ceil(x) : floor(x); }
Quad round(const Quad& x) {
    if (!isfinite(x)) return x;
    const Quad a = fabs(x), f = floor(a), r = a - f >= Quad(0.5) ? f + 1.0 : f;
    return x.hi < 0 ? -r : r;
}
long lround(const Quad& x) { return static_cast<long>(llround(x)); }
long long llround(const Quad& x) {
    const Quad r = round(x);
    return static_cast<long long>(r.hi) + static_cast<long long>(r.lo);
}
Quad fmod(const Quad& x, const Quad& y) {
    if (!isfinite(x) || isnan(y) || y.hi == 0) return kNan;
    if (!isfinite(y)) return x;
    Quad r = x - trunc(x / y) * y;
    // a quotient rounded to the next integer
    if (r.hi != 0 && (r.hi < 0) != (x.hi < 0)) r += (y.hi < 0) != (x.hi < 0) ? -y : y;
    return r;
}

// ============================================================ functions

Quad sqrt(const Quad& x) {
    const double y = std::sqrt(x.hi);
    if (!std::isfinite(y) || y == 0) return y;
    return quickSum(y, (x - twoProd(y, y)).hi / (2 * y));
}
Quad cbrt(const Quad& x) {
    Quad y = std::cbrt(x.hi);
    if (!isfinite(y) || y.hi == 0) return y;
    return y - (y * y * y - x) / (Quad(3.0) * y * y);
}
Quad hypot(const Quad& x, const Quad& y) {
    const Quad a = fabs(x), b = fabs(y);
    if (!isfinite(a) || !isfinite(b)) return std::hypot(a.hi, b.hi);
    const Quad m = std::max(a, b), n = std::min(a, b);
    if (m.hi == 0) return 0.0;
    const Quad t = n / m;
    return m * sqrt(t * t + 1.0);
}

Quad expm1(const Quad& x) { return std::fabs(x.hi) < 0.35 ? (x.hi == 0 ? x : expm1Small(x)) : exp(x) - 1.0; }
Quad exp(const Quad& x) {
    if (std::isnan(x.hi)) return x;
    if (x.hi > 709.7) return std::exp(x.hi);
    if (x.hi < -745.2) return 0.0;
    const double k = std::nearbyint(x.hi / kLn2.hi);
    return scale(expm1Small(x - kLn2 * Quad(k)) + 1.0, static_cast<int>(k));
}
Quad log(const Quad& x) {
    if (!(x.hi > 0) || !isfinite(x)) return std::log(x.hi);
    if (std::fabs(x.hi - 1) < 0.1) return logSeries((x - 1.0) / (x + 1.0));
    int e = 0;
    std::frexp(x.hi, &e);  // away from the ends of the range
    const Quad m = scale(x, -e), y = std::log(m.hi);
    return y + (m * exp(-y) - 1.0) + kLn2 * Quad(static_cast<double>(e));
}
Quad log1p(const Quad& x) { return std::fabs(x.hi) < 0.1 ? (x.hi == 0 ? x : logSeries(x / (x + 2.0))) : log(x + 1.0); }
Quad log2(const Quad& x) {
    const Quad y = log(x);
    return isfinite(y) ? y / kLn2 : y;
}
Quad log10(const Quad& x) {
    const Quad y = log(x);
    return isfinite(y) ? y / kLn10 : y;
}
Quad pow(const Quad& x, const Quad& y) {
    if (!isfinite(x) || !isfinite(y) || x.hi == 0) return std::pow(x.hi, y.hi);
    if (isInt(y) && std::fabs(y.hi) < 1e6) {
        const Quad r = powInt(x, static_cast<long long>(y.hi));
        return isfinite(r) && r.hi != 0 ? r : Quad(std::pow(x.hi, y.hi));
    }
    if (x.hi < 0) {
        if (!isInt(y)) return kNan;
        const Quad r = exp(y * log(-x));
        return fmod(y, 2.0).hi != 0 ? -r : r;
    }
    if (y == Quad(0.5)) return sqrt(x);
    return exp(y * log(x));
}

Quad sin(const Quad& x) {
    if (!isfinite(x)) return kNan;
    if (x.hi == 0) return x;
    Quad s, c;
    sinCos(x, s, c);
    return s;
}
Quad cos(const Quad& x) {
    if (!isfinite(x)) return kNan;
    Quad s, c;
    sinCos(x, s, c);
    return c;
}
Quad tan(const Quad& x) {
    if (!isfinite(x)) return kNan;
    if (x.hi == 0) return x;
    Quad s, c;
    sinCos(x, s, c);
    return s / c;
}
Quad atan2(const Quad& y, const Quad& x) {
    if (isnan(x) || isnan(y)) return kNan;
    if (y.hi == 0) return x.hi < 0 || (x.hi == 0 && std::signbit(x.hi)) ? (std::signbit(y.hi) ? -kPi : kPi) : y;
    if (x.hi == 0 || (!isfinite(y) && isfinite(x))) return y.hi < 0 ? -kHalfPi : kHalfPi;
    if (!isfinite(x)) return quadFactor(std::atan2(y.hi, x.hi));
    const double z = std::atan2(y.hi, x.hi);
    if (std::fabs(z) < 1e-300) return z;
    Quad s, c;
    sinCos(z, s, c);
    return Quad(z) + (y * c - x * s) / (x * c + y * s);  // tan of a tiny angle
}
Quad atan(const Quad& x) { return atan2(x, 1.0); }
Quad asin(const Quad& x) { return fabs(x) > Quad(1.0) ? Quad(kNan) : atan2(x, sqrt((Quad(1.0) - x) * (x + 1.0))); }
Quad acos(const Quad& x) { return fabs(x) > Quad(1.0) ? Quad(kNan) : atan2(sqrt((Quad(1.0) - x) * (x + 1.0)), x); }

Quad sinh(const Quad& x) {
    if (std::fabs(x.hi) < 0.35) {
        const Quad e = expm1(x);
        return scale(e + e / (e + 1.0), -1);
    }
    if (std::fabs(x.hi) > 700) return std::sinh(x.hi);
    const Quad e = exp(x);
    return scale(e - Quad(1.0) / e, -1);
}
Quad cosh(const Quad& x) {
    if (std::fabs(x.hi) > 700 || isnan(x)) return std::cosh(x.hi);
    const Quad e = exp(x);
    return scale(e + Quad(1.0) / e, -1);
}
Quad tanh(const Quad& x) {
    if (isnan(x)) return x;
    if (std::fabs(x.hi) > 40) return x.hi < 0 ? -1.0 : 1.0;
    const Quad e = expm1(scale(x, 1));
    return e / (e + 2.0);
}
Quad asinh(const Quad& x) {
    if (!isfinite(x)) return x;
    const Quad a = fabs(x);
    const Quad r = a.hi > 1e150 ? log(a) + kLn2 : log1p(a + a * a / (sqrt(a * a + 1.0) + 1.0));
    return x.hi < 0 ? -r : r;
}
Quad acosh(const Quad& x) {
    if (!(x >= Quad(1.0))) return kNan;
    if (x.hi > 1e150) return log(x) + kLn2;
    const Quad t = x - 1.0;
    return log1p(t + sqrt(t * (t + 2.0)));
}
Quad atanh(const Quad& x) {
    if (!(fabs(x) < Quad(1.0))) return std::atanh(x.hi);
    return scale(log1p(scale(x, 1) / (Quad(1.0) - x)), -1);
}

Quad erfc(const Quad& x) {
    if (x.hi < 1) return Quad(1.0) - erf(x);
    if (isnan(x)) return x;
    if (x.hi > 27) return 0.0;
    // continued fraction, from the inside out
    Quad f = x;
    for (int k = x.hi < 2 ? 1200 : 400; k > 0; --k) f = x + Quad(0.5 * k) / f;
    return exp(-(x * x)) / (sqrt(kPi) * f);
}
Quad erf(const Quad& x) {
    if (isnan(x) || x.hi == 0) return x;
    if (x.hi < 0) return -erf(-x);
    if (x.hi >= 3) return Quad(1.0) - erfc(x);
    const Quad x2 = scale(x * x, 1);
    Quad t = x, s = x;
    for (int k = 1; k < 200; ++k) {
        t = t * x2 / Quad(static_cast<double>(2 * k + 1));
        s += t;
        if (t.hi < 1e-34 * s.hi) break;
    }
    return scale(s * exp(-(x * x)) / sqrt(kPi), 1);
}
Quad lgamma(const Quad& x) {
    if (!isfinite(x)) return std::lgamma(x.hi);
    if (x.hi > 0) return x.hi > 1e30 ? x * (log(x) - 1.0) : lgammaPositive(x);
    if (isInt(x)) return kInf;
    return log(kPi / fabs(sin(kPi * fmod(x, 2.0)))) - lgammaPositive(Quad(1.0) - x);
}
Quad tgamma(const Quad& x) {
    if (!isfinite(x) || x.hi > 171.7) return std::tgamma(x.hi);
    if (isInt(x)) {
        if (x.hi <= 0) return kNan;
        Quad p = 1.0;
        for (double k = 2; k < x.hi; ++k) p *= Quad(k);
        return p;
    }
    if (x.hi > 0) return exp(lgammaPositive(x));
    return kPi / (sin(kPi * fmod(x, 2.0)) * exp(lgammaPositive(Quad(1.0) - x)));
}

Quad quadPi() { return kPi; }
Quad quadE() { return kE; }

// ================================================================= text

bool parseQuad(const std::string& text, Quad& out) {
    size_t i = 0;
    const size_t n = text.size();
    auto digit = [&](size_t k) { return k < n && ascii::isDigit(static_cast<unsigned char>(text[k])); };
    bool neg = false, point = false, any = false;
    if (i < n && (text[i] == '-' || text[i] == '+')) neg = text[i++] == '-';
    Quad v = 0.0;
    int kept = 0;
    long e10 = 0;
    for (; i < n; ++i) {
        if (text[i] == '.' && !point) { point = true; continue; }
        if (!digit(i)) break;
        any = true;
        if (kept < 32) {  // 32 digits are all exact within 2^106 but for the last bits
            v = v * Quad(10.0) + Quad(static_cast<double>(text[i] - '0'));
            if (kept || text[i] != '0') ++kept;
            if (point) --e10;
        } else if (!point) {
            ++e10;
        }
    }
    if (!any) return false;
    if (i < n && (text[i] == 'e' || text[i] == 'E')) {
        size_t k = i + 1;
        bool en = false;
        if (k < n && (text[k] == '-' || text[k] == '+')) en = text[k++] == '-';
        if (!digit(k)) return false;
        long x = 0;
        for (; digit(k); ++k) x = std::min(x * 10 + (text[k] - '0'), 100000L);
        e10 += en ? -x : x;
        i = k;
    }
    if (i != n) return false;
    if (v.hi != 0) {
        const long mag = e10 + kept;
        if (mag > 309) v = kInf;
        else if (mag < -330) v = 0.0;
        else if (e10 > 0) v *= powInt(10.0, e10);
        else if (e10 < -300) v = v / powInt(10.0, 200) / powInt(10.0, -e10 - 200);
        else if (e10 < 0) v /= powInt(10.0, -e10);
    }
    out = neg ? -v : v;
    return true;
}

std::string formatQuad(const Quad& x, int digits) {
    if (isnan(x)) return "nan";
    if (!isfinite(x)) return x.hi < 0 ? "-inf" : "inf";
    if (x.hi == 0) return "0";
    digits = std::clamp(digits, 1, 32);  // 32 only for integers
    Quad a = fabs(x);
    int e = static_cast<int>(std::floor(std::log10(a.hi)));
    std::string d;
    for (int attempt = 0; attempt < 3; ++attempt) {
        // an integer of so many digits, taken apart in two pieces of a double each
        const int s = digits - 1 - e;
        Quad m = a;
        if (s > 280) m = m * powInt(10.0, 200) * powInt(10.0, s - 200);
        else if (s >= 0) m = m * powInt(10.0, s);
        else m = m / powInt(10.0, -s);
        m = round(m);
        const Quad top = powInt(10.0, digits);
        if (m >= top) { ++e; continue; }
        if (m < powInt(10.0, digits - 1)) { --e; continue; }
        d.clear();
        while (m.hi > 0) {
            Quad q = floor(m / Quad(1e15)), r = m - q * Quad(1e15);
            if (r.hi < 0) { q -= 1.0; r += 1e15; }
            else if (r.hi >= 1e15) { q += 1.0; r -= 1e15; }
            char b[32];
            std::snprintf(b, sizeof b, q.hi > 0 ? "%015lld" : "%lld", static_cast<long long>(r.hi));
            d = b + d;
            m = q;
        }
        break;
    }
    if (d.empty()) return ascii::formatG(x.hi, std::min(digits, 17));
    while (d.size() > 1 && d.back() == '0') d.pop_back();
    std::string o = x.hi < 0 ? "-" : "";
    const int nd = static_cast<int>(d.size());
    if (e < -5 || e >= std::max(digits, 16)) {
        o += d.substr(0, 1);
        if (nd > 1) o += "." + d.substr(1);
        const int ae = std::abs(e);
        o += e < 0 ? "e-" : "e+";
        o += (ae < 10 ? "0" : "") + std::to_string(ae);
    } else if (e < 0) {
        o += "0." + std::string(static_cast<size_t>(-e - 1), '0') + d;
    } else if (nd <= e + 1) {
        o += d + std::string(static_cast<size_t>(e + 1 - nd), '0');
    } else {
        o += d.substr(0, static_cast<size_t>(e) + 1) + "." + d.substr(static_cast<size_t>(e) + 1);
    }
    return o;
}

Quad quadFromDecimal(double x) {
    if (!std::isfinite(x) || x == 0) return x;
    for (int digits : {15, 16, 17}) {
        Quad q;
        if (parseQuad(ascii::formatG(x, digits), q) && q.hi == x) return q;
    }
    return x;
}

Quad quadFactor(double f) {
    if (!std::isfinite(f) || f == 0) return f;
    // a number of few digits, within the rounding of a few operations on doubles
    auto shortDecimal = [](double v, Quad& q) {
        return parseQuad(ascii::formatG(v, 13), q) && std::fabs((q.hi - v) / v) < 1e-15;
    };
    Quad q;
    if (shortDecimal(f, q)) return q;
    if (shortDecimal(1 / f, q)) return Quad(1.0) / q;
    if (shortDecimal(f / kPi.hi, q)) return q * kPi;
    if (shortDecimal(kPi.hi / f, q)) return kPi / q;
    return f;
}

}  // namespace sing
