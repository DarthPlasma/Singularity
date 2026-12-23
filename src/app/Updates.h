// Is there a newer release on GitHub? Asked once a day at the start, if the
// user leaves it on (Impostazioni), and from the Aiuto menu. Nothing about
// the user or the project is sent.
#pragma once

#include <QObject>
#include <QUrl>

class QMessageBox;
class QNetworkAccessManager;
class QNetworkReply;
class QWidget;

class Updates : public QObject {
    Q_OBJECT
public:
    explicit Updates(QWidget* window);
    static bool enabled();
    static void setEnabled(bool on);
    // The version of the answer if it is newer than current; empty: no news.
    static QString newer(const QByteArray& answer, const QString& current);

    void atStart();  // silent when there is nothing to say
    void ask(bool aloud = true);
    void setSource(const QUrl& u) { source_ = u; }  // for the demo
    QMessageBox* box() const { return box_; }
    int probe();  // --check-updates: 0 if the server answered; for the check of the packages

private:
    QWidget* window_;
    QUrl source_;
    QNetworkAccessManager* net_;
    QMessageBox* box_ = nullptr;
    bool busy_ = false;

    QNetworkReply* request();
    void show(QMessageBox* b);
};
