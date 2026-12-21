// Quad: 128-bit number kept as the unevaluated sum of two doubles (106 bits of
// mantissa, about 31 decimal digits, exponent range of a double). None of our
// three compilers offers the same native 128-bit type, so this is portable.
//
// hi is always the value rounded to double: |lo| <= ulp(hi)/2.
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <type_traits>

namespace sing {

// Why a cell is not a number. A NaN with one of these in its low bits is a
// result to show; any other NaN is an empty cell. Whoever only wants numbers
// (graphs, statistics, fits) skips them all with isnan().
enum class Mark { None = 0, NotANumber = 1, DivZero = 2, Complex = 3 };

inline double marked(Mark m) { return std::bit_cast<double>(0x7ff8000000000a50ULL + static_cast<uint64_t>(m)); }
inline Mark markOf(double x) {
    if (!std::isnan(x)) return Mark::None;
    const uint64_t b = std::bit_cast<uint64_t>(x) & 0x0007ffffffffffffULL;
    return b > 0xa50 && b <= 0xa53 ? static_cast<Mark>(b - 0xa50) : Mark::None;
}
inline bool isEmptyCell(double x) { return std::isnan(x) && markOf(x) == Mark::None; }

struct Quad {
    double hi = 0, lo = 0;

    constexpr Quad() = default;
    constexpr Quad(double h, double l) : hi(h), lo(l) {}
    template <class N, std::enable_if_t<std::is_floating_point_v<N>, int> = 0>
    constexpr Quad(N x) : hi(static_cast<double>(x)) {}
    template <class N, std::enable_if_t<std::is_integral_v<N>, int> = 0, class = void>
    constexpr Quad(N x) {
        // two halves, each exact in a double
        const N low = static_cast<N>(x % static_cast<N>(1 << (sizeof(N) > 2 ? 30 : 6)));
        const double a = static_cast<double>(x - low), b = static_cast<double>(low);
        hi = a + b;
        lo = b - (hi - a);
    }
    template <class N, std::enable_if_t<std::is_arithmetic_v<N>, int> = 0>
    explicit operator N() const {
        if constexpr (std::is_integral_v<N>) {
            const double t = std::trunc(hi);
            if (t != hi) return static_cast<N>(t);
            return static_cast<N>(static_cast<N>(hi) + static_cast<N>(std::trunc(lo)));
        } else {
            return static_cast<N>(hi);
        }
    }

    Quad operator-() const { return {-hi, -lo}; }
    Quad& operator+=(const Quad& o);
    Quad& operator-=(const Quad& o);
    Quad& operator*=(const Quad& o);
    Quad& operator/=(const Quad& o);
};

Quad operator+(const Quad& a, const Quad& b);
Quad operator-(const Quad& a, const Quad& b);
Quad operator*(const Quad& a, const Quad& b);
Quad operator/(const Quad& a, const Quad& b);
inline bool operator==(const Quad& a, const Quad& b) { return a.hi == b.hi && a.lo == b.lo; }
inline bool operator!=(const Quad& a, const Quad& b) { return !(a == b); }
inline bool operator<(const Quad& a, const Quad& b) { return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo); }
inline bool operator>(const Quad& a, const Quad& b) { return b < a; }
inline bool operator<=(const Quad& a, const Quad& b) { return a < b || a == b; }
inline bool operator>=(const Quad& a, const Quad& b) { return b <= a; }

inline bool isnan(const Quad& x) { return std::isnan(x.hi); }
inline Mark markOf(const Quad& x) { return markOf(x.hi); }
inline bool isfinite(const Quad& x) { return std::isfinite(x.hi); }

Quad fabs(const Quad& x);
Quad floor(const Quad& x);
Quad ceil(const Quad& x);
Quad trunc(const Quad& x);
Quad round(const Quad& x);  // halves away from zero
long lround(const Quad& x);
long long llround(const Quad& x);
Quad fmod(const Quad& x, const Quad& y);
Quad sqrt(const Quad& x);
Quad cbrt(const Quad& x);
Quad hypot(const Quad& x, const Quad& y);
Quad exp(const Quad& x);
Quad expm1(const Quad& x);
Quad log(const Quad& x);
Quad log1p(const Quad& x);
Quad log2(const Quad& x);
Quad log10(const Quad& x);
Quad pow(const Quad& x, const Quad& y);
Quad sin(const Quad& x);
Quad cos(const Quad& x);
Quad tan(const Quad& x);
Quad asin(const Quad& x);
Quad acos(const Quad& x);
Quad atan(const Quad& x);
Quad atan2(const Quad& y, const Quad& x);
Quad sinh(const Quad& x);
Quad cosh(const Quad& x);
Quad tanh(const Quad& x);
Quad asinh(const Quad& x);
Quad acosh(const Quad& x);
Quad atanh(const Quad& x);
Quad erf(const Quad& x);
Quad erfc(const Quad& x);
Quad tgamma(const Quad& x);
Quad lgamma(const Quad& x);

Quad quadPi();
Quad quadE();

// "-1.25e-3", decimal point only. False when the text is not a number.
bool parseQuad(const std::string& text, Quad& out);
// Significant digits as asked (at most 31), trailing zeros dropped.
std::string formatQuad(const Quad& x, int digits = 31);

// The decimal number a double was typed as (0.1 -> 0.1 to 31 digits).
Quad quadFromDecimal(double x);
// The same for the factor of a unit, which may come from a division (1/h) or from degrees.
Quad quadFactor(double f);

}  // namespace sing
