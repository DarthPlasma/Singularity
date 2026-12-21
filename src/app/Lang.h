// Language of the interface: Italian (the texts as written) or English
// (a table Italian -> English, resources/i18n/en.json). A change takes
// effect starting the program again.
#pragma once

#include <QString>

class QApplication;

namespace lang {

QString current();  // "it" or "en"
void setChosen(const QString& code);
void install(QApplication& app);  // before any window is made
QString text(const char* italian);
QString text(const QString& italian);

}  // namespace lang

// A text of the interface, in the chosen language.
inline QString tx(const char* italian) { return lang::text(italian); }
