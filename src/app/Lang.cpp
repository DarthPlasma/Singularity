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

const QVector<Language>& all() {
    static const QVector<Language> languages = {
        {"it", "Italiano", QLocale(QLocale::Italian, QLocale::Italy)},
        {"en", "English", QLocale(QLocale::English, QLocale::UnitedStates)},
        {"fr", "Français", QLocale(QLocale::French, QLocale::France)},
        {"de", "Deutsch", QLocale(QLocale::German, QLocale::Germany)},
        {"es", "Español", QLocale(QLocale::Spanish, QLocale::Spain)},
        {"pl", "Polski", QLocale(QLocale::Polish, QLocale::Poland)},
    };
    return languages;
}

QString current() {
    static QString code = [] {
        const QString forced = qEnvironmentVariable("SINGULARITY_LANGUAGE").toLower();
        const QString chosen = QSettings().value("ui/language").toString();
        for (const QString& code : {forced, chosen})
            for (const Language& l : all())
                if (l.code == code) return code;
        for (const Language& l : all())
            if (l.locale.language() == QLocale::system().language()) return l.code;
        return QString("en");
    }();
    return code;
}

void setChosen(const QString& code) { QSettings().setValue("ui/language", code); }

void install(QApplication& app) {
    const QString code = current();
    // spin boxes and other localized fields: 1,5 in Italian, 1.5 in English
    for (const Language& l : all())
        if (l.code == code) QLocale::setDefault(l.locale);
    if (code != "it") {
        for (const QString& from : {QString("en"), code}) {  // the second over the first
            QFile f(":/i18n/" + from + ".json");
            if (!f.open(QIODevice::ReadOnly)) continue;
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            for (auto it = o.begin(); it != o.end(); ++it)
                if (const QString said = it.value().toString(); !said.isEmpty()) table().insert(it.key(), said);
        }
        std::unordered_map<std::string, std::string> core;
        for (auto it = table().cbegin(); it != table().cend(); ++it) core.emplace(it.key().toStdString(), it.value().toStdString());
        sing::setTranslations(std::move(core));
    }
    if (code == "en") return;  // Qt's own texts are English already
    // Qt's standard buttons and dialogs (Annulla, Sì, Apri…)
    auto* qt = new QTranslator(&app);
    const QString base = "qtbase_" + code;
    if (qt->load(base, QLibraryInfo::path(QLibraryInfo::TranslationsPath)) ||
        qt->load(base, QCoreApplication::applicationDirPath() + "/translations") ||
        qt->load(base, QCoreApplication::applicationDirPath() + "/../translations") ||  // AppImage
        qt->load(base, QCoreApplication::applicationDirPath() + "/../Resources/translations"))
        QCoreApplication::installTranslator(qt);
}

QString text(const QString& italian) {
    if (table().isEmpty()) return italian;
    auto it = table().constFind(italian);
    return it == table().constEnd() ? italian : *it;
}

QString text(const char* italian) { return text(QString::fromUtf8(italian)); }

}  // namespace lang
