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
            emit markActivated(item->data(Qt::UserRole).toByteArray());
    });

    // Delete: unmark the selected item (the model confirms via removeMark())
    auto *del = new QShortcut(QKeySequence(Qt::Key_Delete), m_listWidget);
    del->setContext(Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, this, [this]()
    {
        if (QListWidgetItem *item = m_listWidget->currentItem())
            emit markRemoveRequested(item->data(Qt::UserRole).toByteArray());
    });
}

QListWidgetItem *
MarkList::findItem(const QByteArray &path) const
{
    for (int i = 0; i < m_listWidget->count(); ++i)
        if (m_listWidget->item(i)->data(Qt::UserRole).toByteArray() == path)
            return m_listWidget->item(i);
    return nullptr;
}

void
MarkList::addMark(const QByteArray &path)
{
    if (findItem(path))
        return;
    const QString text = QString::fromLocal8Bit(path);
    auto *item         = new QListWidgetItem(text, m_listWidget);
    item->setData(Qt::UserRole, path);
    item->setToolTip(text);
}

void
MarkList::removeMark(const QByteArray &path)
{
    if (QListWidgetItem *item = findItem(path))
        delete m_listWidget->takeItem(m_listWidget->row(item));
}

void
MarkList::clearMarks()
{
    m_listWidget->clear();
}
