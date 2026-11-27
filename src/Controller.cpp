#include "Controller.h"

#include "AppSettings.h"
#include "LocalLibrary.h"
#include "StateStore.h"

#include <QAudioOutput>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

namespace {
// The player's source without the query (which holds the login token), for logs.
QString loggableSource(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.adjusted(QUrl::RemoveQuery).toString();
}

const char *errorKindName(ApiError::Kind k)
{
    switch (k) {
    case ApiError::None: return "none";
    case ApiError::Network: return "network";
    case ApiError::Auth: return "login";
    case ApiError::NotFound: return "not found";
    case ApiError::Server: return "server";
    case ApiError::Parse: return "bad reply";
    }
    return "?";
}

constexpr int kSaveIntervalMs = 10 * 1000;           // a crash loses at most this much position
constexpr int kSyncIntervalMs = 6 * 60 * 60 * 1000;  // re-read the album list every 6 hours
constexpr int kSyncRetryMs = 60 * 1000;
constexpr qint64 kResumeRewindMs = 2000;
constexpr qint64 kStaleStreamMs = 30 * 1000;         // reopen the stream after a pause longer than this
constexpr int kCoverSize = 600;
}

Controller::Controller(QObject *parent)
    : QObject(parent)
{
    m_local = new LocalLibrary(this);
    connect(m_local, &LocalLibrary::scanStarted, this,
            [this] { emit statusChanged(tr("Scanning your music folders…"), true); });
    connect(m_local, &LocalLibrary::scanProgress, this, [this](int files) {
        emit statusChanged(tr("Scanning your music folders… %1 files").arg(files), true);
    });
    connect(m_local, &LocalLibrary::scanFinished, this, [this] {
        if (AppSettings::albumSource() != QLatin1String("navidrome") && !m_local->folders().isEmpty())
            emit statusChanged(tr("%n local album(s) found", "", m_local->albumCount()), true);
        rebuildDeck();
    });

    m_audio = new QAudioOutput(this);
    m_audio->setVolume(AppSettings::volume());
    m_player = new QMediaPlayer(this);
    m_player->setAudioOutput(m_audio);

    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        // Only trust positions reported while actually playing. When the player
        // stops, fails or reloads it reports 0, which must not overwrite the
        // position we want to resume from.
        if (m_pendingSeek < 0 && m_player->playbackState() == QMediaPlayer::PlayingState)
            m_lastPos = p;
        emit positionChanged(position(), duration());
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
        if (s == QMediaPlayer::PlayingState)
            applyPendingSeek();
    });
    connect(m_player, &QMediaPlayer::durationChanged, this,
            [this](qint64) { emit positionChanged(position(), duration()); });
    connect(m_player, &QMediaPlayer::seekableChanged, this, [this](bool seekable) {
        if (seekable)
            applyPendingSeek();
    });
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, &Controller::onMediaStatus);
    connect(m_player, &QMediaPlayer::errorOccurred, this, &Controller::onPlayerError);

    m_saveTimer.setInterval(kSaveIntervalMs);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] {
        if (m_wantPlay)
            saveState();
    });
    m_saveTimer.start();

    m_syncTimer.setInterval(kSyncIntervalMs);
    connect(&m_syncTimer, &QTimer::timeout, this, &Controller::syncLibrary);
    m_syncTimer.start();
}

// ---------------------------------------------------------------- startup

void Controller::start()
{
    m_api.setCredentials(AppSettings::credentials());
    m_local->setFolders(AppSettings::localFolders());
    loadNavidromeCache();

    PlaybackState st;
    StateStore::load(m_deck, st);
    m_upNext = st.upNext;
    emit deckChanged();
    emit upNextChanged();

    // Show the album we were on straight away, even before the server answers.
    if (st.album.isValid() && !st.album.songs.isEmpty()) {
        setAlbum(st.album);
        m_track = qBound(0, st.trackIndex, int(st.album.songs.size()) - 1);
        m_lastPos = qMax<qint64>(0, st.positionMs - kResumeRewindMs);
        m_wantPlay = st.wasPlaying && AppSettings::resumePlaying();
        emit trackChanged(m_track);
        emit playingChanged(m_wantPlay);
        emit positionChanged(m_lastPos, duration());
    }

    if (!hasAnySource()) {
        emit statusChanged(tr("No music yet. Open Settings to add a music folder or your Navidrome server."), false);
        emit needsConfiguration();
        return;
    }

    rebuildDeck();
    syncLibrary();
    if (m_album.isValid())
        loadAlbumById(m_album.id, m_track, m_lastPos, m_wantPlay, false);
    else
        nextAlbumInternal(AppSettings::resumePlaying());
}

bool Controller::hasAnySource() const
{
    const QString source = AppSettings::albumSource();
    return (source != QLatin1String("local") && isConfigured())
           || (source != QLatin1String("navidrome") && !m_local->folders().isEmpty());
}

void Controller::reloadCredentials()
{
    const SubsonicApi::Credentials old = m_api.credentials();
    const SubsonicApi::Credentials now = AppSettings::credentials();
    m_api.setCredentials(now);

    cancelPendingLoad();
    ++m_retryGen;
    resetRetry();
    m_syncing = false;
    ++m_syncGen;

    const bool sameServer = old.baseUrl == now.baseUrl && old.user == now.user;
    if (!sameServer) {
        // A different library: the old server's album ids mean nothing here.
        m_naviAlbums.clear();
        m_naviKnown = true;
        saveNavidromeCache();
        if (m_album.isValid() && !m_album.isLocal()) {
            m_player->stop();
            m_player->setSource(QUrl());
            m_album = Album();
            m_track = -1;
            m_wantPlay = false;
            m_cover = QImage();
            m_coverPath.clear();
            emit albumChanged();
            emit coverChanged(m_cover);
            emit playingChanged(false);
        }
    }
    rebuildDeck();
    if (!hasAnySource())
        return;

    syncLibrary();
    if (!m_album.isValid()) {
        if (!m_loading && !m_pendingNextAlbum)
            nextAlbumInternal(true);
    } else if (hasTrack() && !isLocalTrack() && (m_wantPlay || m_player->error() != QMediaPlayer::NoError))
        playTrack(m_track, position(), m_wantPlay);
}

void Controller::reloadLibrarySettings()
{
    m_local->setFolders(AppSettings::localFolders());
    rebuildDeck();
    if (!hasAnySource())
        return;
    syncLibrary();
    if (!m_album.isValid() && !m_loading && !m_pendingNextAlbum)
        nextAlbumInternal(true);
}

// ---------------------------------------------------------------- library

void Controller::syncLibrary()
{
    const QString source = AppSettings::albumSource();
    if (source != QLatin1String("navidrome"))
        m_local->rescan();
    if (source == QLatin1String("local") || m_syncing || !isConfigured())
        return;

    m_syncing = true;
    const quint64 gen = ++m_syncGen;
    m_api.fetchAllAlbums([this, gen](const ApiError &e, const QList<AlbumRef> &albums) {
        if (gen != m_syncGen)
            return;
        m_syncing = false;
        if (!e.ok()) {
            if (e.kind == ApiError::Auth) {
                emit statusChanged(tr("Login failed: %1. Check Settings.").arg(e.message), false);
                return;
            }
            if (m_pendingNextAlbum)
                emit statusChanged(tr("Can't reach the server. Retrying in a minute…"), false);
            QTimer::singleShot(kSyncRetryMs, this, &Controller::syncLibrary);
            return;
        }
        m_naviAlbums = albums;
        m_naviKnown = true;
        saveNavidromeCache();
        rebuildDeck();
    });
}

// Puts together the album ids from the sources in use, leaving out the copy
// the user doesn't want when an album is in both places, and brings the deck
// in line with them.
void Controller::rebuildDeck()
{
    const QString source = AppSettings::albumSource();
    const QString duplicates = AppSettings::duplicatePreference();
    const bool useLocal = source != QLatin1String("navidrome");
    const bool useNavi = source != QLatin1String("local") && isConfigured();

    QSet<QString> localKeys;
    if (useLocal && useNavi && duplicates == QLatin1String("local"))
        localKeys = m_local->albumKeys();

    QStringList ids;
    QSet<QString> naviKeys;
    if (useNavi) {
        if (m_naviKnown) {
            for (const AlbumRef &r : std::as_const(m_naviAlbums)) {
                const QString key = LocalLibrary::albumKey(r.artist, r.name);
                if (localKeys.contains(key))
                    continue; // the local copy plays instead
                ids.append(r.id);
                naviKeys.insert(key);
            }
        } else {
            // The album list hasn't been read yet (first start after updating):
            // keep the Navidrome albums the deck already has.
            const QStringList known = m_deck.allIds();
            for (const QString &id : known) {
                if (!id.startsWith(QLatin1String("local:")))
                    ids.append(id);
            }
        }
    }
    if (useLocal) {
        const bool preferNavi = useNavi && m_naviKnown && duplicates == QLatin1String("navidrome");
        const QStringList localIds = m_local->albumIds();
        for (const QString &id : localIds) {
            if (preferNavi && naviKeys.contains(m_local->keyOf(id)))
                continue; // the Navidrome copy plays instead
            ids.append(id);
        }
    }

    m_deck.sync(ids);
    emit deckChanged();
    saveState();

    if (m_pendingNextAlbum) {
        if (!m_deck.isEmpty()) {
            m_pendingNextAlbum = false;
            nextAlbumInternal(m_pendingAutoplay);
        } else if (!m_syncing && !m_local->isScanning()) {
            m_pendingNextAlbum = false;
            emit statusChanged(tr("No albums found"), false);
        }
    }
}

// ---------------------------------------------------------------- album search

bool Controller::lookupEntry(const QString &albumId, SearchEntry &out) const
{
    out = SearchEntry();
    out.id = albumId;
    if (albumId.startsWith(QLatin1String("local:"))) {
        const Album a = m_local->album(albumId);
        if (!a.isValid())
            return false;
        out.name = a.name;
        out.artist = a.artist;
        out.year = a.year;
        out.local = true;
        return true;
    }
    for (const AlbumRef &r : m_naviAlbums) {
        if (r.id == albumId) {
            out.name = r.name;
            out.artist = r.artist;
            out.year = r.year;
            return true;
        }
    }
    return false;
}

QList<SearchEntry> Controller::searchEntries() const
{
    // The rotation's albums: they already follow the source and "in both places" settings.
    QHash<QString, int> navi;
    for (int i = 0; i < m_naviAlbums.size(); ++i)
        navi.insert(m_naviAlbums.at(i).id, i);

    QList<SearchEntry> out;
    const QStringList ids = m_deck.allIds();
    out.reserve(ids.size());
    for (const QString &id : ids) {
        SearchEntry e;
        e.id = id;
        if (id.startsWith(QLatin1String("local:"))) {
            const Album a = m_local->album(id);
            if (!a.isValid())
                continue;
            e.name = a.name;
            e.artist = a.artist;
            e.year = a.year;
            e.local = true;
        } else {
            const auto it = navi.constFind(id);
            if (it == navi.cend())
                continue; // Navidrome album list not read yet
            const AlbumRef &r = m_naviAlbums.at(it.value());
            e.name = r.name;
            e.artist = r.artist;
            e.year = r.year;
        }
        out.append(e);
    }
    return out;
}

void Controller::playAlbumNow(const QString &albumId)
{
    if (albumId.isEmpty())
        return;
    if (m_upNext == albumId)
        clearUpNext();
    if (m_album.isValid() && m_album.id == albumId && !m_loading) {
        playTrackAt(0); // already the current album: start it over
        return;
    }

    // The album being interrupted (or still loading) wasn't finished, so it
    // doesn't count as played: it goes back among this round's albums.
    if (m_loading && !m_loadingId.isEmpty())
        m_deck.putBack(m_loadingId);
    else if (m_album.isValid())
        m_deck.putBack(m_album.id);

    m_deck.take(albumId);
    emit deckChanged();
    cancelPendingLoad();
    m_trackErrors = 0;
    loadAlbumById(albumId, 0, 0, true, false);
}

void Controller::playAlbumNext(const QString &albumId)
{
    if (albumId.isEmpty())
        return;
    if (m_album.isValid() && m_album.id == albumId) {
        emit statusChanged(tr("That album is already playing"), true);
        return;
    }
    m_upNext = albumId;
    emit upNextChanged();
    saveState();
    SearchEntry e;
    if (lookupEntry(albumId, e))
        emit statusChanged(tr("Up next: %1").arg(e.name), true);
}

void Controller::clearUpNext()
{
    if (m_upNext.isEmpty())
        return;
    m_upNext.clear();
    emit upNextChanged();
    saveState();
}

void Controller::startNewRound()
{
    m_deck.startNewRound();
    emit deckChanged();
    saveState();
}

static QString navidromeCachePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/navidrome-albums.json");
}

void Controller::loadNavidromeCache()
{
    QFile f(navidromeCachePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
    m_naviAlbums.clear();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        AlbumRef r;
        r.id = o.value("id").toString();
        r.name = o.value("name").toString();
        r.artist = o.value("artist").toString();
        r.year = o.value("year").toInt();
        if (!r.id.isEmpty())
            m_naviAlbums.append(r);
    }
    m_naviKnown = true;
}

void Controller::saveNavidromeCache() const
{
    QJsonArray arr;
    for (const AlbumRef &r : m_naviAlbums)
        arr.append(QJsonObject{{"id", r.id}, {"name", r.name}, {"artist", r.artist}, {"year", r.year}});
    QSaveFile f(navidromeCachePath());
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    f.commit();
}

// ---------------------------------------------------------------- albums

void Controller::nextAlbum()
{
    nextAlbumInternal(true);
}

void Controller::nextAlbumInternal(bool autoplay)
{
    if (!m_upNext.isEmpty()) {
        // An album chosen with "Play next" goes before the random ones.
        const QString id = m_upNext;
        m_upNext.clear();
        emit upNextChanged();
        m_deck.take(id);
        emit deckChanged();
        loadAlbumById(id, 0, 0, autoplay, false);
        return;
    }
    if (m_deck.isEmpty()) {
        if (!hasAnySource()) {
            emit statusChanged(tr("No music yet. Open Settings to add a music folder or your Navidrome server."), false);
            return;
        }
        // The album lists haven't arrived yet; carry on once they do.
        m_pendingNextAlbum = true;
        m_pendingAutoplay = autoplay;
        m_wantPlay = autoplay;
        emit playingChanged(m_wantPlay);
        emit statusChanged(tr("Reading the album list…"), true);
        if (!m_syncing && !m_local->isScanning())
            syncLibrary();
        return;
    }
    const QString id = m_deck.draw();
    emit deckChanged();
    loadAlbumById(id, 0, 0, autoplay, true);
}

void Controller::loadAlbumById(const QString &id, int track, qint64 posMs, bool autoplay, bool fromDeck)
{
    const quint64 token = ++m_loadToken;
    ++m_retryGen;
    m_loading = true;
    m_loadingId = id;
    m_wantPlay = autoplay;
    emit playingChanged(m_wantPlay);
    emit statusChanged(tr("Loading album…"), true);

    if (id.startsWith(QLatin1String("local:"))) {
        // Already in memory; finish on the next event-loop turn like a server reply would.
        QTimer::singleShot(0, this, [this, token, id, track, posMs] {
            if (token != m_loadToken)
                return;
            m_loading = false;
            m_loadingId.clear();
            const Album a = m_local->album(id);
            if (a.isValid() && !a.songs.isEmpty())
                albumLoaded(a, track, posMs);
            else
                skipUnavailableAlbum(tr("Skipping an album that is no longer in your music folders"));
        });
        return;
    }

    m_api.fetchAlbum(id, [this, token, id, track, posMs, fromDeck](const ApiError &e, const Album &a) {
        if (token != m_loadToken)
            return; // the user has moved on
        m_loading = false;
        m_loadingId.clear();

        if (e.ok() && !a.songs.isEmpty()) {
            albumLoaded(a, track, posMs);
            return;
        }
        qWarning("naviplayer: couldn't load Navidrome album %s: %s (code %d) %s", qPrintable(id),
                 e.ok() ? "no songs" : errorKindName(e.kind), e.code, qPrintable(e.message));

        if (e.ok() || e.kind == ApiError::NotFound || e.kind == ApiError::Parse) {
            // (logged above)
            // Deleted on the server, or empty: skip it.
            skipUnavailableAlbum(tr("Skipping an album the server couldn't provide"));
            return;
        }

        if (e.kind == ApiError::Auth) {
            emit statusChanged(tr("Login failed: %1. Check Settings.").arg(e.message), false);
            return;
        }

        // Network trouble: put the album back and try again later.
        if (fromDeck) {
            m_deck.undoDraw(id);
            emit deckChanged();
        }
        scheduleRetry([this, id, track, posMs, fromDeck] {
            if (fromDeck)
                nextAlbumInternal(m_wantPlay);
            else
                loadAlbumById(id, track, posMs, m_wantPlay, false);
        }, tr("Can't reach the server"));
    });
}

void Controller::albumLoaded(const Album &a, int track, qint64 posMs)
{
    resetRetry();
    m_skipGuard = 0;
    if (m_album.id == a.id) {
        m_album = a; // refresh the saved copy
        emit albumChanged();
        if (m_cover.isNull())
            fetchCoverFor(a);
    } else {
        setAlbum(a);
    }
    const int t = qBound(0, track, int(a.songs.size()) - 1);
    playTrack(t, posMs, m_wantPlay);
    reportConnected();
}

void Controller::skipUnavailableAlbum(const QString &message)
{
    if (++m_skipGuard > 25) {
        m_skipGuard = 0;
        emit statusChanged(tr("Many albums in a row couldn't be loaded, so playback stopped"), false);
        return;
    }
    emit statusChanged(message, false);
    nextAlbumInternal(m_wantPlay);
}

void Controller::setAlbum(const Album &a)
{
    m_album = a;
    m_track = -1;
    m_cover = QImage();
    m_coverPath.clear();

    // Use the cover saved last time, if there is one, until the fresh one arrives.
    const QString cached = coverPathFor(a.id);
    if (QFile::exists(cached) && m_cover.load(cached))
        m_coverPath = cached;

    emit albumChanged();
    emit coverChanged(m_cover);
    fetchCoverFor(a);
}

QString Controller::coverPathFor(const QString &albumId) const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return dir + QStringLiteral("/cover-%1.png").arg(qHash(albumId), 0, 16);
}

void Controller::fetchCoverFor(const Album &a)
{
    if (a.isLocal()) {
        const QImage img = m_local->cover(a);
        if (!img.isNull())
            storeCover(a.id, img);
        return;
    }
    if (a.coverArt.isEmpty() || !isConfigured())
        return;
    const QString albumId = a.id;
    m_api.fetchCover(a.coverArt, kCoverSize, [this, albumId](const QImage &img) {
        if (!img.isNull() && m_album.id == albumId)
            storeCover(albumId, img);
    });
}

void Controller::storeCover(const QString &albumId, const QImage &img)
{
    m_cover = img;
    // Saved to a file so MPRIS can show it and the next start can use it offline.
    const QString path = coverPathFor(albumId);
    const QString dir = QFileInfo(path).absolutePath();
    QDir().mkpath(dir);
    const QStringList old = QDir(dir).entryList({QStringLiteral("cover-*.png")}, QDir::Files);
    for (const QString &f : old) {
        if (dir + QLatin1Char('/') + f != path)
            QFile::remove(dir + QLatin1Char('/') + f);
    }
    if (img.save(path, "PNG"))
        m_coverPath = path;
    emit coverChanged(m_cover);
}

// ---------------------------------------------------------------- tracks

void Controller::playTrack(int index, qint64 startMs, bool autoplay)
{
    if (!m_album.isValid() || index < 0 || index >= m_album.songs.size())
        return;
    ++m_retryGen;
    m_track = index;
    m_wantPlay = autoplay;
    m_lastPos = qMax<qint64>(0, startMs);
    m_pendingSeek = startMs > 0 ? startMs : -1;

    const Song &s = m_album.songs.at(index);
    m_player->stop();
    m_player->setSource(QUrl()); // so a retry of the same URL really reloads
    const bool local = m_album.isLocal();
    m_player->setSource(local ? QUrl::fromLocalFile(s.path) : m_api.streamUrl(s.id));
    if (autoplay) {
        m_idleTimer.invalidate();
        m_player->play();
        if (!local)
            m_api.scrobble(s.id, false); // "now playing"
    } else {
        m_idleTimer.start(); // the stream is open but idle
    }
    emit trackChanged(index);
    emit playingChanged(autoplay);
    emit positionChanged(position(), duration());
    saveState();
}

void Controller::playTrackAt(int index)
{
    cancelPendingLoad();
    m_trackErrors = 0;
    playTrack(index, 0, true);
}

void Controller::previousTrack()
{
    if (!hasTrack())
        return;
    cancelPendingLoad();
    m_trackErrors = 0;
    // As in most players: more than a few seconds into a track, "previous"
    // restarts it. On the album's first track it always restarts (it never
    // goes back to the previous album).
    if (m_track == 0 || position() > 3000)
        playTrack(m_track, 0, true);
    else
        playTrack(m_track - 1, 0, true);
}

void Controller::nextTrack()
{
    cancelPendingLoad();
    m_trackErrors = 0;
    if (hasTrack() && m_track + 1 < m_album.songs.size())
        playTrack(m_track + 1, 0, true);
    else
        nextAlbumInternal(true);
}

void Controller::togglePlay()
{
    if (m_wantPlay)
        pause();
    else
        play();
}

void Controller::play()
{
    if (!hasTrack()) {
        if (m_album.isValid() && !m_album.songs.isEmpty())
            playTrack(0, 0, true);
        else
            nextAlbumInternal(true);
        return;
    }
    m_wantPlay = true;
    emit playingChanged(true);
    if (m_loading)
        return; // starts once the album has loaded

    // After a long pause the server (or a proxy in front of it) has usually closed
    // the idle HTTP connection, so the player would only play what it had
    // buffered and then fail. Reopen the stream at the saved position instead.
    // (Local files don't have this problem.)
    const bool stale = !isLocalTrack() && m_idleTimer.isValid() && m_idleTimer.elapsed() > kStaleStreamMs;

    const auto status = m_player->mediaStatus();
    if (stale || m_player->source().isEmpty() || m_player->error() != QMediaPlayer::NoError
        || status == QMediaPlayer::NoMedia || status == QMediaPlayer::InvalidMedia) {
        playTrack(m_track, position(), true);
        return;
    }
    m_idleTimer.invalidate();
    m_player->play();
    saveState();
}

void Controller::pause()
{
    m_wantPlay = false;
    m_player->pause();
    m_idleTimer.start();
    emit playingChanged(false);
    saveState();
}

void Controller::seek(qint64 ms)
{
    if (!hasTrack())
        return;
    ms = qMax<qint64>(0, ms);
    m_lastPos = ms;
    // Seeking a stream that hasn't started playing yet is lost by the player,
    // so keep it until playback actually starts.
    if (m_player->source().isEmpty() || !m_player->isSeekable()
        || m_player->playbackState() != QMediaPlayer::PlayingState)
        m_pendingSeek = ms;
    else
        m_player->setPosition(ms);
    emit positionChanged(position(), duration());
    emit seeked(ms);
}

void Controller::setVolume(float v)
{
    v = qBound(0.0f, v, 1.0f);
    m_audio->setVolume(v);
    AppSettings::set("player/volume", v);
    emit volumeChanged(v);
}

float Controller::volume() const
{
    return m_audio->volume();
}

qint64 Controller::position() const
{
    return m_pendingSeek >= 0 ? m_pendingSeek : m_lastPos;
}

qint64 Controller::duration() const
{
    const qint64 d = m_player->duration();
    if (d > 0)
        return d;
    if (hasTrack())
        return qint64(m_album.songs.at(m_track).durationSec) * 1000;
    return 0;
}

QString Controller::serverHost() const
{
    return QUrl(m_api.credentials().baseUrl).host();
}

void Controller::cancelPendingLoad()
{
    ++m_loadToken;
    m_loading = false;
    m_loadingId.clear();
}

void Controller::applyPendingSeek()
{
    // Only once the player is really playing: a position set while the stream is
    // still stopped or loading is ignored, and playback would start from 0.
    if (m_pendingSeek < 0 || !m_player->isSeekable()
        || m_player->playbackState() != QMediaPlayer::PlayingState)
        return;
    const qint64 p = m_pendingSeek;
    m_pendingSeek = -1;
    m_player->setPosition(p);
    m_lastPos = p;
}

void Controller::reportConnected()
{
    if (m_album.isLocal())
        emit statusChanged(tr("Playing from %1").arg(QDir::toNativeSeparators(m_album.folder)), true);
    else
        emit statusChanged(tr("Connected to %1").arg(serverHost()), true);
}

// ---------------------------------------------------------------- player events

void Controller::onMediaStatus(QMediaPlayer::MediaStatus status)
{
    switch (status) {
    case QMediaPlayer::LoadedMedia:
    case QMediaPlayer::BufferingMedia:
        applyPendingSeek();
        break;
    case QMediaPlayer::BufferedMedia:
        applyPendingSeek();
        m_localErrors = 0;
        if (m_trackErrors > 0 || m_retryDelay > 2) {
            m_trackErrors = 0;
            resetRetry();
            reportConnected();
        }
        break;
    case QMediaPlayer::EndOfMedia: {
        if (!hasTrack())
            break;
        if (!isLocalTrack()) {
            // A dropped connection can look like the end of the file: if we stopped
            // well before the track's length, treat it as an error and resume.
            const qint64 expected = qint64(m_album.songs.at(m_track).durationSec) * 1000;
            if (expected > 10000 && m_lastPos < expected - 5000) {
                onPlayerError(QMediaPlayer::NetworkError, tr("the stream ended early"));
                break;
            }
            m_api.scrobble(m_album.songs.at(m_track).id, true);
        }
        m_trackErrors = 0;
        m_localErrors = 0;
        // Not from inside the player's own signal handler.
        QMetaObject::invokeMethod(this, &Controller::nextTrack, Qt::QueuedConnection);
        break;
    }
    default:
        break;
    }
}

void Controller::onPlayerError(QMediaPlayer::Error error, const QString &message)
{
    if (error == QMediaPlayer::NoError || !hasTrack())
        return;
    qWarning("naviplayer: playback error %d on %s track %s: %s", int(error),
             isLocalTrack() ? "local" : "Navidrome", qPrintable(loggableSource(m_player->source())),
             qPrintable(message));

    if (isLocalTrack()) {
        // A local file that can't be played won't get better by retrying: skip it.
        ++m_retryGen;
        if (++m_localErrors > 20) {
            m_localErrors = 0;
            pause();
            emit statusChanged(tr("Many files in a row couldn't be played, so playback stopped"), false);
            return;
        }
        const QString name = QFileInfo(m_album.songs.at(m_track).path).fileName();
        emit statusChanged(tr("Skipped %1 (%2)").arg(name, message), false);
        QMetaObject::invokeMethod(this, &Controller::nextTrack, Qt::QueuedConnection);
        return;
    }

    const int index = m_track;
    const qint64 pos = position();
    const quint64 gen = ++m_retryGen;

    // Ask the server whether it's reachable: if it isn't, keep retrying the same
    // track; if it is, the track itself is the problem, so skip it after a few tries.
    m_api.ping([this, gen, index, pos, message](const ApiError &e, const QString &) {
        if (gen != m_retryGen)
            return;
        if (e.ok() && ++m_trackErrors > 3) {
            m_trackErrors = 0;
            emit statusChanged(tr("Skipped a track that couldn't be played (%1)").arg(message), false);
            nextTrack();
            return;
        }
        scheduleRetry([this, index, pos] { playTrack(index, pos, m_wantPlay); },
                      e.ok() ? tr("Playback problem: %1").arg(message) : tr("Can't reach the server"));
    });
}

void Controller::scheduleRetry(const std::function<void()> &fn, const QString &what)
{
    const int delay = m_retryDelay;
    m_retryDelay = qMin(m_retryDelay * 2, 60);
    const quint64 gen = ++m_retryGen;
    emit statusChanged(tr("%1. Retrying in %2 s…").arg(what).arg(delay), false);
    QTimer::singleShot(delay * 1000, this, [this, gen, fn] {
        if (gen == m_retryGen)
            fn();
    });
}

// ---------------------------------------------------------------- state

void Controller::saveState()
{
    PlaybackState st;
    st.album = m_album;
    st.trackIndex = qMax(0, m_track);
    st.positionMs = position();
    st.wasPlaying = m_wantPlay;
    st.upNext = m_upNext;
    StateStore::save(m_deck, st);
}
