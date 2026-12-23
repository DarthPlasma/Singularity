#include "app/Recovery.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

#include "app/Lang.h"
#include "app/Project.h"

namespace {
QString baseOf(const QString& sgp) { return sgp.chopped(4); }

// Taken only if the program that made it is gone, however old it is.
std::unique_ptr<QLockFile> lockOf(const QString& base) {
    auto l = std::make_unique<QLockFile>(base + ".lock");
    l->setStaleLockTime(0);
    return l;
}
}  // namespace

Recovery::Recovery(const QString& folder) : folder_(folder) {}
Recovery::~Recovery() = default;

QString Recovery::defaultFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery";
}

bool Recovery::write(const Project& p, QString* err) {
    if (base_.isEmpty()) {
        const QString base = QDir(folder_).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
        auto lock = lockOf(base);
        if (!QDir().mkpath(folder_) || !lock->tryLock(0)) {
            if (err) *err = tx("Impossibile scrivere ") + folder_;
            return false;
        }
        base_ = base;
        lock_ = std::move(lock);
    }
    if (!p.writeTo(base_ + ".sgp", err)) return false;
    QSaveFile f(base_ + ".json");
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"original", p.filePath}}).toJson(QJsonDocument::Compact));
        f.commit();
    }
    return true;
}

void Recovery::clear() {
    if (base_.isEmpty()) return;
    QFile::remove(base_ + ".sgp");
    QFile::remove(base_ + ".json");
    lock_.reset();  // removes its file
    base_.clear();
}

QList<Recovery::Found> Recovery::found() const {
    QList<Found> out;
    for (const QFileInfo& i : QDir(folder_).entryInfoList({"*.sgp"}, QDir::Files)) {
        const QString base = baseOf(i.absoluteFilePath());
        if (!lockOf(base)->tryLock(0)) continue;  // of a Singularity at work
        Found f{i.absoluteFilePath(), {}, i.lastModified()};
        if (QFile j(base + ".json"); j.open(QIODevice::ReadOnly))
            f.original = QJsonDocument::fromJson(j.readAll()).object()["original"].toString();
        out << f;
    }
    std::sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.when > b.when; });
    return out;
}

void Recovery::remove(const Found& f) {
    QFile::remove(f.path);
    QFile::remove(baseOf(f.path) + ".json");
}
