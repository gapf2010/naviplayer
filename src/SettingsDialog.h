#pragma once

#include "SubsonicApi.h"

#include <QDialog>

class Controller;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    SettingsDialog(Controller *controller, bool trayAvailable, QWidget *parent = nullptr);
    bool loginChanged() const { return m_loginChanged; }

public slots:
    void accept() override;

private:
    bool credentialsFromForm(SubsonicApi::Credentials &out);
    void testConnection();
    void updateRotation();

    Controller *m_c;
    SubsonicApi m_testApi;
    bool m_loginChanged = false;

    QLineEdit *m_url;
    QLineEdit *m_user;
    QLineEdit *m_pass;
    QPushButton *m_test;
    QLabel *m_testResult;

    QRadioButton *m_themeAuto;
    QRadioButton *m_themeLight;
    QRadioButton *m_themeDark;
    QRadioButton *m_resume;
    QRadioButton *m_paused;
    QCheckBox *m_closeToTray;
    QCheckBox *m_startHidden;
    QCheckBox *m_middleClick;
    QLabel *m_rotation;
};
