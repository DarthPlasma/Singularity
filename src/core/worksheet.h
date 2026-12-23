// Worksheet: named columns with metadata, units and formulas.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/cquad.h"
#include "core/reference.h"
#include "core/units.h"

namespace sing {

enum class ColumnRole { None, X, Y, Z, XErr, YErr, Label };
enum class ColumnKind { Number, Text };

// How the numbers of a column are kept. Float: 16 (draft), 32 (single), 64
// (double, the default) or 128 bits (quad); Integer: signed, of the same sizes.
enum class NumberType { Float, Integer };

// Rounds x to the format. False if it is out of range (x becomes NaN, an empty cell).
bool fitNumber(Quad& x, NumberType type, int bits);
std::string formatName(NumberType type, int bits);  // "Draft (16 bit)", "Intero a 32 bit"

const char* roleTag(ColumnRole r);   // "X", "Y", "yEr±", ...
const char* roleName(ColumnRole r);  // Italian name

// Process-wide unique ids for worksheets, columns and graphs.
uint64_t newObjectId();
void reserveObjectId(uint64_t used);  // after loading a project

// Which rows of a sheet stay in sight, from the values of one column. Those
// filtered out are not drawn nor used by fits, statistics and analyses;
// formulas still see them. Numbers are in the unit of the column.
struct Filter {
    enum Op { Equal, NotEqual, Greater, GreaterEqual, Less, LessEqual, Between, Outside, Empty, NotEmpty, OneOf, Contains, NotContains, StartsWith };
    Op op = Equal;
    double a = 0, b = 0;
    std::vector<double> numbers;     // OneOf, in a column of numbers
    std::vector<std::string> texts;  // OneOf, or the first one for the others
    static bool forText(Op op) { return op == Contains || op == NotContains || op == StartsWith; }
    static bool forNumbers(Op op) { return op >= Greater && op <= Outside; }
};

struct Column {
    uint64_t id = newObjectId();
    std::string name;      // short name: A, B, ...
    std::string longName;  // "Potenziale"
    std::string unit;      // as typed, or as produced by the formula
    std::string comment;
    std::string formula;   // "" = plain data
    ColumnRole role = ColumnRole::Y;
    ColumnKind kind = ColumnKind::Number;
    bool unitAuto = true;  // formula columns: unit follows the result
    NumberType type = NumberType::Float;
    int bits = 64;
    std::vector<double> data;
    std::vector<double> lo;  // low halves of data, only when wide()
    std::vector<CQuad> cx;   // complex numbers, where data is marked Mark::Complex
    std::vector<std::string> text;
    std::set<size_t> masked;  // rows left out of graphs, fits and statistics; the numbers stay
    std::optional<Filter> filter;
    std::shared_ptr<const std::vector<bool>> filtered;  // rows out by the filters of the sheet, the same for its columns; from recalc()
    std::vector<std::string> cellFormulas;  // of single cells; only the constants sheet has them

    std::optional<ReferenceState> reference;  // potentials only

    // filled by Worksheet::recalc
    std::string formulaError;
    std::vector<std::string> formulaWarnings;

    size_t size() const { return kind == ColumnKind::Text ? text.size() : data.size(); }
    UnitParse parsedUnit() const { return parseUnit(unit); }
    std::string displayName() const { return longName.empty() ? name : longName; }
    // "Potenziale (mV)" for axis titles
    std::string axisLabel() const;
    // "Potenziale vs RHE (mV)": the unit alone in brackets, for files that are read back
    std::string fileLabel() const;
    bool isPotential() const;
    // The values of now are measured against e. Chosen before: the original
    // values come back first.
    void chooseReference(const Electrode& e, double pH, double kelvin);
    // Writes the values against e, starting from the original ones. pH and
    // temperature are of the solution: the same for both electrodes.
    void changeReference(const Electrode& e, double pH, double kelvin);
    void dropReference();    // the original values, against nothing
    void syncReference();    // after an edit: cells written by hand give new originals
    void takeOriginals();    // the values of now are original (results of a formula)
    void applyReference();   // values = originals + shift
    double value(size_t row) const;
    void setValue(size_t row, double v);
    // Numbers that do not fit in a double: quad and integers of 64 bits or more.
    bool wide() const { return kind == ColumnKind::Number && (bits > 64 || (bits == 64 && type == NumberType::Integer)); }
    Quad quad(size_t row) const;
    void setQuad(size_t row, const Quad& v);
    // What is typed or pasted: a number, 3+4i, or NaN and DIV/0 as the sheet writes them.
    bool setNumberText(size_t row, const std::string& text);
    // Rounds every number to the format of the column.
    struct Fit {
        size_t changed = 0;  // rounded to something else
        size_t lost = 0;     // out of range, now empty
    };
    Fit fit();
    // Changes the format, rounding the numbers of now.
    Fit setFormat(NumberType t, int newBits);
    // Decimal text, "" for an empty cell: every digit that counts, or few for the eye.
    std::string numberText(size_t row, bool full) const;
    std::string cellFormula(size_t row) const { return row < cellFormulas.size() ? cellFormulas[row] : std::string(); }
    void setCellFormula(size_t row, const std::string& f);
    void setComplex(size_t row, const CQuad& z);
    std::string numberText(const Quad& q, bool full) const;
    void fitComplex();
    void copyCell(size_t row, const Column& from, size_t fromRow);  // same format
    bool isMasked(size_t row) const { return masked.count(row) > 0; }
    void setMasked(size_t row, bool on);
    bool isFiltered(size_t row) const { return filtered && row < filtered->size() && (*filtered)[row]; }
    bool isOut(size_t row) const { return isMasked(row) || isFiltered(row); }  // for one reason or the other
    std::vector<double> kept() const;  // data, NaN where out
    // The masked rows alone follow: for columns whose numbers come from a formula.
    void eraseMaskRow(size_t row);
    void insertMaskRow(size_t row);
    void eraseRow(size_t row);
    void insertRow(size_t row);
    void clearCell(size_t row);
    void trim();  // no empty cells at the end
    void convert(const Unit& from, const Unit& to);
    std::string textAt(size_t row) const;
    void setText(size_t row, const std::string& s);
};

// A constant of the project, one per row of its constants sheet (name, value,
// unit); used in formulas as $name. error: why it cannot be used, badColumn
// the cell to look at.
struct UserConstant {
    std::string name;
    std::string formula;  // "c_R*$T0" when the value is calculated, else ""
    double value = 0;
    double lo = 0;     // low half of the value, for formulas in 128 bits
    CQuad z;           // when value is marked Mark::Complex
    std::string text;  // the value as the sheet shows it
    std::string unit;      // typed, or from the calculation
    bool unitAuto = false;  // from the calculation
    std::string error;
    int badColumn = -1;
    bool conflict = false;  // the name belongs to something else
};
using ConstantTable = std::vector<UserConstant>;

class Worksheet {
public:
    uint64_t id = newObjectId();
    std::string name;
    std::vector<Column> columns;
    std::shared_ptr<const ConstantTable> constants;  // shared by the sheets of a project

    size_t rowCount() const;
    std::string nextColumnName() const;
    Column& addColumn(ColumnRole role = ColumnRole::Y, const std::string& longName = {}, const std::string& unit = {});
    Column& insertColumn(int index, ColumnRole role = ColumnRole::Y);

    int indexOf(uint64_t columnId) const;
    Column* byId(uint64_t columnId);
    const Column* byId(uint64_t columnId) const;
    // short name first, then long name (case-insensitive)
    Column* byName(const std::string& n);
    const Column* byName(const std::string& n) const;

    // X column for a Y column: nearest X on its left, else first X, else -1.
    int xFor(int columnIndex) const;

    // Evaluates every formula column in dependency order, then the filters.
    void recalc();
    bool hasFilter() const;
    size_t filteredRows() const;  // how many are out

private:
    void calculateFormulas();
    void applyFilters();
};

// Reads the three columns of a constants sheet; one item per row, empty rows
// too. Calculates the values given by a formula and writes them in the sheet.
// columnNames: short names of the columns of the project, which a constant cannot take.
ConstantTable readConstants(Worksheet& w, const std::set<std::string>& columnNames = {});

// After an edit that changed names of columns: the formulas of the sheet go on
// using the same columns. Gives the number of formulas rewritten.
int followColumnNames(const Worksheet& before, Worksheet& after);
// The same for constants, old name -> new name, in one formula.
std::string followConstantNames(const std::string& formula, const std::map<std::string, std::string>& names);

}  // namespace sing
