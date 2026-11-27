#pragma once

#include <QImage>
#include <QMainWindow>

class Controller;
class QAction;
class QLabel;
class QPushButton;
class QSlider;
class QToolButton;
class QTreeWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(Controller *controller, QWidget *parent = nullptr);
    void setTrayAvailable(bool available) { m_trayAvailable = available; }
    void showAndRaise();
    void toggleVisible();
    void openSearch();

signals:
    void settingsRequested();
    void quitRequested();

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void buildUi();
    void requestQuit();
    void updateIcons();
    void updateWindowTitle();
    void onAlbumChanged();
    void onTrackChanged(int index);
    void onPlayingChanged(bool playing);
    void onPosition(qint64 pos, qint64 dur);
    void onCover(const QImage &img);
    void onStatus(const QString &text, bool ok);
    void onDeckChanged();
    void onUpNextChanged();
    static QString formatTime(qint64 ms);

    Controller *m_c;
    QLabel *m_cover = nullptr;
    QLabel *m_albumTitle = nullptr;
    QLabel *m_artist = nullptr;
    QLabel *m_meta = nullptr;
    QLabel *m_round = nullptr;
    QLabel *m_upNext = nullptr;
    QAction *m_clearUpNextAct = nullptr;
    QToolButton *m_searchBtn = nullptr;
    QTreeWidget *m_tracks = nullptr;
    QLabel *m_elapsed = nullptr;
    QLabel *m_total = nullptr;
    QSlider *m_seek = nullptr;
    QLabel *m_nowTitle = nullptr;
    QLabel *m_nowSub = nullptr;
    QToolButton *m_playBtn = nullptr;
    QToolButton *m_prevBtn = nullptr;
    QToolButton *m_nextBtn = nullptr;
    QPushButton *m_nextAlbumBtn = nullptr;
    QLabel *m_volumeIcon = nullptr;
    QSlider *m_volume = nullptr;
    QLabel *m_status = nullptr;
    QAction *m_playAct = nullptr;

    QImage m_coverImage;
    bool m_seeking = false;
    bool m_trayAvailable = false;
    bool m_quitting = false;
    bool m_searchOpen = false;
};
