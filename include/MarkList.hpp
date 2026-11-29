#pragma once

#include <QWidget>

class QListWidget;

// Shows the marked paths. Purely a view: the Model owns the marks and tells
// this widget through addMark/removeMark; user actions go out as signals.
class MarkList : public QWidget
{
    Q_OBJECT
public:
    MarkList(QWidget *parent = nullptr);

    void addMark(const QString &path);
    void removeMark(const QString &path);
    void clearMarks();

    // Cursor movement for the key handler (vim-style)
    void highlightNext();
    void highlightPrev();
    void gotoRow(int row); // clamped to the list
    void gotoLast();
    void pageDown();
    void pageUp();
    void removeCurrent(); // ask for the highlighted mark to be removed
    void focusList();

signals:
    void markRemoveRequested(const QString &path); // Delete on an item
    void markActivated(const QString &path);       // Enter / double-click

private:
    void initUI();
    void initConnections();

    QListWidget *m_listWidget = nullptr;
};
