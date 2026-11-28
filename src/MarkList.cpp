#include "MarkList.hpp"

#include <QKeySequence>
#include <QListWidget>
#include <QShortcut>
#include <QVBoxLayout>

MarkList::MarkList(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();
}

void
MarkList::initUI()
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    m_listWidget        = new QListWidget(this);
    layout->addWidget(m_listWidget);
}

void
MarkList::initConnections()
{
    // Enter or double-click: go to the file
    connect(m_listWidget, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item)
    {
        if (item)
            emit markActivated(item->text());
    });

    // Delete: unmark the selected item (the model confirms via removeMark())
    auto *del = new QShortcut(QKeySequence(Qt::Key_Delete), m_listWidget);
    del->setContext(Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, this, [this]()
    {
        if (QListWidgetItem *item = m_listWidget->currentItem())
            emit markRemoveRequested(item->text());
    });
}

void
MarkList::addMark(const QString &path)
{
    if (!m_listWidget->findItems(path, Qt::MatchExactly).isEmpty())
        return;
    auto *item = new QListWidgetItem(path, m_listWidget);
    item->setToolTip(path);
}

void
MarkList::removeMark(const QString &path)
{
    const auto items = m_listWidget->findItems(path, Qt::MatchExactly);
    for (QListWidgetItem *item : items)
        delete m_listWidget->takeItem(m_listWidget->row(item));
}

void
MarkList::clearMarks()
{
    m_listWidget->clear();
}
