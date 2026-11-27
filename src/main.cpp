#include "AppSettings.h"
#include "Controller.h"
#include "Icons.h"
#include "MainWindow.h"
#include "SettingsDialog.h"
#include "Theme.h"
#include "TrayIcon.h"

#ifdef HAVE_MPRIS
#include "Mpris.h"
#endif

#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSystemTrayIcon>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("naviplayer"));
    QApplication::setApplicationName(QStringLiteral("naviplayer"));
    QApplication::setApplicationDisplayName(QStringLiteral("Navidrome Player"));
    QApplication::setApplicationVersion(QString::fromLatin1(APP_VERSION));

    QGuiApplication::setDesktopFileName(QStringLiteral("naviplayer"));
    QApplication::setWindowIcon(Icons::appIcon(true));
    QApplication::setQuitOnLastWindowClosed(false);
    // Shows which copy of the program is running (a build folder or an installed package).
    qInfo("naviplayer %s running from %s", APP_VERSION, qPrintable(QApplication::applicationFilePath()));

    // ---- single instance: a second launch just shows the running window
    const QString user = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME"));
    const QString serverName = QStringLiteral("naviplayer-") + user;
    {
        QLocalSocket probe;
        probe.connectToServer(serverName);
        if (probe.waitForConnected(500)) {
            qInfo("naviplayer is already running: showing its window and exiting. "
                  "To restart it, quit it first (tray menu or Player menu, Quit).");
            probe.write("show\n");
            probe.waitForBytesWritten(500);
            probe.disconnectFromServer();
            return 0;
        }
    }
    QLocalServer::removeServer(serverName);
    QLocalServer instanceServer;
    instanceServer.listen(serverName);

    Theme::captureNative();
    Theme::apply(AppSettings::theme());

    Controller controller;
    MainWindow window(&controller);

    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    window.setTrayAvailable(trayAvailable);

    auto showWindow = [&window] { window.showAndRaise(); };
    auto quit = [&controller] {
        controller.saveState();
        QApplication::quit();
    };

    bool settingsOpen = false;
    auto openSettings = [&] {
        if (settingsOpen)
            return;
        settingsOpen = true;
        if (window.isHidden())
            showWindow();
        SettingsDialog dlg(&controller, trayAvailable, &window);
        if (dlg.exec() == QDialog::Accepted) {
            Theme::apply(AppSettings::theme());
            // Login first: reloading it cancels any album load in progress.
            if (dlg.loginChanged())
                controller.reloadCredentials();
            if (dlg.libraryChanged())
                controller.reloadLibrarySettings();
        }
        settingsOpen = false;
    };

    QObject::connect(&window, &MainWindow::settingsRequested, &window, openSettings);
    QObject::connect(&window, &MainWindow::quitRequested, &window, quit);

    TrayIcon *tray = nullptr;
    if (trayAvailable) {
        tray = new TrayIcon(&controller, &app);
        QObject::connect(tray, &TrayIcon::toggleWindowRequested, &window, &MainWindow::toggleVisible);
        QObject::connect(tray, &TrayIcon::showWindowRequested, &window, showWindow);
        QObject::connect(tray, &TrayIcon::settingsRequested, &window, openSettings);
        QObject::connect(tray, &TrayIcon::searchRequested, &window, &MainWindow::openSearch);
        QObject::connect(tray, &TrayIcon::quitRequested, &window, quit);
        tray->show();
    }

#ifdef HAVE_MPRIS
    auto *mpris = new Mpris(&controller, &app);
    QObject::connect(mpris, &Mpris::raiseRequested, &window, showWindow);
    QObject::connect(mpris, &Mpris::quitRequested, &window, quit);
#endif

    QObject::connect(&instanceServer, &QLocalServer::newConnection, &window, [&] {
        while (QLocalSocket *s = instanceServer.nextPendingConnection()) {
            QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            showWindow();
        }
    });

    QObject::connect(&controller, &Controller::needsConfiguration, &window, [&] {
        // Opened once the event loop runs.
        QTimer::singleShot(0, &window, openSettings);
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &controller, &Controller::saveState);

    if (!(trayAvailable && AppSettings::startHidden()))
        window.show();

    controller.start();
    return app.exec();
}
