#pragma once

#include <QWidget>

class QListWidget;
class BookmarkManager;

// Shows the bookmarks. Purely a view of the manager; user actions go out as
// signals.
class BookmarkList : public QWidget
{
    Q_OBJECT
public:
    explicit BookmarkList(BookmarkManager *manager, QWidget *parent = nullptr);
    void focusList();
    void removeCurrent(); // ask for the highlighted bookmark to be removed

signals:
    void bookmarkActivated(const QString &path); // Enter / double-click
    void bookmarkRemoveRequested(const QString &path);

private:
    void refresh();

    QListWidget *m_list        = nullptr;
    BookmarkManager *m_manager = nullptr;
};
