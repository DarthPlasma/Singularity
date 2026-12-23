#include "app/Settings.h"

#include <QSettings>

#include "app/Lang.h"

namespace prefs {
namespace {
// Italian writes 1,5; English 1.5: the default follows the language.
QChar defaultDecimal() { return lang::current() == "en" ? QChar('.') : QChar(','); }

QChar& cached(int k) {
    static QChar c[2] = {QChar(0), QChar(0)};
    return c[k];
}

QChar read(int k, const char* key) {
    QChar& c = cached(k);
    if (c.isNull()) {
        QString v = QSettings().value(key).toString();
        c = v == "," ? QChar(',') : v == "." ? QChar('.') : defaultDecimal();
    }
    return c;
}

void write(int k, const char* key, QChar c) {
    if (read(k, key) == c) return;
    cached(k) = c;
    QSettings().setValue(key, QString(c));
    emit notifier()->changed();
}
}  // namespace

QChar sheetDecimal() { return read(0, "sheets/decimal"); }
QChar graphDecimal() { return read(1, "graphs/decimal"); }
void setSheetDecimal(QChar c) { write(0, "sheets/decimal", c); }
void setGraphDecimal(QChar c) { write(1, "graphs/decimal", c); }

QString inSheet(QString s) {
    if (sheetDecimal() == ',') s.replace('.', ',');
    return s;
}

QString inGraph(QString s) {
    if (graphDecimal() == ',') s.replace('.', ',');
    return s;
}

Notifier* notifier() {
    static Notifier n;
    return &n;
}

}  // namespace prefs
