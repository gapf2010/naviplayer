#pragma once

#include <QIcon>
#include <QObject>
#include <QSystemTrayIcon>

class Controller;
class QAction;
class QMenu;

class TrayIcon : public QObject
{
    Q_OBJECT
public:
    explicit TrayIcon(Controller *controller, QObject *parent = nullptr);
    ~TrayIcon() override;
    void show();

signals:
    void toggleWindowRequested();
    void showWindowRequested();
    void settingsRequested();
    void searchRequested();
    void quitRequested();

private:
    void update();
    void onActivated(QSystemTrayIcon::ActivationReason reason);

    Controller *m_c;
    QSystemTrayIcon *m_tray;
    QMenu *m_menu;
    QAction *m_header;
    QAction *m_playAct;
    QIcon m_playingIcon;
    QIcon m_pausedIcon;
};
