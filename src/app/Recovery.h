// The copy of the project kept while working, found again after a crash. It
// never touches the file of the user.
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <memory>

class Project;
class QLockFile;

class Recovery {
public:
    explicit Recovery(const QString& folder);
    ~Recovery();  // the copy stays, if there is one: clear() is what removes it
    static QString defaultFolder();

    bool write(const Project& p, QString* err);
    void clear();  // saved, closed or thrown away: nothing to recover

    // Copies left by a Singularity that is no longer running, newest first.
    struct Found {
        QString path;      // the copy, a .sgp file
        QString original;  // the project it comes from; empty if it was never saved
        QDateTime when;
    };
    QList<Found> found() const;
    static void remove(const Found& f);

private:
    QString folder_, base_;  // base_: without extension, empty until the first write
    std::unique_ptr<QLockFile> lock_;
};
