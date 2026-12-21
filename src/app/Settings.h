// Impostazioni: the decimal separator shown in sheets and in graphs (the
// formulas and the files always use the point).
#pragma once

#include <QObject>
#include <QString>

namespace prefs {

QChar sheetDecimal();  // '.' or ','
QChar graphDecimal();
void setSheetDecimal(QChar c);
void setGraphDecimal(QChar c);

// A number written with the point, shown with the chosen separator.
QString inSheet(QString s);
QString inGraph(QString s);

// Emits changed() when a setting changes.
class Notifier : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
signals:
    void changed();
};
Notifier* notifier();

}  // namespace prefs
