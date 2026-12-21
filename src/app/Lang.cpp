#include "app/Lang.h"

#include <unordered_map>

#include <QApplication>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#include "core/i18n.h"

namespace lang {
namespace {
QHash<QString, QString>& table() {
    static QHash<QString, QString> t;
    return t;
}
}  // namespace

QString current() {
    static QString code = [] {
        const QString forced = qEnvironmentVariable("SINGULARITY_LANGUAGE").toLower();
        if (forced == "it" || forced == "en") return forced;
        const QString chosen = QSettings().value("ui/language").toString();
        if (chosen == "it" || chosen == "en") return chosen;
        return QLocale::system().language() == QLocale::Italian ? QString("it") : QString("en");
    }();
    return code;
}

void setChosen(const QString& code) { QSettings().setValue("ui/language", code); }

void install(QApplication& app) {
    // spin boxes and other localized fields: 1,5 in Italian, 1.5 in English
    QLocale::setDefault(current() == "en" ? QLocale(QLocale::English, QLocale::UnitedStates)
                                          : QLocale(QLocale::Italian, QLocale::Italy));
    if (current() == "en") {
        QFile f(":/i18n/en.json");
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            std::unordered_map<std::string, std::string> core;
            for (auto it = o.begin(); it != o.end(); ++it) {
                const QString en = it.value().toString();
                if (en.isEmpty()) continue;
                table().insert(it.key(), en);
                core.emplace(it.key().toStdString(), en.toStdString());
            }
            sing::setTranslations(std::move(core));
        }
        return;  // Qt's own texts are English already
    }
    // Qt's standard buttons and dialogs in Italian (Annulla, Sì, Apri…)
    auto* qt = new QTranslator(&app);
    if (qt->load("qtbase_it", QLibraryInfo::path(QLibraryInfo::TranslationsPath)) ||
        qt->load("qtbase_it", QCoreApplication::applicationDirPath() + "/translations") ||
        qt->load("qtbase_it", QCoreApplication::applicationDirPath() + "/../translations") ||  // AppImage
        qt->load("qtbase_it", QCoreApplication::applicationDirPath() + "/../Resources/translations"))
        QCoreApplication::installTranslator(qt);
}

QString text(const QString& italian) {
    if (table().isEmpty()) return italian;
    auto it = table().constFind(italian);
    return it == table().constEnd() ? italian : *it;
}

QString text(const char* italian) { return text(QString::fromUtf8(italian)); }

}  // namespace lang
