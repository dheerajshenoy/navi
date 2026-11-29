#include "TableView.hpp"

#include <QHeaderView>

TableView::TableView(QWidget *parent) : QTableView(parent)
{
    this->horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->setMinimumWidth(40);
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
