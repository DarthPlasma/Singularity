#include "core/cquad.h"

namespace sing {

namespace {
const Quad kOne = 1.0;
CQuad timesI(const CQuad& z) { return {-z.im, z.re}; }
CQuad overI(const CQuad& z) { return {z.im, -z.re}; }
CQuad half(const CQuad& z) { return {z.re * 0.5, z.im * 0.5}; }
}  // namespace

CQuad operator+(const CQuad& a, const CQuad& b) { return {a.re + b.re, a.im + b.im}; }
CQuad operator-(const CQuad& a, const CQuad& b) { return {a.re - b.re, a.im - b.im}; }
CQuad operator*(const CQuad& a, const CQuad& b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
CQuad operator/(const CQuad& a, const CQuad& b) {
    if (b.im.hi == 0) {
        if (b.re.hi == 0) return {std::nan(""), std::nan("")};
        return {a.re / b.re, a.im / b.re};
    }
    // Smith: no overflow in |b|^2
    if (fabs(b.re) >= fabs(b.im)) {
        const Quad r = b.im / b.re, d = b.re + b.im * r;
        return {(a.re + a.im * r) / d, (a.im - a.re * r) / d};
    }
    const Quad r = b.re / b.im, d = b.re * r + b.im;
    return {(a.re * r + a.im) / d, (a.im * r - a.re) / d};
}

bool parseComplex(const std::string& text, CQuad& out) {
    std::string t;
    for (char c : text)
        if (c != ' ') t += c;
    Quad re = 0.0, im = 0.0;
    if (t.empty()) return false;
    if (t.back() != 'i' && t.back() != 'j') {
        if (!parseQuad(t, re)) return false;
        out = {re, 0.0};
        return true;
    }
    t.pop_back();
    // the sign between the two parts, not the one of an exponent
    size_t cut = 0;
    for (size_t k = t.size(); k-- > 1;)
        if ((t[k] == '+' || t[k] == '-') && t[k - 1] != 'e' && t[k - 1] != 'E') { cut = k; break; }
    if (cut && !parseQuad(t.substr(0, cut), re)) return false;
    const std::string b = t.substr(cut);
    if (b.empty() || b == "+") im = 1.0;
    else if (b == "-") im = -1.0;
    else if (!parseQuad(b, im)) return false;
    out = {re, im};
    return true;
}

Quad abs(const CQuad& z) { return hypot(z.re, z.im); }
Quad arg(const CQuad& z) { return atan2(z.im, z.re); }

CQuad sqrt(const CQuad& z) {
    if (z.re.hi == 0 && z.im.hi == 0) return {};
    const Quad t = sqrt((fabs(z.re) + abs(z)) * 0.5), u = z.im / (t * 2.0);
    if (z.re.hi >= 0) return {t, u};
    return z.im.hi < 0 ? CQuad(-u, -t) : CQuad(u, t);
}
CQuad exp(const CQuad& z) {
    const Quad e = exp(z.re);
    return z.im.hi == 0 ? CQuad(e) : CQuad(e * cos(z.im), e * sin(z.im));
}
CQuad log(const CQuad& z) { return {log(abs(z)), arg(z)}; }
CQuad pow(const CQuad& z, const CQuad& w) {
    if (w.im.hi == 0) {
        if (w.re == Quad(0.5)) return sqrt(z);
        if (floor(w.re) == w.re && std::fabs(w.re.hi) <= 1024) {
            const int n = static_cast<int>(w.re.hi);
            CQuad r = kOne, b = z;
            for (int k = std::abs(n); k; k >>= 1, b = b * b)
                if (k & 1) r = r * b;
            return n < 0 ? CQuad(kOne) / r : r;
        }
    }
    if (z.re.hi == 0 && z.im.hi == 0) return w.re.hi > 0 ? CQuad() : CQuad(std::nan(""), std::nan(""));
    return exp(w * log(z));
}

CQuad sinh(const CQuad& z) { return {sinh(z.re) * cos(z.im), cosh(z.re) * sin(z.im)}; }
CQuad cosh(const CQuad& z) { return {cosh(z.re) * cos(z.im), sinh(z.re) * sin(z.im)}; }
CQuad tanh(const CQuad& z) {
    if (std::fabs(z.re.hi) > 100) return {z.re.hi < 0 ? -1.0 : 1.0, 0.0};
    return sinh(z) / cosh(z);
}
CQuad sin(const CQuad& z) { return overI(sinh(timesI(z))); }
CQuad cos(const CQuad& z) { return cosh(timesI(z)); }
CQuad tan(const CQuad& z) { return overI(tanh(timesI(z))); }

CQuad asin(const CQuad& z) {
    if (z.re.hi < 0) return -asin(-z);  // no cancellation in the sum below
    return overI(log(timesI(z) + sqrt(CQuad(kOne) - z * z)));
}
CQuad acos(const CQuad& z) {
    const CQuad a = asin(z);
    return {quadPi() * 0.5 - a.re, -a.im};
}
CQuad atan(const CQuad& z) {
    const CQuad w = timesI(z);
    return half(timesI(log(CQuad(kOne) - w) - log(CQuad(kOne) + w)));
}
CQuad asinh(const CQuad& z) { return timesI(asin(overI(z))); }
CQuad acosh(const CQuad& z) { return log(z + sqrt(z - CQuad(kOne)) * sqrt(z + CQuad(kOne))); }
CQuad atanh(const CQuad& z) { return half(log(CQuad(kOne) + z) - log(CQuad(kOne) - z)); }

}  // namespace sing
