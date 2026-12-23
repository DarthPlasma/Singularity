// Work on whole sheets: filters on the rows, find and replace, two sheets
// joined on a column, summaries by group (pivot).
#pragma once

#include <string>
#include <vector>

#include "core/worksheet.h"

namespace sing {

std::string folded(const std::string& s);  // small letters, of the same length in bytes
bool sameNumber(double a, double b);       // but for the last digits: 0.1 + 0.2 is 0.3

// ---------------------------------------------------------------- filters
bool passes(const Column& c, size_t row);  // the filter of the column; an empty cell passes Empty only
std::string filterText(const Column& c);   // "> 5 mA", "" none
// A row for each different value of the column, sorted: numbers by size, words
// with their numbers in order (C2 before C10). Empty cells are left out.
std::vector<size_t> distinctRows(const Column& c, size_t rows);

// ------------------------------------------------------- find and replace
struct Search {
    std::string what;
    bool matchCase = false;
    bool whole = false;    // the whole cell; for numbers, the same number
    char decimal = '.';    // how numbers are written in what and with
};
bool matches(const Column& c, size_t row, const Search& s);  // what = "" and whole: an empty cell
// False when the cell would not be a number any more, or belongs to a formula.
bool replaceIn(Column& c, size_t row, const Search& s, const std::string& with);

// ----------------------------------------------------------------- tables
// The values of c in the rows given (-1: empty cell), without its formula and filter.
Column gathered(const Column& c, const std::vector<long>& rows);
// The rows that pass the filters, in a sheet of their own.
void copyVisible(const Worksheet& from, Worksheet& to);

struct Join {
    enum Keep { Common, Left, All };  // rows in both sheets, all those of the first, all of both
    Keep keep = Common;
    double tolerance = 0;  // on numbers, in the unit of the first key: then the nearest row only
    std::vector<int> left, right;  // columns to copy, besides the keys
};
// Joins a and b where their keys are the same; rows out by a filter are left
// out. Without a tolerance a key found more times gives all the pairs. Throws
// std::invalid_argument with a message for the user.
void join(const Worksheet& a, int keyA, const Worksheet& b, int keyB, const Join& how, Worksheet& out);

enum class Stat { Count, Sum, Mean, Sd, Sem, Min, Max, Median };
struct Pivot {
    std::vector<int> rows;    // one or two columns: a row for each of their values
    int column = -1;          // a column of the result for each value of this one
    std::vector<int> values;  // none: only Stat::Count, of the rows
    std::vector<Stat> stats;
};
// Gives how many rows were not counted, for an empty cell in a group. Cells
// left out of the analyses do not count. Throws std::invalid_argument.
size_t pivot(const Worksheet& w, const Pivot& how, Worksheet& out);

}  // namespace sing
