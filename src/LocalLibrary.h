#pragma once

#include "Types.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <atomic>
#include <functional>

class QThread;

// Albums found in the user's local music folders.
//
// Files are scanned on a background thread with TagLib. The tags are cached in
// library.json (keyed by path, size and modification time), so only the first
// scan reads every file; later ones re-read only files that changed.
class LocalLibrary : public QObject
{
    Q_OBJECT
public:
    explicit LocalLibrary(QObject *parent = nullptr);
    ~LocalLibrary() override;

    void setFolders(const QStringList &folders); // doesn't rescan by itself
    QStringList folders() const { return m_folders; }

    void rescan();
    bool isScanning() const { return m_thread != nullptr; }

    QStringList albumIds() const { return m_albums.keys(); }
    int albumCount() const { return int(m_albums.size()); }
    Album album(const QString &id) const { return m_albums.value(id); }
    // Normalized "artist|album" of every local album, to spot the same album on Navidrome.
    QSet<QString> albumKeys() const;
    QString keyOf(const QString &albumId) const { return m_keys.value(albumId); }
    QImage cover(const Album &album) const;

    static QString albumKey(const QString &artist, const QString &album);
    static QStringList fileExtensions();

signals:
    void scanStarted();
    void scanProgress(int filesSeen);
    void scanFinished();

private:
    struct FileInfo {
        qint64 size = 0;
        qint64 mtime = 0;
        QString title;
        QString artist;
        QString album;
        QString albumArtist;
        int track = 0;
        int disc = 0;
        int year = 0;
        int durationSec = 0;
    };
    using Cache = QHash<QString, FileInfo>;

    static Cache scan(const QStringList &folders, const Cache &old,
                      const std::function<void(int)> &progress, const std::atomic_bool &cancel);
    static FileInfo readTags(const QString &path);
    bool isUnderFolders(const QString &path) const;
    void rebuildAlbums();
    void loadCache();
    void saveCache() const;
    static QString cachePath();

    QStringList m_folders;
    Cache m_cache;
    QHash<QString, Album> m_albums;
    QHash<QString, QString> m_keys; // album id -> albumKey()
    QThread *m_thread = nullptr;
    bool m_rescanPending = false;
    std::atomic_bool m_cancel{false};
};
