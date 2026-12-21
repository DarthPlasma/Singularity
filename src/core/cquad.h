// Complex numbers in formulas: two Quad. Principal values, the branch cuts of
// the definitions by log and sqrt (asin(2) = π/2 − 1.317i, acos(2) = 1.317i).
#pragma once

#include "core/quad.h"

namespace sing {

struct CQuad {
    Quad re, im;
    CQuad(Quad r = 0.0, Quad i = 0.0) : re(r), im(i) {}
    CQuad operator-() const { return {-re, -im}; }
};

CQuad operator+(const CQuad& a, const CQuad& b);
CQuad operator-(const CQuad& a, const CQuad& b);
CQuad operator*(const CQuad& a, const CQuad& b);
CQuad operator/(const CQuad& a, const CQuad& b);  // NaN with a zero below

// "3+4i", "-2.5i", "i", "1e-3-2j"; spaces allowed, decimal point only. Plain numbers too.
bool parseComplex(const std::string& text, CQuad& out);

Quad abs(const CQuad& z);
Quad arg(const CQuad& z);
CQuad sqrt(const CQuad& z);
CQuad exp(const CQuad& z);
CQuad log(const CQuad& z);
CQuad pow(const CQuad& z, const CQuad& w);
CQuad sin(const CQuad& z);
CQuad cos(const CQuad& z);
CQuad tan(const CQuad& z);
CQuad asin(const CQuad& z);
CQuad acos(const CQuad& z);
CQuad atan(const CQuad& z);
CQuad sinh(const CQuad& z);
CQuad cosh(const CQuad& z);
CQuad tanh(const CQuad& z);
CQuad asinh(const CQuad& z);
CQuad acosh(const CQuad& z);
CQuad atanh(const CQuad& z);

}  // namespace sing
