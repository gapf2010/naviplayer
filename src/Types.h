#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <algorithm>

struct Song {
    QString id;
    QString title;
    QString artist;
    QString path;      // local file; empty for Navidrome songs
    int durationSec = 0;
    int track = 0;
    int disc = 0;
};

struct Album {
    QString id;
    QString name;
    QString artist;
    QString coverArt;
    QString folder;    // local albums: the folder the files are in
    int year = 0;
    QList<Song> songs;

    bool isValid() const { return !id.isEmpty(); }
    bool isLocal() const { return id.startsWith(QLatin1String("local:")); }

    // Uses the same keys as the Subsonic API, so fromJson() reads both
    // an API "album" object and our own saved copy.
    QJsonObject toJson() const
    {
        QJsonObject o{{"id", id}, {"name", name}, {"artist", artist},
                      {"year", year}, {"coverArt", coverArt}, {"folder", folder}};
        QJsonArray arr;
        for (const Song &s : songs) {
            arr.append(QJsonObject{{"id", s.id}, {"title", s.title}, {"artist", s.artist},
                                   {"duration", s.durationSec}, {"track", s.track},
                                   {"discNumber", s.disc}, {"path", s.path}});
        }
        o.insert("song", arr);
        return o;
    }

    static Album fromJson(const QJsonObject &o)
    {
        Album a;
        a.id = o.value("id").toString();
        a.name = o.value("name").toString();
        a.artist = o.value("artist").toString();
        a.year = o.value("year").toInt();
        a.coverArt = o.value("coverArt").toString();
        a.folder = o.value("folder").toString();
        const QJsonArray arr = o.value("song").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject s = v.toObject();
            Song song;
            song.id = s.value("id").toString();
            song.title = s.value("title").toString();
            song.artist = s.value("artist").toString();
            song.durationSec = s.value("duration").toInt();
            song.track = s.value("track").toInt();
            song.disc = s.value("discNumber").toInt();
            // Only local albums have file paths. Navidrome also sends a "path"
            // (the file's place on the server), which must not be taken for a
            // file on this computer.
            if (a.isLocal())
                song.path = s.value("path").toString();
            if (!song.id.isEmpty())
                a.songs.append(song);
        }
        // Always play in disc / track order.
        std::stable_sort(a.songs.begin(), a.songs.end(), [](const Song &x, const Song &y) {
            if (x.disc != y.disc)
                return x.disc < y.disc;
            return x.track < y.track;
        });
        return a;
    }
};

// A Navidrome album as listed by getAlbumList2: enough to spot duplicates.
struct AlbumRef {
    QString id;
    QString name;
    QString artist;
    int year = 0;
};

// An album in the rotation, as shown by the album search.
struct SearchEntry {
    QString id;
    QString name;
    QString artist;
    int year = 0;
    bool local = false;
};

struct ApiError {
    enum Kind { None, Network, Auth, NotFound, Server, Parse };
    Kind kind = None;
    int code = 0;
    QString message;
    bool ok() const { return kind == None; }
};
