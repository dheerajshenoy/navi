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

void
MarkList::highlightNext()
{
    gotoRow(qMax(0, m_listWidget->currentRow()) + 1);
}

void
MarkList::highlightPrev()
{
    gotoRow(qMax(0, m_listWidget->currentRow()) - 1);
}

void
MarkList::gotoRow(int row)
{
    const int n = m_listWidget->count();
    if (n == 0)
        return;
    m_listWidget->setCurrentRow(qBound(0, row, n - 1));
    m_listWidget->scrollToItem(m_listWidget->currentItem());
}

void
MarkList::gotoLast()
{
    gotoRow(m_listWidget->count() - 1);
}

void
MarkList::pageDown()
{
    const int step = qMax(1, m_listWidget->viewport()->height()
                                 / qMax(1, m_listWidget->sizeHintForRow(0))
                                 / 2);
    gotoRow(qMax(0, m_listWidget->currentRow()) + step);
}

void
MarkList::pageUp()
{
    const int step = qMax(1, m_listWidget->viewport()->height()
                                 / qMax(1, m_listWidget->sizeHintForRow(0))
                                 / 2);
    gotoRow(qMax(0, m_listWidget->currentRow()) - step);
}

void
MarkList::removeCurrent()
{
    if (QListWidgetItem *item = m_listWidget->currentItem())
        emit markRemoveRequested(item->text());
}

void
MarkList::focusList()
{
    m_listWidget->setFocus();
}
