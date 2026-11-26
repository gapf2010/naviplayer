#include "LocalLibrary.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <memory>

// TagLib 2.x. Its headers live in a taglib/ folder; pkg-config adds that folder
// itself to the include path, TagLib's CMake package may not.
#if __has_include(<taglib/fileref.h>)
#include <taglib/audioproperties.h>
#include <taglib/fileref.h>
#include <taglib/tag.h>
#include <taglib/tfile.h>
#include <taglib/tpropertymap.h>
#include <taglib/tvariant.h>
#else
#include <audioproperties.h>
#include <fileref.h>
#include <tag.h>
#include <tfile.h>
#include <tpropertymap.h>
#include <tvariant.h>
#endif

namespace {

constexpr int kCacheVersion = 1;

QString toQString(const TagLib::String &s)
{
    return QString::fromStdString(s.to8Bit(true)).trimmed();
}

QString firstValue(const TagLib::PropertyMap &props, const char *key)
{
    const auto it = props.find(key);
    if (it == props.end() || it->second.isEmpty())
        return QString();
    return toQString(it->second.front());
}

TagLib::FileRef openFile(const QString &path, bool readAudioProperties)
{
#ifdef Q_OS_WIN
    return TagLib::FileRef(reinterpret_cast<const wchar_t *>(path.utf16()), readAudioProperties,
                           TagLib::AudioProperties::Fast);
#else
    const QByteArray name = QFile::encodeName(path);
    return TagLib::FileRef(name.constData(), readAudioProperties, TagLib::AudioProperties::Fast);
#endif
}

QString normalize(const QString &s)
{
    return s.simplified().toCaseFolded();
}

} // namespace

// ---------------------------------------------------------------- setup

LocalLibrary::LocalLibrary(QObject *parent)
    : QObject(parent)
{
    loadCache();
}

LocalLibrary::~LocalLibrary()
{
    if (m_thread) {
        m_cancel = true;
        m_thread->wait();
        delete m_thread;
    }
}

QStringList LocalLibrary::fileExtensions()
{
    return {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"),
            QStringLiteral("oga"), QStringLiteral("opus")};
}

QString LocalLibrary::albumKey(const QString &artist, const QString &album)
{
    return normalize(artist) + QLatin1Char('|') + normalize(album);
}

void LocalLibrary::setFolders(const QStringList &folders)
{
    QStringList clean;
    for (const QString &f : folders) {
        const QString c = QDir::cleanPath(f);
        if (!c.isEmpty() && !clean.contains(c))
            clean.append(c);
    }
    m_folders = clean;
    rebuildAlbums(); // drops albums from folders that were removed; rescan() finds new ones
}

bool LocalLibrary::isUnderFolders(const QString &path) const
{
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    for (const QString &f : m_folders) {
        const QString prefix = f.endsWith(QLatin1Char('/')) ? f : f + QLatin1Char('/');
        if (path.startsWith(prefix, cs))
            return true;
    }
    return false;
}

QSet<QString> LocalLibrary::albumKeys() const
{
    QSet<QString> keys;
    for (const QString &k : m_keys)
        keys.insert(k);
    return keys;
}

// ---------------------------------------------------------------- scanning

void LocalLibrary::rescan()
{
    if (m_thread) {
        m_rescanPending = true; // run again when the current scan ends
        return;
    }
    if (m_folders.isEmpty()) {
        if (!m_cache.isEmpty()) {
            m_cache.clear();
            saveCache();
        }
        rebuildAlbums();
        emit scanFinished();
        return;
    }

    emit scanStarted();
    m_cancel = false;
    auto result = std::make_shared<Cache>();
    const QStringList folders = m_folders;
    const Cache old = m_cache;

    m_thread = QThread::create([this, result, folders, old] {
        auto progress = [this](int n) {
            QMetaObject::invokeMethod(this, [this, n] { emit scanProgress(n); }, Qt::QueuedConnection);
        };
        *result = scan(folders, old, progress, m_cancel);
    });
    connect(m_thread, &QThread::finished, this, [this, result] {
        m_thread->deleteLater();
        m_thread = nullptr;
        if (!m_cancel) {
            m_cache = *result;
            saveCache();
            rebuildAlbums();
        }
        emit scanFinished();
        if (m_rescanPending) {
            m_rescanPending = false;
            rescan();
        }
    });
    m_thread->start(QThread::LowPriority);
}

LocalLibrary::Cache LocalLibrary::scan(const QStringList &folders, const Cache &old,
                                       const std::function<void(int)> &progress,
                                       const std::atomic_bool &cancel)
{
    const QStringList exts = fileExtensions();
    Cache out;
    int count = 0;
    for (const QString &root : folders) {
        QDirIterator it(root, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (cancel)
                return out;
            const QString path = it.next();
            const QFileInfo fi = it.fileInfo();
            if (!exts.contains(fi.suffix().toLower()) || out.contains(path))
                continue;

            const qint64 size = fi.size();
            const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
            const auto cached = old.constFind(path);
            if (cached != old.cend() && cached->size == size && cached->mtime == mtime) {
                out.insert(path, *cached);
            } else {
                FileInfo info = readTags(path);
                info.size = size;
                info.mtime = mtime;
                out.insert(path, info);
            }
            if (++count % 200 == 0)
                progress(count);
        }
    }
    progress(count);
    return out;
}

LocalLibrary::FileInfo LocalLibrary::readTags(const QString &path)
{
    FileInfo info;
    const TagLib::FileRef f = openFile(path, true);
    if (!f.isNull()) {
        if (const TagLib::Tag *t = f.tag()) {
            info.title = toQString(t->title());
            info.artist = toQString(t->artist());
            info.album = toQString(t->album());
            info.track = int(t->track());
            info.year = int(t->year());
        }
        if (const TagLib::File *file = f.file()) {
            const TagLib::PropertyMap props = file->properties();
            info.albumArtist = firstValue(props, "ALBUMARTIST");
            // "1" or "1/2"
            info.disc = firstValue(props, "DISCNUMBER").section(QLatin1Char('/'), 0, 0).toInt();
        }
        if (const TagLib::AudioProperties *ap = f.audioProperties())
            info.durationSec = (ap->lengthInMilliseconds() + 500) / 1000;
    }
    if (info.title.isEmpty())
        info.title = QFileInfo(path).completeBaseName();
    return info;
}

// ---------------------------------------------------------------- albums

void LocalLibrary::rebuildAlbums()
{
    // Folders like "CD1", "Disc 2" belong to the album in the folder above.
    static const QRegularExpression discFolder(QStringLiteral("^(cd|disc|disk)[\\s._-]*\\d+$"),
                                               QRegularExpression::CaseInsensitiveOption);
    struct Group {
        QString name;
        QString folder;
        QString albumArtist;
        QStringList paths;
    };
    QHash<QString, Group> groups;

    for (auto it = m_cache.cbegin(); it != m_cache.cend(); ++it) {
        const QString &path = it.key();
        if (!isUnderFolders(path))
            continue;
        const FileInfo &f = it.value();

        const QFileInfo dirInfo(QFileInfo(path).absolutePath());
        QString albumDir = dirInfo.absoluteFilePath();
        if (discFolder.match(dirInfo.fileName()).hasMatch())
            albumDir = dirInfo.absolutePath();

        // With an album artist tag, group by it and the album title (keeps
        // multi-disc albums together wherever the discs are). Without one, a
        // compilation's tracks have different artists, so group by folder.
        QString key;
        if (!f.album.isEmpty() && !f.albumArtist.isEmpty())
            key = QStringLiteral("t:") + albumKey(f.albumArtist, f.album);
        else if (!f.album.isEmpty())
            key = QStringLiteral("d:") + albumDir + QLatin1Char('|') + normalize(f.album);
        else
            key = QStringLiteral("d:") + albumDir;

        Group &g = groups[key];
        if (g.paths.isEmpty()) {
            g.name = f.album.isEmpty() ? QFileInfo(albumDir).fileName() : f.album;
            g.folder = albumDir;
            g.albumArtist = f.albumArtist;
        }
        g.paths.append(path);
    }

    m_albums.clear();
    m_keys.clear();
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        const Group &g = it.value();
        Album a;
        a.id = QStringLiteral("local:")
               + QString::fromLatin1(
                   QCryptographicHash::hash(it.key().toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
        a.name = g.name;
        a.folder = g.folder;

        QSet<QString> artists;
        for (const QString &path : g.paths) {
            const FileInfo f = m_cache.value(path);
            Song s;
            s.id = path;
            s.path = path;
            s.title = f.title;
            s.artist = f.artist;
            s.durationSec = f.durationSec;
            s.track = f.track;
            s.disc = f.disc;
            a.songs.append(s);
            if (!f.artist.isEmpty())
                artists.insert(f.artist);
            a.year = qMax(a.year, f.year);
        }
        if (!g.albumArtist.isEmpty())
            a.artist = g.albumArtist;
        else if (artists.size() == 1)
            a.artist = *artists.cbegin();
        else if (artists.size() > 1)
            a.artist = tr("Various Artists");

        std::sort(a.songs.begin(), a.songs.end(), [](const Song &x, const Song &y) {
            const int dx = qMax(1, x.disc), dy = qMax(1, y.disc);
            if (dx != dy)
                return dx < dy;
            if (x.track != y.track)
                return x.track < y.track;
            return x.path < y.path;
        });

        m_keys.insert(a.id, albumKey(a.artist, a.name));
        m_albums.insert(a.id, a);
    }
}

QImage LocalLibrary::cover(const Album &a) const
{
    // 1. An image file next to the music.
    if (!a.folder.isEmpty()) {
        const QFileInfoList images =
            QDir(a.folder).entryInfoList({QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
                                          QStringLiteral("*.png")},
                                         QDir::Files);
        static const QStringList preferred{QStringLiteral("cover"), QStringLiteral("folder"),
                                           QStringLiteral("front"), QStringLiteral("album"),
                                           QStringLiteral("albumart")};
        for (const QString &name : preferred) {
            for (const QFileInfo &fi : images) {
                if (fi.completeBaseName().compare(name, Qt::CaseInsensitive) == 0) {
                    const QImage img(fi.filePath());
                    if (!img.isNull())
                        return img;
                }
            }
        }
    }

    // 2. A picture embedded in the album's first file.
    if (!a.songs.isEmpty()) {
        const TagLib::FileRef f = openFile(a.songs.first().path, false);
        if (!f.isNull() && f.file()) {
            const auto pictures = f.file()->complexProperties("PICTURE");
            for (const auto &pic : pictures) {
                const auto it = pic.find("data");
                if (it == pic.end())
                    continue;
                const TagLib::ByteVector data = it->second.toByteVector();
                QImage img;
                if (img.loadFromData(reinterpret_cast<const uchar *>(data.data()), int(data.size())))
                    return img;
            }
        }
    }
    return QImage();
}

// ---------------------------------------------------------------- cache file

QString LocalLibrary::cachePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/library.json");
}

void LocalLibrary::loadCache()
{
    QFile f(cachePath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value("version").toInt() != kCacheVersion)
        return;
    const QJsonObject files = root.value("files").toObject();
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QJsonObject o = it.value().toObject();
        FileInfo fi;
        fi.size = o.value("s").toInteger();
        fi.mtime = o.value("m").toInteger();
        fi.title = o.value("t").toString();
        fi.artist = o.value("a").toString();
        fi.album = o.value("al").toString();
        fi.albumArtist = o.value("aa").toString();
        fi.track = o.value("tr").toInt();
        fi.disc = o.value("d").toInt();
        fi.year = o.value("y").toInt();
        fi.durationSec = o.value("len").toInt();
        m_cache.insert(it.key(), fi);
    }
}

void LocalLibrary::saveCache() const
{
    QJsonObject files;
    for (auto it = m_cache.cbegin(); it != m_cache.cend(); ++it) {
        const FileInfo &fi = it.value();
        files.insert(it.key(), QJsonObject{{"s", fi.size}, {"m", fi.mtime}, {"t", fi.title},
                                           {"a", fi.artist}, {"al", fi.album}, {"aa", fi.albumArtist},
                                           {"tr", fi.track}, {"d", fi.disc}, {"y", fi.year},
                                           {"len", fi.durationSec}});
    }
    QSaveFile f(cachePath());
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(QJsonObject{{"version", kCacheVersion}, {"files", files}})
                .toJson(QJsonDocument::Compact));
    f.commit();
}
