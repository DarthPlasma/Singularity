// Worksheet: named columns with metadata, units and formulas.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/units.h"

namespace sing {

enum class ColumnRole { None, X, Y, Z, XErr, YErr, Label };
enum class ColumnKind { Number, Text };

const char* roleTag(ColumnRole r);   // "X", "Y", "yEr±", ...
const char* roleName(ColumnRole r);  // Italian name

// Process-wide unique ids for worksheets, columns and graphs.
uint64_t newObjectId();
void reserveObjectId(uint64_t used);  // after loading a project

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
    std::vector<double> data;
    std::vector<std::string> text;

    // filled by Worksheet::recalc
    std::string formulaError;
    std::vector<std::string> formulaWarnings;

    size_t size() const { return kind == ColumnKind::Text ? text.size() : data.size(); }
    UnitParse parsedUnit() const { return parseUnit(unit); }
    std::string displayName() const { return longName.empty() ? name : longName; }
    // "Potenziale (mV)" for axis titles
    std::string axisLabel() const;
    double value(size_t row) const;
    void setValue(size_t row, double v);
    std::string textAt(size_t row) const;
    void setText(size_t row, const std::string& s);
};

class Worksheet {
public:
    uint64_t id = newObjectId();
    std::string name;
    std::vector<Column> columns;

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

    // Evaluates every formula column in dependency order.
    void recalc();
};

}  // namespace sing
