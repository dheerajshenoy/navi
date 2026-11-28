#pragma once

#include <QTableView>

class TableView : public QTableView
{
    Q_OBJECT

public:
    TableView(QWidget *parent = nullptr);

    void highlightNext();
    void highlightPrev();

signals:
    void currentIndexChanged(const QModelIndex &current,
                             const QModelIndex &previous);

private:
};
