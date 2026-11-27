#include "ListView.hpp"

ListView::ListView(QWidget *parent) : QListView(parent) {}

void
ListView::highlightNext()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else if (currentIndex().row() + 1 < model()->rowCount())
        setCurrentIndex(model()->index(currentIndex().row() + 1, 0));
}

void
ListView::highlightPrev()
{
    if (!currentIndex().isValid())
        setCurrentIndex(model()->index(0, 0));
    else if (currentIndex().row() > 0)
        setCurrentIndex(model()->index(currentIndex().row() - 1, 0));
}
