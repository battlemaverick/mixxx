#pragma once

#include <QJsonObject>
#include <QStringList>
#include <QUrl>
#include <QVector>

namespace discover {

struct Song {
    QString title, artist, album, tags, path, artwork, id;
    QUrl asset;
    QStringList words;
    int plays = 0;
    double bpm = 0;
    void index();
};

struct Filter {
    QString text;
    QString region;
    QStringList hints;
    bool party = false;
    bool top = false;
};

QStringList tokenize(const QString& text);
QVector<int> rank(const QVector<Song>& songs, const Filter& filter);
QJsonObject requestBody(bool claude, const QString& model, const QString& query);
QStringList readHints(bool claude, const QJsonObject& response);
bool permittedAsset(const QUrl& url);

}
