#include "SettingsDialog.h"

#include "AppSettings.h"
#include "Controller.h"
#include "LocalLibrary.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTabWidget>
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
    m_tabs = new QTabWidget;
    m_tabs->addTab(buildMusicTab(), tr("Music"));
    m_tabs->addTab(buildServerTab(), tr("Navidrome"));
    m_tabs->addTab(buildGeneralTab(trayAvailable), tr("General"));
    layout->addWidget(m_tabs);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    layout->addWidget(buttons);

    LocalLibrary *lib = m_c->localLibrary();
    connect(lib, &LocalLibrary::scanStarted, this, &SettingsDialog::updateLocalStatus);
    connect(lib, &LocalLibrary::scanProgress, this, &SettingsDialog::updateLocalStatus);
    connect(lib, &LocalLibrary::scanFinished, this, &SettingsDialog::updateLocalStatus);
    connect(m_c, &Controller::deckChanged, this, &SettingsDialog::updateRotation);
    updateLocalStatus();
    updateRotation();
    updateSourceWidgets();

    setMinimumWidth(520);
}

// ---------------------------------------------------------------- tabs

QWidget *SettingsDialog::buildMusicTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    // ---- where albums come from
    auto *srcBox = new QGroupBox(tr("Play albums from"));
    auto *srcLayout = new QVBoxLayout(srcBox);
    m_srcLocal = new QRadioButton(tr("My music folders"));
    m_srcNavidrome = new QRadioButton(tr("My Navidrome server"));
    m_srcBoth = new QRadioButton(tr("Both"));
    srcLayout->addWidget(m_srcLocal);
    srcLayout->addWidget(m_srcNavidrome);
    srcLayout->addWidget(m_srcBoth);
    const QString source = AppSettings::albumSource();
    if (source == QLatin1String("navidrome"))
        m_srcNavidrome->setChecked(true);
    else if (source == QLatin1String("both"))
        m_srcBoth->setChecked(true);
    else
        m_srcLocal->setChecked(true);

    auto *dupRow = new QHBoxLayout;
    m_dupLabel = new QLabel(tr("When an album is in both places:"));
    m_duplicates = new QComboBox;
    m_duplicates->addItem(tr("Play the local copy"), QStringLiteral("local"));
    m_duplicates->addItem(tr("Play the Navidrome copy"), QStringLiteral("navidrome"));
    m_duplicates->addItem(tr("Play both copies"), QStringLiteral("both"));
    const int dupIndex = m_duplicates->findData(AppSettings::duplicatePreference());
    m_duplicates->setCurrentIndex(dupIndex >= 0 ? dupIndex : 0);
    dupRow->addSpacing(24);
    dupRow->addWidget(m_dupLabel);
    dupRow->addWidget(m_duplicates, 1);
    srcLayout->addLayout(dupRow);
    for (QRadioButton *b : {m_srcLocal, m_srcNavidrome, m_srcBoth})
        connect(b, &QRadioButton::toggled, this, &SettingsDialog::updateSourceWidgets);
    layout->addWidget(srcBox);

    // ---- local folders
    auto *folderBox = new QGroupBox(tr("Music folders"));
    auto *folderLayout = new QVBoxLayout(folderBox);
    m_folders = new QListWidget;
    m_folders->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_folders->setMinimumHeight(fontMetrics().height() * 5);
    const QStringList folders = AppSettings::localFolders();
    for (const QString &f : folders) {
        auto *item = new QListWidgetItem(QDir::toNativeSeparators(f), m_folders);
        item->setData(Qt::UserRole, f);
    }
    auto *folderButtons = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add folder…"));
    m_removeFolder = new QPushButton(tr("Remove"));
    folderButtons->addWidget(add);
    folderButtons->addWidget(m_removeFolder);
    folderButtons->addStretch(1);
    m_localStatus = new QLabel;
    m_localStatus->setForegroundRole(QPalette::PlaceholderText);
    folderLayout->addWidget(m_folders);
    folderLayout->addLayout(folderButtons);
    folderLayout->addWidget(m_localStatus);
    folderLayout->addWidget(hint(tr("MP3, FLAC and Ogg (Vorbis and Opus) files are grouped into albums by their "
                                    "album and album artist tags, or by folder when those are missing.")));
    connect(add, &QPushButton::clicked, this, &SettingsDialog::addFolder);
    connect(m_removeFolder, &QPushButton::clicked, this, &SettingsDialog::removeFolders);
    connect(m_folders, &QListWidget::itemSelectionChanged, this,
            [this] { m_removeFolder->setEnabled(!m_folders->selectedItems().isEmpty()); });
    m_removeFolder->setEnabled(false);
    layout->addWidget(folderBox);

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
    layout->addWidget(rotBox);
    layout->addStretch(1);
    return page;
}

QWidget *SettingsDialog::buildServerTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *serverBox = new QGroupBox(tr("Navidrome server"));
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
    form->addRow(hint(tr("Leave these empty if you only play from your music folders. Clearing them "
                         "removes the saved login.")));
    connect(m_test, &QPushButton::clicked, this, &SettingsDialog::testConnection);
    layout->addWidget(serverBox);
    layout->addStretch(1);
    return page;
}

QWidget *SettingsDialog::buildGeneralTab(bool trayAvailable)
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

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
    layout->addStretch(1);
    return page;
}

// ---------------------------------------------------------------- music tab helpers

QString SettingsDialog::selectedSource() const
{
    if (m_srcNavidrome->isChecked())
        return QStringLiteral("navidrome");
    if (m_srcBoth->isChecked())
        return QStringLiteral("both");
    return QStringLiteral("local");
}

QStringList SettingsDialog::folderList() const
{
    QStringList out;
    for (int i = 0; i < m_folders->count(); ++i)
        out.append(m_folders->item(i)->data(Qt::UserRole).toString());
    return out;
}

void SettingsDialog::updateSourceWidgets()
{
    const bool both = m_srcBoth->isChecked();
    m_dupLabel->setEnabled(both);
    m_duplicates->setEnabled(both);
}

void SettingsDialog::addFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose a music folder"), QDir::homePath());
    if (dir.isEmpty())
        return;
    const QString clean = QDir::cleanPath(dir);
    if (folderList().contains(clean))
        return;
    auto *item = new QListWidgetItem(QDir::toNativeSeparators(clean), m_folders);
    item->setData(Qt::UserRole, clean);
}

void SettingsDialog::removeFolders()
{
    const QList<QListWidgetItem *> selected = m_folders->selectedItems();
    for (QListWidgetItem *item : selected)
        delete item;
}

void SettingsDialog::updateLocalStatus()
{
    const LocalLibrary *lib = m_c->localLibrary();
    if (lib->isScanning())
        m_localStatus->setText(tr("Scanning…"));
    else if (lib->folders().isEmpty())
        m_localStatus->setText(tr("No folders added yet."));
    else
        m_localStatus->setText(tr("%n album(s) found", "", lib->albumCount()));
}

void SettingsDialog::updateRotation()
{
    const AlbumDeck &d = m_c->deck();
    if (d.total() == 0) {
        m_rotation->setText(tr("No albums in the rotation yet."));
        return;
    }
    m_rotation->setText(tr("Round %1 · %2 of %3 albums played · %4 to go")
                            .arg(d.round())
                            .arg(d.played())
                            .arg(d.total())
                            .arg(d.total() - d.played()));
}

// ---------------------------------------------------------------- server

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

// ---------------------------------------------------------------- save

void SettingsDialog::accept()
{
    QString source = selectedSource();
    const QStringList folders = folderList();
    const bool serverTyped =
        !m_url->text().trimmed().isEmpty() || !m_user->text().trimmed().isEmpty() || !m_pass->text().isEmpty();

    if (source == QLatin1String("local") && folders.isEmpty()) {
        if (serverTyped) {
            // Typical first start: the server was filled in, but the source was
            // left at its default (music folders).
            const auto answer = QMessageBox::question(
                this, tr("No music folders"),
                tr("You haven't added any music folders, but you entered a Navidrome server.\n\n"
                   "Play albums from your Navidrome server instead?"));
            if (answer != QMessageBox::Yes) {
                m_tabs->setCurrentIndex(0);
                return;
            }
            m_srcNavidrome->setChecked(true);
            source = QStringLiteral("navidrome");
        } else {
            m_tabs->setCurrentIndex(0);
            m_localStatus->setText(tr("Add at least one music folder."));
            QMessageBox::information(
                this, tr("Nothing to play yet"),
                tr("Add a music folder with \"Add folder…\" on the Music tab, or enter your server "
                   "on the Navidrome tab and choose \"My Navidrome server\" under \"Play albums from\"."));
            return;
        }
    }

    // The server is needed when it's the only source, or when "Both" has no folders.
    const bool serverNeeded = source == QLatin1String("navidrome")
                              || (source == QLatin1String("both") && folders.isEmpty());

    const SubsonicApi::Credentials old = AppSettings::credentials();
    SubsonicApi::Credentials cred;
    if (serverTyped || serverNeeded) {
        if (!credentialsFromForm(cred)) {
            m_tabs->setCurrentIndex(1);
            QMessageBox::warning(this, tr("Navidrome server"), m_testResult->text());
            return;
        }
    } // else: all fields empty, so no server (an existing login is removed)

    m_loginChanged = cred.baseUrl != old.baseUrl || cred.user != old.user || cred.token != old.token;
    if (m_loginChanged)
        AppSettings::setCredentials(cred);

    const QString duplicates = m_duplicates->currentData().toString();
    m_libraryChanged = source != AppSettings::albumSource() || folders != AppSettings::localFolders()
                       || duplicates != AppSettings::duplicatePreference();
    AppSettings::set("library/source", source);
    AppSettings::set("library/duplicates", duplicates);
    AppSettings::set("local/folders", folders);

    AppSettings::set("appearance/theme", m_themeLight->isChecked()  ? QStringLiteral("light")
                                         : m_themeDark->isChecked() ? QStringLiteral("dark")
                                                                    : QStringLiteral("auto"));
    AppSettings::set("startup/mode", m_resume->isChecked() ? QStringLiteral("resume") : QStringLiteral("paused"));
    AppSettings::set("window/closeToTray", m_closeToTray->isChecked());
    AppSettings::set("window/startHidden", m_startHidden->isChecked());
    AppSettings::set("tray/middleClick", m_middleClick->isChecked());
    QDialog::accept();
}
