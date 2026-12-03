#pragma once

#include "Config.hpp"

#include <QStringList>
#include <QTableView>

class TableView : public QTableView
{
    Q_OBJECT

public:
    TableView(const Config &config, QWidget *parent = nullptr);

    void highlightNext();
    void highlightPrev();
    void pageDown();
    void pageUp();

    // Disable the built-in type-to-select; keys go through KeyHandler instead
    void keyboardSearch(const QString &search) override
    {
        Q_UNUSED(search);
    }

signals:
    // The user started dragging; Navi decides which paths go along
    void dragRequested();
    // Files dropped on the list. `targetDir` is the folder under the cursor,
    // or the current directory. `action` is IgnoreAction when the user did
    // not ask for one (no Ctrl/Shift): the receiver picks a default.
    void filesDropped(const QStringList &paths, const QString &targetDir,
                      Qt::DropAction action);
    void currentIndexChanged(const QModelIndex &current,
                             const QModelIndex &previous);

protected:
    void startDrag(Qt::DropActions supportedActions) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void setDropRow(int row);
    QString dropTarget(const QPoint &pos, QModelIndex *folderRow) const;
    void scrollHalfPage(int direction); // +1 down, -1 up
    const Config &m_config;
    int m_dropRow = -1; // folder row highlighted while dragging over it
};
