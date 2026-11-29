#include "TableView.hpp"

#include <QHeaderView>
#include <QScrollBar>

TableView::TableView(QWidget *parent) : QTableView(parent)
{
    this->horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->setMinimumWidth(40);

    // The cursor is the only selection (marks are tracked separately). With
    // the default ExtendedSelection, setCurrentIndex() while Ctrl is held (as
    // with C-d / C-u) adds to the selection instead of replacing it, which
    // left a second highlighted row behind.
    setSelectionMode(QAbstractItemView::SingleSelection);
    setFrameShape(QFrame::NoFrame);
    setFrameShadow(QFrame::Plain);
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

    setCurrentIndex(model()->index(next, currentIndex().isValid()
                                             ? currentIndex().column()
                                             : 0));

    // setCurrentIndex only scrolls enough to make the row visible; shift the
    // view by the same amount as the cursor afterwards
    QScrollBar *bar  = verticalScrollBar();
    const int step   = verticalScrollMode() == ScrollPerItem ? half
                                                             : half * rowH;
    bar->setValue(bar->value() + direction * step);
}

// C-d
void
TableView::pageDown()
{
    scrollHalfPage(1);
}

// C-u
void
TableView::pageUp()
{
    scrollHalfPage(-1);
}
