// Text table import (TXT/CSV/DAT), ported from IMPeDANCE data_io.read_table,
// plus recognition of names and units in header lines ("E/V", "I (µA)", "freq_Hz").
#pragma once

#include <string>
#include <vector>

namespace sing {

struct ImportOptions {
    std::string delimiter = "auto";  // "auto", "\t", ";", ",", "space"
    char decimal = '.';              // '.' or ','
    int skipRows = 0;
};

struct ImportedColumn {
    std::string longName;
    std::string unit;
    std::vector<double> data;
    std::vector<std::string> text;  // of a column of words (spreadsheets only), then data are NaN
    std::string note;               // the date of the first value, when data are seconds from it
};

struct ImportResult {
    bool ok = false;
    std::string error;
    std::vector<ImportedColumn> columns;
    std::vector<std::string> header;  // skipped header / comment lines
    int skippedRows = 0;              // numeric rows with a different column count
};

ImportResult parseTable(const std::string& text, const ImportOptions& opt);
ImportResult readTable(const std::string& path, const ImportOptions& opt);

// "E (V)" -> E, V ;  "Ewe/V" -> Ewe, V ;  "freq_Hz" -> freq, Hz
void splitNameUnit(const std::string& label, std::string& name, std::string& unit);

// Number with '.' or ',' decimal separator; false if not a number.
bool parseNumber(const std::string& s, char decimal, double& v);

// Splits a line with the given delimiter ("space" = any whitespace).
std::vector<std::string> splitLine(const std::string& line, const std::string& delimiter);

}  // namespace sing
