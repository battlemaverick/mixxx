#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>

#include "library/discover/search.h"

namespace {
using namespace discover;

Song track(QString title, QString tags, int plays = 0) {
    Song song;
    song.title = title;
    song.tags = tags;
    song.plays = plays;
    song.index();
    return song;
}

TEST(DiscoverTest, SearchByFilmTypoAndOriginalScript) {
    QVector<Song> songs{track("Yamaho Yama", "Chirutha Telugu యమహో"), track("Other", "Tamil")};
    Filter filter;
    filter.text = "yamaho chirtuha";
    EXPECT_EQ(rank(songs, filter), QVector<int>({0}));
    filter.text = "యమహో";
    EXPECT_EQ(rank(songs, filter), QVector<int>({0}));
}

TEST(DiscoverTest, KeepVersionsDistinct) {
    QVector<Song> songs{track("Veera Veera Remix", ""), track("Veera Veera", "")};
    Filter filter;
    filter.text = "veera veera";
    EXPECT_EQ(rank(songs, filter), QVector<int>({1, 0}));
    filter.text += " remix";
    EXPECT_EQ(rank(songs, filter), QVector<int>({0}));
}

TEST(DiscoverTest, RegionalPartyAndPlayCounts) {
    QVector<Song> songs{track("A", "Hindi party", 10), track("B", "Telugu party", 5),
            track("C", "Telugu ballad", 20), track("D", "Telugu dance")};
    Filter filter;
    filter.region = "telugu tollywood";
    filter.party = true;
    EXPECT_EQ(rank(songs, filter), QVector<int>({1, 3}));
    filter.party = false;
    filter.top = true;
    EXPECT_EQ(rank(songs, filter), QVector<int>({2, 1}));
}

TEST(DiscoverTest, SuggestionsResolveOnlyToRealTracks) {
    Filter filter;
    filter.text = "the intro with the red car";
    filter.hints = {"Imaginary tune", "Adaraku"};
    EXPECT_TRUE(rank({}, filter).isEmpty());
    EXPECT_EQ(rank({track("Adaraku", "Athadu")}, filter), QVector<int>({0}));
}

TEST(DiscoverTest, RestrictedAssetSources) {
    EXPECT_TRUE(permittedAsset(QUrl("https://example.org/file.mp3")));
    EXPECT_TRUE(permittedAsset(QUrl("http://127.0.0.1:8080/file.mp3")));
    EXPECT_FALSE(permittedAsset(QUrl("http://example.org/file.mp3")));
    EXPECT_FALSE(permittedAsset(QUrl("https://user:pass@example.org/file.mp3")));
    EXPECT_FALSE(permittedAsset(QUrl("file:///tmp/audio.mp3")));
}

TEST(DiscoverTest, OpenAiResponseAndIncompleteResult) {
    const auto request = requestBody(false, "model", "clue");
    EXPECT_FALSE(request.value("store").toBool(true));
    EXPECT_EQ(request.value("input").toString(), "clue");
    auto response = QJsonDocument::fromJson(R"({
        "status":"completed","output":[{"type":"message","content":[
        {"type":"output_text","text":"{\"queries\":[\"Test\",\"Test\",\"https://example.org\"]}"}]}]})").object();
    EXPECT_EQ(readHints(false, response), QStringList({"Test"}));
    response["status"] = "incomplete";
    EXPECT_TRUE(readHints(false, response).isEmpty());
}

TEST(DiscoverTest, ClaudeResponseAndRefusal) {
    const auto request = requestBody(true, "model", "clue");
    EXPECT_TRUE(request.contains("output_config"));
    auto response = QJsonDocument::fromJson(R"({
        "stop_reason":"end_turn","content":[
        {"type":"text","text":"{\"queries\":[\"Veera Veera\"]}"}]})").object();
    EXPECT_EQ(readHints(true, response), QStringList({"Veera Veera"}));
    response["stop_reason"] = "refusal";
    EXPECT_TRUE(readHints(true, response).isEmpty());
}
}
