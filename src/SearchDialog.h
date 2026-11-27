#pragma once

#include "Types.h"

#include <QDialog>
#include <QList>

class Controller;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// "Find album": search the rotation's albums by album or artist name and play
// one now or after the current album.
class SearchDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SearchDialog(Controller *controller, QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Item {
        SearchEntry entry;
        QString name;    // folded for matching
        QString artist;  // folded for matching
    };

    void refilter();
    void play(bool now);
    void updateButtons();

    Controller *m_c;
    QList<Item> m_items;
    QLineEdit *m_query;
    QListWidget *m_results;
    QLabel *m_count;
    QPushButton *m_playNow;
    QPushButton *m_playNext;
};
