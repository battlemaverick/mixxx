#include "library/discover/discoverfeature.h"

#include <QComboBox>
#include <QCryptographicHash>
#include <QDrag>
#include <QFutureWatcher>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include "control/controlobject.h"
#include "library/coverartutils.h"
#include "library/discover/discoverdrag.h"
#include "library/discover/search.h"
#include "library/discover/transfer.h"
#include "library/library.h"
#include "library/libraryview.h"
#include "mixer/basetrackplayer.h"
#include "mixer/playermanager.h"
#include "sources/soundsourceproxy.h"
#include "track/track.h"
#include "util/db/dbconnectionpooled.h"
#include "util/db/dbconnectionpooler.h"
#include "widget/wlibrary.h"

namespace {
using discover::Song;

struct Collection {
    QVector<Song> songs;
    QMap<QString, QVector<int>> charts;
    QString error;
};

Collection collect(mixxx::DbConnectionPoolPtr pool, const QString& catalog) {
    Collection data;
    mixxx::DbConnectionPooler worker(pool);
    if (!worker.isPooling()) {
        data.error = QObject::tr("Library connection unavailable");
        return data;
    }
    QSqlDatabase db = mixxx::DbConnectionPooled(pool);
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec("SELECT t.location,l.title,l.artist,l.album,l.genre,l.timesplayed,"
                    "l.bpm,l.coverart_location FROM library l JOIN track_locations t "
                    "ON l.location=t.id WHERE l.mixxx_deleted=0 AND t.fs_deleted=0 "
                    "ORDER BY l.id DESC")) {
        data.error = QObject::tr("Unable to read the library");
        return data;
    }
    QHash<QString, int> paths;
    while (query.next()) {
        Song song;
        song.path = query.value(0).toString();
        song.title = query.value(1).toString();
        if (song.title.isEmpty()) {
            song.title = QFileInfo(song.path).completeBaseName();
        }
        song.artist = query.value(2).toString();
        song.album = query.value(3).toString();
        song.tags = query.value(4).toString();
        song.plays = query.value(5).toInt();
        song.bpm = query.value(6).toDouble();
        const auto art = query.value(7).toString();
        if (!art.isEmpty()) {
            song.artwork = QFileInfo(song.path).dir().filePath(art);
        }
        song.index();
        paths.insert(song.path, data.songs.size());
        data.songs.append(song);
    }
    if (catalog.isEmpty()) {
        return data;
    }
    QFile file(catalog);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
        data.error = QObject::tr("Cannot open catalog (16 MB limit)");
        return data;
    }
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    QHash<QString, int> ids;
    for (auto value : root.value("tracks").toArray()) {
        const auto row = value.toObject();
        Song song;
        song.id = row.value("id").toString();
        song.title = row.value("title").toString();
        song.artist = row.value("artist").toString();
        song.album = row.value("film").toString();
        song.bpm = row.value("bpm").toDouble();
        song.asset = QUrl(row.value("asset").toString(), QUrl::StrictMode);
        if (song.id.isEmpty() || song.title.isEmpty() || ids.contains(song.id) ||
                !discover::permittedAsset(song.asset)) {
            continue;
        }
        for (const auto key : {"language", "industry", "genre", "tags", "aliases"}) {
            song.tags += " " + row.value(key).toString();
            for (auto tag : row.value(key).toArray()) {
                song.tags += " " + tag.toString();
            }
        }
        const auto art = row.value("art").toString();
        if (!art.isEmpty()) {
            song.artwork = QFileInfo(catalog).dir().filePath(art);
        }
        const auto identity = QJsonDocument(QJsonArray{catalog, song.id,
                row.value("versionId").toString()}).toJson(QJsonDocument::Compact);
        const auto name = QCryptographicHash::hash(identity, QCryptographicHash::Sha256)
                                  .toHex().left(32);
        const auto downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (downloads.isEmpty()) {
            continue;
        }
        song.path = QDir(downloads).filePath("Mixxx/" + QString::fromLatin1(name) + ".mp3");
        song.index();
        if (paths.contains(song.path)) {
            const int index = paths.value(song.path);
            data.songs[index].words += song.words;
            ids.insert(song.id, index);
        } else {
            ids.insert(song.id, data.songs.size());
            data.songs.append(song);
        }
    }
    if (ids.isEmpty()) {
        data.error = QObject::tr("No usable tracks in catalog");
    }
    for (auto value : root.value("charts").toArray()) {
        const auto chart = value.toObject();
        const auto label = chart.value("label").toString();
        for (auto id : chart.value("trackIds").toArray()) {
            if (!label.isEmpty() && ids.contains(id.toString())) {
                data.charts[label].append(ids.value(id.toString()));
            }
        }
    }
    return data;
}

class Results final : public QListWidget, public discover::DragSource {
  public:
    std::function<void(int)> dragRow;

  protected:
    void startDrag(Qt::DropActions) override {
        if (currentRow() >= 0) {
            dragRow(currentRow());
        }
    }
};

QImage cover(const Song& song) {
    if (!song.artwork.isEmpty()) {
        QImageReader reader(song.artwork);
        if (reader.size().isValid()) {
            reader.setScaledSize(reader.size().scaled(64, 64, Qt::KeepAspectRatio));
            auto image = reader.read();
            if (!image.isNull()) {
                return image;
            }
        }
    }
    if (song.asset.isEmpty()) {
        auto image = CoverArtUtils::extractEmbeddedCover(
                mixxx::FileAccess(mixxx::FileInfo(song.path)));
        if (!image.isNull()) {
            return image.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
    }
    return {};
}

class Panel final : public QWidget, public LibraryView {
  public:
    Panel(Library* library, PlayerManager* players)
            : m_library(library), m_players(players) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(8, 6, 8, 6);
        auto* top = new QHBoxLayout;
        layout->addLayout(top);
        m_query->setPlaceholderText(tr("Find a track, artist or film … or describe a song and choose Ask AI"));
        m_query->setClearButtonEnabled(true);
        m_query->setMaxLength(500);
        top->addWidget(m_query, 1);
        m_provider->addItems({"OpenAI", "Claude"});
        top->addWidget(m_provider);
        top->addWidget(m_ask);
        m_ask->setToolTip(tr("Send only the search text to the selected provider"));
        auto* catalog = new QPushButton(tr("Open catalog…"));
        top->addWidget(catalog);
        auto* refresh = new QPushButton(tr("Refresh"));
        top->addWidget(refresh);
        auto* bar = new QHBoxLayout;
        layout->addLayout(bar);
        m_region->addItem(tr("All regions"), "");
        m_region->addItem(tr("Bollywood"), "bollywood hindi");
        m_region->addItem(tr("Tollywood"), "tollywood telugu");
        m_region->addItem(tr("Tamil"), "tamil kollywood");
        m_region->addItem(tr("Punjabi"), "punjabi");
        m_region->addItem(tr("Malayalam"), "malayalam mollywood");
        m_region->addItem(tr("Kannada"), "kannada sandalwood");
        bar->addWidget(m_region);
        m_category->addItems({tr("All tracks"), tr("Most played"), tr("Party picks")});
        bar->addWidget(m_category);
        bar->addWidget(m_count);
        bar->addStretch();
        bar->addWidget(m_previous);
        bar->addWidget(m_next);
        layout->addWidget(m_note);
        m_note->setTextFormat(Qt::PlainText);
        m_note->setWordWrap(true);
        m_note->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_note->hide();
        m_results->setIconSize({52, 52});
        m_results->setSpacing(2);
        m_results->setUniformItemSizes(true);
        m_results->setDragEnabled(true);
        m_results->setDragDropMode(QAbstractItemView::DragOnly);
        m_results->setAlternatingRowColors(true);
        layout->addWidget(m_results, 1);
        auto* footer = new QHBoxLayout;
        layout->addLayout(footer);
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(true);
        footer->addWidget(m_status, 1);
        footer->addWidget(m_cancel);
        m_cancel->hide();
        connect(m_cancel, &QPushButton::clicked, this, [this] {
            if (m_transfer) {
                m_transfer->cancelled = true;
            }
        });
        m_results->dragRow = [this](int row) {
            const auto song = m_visible.at(row);
            auto* drag = new QDrag(m_results);
            auto* payload = new discover::DeckDrag(
                    [self = QPointer<Panel>(this), song](const QString& group) {
                        if (self) {
                            self->load(song, group);
                        }
                    });
            m_results->payload = payload;
            drag->setMimeData(payload);
            drag->setPixmap(m_results->item(row)->icon().pixmap(52, 52));
            drag->exec(Qt::CopyAction);
        };
        connect(catalog, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getOpenFileName(this, tr("Open trusted music catalog"),
                    QString(), tr("JSON catalog (*.json)"));
            if (!path.isEmpty()) {
                m_catalog = path;
                reload();
            }
        });
        connect(refresh, &QPushButton::clicked, this, &Panel::reload);
        m_debounce.setSingleShot(true);
        connect(&m_debounce, &QTimer::timeout, this, &Panel::search);
        connect(m_region, &QComboBox::currentIndexChanged, this, &Panel::search);
        connect(m_category, &QComboBox::currentIndexChanged, this, &Panel::search);
        connect(m_query, &QLineEdit::textChanged, this, &Panel::resetHints);
        connect(m_provider, &QComboBox::currentIndexChanged, this, &Panel::resetHints);
        connect(m_ask, &QPushButton::clicked, this, &Panel::ask);
        connect(m_next, &QPushButton::clicked, this, [this] { showPage(m_start + kPage); });
        connect(m_previous, &QPushButton::clicked, this, [this] { showPage(m_start - kPage); });
        connect(&m_progress, &QTimer::timeout, this, [this] {
            const auto size = m_transfer->total.load();
            const auto bytes = m_transfer->received.load();
            m_status->setText(tr("Downloading for %1 · %2").arg(m_target,
                    size > 0 ? tr("%1%").arg(bytes * 100 / size) :
                               tr("%1 KB").arg(bytes / 1024)));
        });
        m_art.setMaxThreadCount(2);
        showPage(0);
    }

    ~Panel() override {
        if (m_transfer) {
            m_transfer->cancelled = true;
        }
        ++(*m_artPage);
        m_art.waitForDone();
        m_workers.waitForDone();
    }

    void onShow() override {
        if (!m_started) {
            reload();
        }
    }
    void setFocus() override {
        m_query->setFocus();
    }
    bool hasFocus() const override {
        return m_query->hasFocus() || m_results->hasFocus();
    }

  private:
    void reload() {
        m_started = true;
        const auto generation = ++m_reload;
        m_count->setText(tr("Indexing…"));
        auto* watcher = new QFutureWatcher<Collection>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            if (generation != m_reload) {
                return;
            }
            m_data = watcher->result();
            m_matches.clear();
            showPage(0);
            const QSignalBlocker blocker(m_category);
            while (m_category->count() > 3) {
                m_category->removeItem(3);
            }
            m_category->addItems(m_data.charts.keys());
            if (!m_transfer) {
                m_status->setText(m_data.error.isEmpty() ?
                        tr("Drag a track to an empty deck to load it paused") : m_data.error);
            }
            search();
        });
        watcher->setFuture(QtConcurrent::run(&m_workers, collect, m_library->dbConnectionPool(), m_catalog));
    }

    void search() {
        const auto generation = ++m_search;
        m_debounce.stop();
        const int mode = m_category->currentIndex();
        discover::Filter filter{m_query->text(), m_region->currentData().toString(),
                m_hints, mode == 2, mode == 1};
        auto* watcher = new QFutureWatcher<QVector<int>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation] {
            watcher->deleteLater();
            if (generation == m_search) {
                m_matches = watcher->result();
                showPage(0);
            }
        });
        const auto chart = m_data.charts.value(m_category->currentText());
        watcher->setFuture(QtConcurrent::run(&m_workers, [songs = m_data.songs, filter, chart] {
            auto ranked = discover::rank(songs, filter);
            if (!chart.isEmpty()) {
                const QSet<int> valid(ranked.cbegin(), ranked.cend());
                ranked.clear();
                for (int index : chart) {
                    if (valid.contains(index)) {
                        ranked.append(index);
                    }
                }
            }
            return ranked;
        }));
    }

    void showPage(int start) {
        const auto page = ++m_page;
        *m_artPage = page;
        m_start = qMax(0, start);
        m_visible.clear();
        m_results->clear();
        const int end = qMin<int>(m_matches.size(), m_start + kPage);
        m_previous->setEnabled(m_start > 0);
        m_next->setEnabled(end < m_matches.size());
        m_count->setText(end ? tr("%1–%2 of %3").arg(m_start + 1).arg(end).arg(m_matches.size())
                             : tr("No matches"));
        for (int i = m_start; i < end; ++i) {
            const auto& song = m_data.songs.at(m_matches.at(i));
            int row = m_visible.size();
            m_visible.append(song);
            QPixmap tile(52, 52);
            tile.fill(QColor::fromHsv(qHash(song.title) % 360, 135, 128));
            QPainter painter(&tile);
            painter.setPen(Qt::white);
            painter.drawText(tile.rect(), Qt::AlignCenter, song.title.left(2).toUpper());
            painter.end();
            QStringList detail{song.artist, song.album};
            if (song.bpm > 0) {
                detail << tr("%1 BPM").arg(song.bpm, 0, 'f', 1);
            }
            detail << (song.asset.isEmpty() ? QFileInfo(song.path).suffix().toUpper() + tr(" · Local")
                                           : tr("MP3 · Download on drop"));
            detail.removeAll("");
            auto* item = new QListWidgetItem(QIcon(tile), song.title + "\n" + detail.join("   ·   "), m_results);
            item->setSizeHint({100, 60});
            if (m_icons.contains(song.path)) {
                item->setIcon(m_icons.value(song.path));
                continue;
            }
            auto* watcher = new QFutureWatcher<QImage>(this);
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, page, row] {
                watcher->deleteLater();
                if (m_page == page && !watcher->result().isNull()) {
                    QIcon icon(QPixmap::fromImage(watcher->result()));
                    m_results->item(row)->setIcon(icon);
                    if (m_icons.size() >= 200) {
                        m_icons.clear();
                    }
                    m_icons.insert(m_visible.at(row).path, icon);
                }
            });
            watcher->setFuture(QtConcurrent::run(&m_art, [song, token = m_artPage, page] {
                return token->load() == page ? cover(song) : QImage();
            }));
        }
    }

    void resetHints() {
        ++m_search;
        m_hints.clear();
        m_note->hide();
        if (m_reply) {
            m_reply->abort();
        }
        m_debounce.start(85);
    }

    void ask() {
        const auto query = m_query->text().trimmed();
        if (query.isEmpty() || m_reply) {
            m_query->setFocus();
            return;
        }
        const bool claude = m_provider->currentIndex() == 1;
        auto& key = m_keys[claude];
        if (key.isEmpty()) {
            key = QInputDialog::getText(this, tr("Session API key"),
                    tr("%1 API key for this session").arg(m_provider->currentText()),
                    QLineEdit::Password).trimmed().toUtf8();
            if (key.isEmpty()) {
                return;
            }
        }
        QNetworkRequest request(QUrl(claude ? "https://api.anthropic.com/v1/messages"
                                           : "https://api.openai.com/v1/responses"));
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(30000);
        if (claude) {
            request.setRawHeader("x-api-key", key);
            request.setRawHeader("anthropic-version", "2023-06-01");
        } else {
            request.setRawHeader("Authorization", "Bearer " + key);
        }
        auto model = claude ? qEnvironmentVariable("MIXXX_CLAUDE_MODEL", "claude-sonnet-4-6")
                            : qEnvironmentVariable("MIXXX_OPENAI_MODEL", "gpt-4.1-mini");
        const auto body = discover::requestBody(claude, model, query);
        m_reply = m_network.post(request, QJsonDocument(body).toJson());
        m_ask->setEnabled(false);
        m_note->setText(tr("Finding possible titles…"));
        m_note->show();
        connect(m_reply, &QNetworkReply::finished, this, [this, claude] {
            auto* reply = m_reply;
            m_reply = nullptr;
            reply->deleteLater();
            m_ask->setEnabled(true);
            if (reply->error() == QNetworkReply::OperationCanceledError) {
                return;
            }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status != 200 || reply->error() != QNetworkReply::NoError) {
                if (status == 401 || status == 403) {
                    m_keys[claude].clear();
                }
                m_note->setText(tr("AI unavailable (HTTP %1). Local search is still active.").arg(status));
                return;
            }
            m_hints = discover::readHints(claude, QJsonDocument::fromJson(reply->readAll()).object());
            m_note->setText(m_hints.isEmpty() ? tr("No suggestions. Try another clue.")
                                              : tr("Possible titles · %1").arg(m_hints.join("   /   ")));
            search();
        });
    }

    bool available(const QString& group) const {
        auto* player = m_players->getPlayer(group);
        return player && !player->getLoadedTrack() && ControlObject::get(ConfigKey(group, "play")) <= 0;
    }

    void load(const Song& song, const QString& group) {
        if (!available(group)) {
            m_status->setText(tr("Choose an empty, stopped deck"));
            return;
        }
        if (song.asset.isEmpty()) {
            m_library->slotLoadLocationToPlayer(song.path, group, false);
            return;
        }
        if (m_transfer) {
            m_status->setText(tr("Wait for the current download or cancel it"));
            return;
        }
        auto* watcher = new QFutureWatcher<QString>(this);
        m_target = group;
        auto* player = m_players->getPlayer(group);
        connect(player, &BaseTrackPlayer::loadingTrack, watcher, [this] { m_target.clear(); });
        connect(player, &BaseTrackPlayer::trackUnloaded, watcher, [this] { m_target.clear(); });
        connect(player, &BaseTrackPlayer::newTrackLoaded, watcher, [this] { m_target.clear(); });
        m_transfer = std::make_shared<discover::Transfer>();
        m_progress.start(150);
        m_cancel->show();
        m_status->setText(tr("Preparing %1…").arg(song.title));
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, group, song, player = QPointer<BaseTrackPlayer>(player)] {
            if (player) {
                disconnect(player, nullptr, watcher, nullptr);
            }
            watcher->deleteLater();
            m_progress.stop();
            m_cancel->hide();
            const bool cancelled = m_transfer->cancelled.load();
            m_transfer.reset();
            if (cancelled) {
                m_status->setText(tr("Canceled"));
            } else if (!watcher->result().isEmpty()) {
                m_status->setText(watcher->result());
            } else if (!player || m_target != group || !available(group)) {
                m_status->setText(tr("Deck changed. Saved in Downloads/Mixxx. Drag again to load."));
            } else {
                m_status->setText(tr("Saved · %1").arg(song.title));
                for (auto& entry : m_data.songs) {
                    if (entry.path == song.path) {
                        entry.asset.clear();
                        break;
                    }
                }
                showPage(m_start);
                m_library->slotLoadLocationToPlayer(song.path, group, false);
            }
        });
        watcher->setFuture(QtConcurrent::run(&m_workers, [song, job = m_transfer] {
            return job->fetch(song.asset, song.path, [](const QString& path) {
                SoundSourceProxy proxy(Track::newTemporary(path));
                auto source = proxy.openAudioSource();
                return source && source->frameLength() > 0 && source->verifyReadable();
            });
        }));
    }

    Library* const m_library;
    PlayerManager* const m_players;
    QLineEdit* const m_query = new QLineEdit;
    QComboBox* const m_provider = new QComboBox;
    QPushButton* const m_ask = new QPushButton(tr("Ask AI"));
    QComboBox* const m_region = new QComboBox;
    QComboBox* const m_category = new QComboBox;
    QLabel* const m_count = new QLabel;
    QPushButton* const m_previous = new QPushButton(tr("Previous"));
    QPushButton* const m_next = new QPushButton(tr("Next"));
    QLabel* const m_note = new QLabel;
    Results* const m_results = new Results;
    QLabel* const m_status = new QLabel;
    QPushButton* const m_cancel = new QPushButton(tr("Cancel"));
    QTimer m_progress, m_debounce;
    QThreadPool m_workers, m_art;
    QNetworkAccessManager m_network;
    QNetworkReply* m_reply = nullptr;
    QByteArray m_keys[2]{qgetenv("OPENAI_API_KEY"), qgetenv("ANTHROPIC_API_KEY")};
    QStringList m_hints;
    QString m_catalog, m_target;
    Collection m_data;
    QVector<int> m_matches;
    QVector<Song> m_visible;
    QHash<QString, QIcon> m_icons;
    std::shared_ptr<discover::Transfer> m_transfer;
    std::shared_ptr<std::atomic_int> m_artPage = std::make_shared<std::atomic_int>(0);
    static constexpr int kPage = 40;
    int m_reload = 0, m_search = 0, m_page = 0, m_start = 0;
    bool m_started = false;
};
}

DiscoverFeature::DiscoverFeature(Library* library, UserSettingsPointer config, PlayerManager* players)
        : LibraryFeature(library, config, QStringLiteral("autodj")),
          m_tree(new TreeItemModel(this)),
          m_players(players) {
}

QVariant DiscoverFeature::title() {
    return tr("Discover");
}

TreeItemModel* DiscoverFeature::sidebarModel() const {
    return m_tree;
}

void DiscoverFeature::bindLibraryWidget(WLibrary* widget, KeyboardEventFilter*) {
    widget->registerView("Discover", new Panel(m_pLibrary, m_players));
}

void DiscoverFeature::activate() {
    emit switchToView("Discover");
    emit disableSearch();
    emit enableCoverArtDisplay(false);
}
