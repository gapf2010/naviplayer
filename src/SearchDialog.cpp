#include "SearchDialog.h"

#include "Controller.h"
#include "TextUtil.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kMaxShown = 300; // keeps the list quick to fill with a big library
}

SearchDialog::SearchDialog(Controller *controller, QWidget *parent)
    : QDialog(parent)
    , m_c(controller)
{
    setWindowTitle(tr("Find album"));
    auto *layout = new QVBoxLayout(this);

    m_query = new QLineEdit;
    m_query->setPlaceholderText(tr("Album or artist"));
    m_query->setClearButtonEnabled(true);
    m_query->installEventFilter(this);

    m_results = new QListWidget;
    m_results->setUniformItemSizes(true);
    m_results->setAlternatingRowColors(true);

    m_count = new QLabel;
    m_count->setForegroundRole(QPalette::PlaceholderText);

    auto *buttons = new QDialogButtonBox;
    m_playNow = buttons->addButton(tr("Play now"), QDialogButtonBox::AcceptRole);
    m_playNext = buttons->addButton(tr("Play next"), QDialogButtonBox::ActionRole);
    buttons->addButton(QDialogButtonBox::Close);
    m_playNow->setDefault(true);
    m_playNow->setToolTip(tr("Stop the current album and play this one. The current album goes back into "
                             "the rotation."));
    m_playNext->setToolTip(tr("Play this album when the current one ends"));

    layout->addWidget(m_query);
    layout->addWidget(m_results, 1);
    layout->addWidget(m_count);
    layout->addWidget(buttons);

    connect(m_query, &QLineEdit::textChanged, this, &SearchDialog::refilter);
    // Enter in the search box presses the default button, "Play now".
    connect(m_results, &QListWidget::itemActivated, this, [this] { play(true); });
    connect(m_results, &QListWidget::currentItemChanged, this, &SearchDialog::updateButtons);
    connect(m_playNow, &QPushButton::clicked, this, [this] { play(true); });
    connect(m_playNext, &QPushButton::clicked, this, [this] { play(false); });
    connect(buttons, &QDialogButtonBox::rejected, this, &SearchDialog::reject);

    // Prepare the folded names once; filtering then only compares strings.
    const QList<SearchEntry> entries = m_c->searchEntries();
    m_items.reserve(entries.size());
    for (const SearchEntry &e : entries)
        m_items.append(Item{e, foldForSearch(e.name), foldForSearch(e.artist)});
    std::sort(m_items.begin(), m_items.end(), [](const Item &a, const Item &b) {
        if (a.artist != b.artist)
            return a.artist < b.artist;
        return a.name < b.name;
    });

    resize(520, 480);
    refilter();
    m_query->setFocus();
}

void SearchDialog::refilter()
{
    const QString query = foldForSearch(m_query->text());
    const QStringList words = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);

    // Every word must appear in the album or artist name, in any order.
    // Best matches first: album name starts with the text, then contains it,
    // then the artist matches it, then the words are spread over both.
    struct Hit {
        int rank;
        int index;
    };
    QList<Hit> hits;
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &it = m_items.at(i);
        bool all = true;
        for (const QString &w : words) {
            if (!it.name.contains(w) && !it.artist.contains(w)) {
                all = false;
                break;
            }
        }
        if (!all)
            continue;
        int rank = 3;
        if (query.isEmpty())
            rank = 0;
        else if (it.name.startsWith(query))
            rank = 0;
        else if (it.name.contains(query))
            rank = 1;
        else if (it.artist.contains(query))
            rank = 2;
        hits.append(Hit{rank, i});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.rank < b.rank; });

    m_results->clear();
    const int shown = int(qMin<qsizetype>(hits.size(), kMaxShown));
    for (int i = 0; i < shown; ++i) {
        const SearchEntry &e = m_items.at(hits.at(i).index).entry;
        QStringList details;
        details << (e.artist.isEmpty() ? tr("Unknown artist") : e.artist);
        if (e.year > 0)
            details << QString::number(e.year);
        details << (e.local ? tr("Local") : tr("Navidrome"));
        auto *item = new QListWidgetItem(e.name + QLatin1Char('\n') + details.join(QStringLiteral(" · ")),
                                         m_results);
        item->setData(Qt::UserRole, e.id);
    }
    if (shown > 0)
        m_results->setCurrentRow(0);

    if (m_items.isEmpty())
        m_count->setText(tr("No albums in the rotation yet."));
    else if (hits.isEmpty())
        m_count->setText(tr("No albums match."));
    else if (hits.size() > shown)
        m_count->setText(tr("%1 albums match, showing the first %2. Type more to narrow it down.")
                             .arg(hits.size())
                             .arg(shown));
    else
        m_count->setText(tr("%n album(s)", "", int(hits.size())));
    updateButtons();
}

void SearchDialog::updateButtons()
{
    const bool has = m_results->currentItem() != nullptr;
    m_playNow->setEnabled(has);
    m_playNext->setEnabled(has);
}

void SearchDialog::play(bool now)
{
    const QListWidgetItem *item = m_results->currentItem();
    if (!item)
        return;
    const QString id = item->data(Qt::UserRole).toString();
    if (now)
        m_c->playAlbumNow(id);
    else
        m_c->playAlbumNext(id);
    accept();
}

bool SearchDialog::eventFilter(QObject *watched, QEvent *event)
{
    // Arrow keys in the search box move through the results.
    if (watched == m_query && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
            QCoreApplication::sendEvent(m_results, event);
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}
