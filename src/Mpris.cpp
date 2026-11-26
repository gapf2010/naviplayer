#include "Mpris.h"

#include "Controller.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QUrl>

namespace {
const QString kObjectPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPlayerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kServiceName = QStringLiteral("org.mpris.MediaPlayer2.naviplayer");
}

Mpris::Mpris(Controller *controller, QObject *parent)
    : QObject(parent)
    , m_c(controller)
{
    new MprisRoot(this);
    m_player = new MprisPlayer(this);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    bus.registerObject(kObjectPath, this);
    if (!bus.registerService(kServiceName))
        bus.registerService(kServiceName + QStringLiteral(".instance%1").arg(QCoreApplication::applicationPid()));

    connect(m_c, &Controller::playingChanged, this,
            [this] { notify(QStringLiteral("PlaybackStatus"), playbackStatus()); });
    auto metaChanged = [this] { notify(QStringLiteral("Metadata"), metadata()); };
    connect(m_c, &Controller::albumChanged, this, metaChanged);
    connect(m_c, &Controller::trackChanged, this, metaChanged);
    connect(m_c, &Controller::coverChanged, this, metaChanged);
    connect(m_c, &Controller::volumeChanged, this,
            [this](float v) { notify(QStringLiteral("Volume"), double(v)); });
    connect(m_c, &Controller::seeked, this,
            [this](qint64 ms) { emit m_player->Seeked(qlonglong(ms) * 1000); });
}

QString Mpris::playbackStatus() const
{
    if (!m_c->album().isValid() || m_c->trackIndex() < 0)
        return QStringLiteral("Stopped");
    return m_c->isPlaying() ? QStringLiteral("Playing") : QStringLiteral("Paused");
}

QDBusObjectPath Mpris::trackPath() const
{
    const Album &a = m_c->album();
    const int i = m_c->trackIndex();
    if (!a.isValid() || i < 0 || i >= a.songs.size())
        return QDBusObjectPath(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
    const QString key = a.id + QLatin1Char('/') + a.songs.at(i).id;
    const size_t h = qHash(key);
    return QDBusObjectPath(QStringLiteral("/org/naviplayer/track/t%1").arg(quint64(h)));
}

QVariantMap Mpris::metadata() const
{
    QVariantMap m;
    m.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(trackPath()));
    const Album &a = m_c->album();
    const int i = m_c->trackIndex();
    if (!a.isValid() || i < 0 || i >= a.songs.size())
        return m;

    const Song &s = a.songs.at(i);
    m.insert(QStringLiteral("mpris:length"), qlonglong(m_c->duration()) * 1000);
    m.insert(QStringLiteral("xesam:title"), s.title);
    m.insert(QStringLiteral("xesam:artist"), QStringList{s.artist.isEmpty() ? a.artist : s.artist});
    m.insert(QStringLiteral("xesam:album"), a.name);
    m.insert(QStringLiteral("xesam:albumArtist"), QStringList{a.artist});
    m.insert(QStringLiteral("xesam:trackNumber"), i + 1);
    if (!m_c->coverFilePath().isEmpty())
        m.insert(QStringLiteral("mpris:artUrl"), QUrl::fromLocalFile(m_c->coverFilePath()).toString());
    return m;
}

void Mpris::notify(const QString &property, const QVariant &value)
{
    QDBusMessage msg = QDBusMessage::createSignal(kObjectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
    QVariantMap changed;
    changed.insert(property, value);
    msg << kPlayerIface << changed << QStringList();
    QDBusConnection::sessionBus().send(msg);
}

// ---------------------------------------------------------------- org.mpris.MediaPlayer2

MprisRoot::MprisRoot(Mpris *parent)
    : QDBusAbstractAdaptor(parent)
    , m_m(parent)
{
}

QString MprisRoot::identity() const
{
    return QGuiApplication::applicationDisplayName();
}

QString MprisRoot::desktopEntry() const
{
    return QGuiApplication::desktopFileName();
}

void MprisRoot::Raise()
{
    emit m_m->raiseRequested();
}

void MprisRoot::Quit()
{
    emit m_m->quitRequested();
}

// ---------------------------------------------------------------- org.mpris.MediaPlayer2.Player

MprisPlayer::MprisPlayer(Mpris *parent)
    : QDBusAbstractAdaptor(parent)
    , m_m(parent)
{
}

double MprisPlayer::volume() const
{
    return m_m->controller()->volume();
}

void MprisPlayer::setVolume(double v)
{
    m_m->controller()->setVolume(float(qBound(0.0, v, 1.0)));
}

qlonglong MprisPlayer::position() const
{
    return qlonglong(m_m->controller()->position()) * 1000;
}

void MprisPlayer::Next() { m_m->controller()->nextTrack(); }
void MprisPlayer::Previous() { m_m->controller()->previousTrack(); }
void MprisPlayer::Pause() { m_m->controller()->pause(); }
void MprisPlayer::PlayPause() { m_m->controller()->togglePlay(); }
void MprisPlayer::Stop() { m_m->controller()->pause(); }
void MprisPlayer::Play() { m_m->controller()->play(); }
void MprisPlayer::OpenUri(const QString &) {}

void MprisPlayer::Seek(qlonglong offset)
{
    Controller *c = m_m->controller();
    const qint64 target = c->position() + offset / 1000;
    if (target > c->duration())
        c->nextTrack();
    else
        c->seek(qMax<qint64>(0, target));
}

void MprisPlayer::SetPosition(const QDBusObjectPath &trackId, qlonglong pos)
{
    Controller *c = m_m->controller();
    if (trackId.path() != m_m->trackPath().path())
        return;
    const qint64 ms = pos / 1000;
    if (ms < 0 || ms > c->duration())
        return;
    c->seek(ms);
}
