#include "StateStore.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace StateStore {

QString filePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/state.json");
}

bool load(AlbumDeck &deck, PlaybackState &state)
{
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value("version").toInt() != 1)
        return false;

    deck.fromJson(root.value("deck").toObject());
    const QJsonObject cur = root.value("current").toObject();
    state.album = Album::fromJson(cur.value("album").toObject());
    state.trackIndex = cur.value("trackIndex").toInt();
    state.positionMs = cur.value("positionMs").toInteger();
    state.wasPlaying = root.value("wasPlaying").toBool();
    state.upNext = root.value("upNext").toString();
    return true;
}

bool save(const AlbumDeck &deck, const PlaybackState &state)
{
    QJsonObject cur{{"album", state.album.toJson()},
                    {"trackIndex", state.trackIndex},
                    {"positionMs", state.positionMs}};
    QJsonObject root{{"version", 1},
                     {"deck", deck.toJson()},
                     {"current", cur},
                     {"wasPlaying", state.wasPlaying},
                     {"upNext", state.upNext}};

    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return f.commit();
}

} // namespace StateStore
