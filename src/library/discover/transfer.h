#pragma once

#include <QUrl>
#include <atomic>
#include <functional>

namespace discover {

struct Transfer {
    std::atomic_bool cancelled{false};
    std::atomic<qint64> received{0};
    std::atomic<qint64> total{-1};
    QString fetch(const QUrl& url,
            const QString& destination,
            const std::function<bool(const QString&)>& validate);
};

}
