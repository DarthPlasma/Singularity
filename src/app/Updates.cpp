#include "app/Updates.h"

#include <QDate>
#include <QDesktopServices>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSettings>
#include <QVersionNumber>
#include <cstdio>

#include "app/Lang.h"

namespace {
const char* const kLatest = "https://api.github.com/repos/DarthPlasma/Singularity/releases/latest";
const char* const kPage = "https://github.com/DarthPlasma/Singularity/releases/latest";  // never an address from the answer
}  // namespace

Updates::Updates(QWidget* window) : QObject(window), window_(window), source_(QString(kLatest)), net_(new QNetworkAccessManager(this)) {}

bool Updates::enabled() { return QSettings().value("updates/check", true).toBool(); }
void Updates::setEnabled(bool on) { QSettings().setValue("updates/check", on); }

QString Updates::newer(const QByteArray& answer, const QString& current) {
    QString tag = QJsonDocument::fromJson(answer).object()["tag_name"].toString();
    if (tag.startsWith('v')) tag.remove(0, 1);
    qsizetype end = 0;
    const QVersionNumber there = QVersionNumber::fromString(tag, &end);
    if (there.isNull() || end != tag.size()) return {};  // "0.7.0-beta" is not for all
    return there > QVersionNumber::fromString(current) ? there.toString() : QString();
}

QNetworkReply* Updates::request() {
    QNetworkRequest r(source_);
    r.setHeader(QNetworkRequest::UserAgentHeader, "Singularity");
    r.setRawHeader("Accept", "application/vnd.github+json");
    r.setTransferTimeout(10000);
    return net_->get(r);
}

void Updates::atStart() {
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    if (!enabled() || QSettings().value("updates/last").toString() == today) return;
    ask(false);
}

void Updates::ask(bool aloud) {
    if (busy_) return;
    busy_ = true;
    QNetworkReply* r = request();
    connect(r, &QNetworkReply::finished, this, [this, r, aloud] {
        r->deleteLater();
        busy_ = false;
        const bool ok = r->error() == QNetworkReply::NoError;
        if (ok) QSettings().setValue("updates/last", QDate::currentDate().toString(Qt::ISODate));
        const QString found = ok ? newer(r->readAll(), SINGULARITY_VERSION) : QString();
        if (!aloud && (found.isEmpty() || QSettings().value("updates/skip").toString() == found)) return;
        auto* b = new QMessageBox(window_);
        b->setWindowTitle(tx("Aggiornamenti"));
        b->setTextFormat(Qt::PlainText);
        if (!ok) {
            b->setIcon(QMessageBox::Warning);
            b->setText(tx("Non riesco a controllare: verifica la connessione a internet e riprova."));
        } else if (found.isEmpty()) {
            b->setIcon(QMessageBox::Information);
            b->setText(QString(tx("Singularity %1 è la versione più recente.")).arg(SINGULARITY_VERSION));
        } else {
            b->setIcon(QMessageBox::Information);
            b->setText(QString(tx("È uscita la versione %1 di Singularity. Tu hai la %2.")).arg(found, SINGULARITY_VERSION));
            b->setInformativeText(tx("La pagina delle versioni dice che cosa cambia e ha i file da scaricare."));
            auto* page = b->addButton(tx("Apri la pagina"), QMessageBox::AcceptRole);
            b->addButton(tx("Più tardi"), QMessageBox::RejectRole);
            auto* skip = b->addButton(tx("Salta questa"), QMessageBox::DestructiveRole);
            b->setDefaultButton(page);
            connect(page, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(QString(kPage))); });
            connect(skip, &QPushButton::clicked, this, [found] { QSettings().setValue("updates/skip", found); });
        }
        show(b);
    });
}

void Updates::show(QMessageBox* b) {
    if (box_) box_->close();
    box_ = b;
    b->setAttribute(Qt::WA_DeleteOnClose);
    b->setModal(false);  // work goes on
    connect(b, &QObject::destroyed, this, [this, b] {
        if (box_ == b) box_ = nullptr;
    });
    b->show();
}

int Updates::probe() {
    QNetworkReply* r = request();
    QEventLoop wait;
    connect(r, &QNetworkReply::finished, &wait, &QEventLoop::quit);
    wait.exec();
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    std::printf("[updates] http %d, %s, newer: %s\n", status, qPrintable(r->errorString()), qPrintable(newer(r->readAll(), SINGULARITY_VERSION)));
    std::fflush(stdout);
    r->deleteLater();
    return status > 0 ? 0 : 1;  // even a refusal: the connection and its encryption work
}
