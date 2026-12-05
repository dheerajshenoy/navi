#include "BookmarkList.hpp"

#include "BookmarkManager.hpp"

#include <QListWidget>
#include <QListWidgetItem>
#include <QVBoxLayout>

BookmarkList::BookmarkList(BookmarkManager *manager, QWidget *parent)
    : QWidget(parent), m_manager(manager)
{
    auto *layout = new QVBoxLayout(this);
    m_list       = new QListWidget(this);
    layout->addWidget(m_list);

    connect(m_list, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item)
    {
        if (item)
            emit bookmarkActivated(item->text());
    });
    connect(m_manager, &BookmarkManager::changed, this,
            &BookmarkList::refresh);

    refresh();
}

void
BookmarkList::refresh()
{
    const QString current
        = m_list->currentItem() ? m_list->currentItem()->text() : QString();
    const int row = m_list->currentRow();

    m_list->clear();
    for (const QString &bookmark : m_manager->bookmarks())
    {
        auto *item = new QListWidgetItem(bookmark, m_list);
        item->setToolTip(bookmark);
    }

    // Keep the cursor near where it was
    const auto same = m_list->findItems(current, Qt::MatchExactly);
    if (!same.isEmpty())
        m_list->setCurrentItem(same.first());
    else if (m_list->count() > 0)
        m_list->setCurrentRow(qMin(qMax(row, 0), m_list->count() - 1));
}

void
BookmarkList::removeCurrent()
{
    if (QListWidgetItem *item = m_list->currentItem())
        emit bookmarkRemoveRequested(item->text());
}

void
BookmarkList::focusList()
{
    m_list->setFocus();
}
