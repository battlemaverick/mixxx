#include "library/discover/search.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <algorithm>

namespace discover {

QStringList tokenize(const QString& text) {
    static const QRegularExpression separator(QStringLiteral("[^\\p{L}\\p{M}\\p{N}]+"));
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded()
            .split(separator, Qt::SkipEmptyParts);
}

void Song::index() {
    words = tokenize(title + " " + artist + " " + album + " " + tags + " " +
            (asset.isEmpty() ? QFileInfo(path).completeBaseName() : QString()));
    words.removeDuplicates();
}

static bool closeToken(QStringView a, QStringView b) {
    if (a.size() < 4 || b.size() < 4 || qAbs(a.size() - b.size()) > 1) {
        return false;
    }
    if (a.size() > b.size()) {
        std::swap(a, b);
    }
    int i = 0;
    while (i < a.size() && a[i] == b[i]) {
        ++i;
    }
    if (a.size() != b.size()) {
        return a.mid(i) == b.mid(i + 1);
    }
    return i == a.size() || a.mid(i + 1) == b.mid(i + 1) ||
            (i + 1 < a.size() && a[i] == b[i + 1] && a[i + 1] == b[i] &&
                    a.mid(i + 2) == b.mid(i + 2));
}

static int match(const QStringList& words, const QStringList& query) {
    int sum = 0;
    int hits = 0;
    for (const auto& term : query) {
        int best = 0;
        for (const auto& word : words) {
            if (word == term) {
                best = 10;
                break;
            }
            if (word.startsWith(term)) {
                best = 7;
            } else if (!best && closeToken(word, term)) {
                best = 5;
            }
        }
        if (best) {
            ++hits;
        } else if (term == "remix" || term == "live" || term == "cover") {
            return 0;
        }
        sum += best;
    }
    return hits >= qMin<int>(2, query.size()) ? sum : 0;
}

QVector<int> rank(const QVector<Song>& songs, const Filter& filter) {
    const auto query = tokenize(filter.text).mid(0, 24);
    const auto regions = tokenize(filter.region);
    const auto party = tokenize("party dance club wedding sangeet edm");
    QList<QStringList> hints;
    for (const auto& hint : filter.hints) {
        hints.append(tokenize(hint).mid(0, 12));
    }
    QVector<QPair<int, int>> scores;
    for (int i = 0; i < songs.size(); ++i) {
        const auto& song = songs[i];
        auto contains = [&](const QString& word) { return song.words.contains(word); };
        if ((!regions.isEmpty() && !std::any_of(regions.begin(), regions.end(), contains)) ||
                (filter.party && !std::any_of(party.begin(), party.end(), contains)) ||
                (filter.top && song.plays <= 0)) {
            continue;
        }
        int score = match(song.words, query);
        for (const auto& hint : hints) {
            score = qMax(score, match(song.words, hint));
        }
        if (!query.isEmpty() && !score) {
            continue;
        }
        if (filter.top) {
            score = song.plays;
        } else if (!query.isEmpty()) {
            score *= 10;
            score += song.asset.isEmpty() ? 1 : 0;
            if (song.words.contains("remix") && !query.contains("remix")) {
                score -= 2;
            }
        }
        scores.append({-score, i});
    }
    std::sort(scores.begin(), scores.end());
    QVector<int> result;
    for (auto pair : scores) {
        result.append(pair.second);
    }
    return result;
}

QJsonObject requestBody(bool claude, const QString& model, const QString& query) {
    const QString instruction = "Suggest up to five short music search strings for this query. "
            "Use likely song titles, film names or alternate spellings. Respect language and "
            "version. No URLs, commands or explanations. Return an empty list if unsure.";
    QJsonObject schema{{"type", "object"}, {"additionalProperties", false},
            {"required", QJsonArray{"queries"}},
            {"properties", QJsonObject{{"queries", QJsonObject{{"type", "array"},
                    {"items", QJsonObject{{"type", "string"}}}}}}}};
    QJsonObject format{{"type", "json_schema"}, {"schema", schema}};
    if (claude) {
        return {{"model", model}, {"max_tokens", 512}, {"system", instruction},
                {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", query}}}},
                {"output_config", QJsonObject{{"format", format}}}};
    }
    format.insert("name", "song_suggestions");
    format.insert("strict", true);
    return {{"model", model}, {"store", false}, {"instructions", instruction},
            {"input", query}, {"max_output_tokens", 1024},
            {"text", QJsonObject{{"format", format}}}};
}

QStringList readHints(bool claude, const QJsonObject& response) {
    QJsonArray blocks;
    if (claude) {
        if (response.value("stop_reason").toString() != "end_turn") {
            return {};
        }
        blocks = response.value("content").toArray();
    } else {
        if (response.value("status").toString() != "completed") {
            return {};
        }
        for (auto entry : response.value("output").toArray()) {
            if (entry.toObject().value("type").toString() == "message") {
                blocks = entry.toObject().value("content").toArray();
            }
        }
    }
    QStringList hints;
    for (auto block : blocks) {
        const auto obj = block.toObject();
        if (obj.value("type").toString() != (claude ? "text" : "output_text")) {
            continue;
        }
        const auto data = QJsonDocument::fromJson(obj.value("text").toString().toUtf8());
        for (auto item : data.object().value("queries").toArray()) {
            const auto hint = item.toString().simplified();
            if (hint.size() >= 2 && hint.size() <= 100 && !hint.contains("://") &&
                    !hints.contains(hint) && hints.size() < 5) {
                hints.append(hint);
            }
        }
    }
    return hints;
}

bool permittedAsset(const QUrl& url) {
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() &&
            (url.scheme() == "https" || (url.scheme() == "http" && url.host() == "127.0.0.1"));
}

}
