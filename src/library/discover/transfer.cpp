#include "library/discover/transfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>

#include "library/discover/search.h"

namespace discover {

QString Transfer::fetch(const QUrl& url,
        const QString& destination,
        const std::function<bool(const QString&)>& validate) {
    auto message = [](const char* text) {
        return QCoreApplication::translate("Discover", text);
    };
    if (!permittedAsset(url)) {
        return message("Unsupported download URL");
    }
    if (QFileInfo::exists(destination)) {
        return validate(destination) ? QString() : message("Cached file is unreadable");
    }
    const auto directory = QFileInfo(destination).absoluteDir();
    if (!directory.mkpath(".")) {
        return message("Cannot create download directory");
    }
    QTemporaryDir staging(directory.filePath(".discover-XXXXXX"));
    QFile file(staging.filePath("audio.mp3"));
    if (!staging.isValid() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        return message("Cannot write to download directory");
    }
    constexpr qint64 maxBytes = 150 * 1024 * 1024;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
            QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    QEventLoop loop;
    QTimer poll;
    QTimer deadline;
    deadline.setSingleShot(true);
    auto* reply = manager.get(request);
    reply->setReadBufferSize(256 * 1024);
    QString error;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (cancelled.load()) {
            reply->abort();
        }
    });
    QObject::connect(&deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
    auto consume = [&] {
        if (!reply->isOpen() || !error.isEmpty()) {
            return;
        }
        auto size = reply->header(QNetworkRequest::ContentLengthHeader);
        total = size.isValid() ? size.toLongLong() : -1;
        const auto bytes = reply->readAll();
        if (total > maxBytes || file.size() + bytes.size() > maxBytes) {
            error = message("MP3 exceeds 150 MB");
        } else if (file.write(bytes) != bytes.size()) {
            error = message("Could not write audio to disk");
        }
        received = file.size();
        if (!error.isEmpty() && !reply->isFinished()) {
            reply->abort();
        }
    };
    QObject::connect(reply, &QIODevice::readyRead, &loop, consume);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    poll.start(100);
    deadline.start(180000);
    if (!reply->isFinished()) {
        loop.exec();
    }
    consume();
    if (cancelled.load()) {
        return message("Canceled");
    }
    if (!error.isEmpty()) {
        return error;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        return message("Download failed (HTTP %1)").arg(status);
    }
    if (file.size() == 0 || (total >= 0 && total != file.size()) || !file.flush()) {
        return message("Incomplete download");
    }
    file.close();
    if (!validate(file.fileName())) {
        return message("Cannot decode downloaded MP3");
    }
    if (cancelled.load()) {
        return message("Canceled");
    }
    if (!file.rename(destination)) {
        return message("Cannot save file without overwriting");
    }
    return {};
}

}
