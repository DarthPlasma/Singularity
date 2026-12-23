// The cells of a spreadsheet, and the table found among them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/textio.h"

namespace sing {

struct Cell {
    enum class Kind : uint8_t { Empty, Number, Text };
    Kind kind = Kind::Empty;
    bool date = false;  // a number shown as a date or a time: days
    int text = -1;      // in CellTable::strings
    double number = 0;  // NaN: an error, as #N/A
};

struct CellTable {
    std::vector<std::vector<Cell>> rows;
    std::vector<std::string> strings;
    bool from1904 = false;       // the day 0 of the dates
    int formulasWithoutValue = 0;
};

// Unlike a text file every cell keeps its column: an empty one gives NaN.
// Columns of words are kept as text; dates and times become seconds. A row of
// units under the names is recognised.
ImportResult tableFromCells(const CellTable& t, char decimal, int skipRows);

bool seemsDecimalComma(const CellTable& t);  // numbers written as text, "1,5"

}  // namespace sing
