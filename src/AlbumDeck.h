#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

// The shuffled play order. Every album on the server is played once per
// "round" before any album repeats.
class AlbumDeck
{
public:
    // Bring the deck in line with the server's current album list: albums that
    // disappeared are dropped, new ones are inserted at random positions in the
    // part of the deck that hasn't been played yet.
    void sync(const QStringList &serverIds);

    // Takes the next album off the top, starting a new round when the deck is empty.
    QString draw();
    // Puts an album back on top (used when loading it failed for network reasons).
    void undoDraw(const QString &id);
    // Takes a chosen album out of this round (it counts as played).
    void take(const QString &id);
    // Puts an album that wasn't finished back at a random place among this round's
    // unplayed albums (it no longer counts as played).
    void putBack(const QString &id);
    void startNewRound();

    bool isEmpty() const { return m_all.isEmpty(); }
    int total() const { return int(m_all.size()); }
    int played() const { return int(m_all.size() - m_remaining.size()); }
    int round() const { return m_round; }
    QStringList allIds() const { return m_all; }

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);

private:
    QStringList m_all;        // every album on the server
    QStringList m_remaining;  // this round's albums not played yet, in play order
    QString m_last;           // last album drawn, so a new round doesn't start with it
    int m_round = 0;
};
