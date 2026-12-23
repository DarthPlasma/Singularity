// An Excel file (.xlsx, .xlsm): the values of its cells, sheet by sheet.
#pragma once

#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

#include "core/cells.h"
#include "core/zip.h"

class Workbook {
public:
    // By its content, not by its name. True for the old .xls too, that is then refused.
    static bool is(const QString& path);
    // nullptr: err says why. A file still in use elsewhere is not read again.
    static std::shared_ptr<Workbook> open(const QString& path, QString* err);

    const QStringList& sheets() const { return names_; }
    const sing::CellTable& cells(int sheet);  // read when asked for

private:
    sing::ZipReader zip_;
    QStringList names_;
    std::vector<std::string> parts_;  // the file of each sheet
    std::vector<std::unique_ptr<sing::CellTable>> cells_;
    std::vector<std::string> strings_;
    std::vector<bool> dates_;  // by style of cell
    bool from1904_ = false;
    bool load(const QString& path, QString* err);
};
