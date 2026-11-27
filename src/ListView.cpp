#include "ListView.hpp"

ListView::ListView(QWidget *parent) : QListView(parent) {}

void
ListView::highlightNext()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else
        setCurrentIndex(model()->index(currentIndex().row() + 1, 0));
}

void
ListView::highlightPrev()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else
        setCurrentIndex(model()->index(currentIndex().row() - 1, 0));
}
