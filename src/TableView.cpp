#include "TableView.hpp"

#include "Model.hpp"

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHeaderView>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QUrl>
#include <dirent.h>

namespace
{
// Many Qt styles ignore BackgroundRole on headers, so paint the tint here
class MarkHeader : public QHeaderView
{
public:
    explicit MarkHeader(QWidget *parent)
        : QHeaderView(Qt::Vertical, parent)
    {
    }

protected:
    void paintSection(QPainter *painter, const QRect &rect,
                      int logicalIndex) const override
    {
        QHeaderView::paintSection(painter, rect, logicalIndex);
        const QVariant bg
            = model()->headerData(logicalIndex, Qt::Vertical,
                                  Qt::BackgroundRole);
        if (bg.canConvert<QColor>() && bg.value<QColor>().isValid())
            painter->fillRect(rect, bg.value<QColor>());
    }
};
} // namespace

TableView::TableView(const Config &config, QWidget *parent)
    : m_config(config), QTableView(parent)
{
    setVerticalHeader(new MarkHeader(this));
    this->horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->setMinimumWidth(40);

    // The cursor is the only selection (marks are tracked separately). With
    // the default ExtendedSelection, setCurrentIndex() while Ctrl is held (as
    // with C-d / C-u) adds to the selection instead of replacing it, which
    // left a second highlighted row behind.
    setSelectionMode(QAbstractItemView::SingleSelection);
    setFrameShape(QFrame::NoFrame);
    setFrameShadow(QFrame::Plain);

    setDragEnabled(true);
    setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDropIndicatorShown(false); // we highlight the folder row instead
    horizontalHeader()->setVisible(false);

    if (m_config.line_number.enabled)
        verticalHeader()->setVisible(true);
    else
        verticalHeader()->setVisible(false);
}

void
TableView::startDrag(Qt::DropActions)
{
    emit dragRequested();
}

// Folder under `pos` if it is a directory, else the directory being listed
QString
TableView::dropTarget(const QPoint &pos, QModelIndex *folderRow) const
{
    auto *m = qobject_cast<Model *>(model());
    if (!m)
        return {};

    const QModelIndex idx = indexAt(pos);
    if (idx.isValid())
    {
        const Entry *e = m->entry(idx);
        if (e && e->type == DT_DIR)
        {
            if (folderRow)
                *folderRow = idx;
            return m->fullPath(idx);
        }
    }
    if (folderRow)
        *folderRow = QModelIndex();
    return m->path();
}

void
TableView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        event->ignore();
}

void
TableView::dragMoveEvent(QDragMoveEvent *event)
{
    if (!event->mimeData()->hasUrls())
    {
        event->ignore();
        return;
    }
    // Highlight the folder the files would land in
    QModelIndex folder;
    dropTarget(event->position().toPoint(), &folder);
    setDropRow(folder.isValid() ? folder.row() : -1);
    event->acceptProposedAction();
}

void
TableView::dragLeaveEvent(QDragLeaveEvent *event)
{
    setDropRow(-1);
    QTableView::dragLeaveEvent(event);
}

void
TableView::setDropRow(int row)
{
    if (row == m_dropRow)
        return;
    m_dropRow = row;
    viewport()->update();
}

// Outline the folder row the drop would go into
void
TableView::paintEvent(QPaintEvent *event)
{
    QTableView::paintEvent(event);
    if (m_dropRow < 0 || !model())
        return;

    QRect r = visualRect(model()->index(m_dropRow, 0));
    r.setLeft(0);
    r.setRight(viewport()->width() - 1);
    QPainter p(viewport());
    p.setPen(QPen(palette().highlight().color(), 2));
    p.drawRect(r.adjusted(1, 1, -1, -1));
}

void
TableView::dropEvent(QDropEvent *event)
{
    setDropRow(-1);
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls())
        if (url.isLocalFile()) // reject http:// etc. from browsers
            paths << url.toLocalFile();
    if (paths.isEmpty())
    {
        event->ignore();
        return;
    }

    const Qt::KeyboardModifiers mods = event->modifiers();
    Qt::DropAction action            = Qt::IgnoreAction;
    if (mods & Qt::ControlModifier)
        action = Qt::CopyAction;
    else if (mods & Qt::ShiftModifier)
        action = Qt::MoveAction;

    const QString target = dropTarget(event->position().toPoint(), nullptr);
    event->setDropAction(action == Qt::IgnoreAction ? Qt::CopyAction : action);
    event->accept();
    emit filesDropped(paths, target, action);
}

void
TableView::highlightNext()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else if (currentIndex().row() < model()->rowCount() - 1)
        setCurrentIndex(model()->index(currentIndex().row() + 1, 0));
}

void
TableView::highlightPrev()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else if (currentIndex().row() > 0)
        setCurrentIndex(model()->index(currentIndex().row() - 1, 0));
}

// Vim-style half-page scroll: the cursor and the view both move by half a
// screen, so the cursor stays at the same place on screen until an end is hit.
void
TableView::scrollHalfPage(int direction)
{
    const int rows = model()->rowCount();
    if (rows == 0)
        return;

    const int rowH = rowHeight(0);
    if (rowH <= 0)
        return;

    const int half = qMax(1, viewport()->height() / rowH / 2);
    const int cur  = currentIndex().isValid() ? currentIndex().row() : 0;
    const int next = qBound(0, cur + direction * half, rows - 1);

    setCurrentIndex(model()->index(
        next, currentIndex().isValid() ? currentIndex().column() : 0));

    // setCurrentIndex only scrolls enough to make the row visible; shift the
    // view by the same amount as the cursor afterwards
    QScrollBar *bar = verticalScrollBar();
    const int step = verticalScrollMode() == ScrollPerItem ? half : half * rowH;
    bar->setValue(bar->value() + direction * step);
}

void
TableView::pageDown()
{
    scrollHalfPage(1);
}

void
TableView::pageUp()
{
    scrollHalfPage(-1);
}
