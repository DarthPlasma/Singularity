#include "core/richtext.h"

#include <cstring>

namespace sing {

namespace {

bool isMark(const std::string& s, size_t k) { return k + 1 < s.size() && s[k] == '/' && std::strchr("dubig", s[k + 1]); }

// The next mark of that letter, from k on; npos if there is none.
size_t nextMark(const std::string& s, size_t k, char letter) {
    for (; k < s.size(); ++k) {
        if (s[k] == '/' && isMark(s, k + 1)) {  // //d
            k += 2;
            continue;
        }
        if (isMark(s, k) && s[k + 1] == letter) return k;
    }
    return std::string::npos;
}

std::string greek(char c) {
    static const char latin[] = "abgdezhqiklmnxoprstufcywABGDEZHQIKLMNXOPRSTUFCYW";
    static const char* const letters[] = {"α", "β", "γ", "δ", "ε", "ζ", "η", "θ", "ι", "κ", "λ", "μ", "ν", "ξ", "ο", "π",
                                          "ρ", "σ", "τ", "υ", "φ", "χ", "ψ", "ω", "Α", "Β", "Γ", "Δ", "Ε", "Ζ", "Η", "Θ",
                                          "Ι", "Κ", "Λ", "Μ", "Ν", "Ξ", "Ο", "Π", "Ρ", "Σ", "Τ", "Υ", "Φ", "Χ", "Ψ", "Ω"};
    const char* at = c ? std::strchr(latin, c) : nullptr;
    return at ? letters[at - latin] : std::string(1, c);
}

}  // namespace

std::vector<TextRun> richText(const std::string& s) {
    std::vector<TextRun> out;
    std::string open;  // the marks open now, the last one at the end
    std::string text;
    auto flush = [&] {
        if (text.empty()) return;
        TextRun r;
        r.text = text;
        for (char c : open) {
            if (c == 'd') r.level = -1;
            if (c == 'u') r.level = 1;
            r.bold = r.bold || c == 'b';
            r.italic = r.italic || c == 'i';
        }
        out.push_back(r);
        text.clear();
    };
    for (size_t k = 0; k < s.size(); ++k) {
        if (s[k] == '/' && isMark(s, k + 1)) {
            text += s.substr(k + 1, 2);
            k += 2;
            continue;
        }
        if (isMark(s, k)) {
            const char c = s[k + 1];
            if (const size_t at = open.find(c); at != std::string::npos) {
                flush();
                open.erase(at, 1);
                ++k;
                continue;
            }
            const size_t close = nextMark(s, k + 2, c);
            if (close != std::string::npos && close > k + 2 && !std::strchr(" ,;:)]", s[k + 2])) {
                flush();
                open += c;
                ++k;
                continue;
            }
        }
        if (open.find('g') != std::string::npos) text += greek(s[k]);
        else text += s[k];
    }
    flush();
    return out;
}

}  // namespace sing
