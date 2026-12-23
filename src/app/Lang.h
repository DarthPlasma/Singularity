// Language of the interface: Italian (the texts as written) or another one (a
// table Italian -> that language, resources/i18n/<code>.json; what is missing
// there is said in English). A change takes effect starting the program again.
#pragma once

#include <QLocale>
#include <QString>
#include <QVector>

class QApplication;

namespace lang {

struct Language {
    QString code, name;  // the name as its speakers write it
    QLocale locale;
};
const QVector<Language>& all();

QString current();  // the code
void setChosen(const QString& code);
void install(QApplication& app);  // before any window is made
QString text(const char* italian);
QString text(const QString& italian);

}  // namespace lang

// A text of the interface, in the chosen language. Where one Italian word has two
// meanings that other languages tell apart, the second one is written with a space
// at its end: "Analisi" (many) and "Analisi " (one), "Carica" (coulombs) and
// "Carica " (the charging of a battery).
inline QString tx(const char* italian) { return lang::text(italian); }
