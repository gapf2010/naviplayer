#include "Controller.h"

#include "AppSettings.h"
#include "StateStore.h"

#include <QAudioOutput>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

namespace {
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

    PlaybackState st;
    StateStore::load(m_deck, st);
    emit deckChanged();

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

    if (!isConfigured()) {
        emit statusChanged(tr("Not connected. Open Settings to add your Navidrome server."), false);
        emit needsConfiguration();
        return;
    }

    syncLibrary();
    if (m_album.isValid())
        loadAlbumById(m_album.id, m_track, m_lastPos, m_wantPlay, false);
    else
        nextAlbumInternal(AppSettings::resumePlaying());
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
        // A different library: its album ids mean nothing here.
        m_player->stop();
        m_player->setSource(QUrl());
        m_deck = AlbumDeck();
        m_album = Album();
        m_track = -1;
        m_wantPlay = false;
        m_cover = QImage();
        m_coverPath.clear();
        emit albumChanged();
        emit coverChanged(m_cover);
        emit deckChanged();
        emit playingChanged(false);
        saveState();
    }
    if (!isConfigured())
        return;

    syncLibrary();
    if (!m_album.isValid())
        nextAlbumInternal(true);
    else if (hasTrack() && (m_wantPlay || m_player->error() != QMediaPlayer::NoError))
        playTrack(m_track, position(), m_wantPlay);
}

// ---------------------------------------------------------------- library

void Controller::syncLibrary()
{
    if (m_syncing || !isConfigured())
        return;
    m_syncing = true;
    const quint64 gen = ++m_syncGen;
    m_api.fetchAllAlbumIds([this, gen](const ApiError &e, const QStringList &ids) {
        if (gen != m_syncGen)
            return;
        m_syncing = false;
        if (!e.ok()) {
            if (e.kind == ApiError::Auth) {
                emit statusChanged(tr("Login failed: %1. Check Settings.").arg(e.message), false);
                return;
            }
            QTimer::singleShot(kSyncRetryMs, this, &Controller::syncLibrary);
            return;
        }
        m_deck.sync(ids);
        emit deckChanged();
        saveState();
        if (m_pendingNextAlbum) {
            m_pendingNextAlbum = false;
            nextAlbumInternal(m_pendingAutoplay);
        }
    });
}

void Controller::startNewRound()
{
    m_deck.startNewRound();
    emit deckChanged();
    saveState();
}

// ---------------------------------------------------------------- albums

void Controller::nextAlbum()
{
    nextAlbumInternal(true);
}

void Controller::nextAlbumInternal(bool autoplay)
{
    if (m_deck.isEmpty()) {
        if (m_syncing || !isConfigured()) {
            // The album list hasn't arrived yet; carry on once it does.
            m_pendingNextAlbum = true;
            m_pendingAutoplay = autoplay;
            m_wantPlay = autoplay;
            emit playingChanged(m_wantPlay);
            emit statusChanged(tr("Reading the album list…"), true);
            syncLibrary();
            return;
        }
        emit statusChanged(tr("No albums found on the server"), false);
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
    m_wantPlay = autoplay;
    emit playingChanged(m_wantPlay);
    emit statusChanged(tr("Loading album…"), true);

    m_api.fetchAlbum(id, [this, token, id, track, posMs, fromDeck](const ApiError &e, const Album &a) {
        if (token != m_loadToken)
            return; // the user has moved on
        m_loading = false;

        if (e.ok() && !a.songs.isEmpty()) {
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
            return;
        }

        if (e.ok() || e.kind == ApiError::NotFound || e.kind == ApiError::Parse) {
            // Deleted on the server, or empty: skip it.
            if (++m_skipGuard > 25) {
                m_skipGuard = 0;
                emit statusChanged(tr("Many albums in a row couldn't be loaded, so playback stopped"), false);
                return;
            }
            emit statusChanged(tr("Skipping an album the server couldn't provide"), false);
            nextAlbumInternal(m_wantPlay);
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
    if (a.coverArt.isEmpty() || !isConfigured())
        return;
    const QString albumId = a.id;
    m_api.fetchCover(a.coverArt, kCoverSize, [this, albumId](const QImage &img) {
        if (img.isNull() || m_album.id != albumId)
            return;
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
    });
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
    m_player->setSource(m_api.streamUrl(s.id));
    if (autoplay) {
        m_idleTimer.invalidate();
        m_player->play();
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
    const bool stale = m_idleTimer.isValid() && m_idleTimer.elapsed() > kStaleStreamMs;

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
        if (m_trackErrors > 0 || m_retryDelay > 2) {
            m_trackErrors = 0;
            resetRetry();
            reportConnected();
        }
        break;
    case QMediaPlayer::EndOfMedia: {
        if (!hasTrack())
            break;
        // A dropped connection can look like the end of the file: if we stopped
        // well before the track's length, treat it as an error and resume.
        const qint64 expected = qint64(m_album.songs.at(m_track).durationSec) * 1000;
        if (expected > 10000 && m_lastPos < expected - 5000) {
            onPlayerError(QMediaPlayer::NetworkError, tr("the stream ended early"));
            break;
        }
        m_api.scrobble(m_album.songs.at(m_track).id, true);
        m_trackErrors = 0;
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
    StateStore::save(m_deck, st);
}
