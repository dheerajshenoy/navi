#include "TableView.hpp"

#include <QHeaderView>

TableView::TableView(QWidget *parent) : QTableView(parent)
{
    this->horizontalHeader()->setStretchLastSection(true);

    connect(this, &TableView::currentIndexChanged, this,
            [this](const QModelIndex &current, const QModelIndex &previous)
    {
        Q_UNUSED(previous);
        emit currentIndexChanged(current, previous);
    });
}

void
TableView::highlightNext()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else if (currentIndex().row() + 1 < model()->rowCount())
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
