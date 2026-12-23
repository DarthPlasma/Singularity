#include "app/Workbook.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QXmlStreamReader>
#include <cmath>

#include "app/Lang.h"
#include "app/Project.h"

namespace {

// Elements by their local name: the prefix and the namespace change with the program that wrote the file.
QByteArray part(const sing::ZipReader& z, const std::string& name) {
    std::string s;
    return z.read(name, s) ? QByteArray(s.data(), static_cast<qsizetype>(s.size())) : QByteArray();
}

// The text of a string made of pieces with their own looks; not its phonetic guide.
QString richText(QXmlStreamReader& x) {
    QString s;
    const QString element = x.name().toString();
    while (!x.atEnd()) {
        x.readNext();
        if (x.isEndElement() && x.name() == element) break;
        if (!x.isStartElement()) continue;
        if (x.name() == QLatin1String("t")) s += x.readElementText();
        else if (x.name() == QLatin1String("rPh")) x.skipCurrentElement();
    }
    return s;
}

std::string clean(QString s) { return ss(s.replace("_x000D_", " ").simplified()); }

bool showsTime(const QString& format) {
    bool quoted = false;
    for (int i = 0; i < format.size(); ++i) {
        const QChar c = format[i].toLower();
        if (c == '"') quoted = !quoted;
        else if (quoted) continue;
        else if (c == '\\' || c == '_' || c == '*') ++i;  // the next one is itself, or a space
        else if (c == '[') {
            const int end = static_cast<int>(format.indexOf(']', i));
            if (end < 0) return false;
            const QString in = format.mid(i + 1, end - i - 1).toLower();
            if (!in.isEmpty() && (in.count('h') == in.size() || in.count('m') == in.size() || in.count('s') == in.size())) return true;
            i = end;
        } else if (c == 'y' || c == 'd' || c == 'h' || c == 's' || c == 'm') return true;
    }
    return false;
}

// "BC12" -> 54, -1 if it is not a cell
int columnOf(QStringView ref) {
    int c = 0, i = 0;
    for (; i < ref.size() && ref[i].isLetter() && i < 4; ++i) c = c * 26 + (ref[i].toUpper().unicode() - 'A' + 1);
    return i == 0 || c < 1 || c > 16384 ? -1 : c - 1;
}

}  // namespace

bool Workbook::is(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray start = f.read(8);
    return start.startsWith("PK\3\4") || start == QByteArray::fromHex("d0cf11e0a1b11ae1");
}

std::shared_ptr<Workbook> Workbook::open(const QString& path, QString* err) {
    static QString lastKey;
    static std::weak_ptr<Workbook> last;
    const QFileInfo i(path);
    const QString key = i.absoluteFilePath() + "|" + QString::number(i.size()) + "|" + i.lastModified().toString(Qt::ISODateWithMs);
    if (auto same = last.lock(); same && key == lastKey) return same;
    auto w = std::make_shared<Workbook>();
    if (!w->load(path, err)) return nullptr;
    last = w;
    lastKey = key;
    return w;
}

bool Workbook::load(const QString& path, QString* err) {
    auto fail = [err](const QString& t) {
        *err = t;
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(tx("Impossibile aprire il file ") + path);
    const QByteArray bytes = f.readAll();
    if (!bytes.startsWith("PK"))
        return fail(tx("È un file Excel vecchio (.xls) o protetto da password: aprilo in Excel e salvalo come .xlsx, senza password."));
    if (!zip_.open(bytes.toStdString())) return fail(tx("Il file Excel è rovinato o incompleto."));

    // where the workbook is, and its parts
    std::string book = "xl/workbook.xml";
    auto relations = [&](const std::string& of) {
        QMap<QString, QString> out;  // id, or type of the root -> target
        const size_t slash = of.rfind('/');
        const std::string dir = slash == std::string::npos ? "" : of.substr(0, slash + 1);
        QXmlStreamReader x(part(zip_, dir + "_rels/" + of.substr(dir.size()) + ".rels"));
        while (!x.atEnd())
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("Relationship")) {
                const auto a = x.attributes();
                QString target = a.value("Target").toString();
                target = target.startsWith('/') ? target.mid(1) : qs(dir) + target;
                out[a.value("Id").toString()] = target;
                out[a.value("Type").toString().section('/', -1)] = target;
            }
        return out;
    };
    if (const auto root = relations(""); root.contains("officeDocument")) book = ss(root["officeDocument"]);
    if (!zip_.has(book)) return fail(tx("Non è un file Excel (.xlsx)."));
    const auto parts = relations(book);
    {
        QXmlStreamReader x(part(zip_, book));
        while (!x.atEnd()) {
            if (x.readNext() != QXmlStreamReader::StartElement) continue;
            const auto a = x.attributes();
            if (x.name() == QLatin1String("workbookPr")) from1904_ = a.value("date1904") == QLatin1String("1") || a.value("date1904") == QLatin1String("true");
            if (x.name() != QLatin1String("sheet")) continue;
            QString id;
            for (const auto& v : a)
                if (v.name() == QLatin1String("id")) id = v.value().toString();  // r:id
            const QString target = parts.value(id);
            if (!target.contains("worksheets/")) continue;  // a chart, a macro
            names_ << a.value("name").toString();
            parts_.push_back(ss(target));
        }
        if (x.hasError() || names_.isEmpty()) return fail(tx("Il file Excel è rovinato o incompleto."));
    }
    cells_.resize(parts_.size());
    {
        QXmlStreamReader x(part(zip_, ss(parts.value("sharedStrings", "xl/sharedStrings.xml"))));
        while (!x.atEnd())
            if (x.readNext() == QXmlStreamReader::StartElement && x.name() == QLatin1String("si")) strings_.push_back(clean(richText(x)));
    }
    QXmlStreamReader x(part(zip_, ss(parts.value("styles", "xl/styles.xml"))));
    QMap<int, QString> formats;
    bool inCells = false;
    while (!x.atEnd()) {
        x.readNext();
        if (x.name() == QLatin1String("cellXfs")) inCells = x.isStartElement();
        if (!x.isStartElement()) continue;
        const auto a = x.attributes();
        if (x.name() == QLatin1String("numFmt")) formats[a.value("numFmtId").toInt()] = a.value("formatCode").toString();
        if (inCells && x.name() == QLatin1String("xf")) {
            const int n = a.value("numFmtId").toInt();
            dates_.push_back(formats.contains(n) ? showsTime(formats[n]) : (n >= 14 && n <= 22) || (n >= 27 && n <= 36) || (n >= 45 && n <= 47) || (n >= 50 && n <= 58));
        }
    }
    return true;
}

const sing::CellTable& Workbook::cells(int sheet) {
    using Kind = sing::Cell::Kind;
    auto& slot = cells_[static_cast<size_t>(sheet)];
    if (slot) return *slot;
    slot = std::make_unique<sing::CellTable>();
    sing::CellTable& t = *slot;
    t.from1904 = from1904_;
    std::vector<int> shared(strings_.size(), -1);  // only the strings of this sheet
    QXmlStreamReader x(part(zip_, parts_[static_cast<size_t>(sheet)]));
    int row = -1, col = -1;
    while (!x.atEnd()) {
        if (x.readNext() != QXmlStreamReader::StartElement) continue;
        if (x.name() == QLatin1String("row")) {
            const int r = x.attributes().value("r").toInt();
            row = r > 0 ? r - 1 : row + 1;
            col = -1;
            if (row >= 1048576) break;
            if (static_cast<size_t>(row) >= t.rows.size()) t.rows.resize(static_cast<size_t>(row) + 1);
            continue;
        }
        if (x.name() != QLatin1String("c") || row < 0) continue;
        const auto a = x.attributes();
        const int at = columnOf(a.value("r"));
        col = at >= 0 ? at : col + 1;
        const QString type = a.value("t").toString();
        const size_t style = static_cast<size_t>(a.value("s").toInt());
        QString v, inside;
        bool formula = false, hasValue = false;
        while (!x.atEnd()) {
            x.readNext();
            if (x.isEndElement() && x.name() == QLatin1String("c")) break;
            if (!x.isStartElement()) continue;
            if (x.name() == QLatin1String("v")) v = x.readElementText(), hasValue = true;
            else if (x.name() == QLatin1String("is")) inside = richText(x);
            else if (x.name() == QLatin1String("f")) formula = true, x.skipCurrentElement();
        }
        sing::Cell c;
        auto text = [&](const std::string& s) {
            if (s.empty()) return;
            c.kind = Kind::Text;
            c.text = static_cast<int>(t.strings.size());
            t.strings.push_back(s);
        };
        if (type == "s") {
            const size_t k = static_cast<size_t>(v.toULongLong());
            if (hasValue && k < strings_.size() && !strings_[k].empty()) {
                if (shared[k] < 0) {
                    shared[k] = static_cast<int>(t.strings.size());
                    t.strings.push_back(strings_[k]);
                }
                c.kind = Kind::Text;
                c.text = shared[k];
            }
        } else if (type == "inlineStr") {
            text(clean(inside));
        } else if (type == "str") {
            text(clean(v));
        } else if (type == "e") {
            c.kind = Kind::Number;
            c.number = NAN;
        } else if (hasValue && !v.isEmpty()) {
            bool ok = false;
            c.number = v.toDouble(&ok);
            if (ok) {
                c.kind = Kind::Number;
                c.date = type != "b" && style < dates_.size() && dates_[style];
            } else if (type == "d") {
                const QDateTime d = QDateTime::fromString(v, Qt::ISODate);
                if (d.isValid()) {
                    c.kind = Kind::Number;
                    c.date = true;
                    c.number = QDate(from1904_ ? 1904 : 1899, from1904_ ? 1 : 12, from1904_ ? 1 : 30).daysTo(d.date()) + d.time().msecsSinceStartOfDay() / 86400000.0;
                }
            }
        }
        if (formula && v.isEmpty() && type != "str") ++t.formulasWithoutValue;
        if (c.kind == Kind::Empty) continue;
        auto& cells = t.rows[static_cast<size_t>(row)];
        if (static_cast<size_t>(col) >= cells.size()) cells.resize(static_cast<size_t>(col) + 1);
        cells[static_cast<size_t>(col)] = c;
    }
    return t;
}
