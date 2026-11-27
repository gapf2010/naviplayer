#pragma once

#include "AlbumDeck.h"
#include "SubsonicApi.h"
#include "Types.h"

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QMediaPlayer>
#include <QObject>
#include <QTimer>

#include <functional>

class LocalLibrary;
class QAudioOutput;

// The core of the app: owns the album sources (Navidrome and local folders),
// the album deck and the audio player, and carries out the commands
// (play/pause, previous/next track, next album). The window, tray icon and
// MPRIS all just call into it.
class Controller : public QObject
{
    Q_OBJECT
public:
    explicit Controller(QObject *parent = nullptr);

    void start();                  // restore saved state and connect
    void reloadCredentials();      // after the settings dialog changed the login
    void reloadLibrarySettings();  // after the settings dialog changed folders or sources

    bool isConfigured() const { return m_api.credentials().isComplete(); }
    bool hasAnySource() const;
    const Album &album() const { return m_album; }
    int trackIndex() const { return m_track; }
    bool isPlaying() const { return m_wantPlay; }
    qint64 position() const;
    qint64 duration() const;
    float volume() const;
    const AlbumDeck &deck() const { return m_deck; }
    LocalLibrary *localLibrary() const { return m_local; }
    QImage cover() const { return m_cover; }
    QString coverFilePath() const { return m_coverPath; }
    QString serverHost() const;

    // Albums currently in the rotation, for the album search.
    QList<SearchEntry> searchEntries() const;
    bool lookupEntry(const QString &albumId, SearchEntry &out) const;
    QString upNext() const { return m_upNext; }

public slots:
    void togglePlay();
    void play();
    void pause();
    void previousTrack();
    void nextTrack();
    void nextAlbum();
    void playTrackAt(int index);
    void seek(qint64 ms);
    void setVolume(float v);
    void syncLibrary();
    void startNewRound();
    void saveState();
    void playAlbumNow(const QString &albumId);
    void playAlbumNext(const QString &albumId);
    void clearUpNext();

signals:
    void albumChanged();
    void trackChanged(int index);
    void playingChanged(bool playing);
    void positionChanged(qint64 positionMs, qint64 durationMs);
    void seeked(qint64 positionMs);
    void volumeChanged(float volume);
    void coverChanged(const QImage &cover);
    void deckChanged();
    void statusChanged(const QString &text, bool ok);
    void needsConfiguration();
    void upNextChanged();

private:
    void rebuildDeck();
    void nextAlbumInternal(bool autoplay);
    void loadAlbumById(const QString &id, int track, qint64 posMs, bool autoplay, bool fromDeck);
    void albumLoaded(const Album &a, int track, qint64 posMs);
    void skipUnavailableAlbum(const QString &message);
    void setAlbum(const Album &a);
    void fetchCoverFor(const Album &a);
    void storeCover(const QString &albumId, const QImage &img);
    QString coverPathFor(const QString &albumId) const;
    void playTrack(int index, qint64 startMs, bool autoplay);
    void cancelPendingLoad();
    void applyPendingSeek();
    void scheduleRetry(const std::function<void()> &fn, const QString &what);
    void resetRetry() { m_retryDelay = 2; }
    bool hasTrack() const { return m_album.isValid() && m_track >= 0 && m_track < m_album.songs.size(); }
    bool isLocalTrack() const { return hasTrack() && !m_album.songs.at(m_track).path.isEmpty(); }
    void reportConnected();
    void loadNavidromeCache();
    void saveNavidromeCache() const;

    void onMediaStatus(QMediaPlayer::MediaStatus status);
    void onPlayerError(QMediaPlayer::Error error, const QString &message);

    SubsonicApi m_api;
    LocalLibrary *m_local = nullptr;
    AlbumDeck m_deck;
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio = nullptr;

    QList<AlbumRef> m_naviAlbums;  // last album list read from Navidrome
    bool m_naviKnown = false;      // m_naviAlbums is valid (read now or saved earlier)

    Album m_album;
    int m_track = -1;
    bool m_wantPlay = false;      // what the user asked for (the player may still be loading)
    qint64 m_lastPos = 0;
    qint64 m_pendingSeek = -1;    // applied once the stream is playing and seekable

    QImage m_cover;
    QString m_coverPath;
    QString m_upNext;             // album chosen with "Play next"
    QString m_loadingId;          // album being loaded right now

    bool m_loading = false;
    bool m_syncing = false;
    bool m_pendingNextAlbum = false;
    bool m_pendingAutoplay = false;
    quint64 m_loadToken = 0;      // ignores replies for albums the user has moved past
    quint64 m_retryGen = 0;       // cancels retries that are no longer wanted
    quint64 m_syncGen = 0;
    int m_retryDelay = 2;
    int m_trackErrors = 0;
    int m_localErrors = 0;
    int m_skipGuard = 0;

    QTimer m_saveTimer;
    QTimer m_syncTimer;
    QElapsedTimer m_idleTimer;    // how long the stream has been paused or idle
};
