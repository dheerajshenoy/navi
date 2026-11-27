#pragma once

#include <QListView>

class ListView : public QListView
{
public:
    ListView(QWidget *parent = nullptr);

    void highlightNext();
    void highlightPrev();

private:
};
