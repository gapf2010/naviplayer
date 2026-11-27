#include "MainWindow.h"

#include "AppSettings.h"
#include "Controller.h"
#include "SearchDialog.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QEvent>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <climits>

namespace {
constexpr int kCover = 232;

QIcon themed(const QWidget *w, const char *name, QStyle::StandardPixmap fallback)
{
    return QIcon::fromTheme(QString::fromLatin1(name), w->style()->standardIcon(fallback));
}
}

MainWindow::MainWindow(Controller *controller, QWidget *parent)
    : QMainWindow(parent)
    , m_c(controller)
{
    buildUi();

    connect(m_c, &Controller::albumChanged, this, &MainWindow::onAlbumChanged);
    connect(m_c, &Controller::trackChanged, this, &MainWindow::onTrackChanged);
    connect(m_c, &Controller::playingChanged, this, &MainWindow::onPlayingChanged);
    connect(m_c, &Controller::positionChanged, this, &MainWindow::onPosition);
    connect(m_c, &Controller::coverChanged, this, &MainWindow::onCover);
    connect(m_c, &Controller::statusChanged, this, &MainWindow::onStatus);
    connect(m_c, &Controller::deckChanged, this, &MainWindow::onDeckChanged);
    connect(m_c, &Controller::upNextChanged, this, &MainWindow::onUpNextChanged);
    connect(m_c, &Controller::volumeChanged, this, [this](float v) {
        const QSignalBlocker block(m_volume);
        m_volume->setValue(qRound(v * 100));
    });

    if (!restoreGeometry(AppSettings::store().value(QStringLiteral("window/geometry")).toByteArray()))
        resize(780, 540);

    onAlbumChanged();
    onPlayingChanged(m_c->isPlaying());
    onDeckChanged();
    onUpNextChanged();
    {
        const QSignalBlocker block(m_volume);
        m_volume->setValue(qRound(m_c->volume() * 100));
    }
}

void MainWindow::buildUi()
{
    // ---- menu
    QMenu *menu = menuBar()->addMenu(tr("&Player"));
    m_playAct = menu->addAction(tr("Play"));
    m_playAct->setShortcut(QKeySequence(Qt::Key_Space));
    connect(m_playAct, &QAction::triggered, m_c, &Controller::togglePlay);

    QAction *prevAct = menu->addAction(tr("Previous track"));
    prevAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Left));
    connect(prevAct, &QAction::triggered, m_c, &Controller::previousTrack);

    QAction *nextAct = menu->addAction(tr("Next track"));
    nextAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Right));
    connect(nextAct, &QAction::triggered, m_c, &Controller::nextTrack);

    QAction *nextAlbumAct = menu->addAction(tr("Next album"));
    nextAlbumAct->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Right));
    connect(nextAlbumAct, &QAction::triggered, m_c, &Controller::nextAlbum);

    menu->addSeparator();
    QAction *findAct = menu->addAction(tr("Find album…"));
    findAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F));
    connect(findAct, &QAction::triggered, this, &MainWindow::openSearch);

    m_clearUpNextAct = menu->addAction(tr("Cancel “Up next”"));
    connect(m_clearUpNextAct, &QAction::triggered, m_c, &Controller::clearUpNext);

    menu->addSeparator();
    QAction *settingsAct = menu->addAction(tr("Settings…"));
    settingsAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
    connect(settingsAct, &QAction::triggered, this, &MainWindow::settingsRequested);

    QAction *quitAct = menu->addAction(tr("Quit"));
    quitAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    connect(quitAct, &QAction::triggered, this, &MainWindow::requestQuit);

    // ---- album column
    auto *central = new QWidget(this);
    auto *outer = new QVBoxLayout(central);
    outer->setContentsMargins(20, 16, 20, 12);
    outer->setSpacing(14);

    auto *top = new QHBoxLayout;
    top->setSpacing(24);

    auto *left = new QVBoxLayout;
    left->setSpacing(4);
    m_cover = new QLabel;
    m_cover->setFixedSize(kCover, kCover);
    m_cover->setAlignment(Qt::AlignCenter);
    m_cover->setFrameShape(QFrame::StyledPanel);
    m_cover->setText(tr("No cover"));

    m_albumTitle = new QLabel;
    QFont titleFont = m_albumTitle->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.35);
    titleFont.setBold(true);
    m_albumTitle->setFont(titleFont);
    m_albumTitle->setWordWrap(true);
    m_albumTitle->setFixedWidth(kCover);
    m_albumTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_artist = new QLabel;
    m_artist->setWordWrap(true);
    m_artist->setFixedWidth(kCover);
    m_artist->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_meta = new QLabel;
    m_meta->setForegroundRole(QPalette::PlaceholderText);
    m_round = new QLabel;
    m_round->setForegroundRole(QPalette::PlaceholderText);
    m_upNext = new QLabel;
    m_upNext->setWordWrap(true);
    m_upNext->setFixedWidth(kCover);

    left->addWidget(m_cover);
    left->addSpacing(8);
    left->addWidget(m_albumTitle);
    left->addWidget(m_artist);
    left->addWidget(m_meta);
    left->addSpacing(6);
    left->addWidget(m_round);
    left->addWidget(m_upNext);
    left->addStretch(1);

    // ---- track list
    auto *right = new QVBoxLayout;
    right->setSpacing(6);
    auto *tracksLabel = new QLabel(tr("Tracks"));
    QFont small = tracksLabel->font();
    small.setBold(true);
    tracksLabel->setFont(small);
    tracksLabel->setForegroundRole(QPalette::PlaceholderText);

    m_tracks = new QTreeWidget;
    m_tracks->setColumnCount(3);
    m_tracks->setHeaderHidden(true);
    m_tracks->setRootIsDecorated(false);
    m_tracks->setUniformRowHeights(true);
    m_tracks->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tracks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tracks->setAllColumnsShowFocus(true);
    m_tracks->header()->setStretchLastSection(false);
    m_tracks->header()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_tracks->header()->resizeSection(0, 44);
    m_tracks->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_tracks->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tracks->setToolTip(tr("Double-click a track to play it"));
    connect(m_tracks, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        m_c->playTrackAt(m_tracks->indexOfTopLevelItem(item));
    });

    m_searchBtn = new QToolButton;
    m_searchBtn->setText(tr("Find album…"));
    m_searchBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_searchBtn->setAutoRaise(true);
    m_searchBtn->setToolTip(tr("Find an album and play it (Ctrl+F)"));
    m_searchBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_searchBtn, &QToolButton::clicked, this, &MainWindow::openSearch);
    auto *tracksHeader = new QHBoxLayout;
    tracksHeader->addWidget(tracksLabel);
    tracksHeader->addStretch(1);
    tracksHeader->addWidget(m_searchBtn);
    right->addLayout(tracksHeader);
    right->addWidget(m_tracks, 1);

    top->addLayout(left);
    top->addLayout(right, 1);
    outer->addLayout(top, 1);

    // ---- seek bar
    auto *seekRow = new QHBoxLayout;
    seekRow->setSpacing(10);
    m_elapsed = new QLabel(QStringLiteral("0:00"));
    m_total = new QLabel(QStringLiteral("0:00"));
    const int timeWidth = fontMetrics().horizontalAdvance(QStringLiteral("00:00:00"));
    m_elapsed->setMinimumWidth(timeWidth);
    m_total->setMinimumWidth(timeWidth);
    m_total->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_seek = new QSlider(Qt::Horizontal);
    m_seek->setRange(0, 0);
    m_seek->setPageStep(10000);
    m_seek->setFocusPolicy(Qt::NoFocus);
    connect(m_seek, &QSlider::sliderPressed, this, [this] { m_seeking = true; });
    connect(m_seek, &QSlider::sliderMoved, this, [this](int v) { m_elapsed->setText(formatTime(v)); });
    connect(m_seek, &QSlider::sliderReleased, this, [this] {
        m_seeking = false;
        m_c->seek(m_seek->value());
    });
    connect(m_seek, &QSlider::actionTriggered, this, [this](int action) {
        if (action == QAbstractSlider::SliderPageStepAdd || action == QAbstractSlider::SliderPageStepSub)
            m_c->seek(m_seek->sliderPosition());
    });
    seekRow->addWidget(m_elapsed);
    seekRow->addWidget(m_seek, 1);
    seekRow->addWidget(m_total);
    outer->addLayout(seekRow);

    // ---- controls
    auto *controls = new QGridLayout;
    controls->setColumnStretch(0, 1);
    controls->setColumnStretch(2, 1);

    auto *now = new QVBoxLayout;
    now->setSpacing(2);
    m_nowTitle = new QLabel;
    QFont nowFont = m_nowTitle->font();
    nowFont.setBold(true);
    m_nowTitle->setFont(nowFont);
    m_nowSub = new QLabel;
    m_nowSub->setForegroundRole(QPalette::PlaceholderText);
    now->addWidget(m_nowTitle);
    now->addWidget(m_nowSub);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    m_playBtn = new QToolButton;
    m_playBtn->setIconSize(QSize(28, 28));
    m_playBtn->setMinimumSize(52, 52);
    m_playBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_playBtn, &QToolButton::clicked, m_c, &Controller::togglePlay);

    m_prevBtn = new QToolButton;
    m_prevBtn->setIconSize(QSize(22, 22));
    m_prevBtn->setMinimumSize(44, 44);
    m_prevBtn->setToolTip(tr("Previous track"));
    m_prevBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_prevBtn, &QToolButton::clicked, m_c, &Controller::previousTrack);

    m_nextBtn = new QToolButton;
    m_nextBtn->setIconSize(QSize(22, 22));
    m_nextBtn->setMinimumSize(44, 44);
    m_nextBtn->setToolTip(tr("Next track"));
    m_nextBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_nextBtn, &QToolButton::clicked, m_c, &Controller::nextTrack);

    m_nextAlbumBtn = new QPushButton(tr("Next album"));
    m_nextAlbumBtn->setMinimumHeight(44);
    m_nextAlbumBtn->setFocusPolicy(Qt::NoFocus);
    connect(m_nextAlbumBtn, &QPushButton::clicked, m_c, &Controller::nextAlbum);

    buttons->addWidget(m_playBtn);
    buttons->insertWidget(0, m_prevBtn);
    buttons->addWidget(m_nextBtn);
    buttons->addWidget(m_nextAlbumBtn);

    auto *vol = new QHBoxLayout;
    vol->setSpacing(8);
    vol->addStretch(1);
    m_volumeIcon = new QLabel;
    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, 100);
    m_volume->setFixedWidth(110);
    m_volume->setToolTip(tr("Volume"));
    m_volume->setFocusPolicy(Qt::NoFocus);
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) { m_c->setVolume(v / 100.0f); });
    vol->addWidget(m_volumeIcon);
    vol->addWidget(m_volume);

    controls->addLayout(now, 0, 0);
    controls->addLayout(buttons, 0, 1);
    controls->addLayout(vol, 0, 2);
    outer->addLayout(controls);

    setCentralWidget(central);

    m_status = new QLabel;
    m_status->setTextFormat(Qt::RichText);
    statusBar()->addWidget(m_status, 1);
    statusBar()->setSizeGripEnabled(false);

    updateIcons();
}

void MainWindow::updateIcons()
{
    m_prevBtn->setIcon(themed(this, "media-skip-backward", QStyle::SP_MediaSkipBackward));
    m_searchBtn->setIcon(themed(this, "edit-find", QStyle::SP_FileDialogContentsView));
    m_nextBtn->setIcon(themed(this, "media-skip-forward", QStyle::SP_MediaSkipForward));
    m_nextAlbumBtn->setIcon(themed(this, "media-seek-forward", QStyle::SP_MediaSeekForward));
    const QIcon volIcon = themed(this, "audio-volume-medium", QStyle::SP_MediaVolume);
    m_volumeIcon->setPixmap(volIcon.pixmap(QSize(16, 16), devicePixelRatioF()));
    onPlayingChanged(m_c->isPlaying());
    onTrackChanged(m_c->trackIndex());
}

void MainWindow::changeEvent(QEvent *event)
{
    if ((event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) && m_nextBtn)
        updateIcons();
    QMainWindow::changeEvent(event);
}

// ---------------------------------------------------------------- window behaviour

void MainWindow::showAndRaise()
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}

void MainWindow::toggleVisible()
{
    if (isVisible() && !isMinimized())
        hide();
    else
        showAndRaise();
}

void MainWindow::openSearch()
{
    if (m_searchOpen)
        return;
    m_searchOpen = true;
    showAndRaise();
    SearchDialog dlg(m_c, this);
    dlg.exec();
    m_searchOpen = false;
}

void MainWindow::onUpNextChanged()
{
    const QString id = m_c->upNext();
    SearchEntry e;
    if (id.isEmpty() || !m_c->lookupEntry(id, e)) {
        m_upNext->clear();
        m_upNext->hide();
        m_clearUpNextAct->setEnabled(false);
        return;
    }
    const QString text = e.artist.isEmpty() ? e.name : tr("%1 — %2").arg(e.name, e.artist);
    m_upNext->setText(tr("Up next: %1").arg(text));
    m_upNext->show();
    m_clearUpNextAct->setEnabled(true);
}

void MainWindow::requestQuit()
{
    m_quitting = true;
    AppSettings::set("window/geometry", saveGeometry());
    emit quitRequested();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    AppSettings::set("window/geometry", saveGeometry());
    if (m_quitting) {
        event->accept();
        return;
    }
    if (AppSettings::closeToTray()) {
        event->ignore();
        if (m_trayAvailable)
            hide();          // keeps playing; reopen from the tray icon
        else
            showMinimized(); // no tray on this desktop: never become unreachable
        return;
    }
    event->accept();
    emit quitRequested();
}

// ---------------------------------------------------------------- updates

QString MainWindow::formatTime(qint64 ms)
{
    if (ms < 0)
        ms = 0;
    const qint64 total = ms / 1000;
    const qint64 h = total / 3600;
    const qint64 m = (total / 60) % 60;
    const qint64 s = total % 60;
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

void MainWindow::onAlbumChanged()
{
    const Album &a = m_c->album();
    m_tracks->clear();
    if (!a.isValid()) {
        m_albumTitle->setText(tr("No album yet"));
        m_artist->clear();
        m_meta->clear();
        m_nowTitle->setText(tr("Nothing playing"));
        m_nowSub->clear();
        updateWindowTitle();
        return;
    }
    m_albumTitle->setText(a.name);
    m_artist->setText(a.artist);
    QStringList meta;
    if (a.year > 0)
        meta << QString::number(a.year);
    meta << tr("%n track(s)", "", int(a.songs.size()));
    meta << (a.isLocal() ? tr("Local") : tr("Navidrome"));
    m_meta->setText(meta.join(QStringLiteral(" · ")));
    m_albumTitle->setToolTip(a.isLocal() ? QDir::toNativeSeparators(a.folder) : QString());

    int n = 1;
    for (const Song &s : a.songs) {
        auto *item = new QTreeWidgetItem(m_tracks);
        item->setText(0, QString::number(n++));
        item->setText(1, s.title);
        item->setText(2, formatTime(qint64(s.durationSec) * 1000));
        item->setTextAlignment(0, Qt::AlignRight | Qt::AlignVCenter);
        item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        if (!s.artist.isEmpty() && s.artist != a.artist)
            item->setToolTip(1, s.artist);
    }
    onTrackChanged(m_c->trackIndex());
    onDeckChanged();
}

void MainWindow::onTrackChanged(int index)
{
    const QIcon playingIcon = themed(this, "media-playback-start", QStyle::SP_MediaPlay);
    for (int i = 0; i < m_tracks->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_tracks->topLevelItem(i);
        const bool current = i == index;
        QFont f = m_tracks->font();
        f.setBold(current);
        for (int col = 0; col < 3; ++col)
            item->setFont(col, f);
        item->setIcon(0, current ? playingIcon : QIcon());
        item->setText(0, current ? QString() : QString::number(i + 1));
        if (current) {
            m_tracks->setCurrentItem(item);
            m_tracks->scrollToItem(item);
        }
    }

    const Album &a = m_c->album();
    if (a.isValid() && index >= 0 && index < a.songs.size()) {
        m_nowTitle->setText(a.songs.at(index).title);
        m_nowSub->setText(tr("Track %1 of %2").arg(index + 1).arg(a.songs.size()));
    } else if (a.isValid()) {
        m_nowTitle->setText(a.name);
        m_nowSub->clear();
    }
    updateWindowTitle();
}

void MainWindow::onPlayingChanged(bool playing)
{
    m_playBtn->setIcon(playing ? themed(this, "media-playback-pause", QStyle::SP_MediaPause)
                               : themed(this, "media-playback-start", QStyle::SP_MediaPlay));
    m_playBtn->setToolTip(playing ? tr("Pause") : tr("Play"));
    m_playAct->setText(playing ? tr("Pause") : tr("Play"));
}

void MainWindow::onPosition(qint64 pos, qint64 dur)
{
    m_total->setText(formatTime(dur));
    if (m_seeking)
        return;
    m_seek->setRange(0, int(qMin<qint64>(dur, INT_MAX)));
    m_seek->setValue(int(qMin<qint64>(pos, INT_MAX)));
    m_elapsed->setText(formatTime(pos));
}

void MainWindow::onCover(const QImage &img)
{
    m_coverImage = img;
    if (img.isNull()) {
        m_cover->setPixmap(QPixmap());
        m_cover->setText(tr("No cover"));
        return;
    }
    const qreal dpr = devicePixelRatioF();
    QPixmap pm = QPixmap::fromImage(
        img.scaled(QSize(kCover, kCover) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pm.setDevicePixelRatio(dpr);
    m_cover->setPixmap(pm);
}

void MainWindow::onStatus(const QString &text, bool ok)
{
    m_status->setText(QStringLiteral("<span style=\"color:%1\">&#9679;</span>&nbsp; %2")
                          .arg(ok ? QStringLiteral("#1e8e4e") : QStringLiteral("#c2410c"),
                               text.toHtmlEscaped()));
}

void MainWindow::onDeckChanged()
{
    const AlbumDeck &d = m_c->deck();
    if (d.total() > 0)
        m_round->setText(tr("Album %1 of %2 · round %3").arg(d.played()).arg(d.total()).arg(d.round()));
    else
        m_round->clear();
}

void MainWindow::updateWindowTitle()
{
    // Qt appends the application name on Linux and Windows.
    const Album &a = m_c->album();
    const int i = m_c->trackIndex();
    if (a.isValid() && i >= 0 && i < a.songs.size()) {
        const Song &s = a.songs.at(i);
        setWindowTitle(QStringLiteral("%1 — %2").arg(s.title, s.artist.isEmpty() ? a.artist : s.artist));
    } else {
        setWindowTitle(QString());
    }
}
