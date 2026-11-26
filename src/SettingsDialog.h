#pragma once

#include "SubsonicApi.h"

#include <QDialog>

class Controller;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QTabWidget;

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    SettingsDialog(Controller *controller, bool trayAvailable, QWidget *parent = nullptr);
    bool loginChanged() const { return m_loginChanged; }
    bool libraryChanged() const { return m_libraryChanged; }

public slots:
    void accept() override;

private:
    QWidget *buildMusicTab();
    QWidget *buildServerTab();
    QWidget *buildGeneralTab(bool trayAvailable);

    bool credentialsFromForm(SubsonicApi::Credentials &out);
    void testConnection();
    void updateRotation();
    void updateLocalStatus();
    void updateSourceWidgets();
    void addFolder();
    void removeFolders();
    QString selectedSource() const;
    QStringList folderList() const;

    Controller *m_c;
    SubsonicApi m_testApi;
    bool m_loginChanged = false;
    bool m_libraryChanged = false;

    QTabWidget *m_tabs = nullptr;

    // Music tab
    QRadioButton *m_srcLocal = nullptr;
    QRadioButton *m_srcNavidrome = nullptr;
    QRadioButton *m_srcBoth = nullptr;
    QLabel *m_dupLabel = nullptr;
    QComboBox *m_duplicates = nullptr;
    QListWidget *m_folders = nullptr;
    QPushButton *m_removeFolder = nullptr;
    QLabel *m_localStatus = nullptr;
    QLabel *m_rotation = nullptr;

    // Navidrome tab
    QLineEdit *m_url = nullptr;
    QLineEdit *m_user = nullptr;
    QLineEdit *m_pass = nullptr;
    QPushButton *m_test = nullptr;
    QLabel *m_testResult = nullptr;

    // General tab
    QRadioButton *m_themeAuto = nullptr;
    QRadioButton *m_themeLight = nullptr;
    QRadioButton *m_themeDark = nullptr;
    QRadioButton *m_resume = nullptr;
    QRadioButton *m_paused = nullptr;
    QCheckBox *m_closeToTray = nullptr;
    QCheckBox *m_startHidden = nullptr;
    QCheckBox *m_middleClick = nullptr;
};
