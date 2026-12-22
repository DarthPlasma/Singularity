// Texts of the graphs with subscripts and the like: H/d2/dO, cm/u-2/u. Each
// mark opens and closes: /d subscript, /u superscript, /b bold, /i italic,
// /g Greek letters. A mark never closed is plain text, so that "2 mAh/d" is
// written as it is; so is one before a space or , ; : ) ]. //d is always "/d".
#pragma once

#include <string>
#include <vector>

namespace sing {

struct TextRun {
    std::string text;
    int level = 0;  // -1 subscript, 1 superscript
    bool bold = false, italic = false;
};
std::vector<TextRun> richText(const std::string& s);

}  // namespace sing
