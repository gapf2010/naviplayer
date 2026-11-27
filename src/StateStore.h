#pragma once

#include "AlbumDeck.h"
#include "Types.h"

#include <QString>

struct PlaybackState {
    Album album;          // a copy, so the window can show it even before the server answers
    int trackIndex = 0;
    qint64 positionMs = 0;
    bool wasPlaying = false;
    QString upNext;       // album chosen with "Play next", if any
};

// Saves and restores everything needed to carry on after a restart.
// The file is written atomically (QSaveFile), so a crash or power cut
// mid-write leaves the previous version intact.
namespace StateStore {
QString filePath();
bool load(AlbumDeck &deck, PlaybackState &state);
bool save(const AlbumDeck &deck, const PlaybackState &state);
}
