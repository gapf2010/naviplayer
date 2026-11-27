#include "TrayIcon.h"

#include "AppSettings.h"
#include "Controller.h"
#include "Icons.h"

#include <QAction>
#include <QApplication>
#include <QMenu>

TrayIcon::TrayIcon(Controller *controller, QObject *parent)
    : QObject(parent)
    , m_c(controller)
    , m_tray(new QSystemTrayIcon(this))
    , m_menu(new QMenu)
    , m_playingIcon(Icons::appIcon(true))
    , m_pausedIcon(Icons::appIcon(false))
{
    m_header = m_menu->addAction(QString());
    m_header->setEnabled(false);
    m_menu->addSeparator();

    m_playAct = m_menu->addAction(tr("Play"));
    connect(m_playAct, &QAction::triggered, m_c, &Controller::togglePlay);
    QAction *prev = m_menu->addAction(tr("Previous track"));
    connect(prev, &QAction::triggered, m_c, &Controller::previousTrack);
    QAction *next = m_menu->addAction(tr("Next track"));
    connect(next, &QAction::triggered, m_c, &Controller::nextTrack);
    QAction *nextAlbum = m_menu->addAction(tr("Next album"));
    connect(nextAlbum, &QAction::triggered, m_c, &Controller::nextAlbum);
    m_menu->addSeparator();

    QAction *showWindow = m_menu->addAction(tr("Show window"));
    connect(showWindow, &QAction::triggered, this, &TrayIcon::showWindowRequested);
    QAction *find = m_menu->addAction(tr("Find album…"));
    connect(find, &QAction::triggered, this, &TrayIcon::searchRequested);
    QAction *settings = m_menu->addAction(tr("Settings…"));
    connect(settings, &QAction::triggered, this, &TrayIcon::settingsRequested);
    m_menu->addSeparator();
    QAction *quit = m_menu->addAction(tr("Quit"));
    connect(quit, &QAction::triggered, this, &TrayIcon::quitRequested);

    m_tray->setContextMenu(m_menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &TrayIcon::onActivated);

    connect(m_c, &Controller::playingChanged, this, &TrayIcon::update);
    connect(m_c, &Controller::trackChanged, this, &TrayIcon::update);
    connect(m_c, &Controller::albumChanged, this, &TrayIcon::update);
    update();
}

TrayIcon::~TrayIcon()
{
    delete m_menu;
}

void TrayIcon::show()
{
    m_tray->show();
}

void TrayIcon::onActivated(QSystemTrayIcon::ActivationReason reason)
{
    switch (reason) {
    case QSystemTrayIcon::Trigger:
        emit toggleWindowRequested();
        break;
    case QSystemTrayIcon::MiddleClick:
        if (AppSettings::middleClickPlayPause())
            m_c->togglePlay();
        break;
    default:
        break;
    }
}

void TrayIcon::update()
{
    const bool playing = m_c->isPlaying();
    m_tray->setIcon(playing ? m_playingIcon : m_pausedIcon);
    m_playAct->setText(playing ? tr("Pause") : tr("Play"));

    const Album &a = m_c->album();
    const int i = m_c->trackIndex();
    if (a.isValid() && i >= 0 && i < a.songs.size()) {
        const Song &s = a.songs.at(i);
        const QString artist = s.artist.isEmpty() ? a.artist : s.artist;
        m_header->setText(QStringLiteral("%1 — %2").arg(s.title, artist));
        m_tray->setToolTip(QStringLiteral("%1\n%2 · %3%4")
                               .arg(s.title, artist, a.name,
                                    playing ? QString() : QStringLiteral(" (%1)").arg(tr("paused"))));
    } else {
        m_header->setText(tr("Nothing playing"));
        m_tray->setToolTip(QApplication::applicationDisplayName());
    }
}
