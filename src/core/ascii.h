// Locale-independent character tests and number conversions. The GUI runs
// with the system locale (Qt calls setlocale), where <cctype> may treat UTF-8
// bytes as letters and strtod/printf may use a decimal comma.
#pragma once

#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

namespace sing::ascii {

inline bool isDigit(int c) { return c >= '0' && c <= '9'; }
inline bool isAlpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool isAlnum(int c) { return isAlpha(c) || isDigit(c); }
inline bool isSpace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
inline int toLower(int c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }

// Like std::stod with the "C" locale: throws std::invalid_argument if nothing is read.
inline double toDouble(const std::string& s, size_t* used = nullptr) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    if (in.fail()) throw std::invalid_argument("numero non valido: " + s);
    if (used) *used = in.eof() ? s.size() : static_cast<size_t>(in.tellg());
    return v;
}

// printf("%.*g") with the "C" locale.
inline std::string formatG(double v, int digits = 6) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(digits);
    out << v;
    return out.str();
}

}  // namespace sing::ascii
