#include "SettingsDialog.h"

#include "AppSettings.h"
#include "Controller.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr qreal kGnomeFontScale = 0.88;

QLabel *hint(const QString &text)
{
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    l->setForegroundRole(QPalette::PlaceholderText);
    return l;
}
}

SettingsDialog::SettingsDialog(Controller *controller, bool trayAvailable, QWidget *parent)
    : QDialog(parent)
    , m_c(controller)
{
    setWindowTitle(tr("Settings"));

    // GNOME's interface font is larger than other desktops' defaults, which makes
    // this text-heavy dialog look oversized there; use a slightly smaller size.
    // Set before any child widget is created, so they all inherit it.
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("GNOME"), Qt::CaseInsensitive)) {
        QFont f = font();
        if (f.pointSizeF() > 0)
            f.setPointSizeF(f.pointSizeF() * kGnomeFontScale);
        else if (f.pixelSize() > 0)
            f.setPixelSize(qRound(f.pixelSize() * kGnomeFontScale));
        setFont(f);
    }
    auto *layout = new QVBoxLayout(this);

    // ---- server
    auto *serverBox = new QGroupBox(tr("Server"));
    auto *form = new QFormLayout(serverBox);
    m_url = new QLineEdit(AppSettings::value("server/url"));
    m_url->setPlaceholderText(QStringLiteral("https://music.example.com"));
    m_user = new QLineEdit(AppSettings::value("server/user"));
    m_pass = new QLineEdit;
    m_pass->setEchoMode(QLineEdit::Password);
    if (AppSettings::credentials().isComplete())
        m_pass->setPlaceholderText(tr("Unchanged"));
    form->addRow(tr("Server address"), m_url);
    form->addRow(tr("Username"), m_user);
    form->addRow(tr("Password"), m_pass);

    auto *testRow = new QHBoxLayout;
    m_test = new QPushButton(tr("Test connection"));
    m_testResult = new QLabel;
    m_testResult->setWordWrap(true);
    testRow->addWidget(m_test);
    testRow->addWidget(m_testResult, 1);
    form->addRow(testRow);
    form->addRow(hint(tr("The password itself is never saved, only a login token made from it.")));
    connect(m_test, &QPushButton::clicked, this, &SettingsDialog::testConnection);
    layout->addWidget(serverBox);

    // ---- appearance
    auto *appBox = new QGroupBox(tr("Appearance"));
    auto *appLayout = new QVBoxLayout(appBox);
    auto *themeRow = new QHBoxLayout;
    themeRow->addWidget(new QLabel(tr("Theme:")));
    m_themeAuto = new QRadioButton(tr("Automatic"));
    m_themeLight = new QRadioButton(tr("Light"));
    m_themeDark = new QRadioButton(tr("Dark"));
    themeRow->addWidget(m_themeAuto);
    themeRow->addWidget(m_themeLight);
    themeRow->addWidget(m_themeDark);
    themeRow->addStretch(1);
    appLayout->addLayout(themeRow);
    appLayout->addWidget(hint(tr("Automatic follows your desktop's light or dark setting and switches when it changes.")));
    const QString theme = AppSettings::theme();
    if (theme == QLatin1String("light"))
        m_themeLight->setChecked(true);
    else if (theme == QLatin1String("dark"))
        m_themeDark->setChecked(true);
    else
        m_themeAuto->setChecked(true);
    layout->addWidget(appBox);

    // ---- startup
    auto *startBox = new QGroupBox(tr("When the app starts"));
    auto *startLayout = new QVBoxLayout(startBox);
    m_resume = new QRadioButton(tr("Resume where I left off (playing if it was playing)"));
    m_paused = new QRadioButton(tr("Restore the album and track, but stay paused"));
    (AppSettings::resumePlaying() ? m_resume : m_paused)->setChecked(true);
    startLayout->addWidget(m_resume);
    startLayout->addWidget(m_paused);
    layout->addWidget(startBox);

    // ---- window and tray
    auto *winBox = new QGroupBox(tr("Window and tray icon"));
    auto *winLayout = new QVBoxLayout(winBox);
    m_closeToTray = new QCheckBox(tr("Keep playing when the window is closed"));
    m_startHidden = new QCheckBox(tr("Start hidden in the tray"));
    m_middleClick = new QCheckBox(tr("Middle-click the tray icon to play or pause"));
    m_closeToTray->setChecked(AppSettings::closeToTray());
    m_startHidden->setChecked(AppSettings::startHidden());
    m_middleClick->setChecked(AppSettings::middleClickPlayPause());
    winLayout->addWidget(m_closeToTray);
    winLayout->addWidget(m_startHidden);
    winLayout->addWidget(m_middleClick);
    if (!trayAvailable) {
        m_startHidden->setEnabled(false);
        m_middleClick->setEnabled(false);
        winLayout->addWidget(hint(tr("No system tray was found on this desktop, so closing the window "
                                     "minimizes it instead. On GNOME, the AppIndicator extension adds a tray.")));
    }
    layout->addWidget(winBox);

    // ---- album rotation
    auto *rotBox = new QGroupBox(tr("Album rotation"));
    auto *rotLayout = new QVBoxLayout(rotBox);
    m_rotation = new QLabel;
    rotLayout->addWidget(m_rotation);
    auto *rotButtons = new QHBoxLayout;
    auto *checkNew = new QPushButton(tr("Check for new albums"));
    auto *newRound = new QPushButton(tr("Start a new round"));
    rotButtons->addWidget(checkNew);
    rotButtons->addWidget(newRound);
    rotButtons->addStretch(1);
    rotLayout->addLayout(rotButtons);
    connect(checkNew, &QPushButton::clicked, m_c, &Controller::syncLibrary);
    connect(newRound, &QPushButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(
            this, tr("Start a new round"),
            tr("Reshuffle every album and start a new round? Albums already played in this round can come up again."));
        if (answer == QMessageBox::Yes)
            m_c->startNewRound();
    });
    connect(m_c, &Controller::deckChanged, this, &SettingsDialog::updateRotation);
    updateRotation();
    layout->addWidget(rotBox);

    // ---- buttons
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    layout->addWidget(buttons);

    setMinimumWidth(480);
}

void SettingsDialog::updateRotation()
{
    const AlbumDeck &d = m_c->deck();
    if (d.total() == 0) {
        m_rotation->setText(tr("The album list hasn't been read yet."));
        return;
    }
    m_rotation->setText(tr("Round %1 · %2 of %3 albums played · %4 to go")
                            .arg(d.round())
                            .arg(d.played())
                            .arg(d.total())
                            .arg(d.total() - d.played()));
}

bool SettingsDialog::credentialsFromForm(SubsonicApi::Credentials &out)
{
    const QString url = SubsonicApi::normalizeUrl(m_url->text());
    const QString user = m_user->text().trimmed();
    const QString pass = m_pass->text();

    if (url.isEmpty() || user.isEmpty()) {
        m_testResult->setText(tr("Enter the server address and username."));
        return false;
    }
    const QUrl parsed(url);
    if (!parsed.isValid() || (parsed.scheme() != QLatin1String("http") && parsed.scheme() != QLatin1String("https"))
        || parsed.host().isEmpty()) {
        m_testResult->setText(tr("The address must start with http:// or https://"));
        return false;
    }
    if (!pass.isEmpty()) {
        out = SubsonicApi::makeCredentials(url, user, pass);
        return true;
    }
    const SubsonicApi::Credentials stored = AppSettings::credentials();
    if (stored.isComplete() && stored.baseUrl == url && stored.user == user) {
        out = stored;
        return true;
    }
    m_testResult->setText(tr("Enter the password."));
    return false;
}

void SettingsDialog::testConnection()
{
    SubsonicApi::Credentials cred;
    if (!credentialsFromForm(cred))
        return;
    m_testResult->setText(tr("Testing…"));
    m_test->setEnabled(false);
    m_testApi.setCredentials(cred);
    m_testApi.ping([this](const ApiError &e, const QString &info) {
        m_test->setEnabled(true);
        if (e.ok())
            m_testResult->setText(tr("Connected · %1").arg(info));
        else
            m_testResult->setText(tr("Failed: %1").arg(e.message));
    });
}

void SettingsDialog::accept()
{
    SubsonicApi::Credentials cred;
    if (!credentialsFromForm(cred))
        return;

    const SubsonicApi::Credentials old = AppSettings::credentials();
    m_loginChanged = cred.baseUrl != old.baseUrl || cred.user != old.user || cred.token != old.token;
    if (m_loginChanged)
        AppSettings::setCredentials(cred);

    AppSettings::set("appearance/theme", m_themeLight->isChecked()  ? QStringLiteral("light")
                                         : m_themeDark->isChecked() ? QStringLiteral("dark")
                                                                    : QStringLiteral("auto"));
    AppSettings::set("startup/mode", m_resume->isChecked() ? QStringLiteral("resume") : QStringLiteral("paused"));
    AppSettings::set("window/closeToTray", m_closeToTray->isChecked());
    AppSettings::set("window/startHidden", m_startHidden->isChecked());
    AppSettings::set("tray/middleClick", m_middleClick->isChecked());
    QDialog::accept();
}
