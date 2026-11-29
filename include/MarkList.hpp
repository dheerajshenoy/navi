#pragma once

#include <QWidget>

class QListWidget;
class QListWidgetItem;

// Shows the marked paths. Purely a view: the Model owns the marks and tells
// this widget through addMark/removeMark; user actions go out as signals.
class MarkList : public QWidget
{
    Q_OBJECT
public:
    MarkList(QWidget *parent = nullptr);

    // Paths are raw bytes; the list shows them decoded, but keeps the bytes
    void addMark(const QByteArray &path);
    void removeMark(const QByteArray &path);
    void clearMarks();

signals:
    void markRemoveRequested(const QByteArray &path); // Delete on an item
    void markActivated(const QByteArray &path);       // Enter / double-click

private:
    void initUI();
    void initConnections();
    QListWidgetItem *findItem(const QByteArray &path) const;

    QListWidget *m_listWidget = nullptr;
};
