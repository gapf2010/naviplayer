#include "AlbumDeck.h"

#include <QJsonArray>
#include <QRandomGenerator>
#include <QSet>

static QStringList toStringList(const QJsonValue &v)
{
    QStringList out;
    const QJsonArray arr = v.toArray();
    out.reserve(arr.size());
    for (const QJsonValue &x : arr)
        out.append(x.toString());
    return out;
}

void AlbumDeck::sync(const QStringList &serverIds)
{
    const QSet<QString> server(serverIds.cbegin(), serverIds.cend());
    const QSet<QString> known(m_all.cbegin(), m_all.cend());

    m_remaining.removeIf([&server](const QString &id) { return !server.contains(id); });

    auto *rng = QRandomGenerator::global();
    for (const QString &id : serverIds) {
        if (!known.contains(id)) {
            const int pos = int(rng->bounded(qint64(m_remaining.size()) + 1));
            m_remaining.insert(pos, id);
        }
    }
    m_all = serverIds;

    if (m_round == 0 && !m_all.isEmpty())
        startNewRound();
}

void AlbumDeck::startNewRound()
{
    m_remaining = m_all;
    auto *rng = QRandomGenerator::global();
    // Fisher-Yates shuffle
    for (qsizetype i = m_remaining.size() - 1; i > 0; --i) {
        const qsizetype j = rng->bounded(qint64(i) + 1);
        m_remaining.swapItemsAt(i, j);
    }
    // Don't start the new round with the album that just played.
    if (m_remaining.size() > 1 && m_remaining.first() == m_last) {
        const qsizetype j = 1 + rng->bounded(qint64(m_remaining.size()) - 1);
        m_remaining.swapItemsAt(0, j);
    }
    ++m_round;
}

QString AlbumDeck::draw()
{
    if (m_all.isEmpty())
        return QString();
    if (m_remaining.isEmpty())
        startNewRound();
    m_last = m_remaining.takeFirst();
    return m_last;
}

void AlbumDeck::undoDraw(const QString &id)
{
    if (!id.isEmpty() && !m_remaining.contains(id))
        m_remaining.prepend(id);
}

void AlbumDeck::take(const QString &id)
{
    m_remaining.removeAll(id);
    m_last = id;
}

void AlbumDeck::putBack(const QString &id)
{
    if (id.isEmpty() || !m_all.contains(id) || m_remaining.contains(id))
        return;
    const int pos = int(QRandomGenerator::global()->bounded(qint64(m_remaining.size()) + 1));
    m_remaining.insert(pos, id);
}

QJsonObject AlbumDeck::toJson() const
{
    return QJsonObject{{"all", QJsonArray::fromStringList(m_all)},
                       {"remaining", QJsonArray::fromStringList(m_remaining)},
                       {"last", m_last},
                       {"round", m_round}};
}

void AlbumDeck::fromJson(const QJsonObject &o)
{
    m_all = toStringList(o.value("all"));
    m_remaining = toStringList(o.value("remaining"));
    m_last = o.value("last").toString();
    m_round = o.value("round").toInt();
}
