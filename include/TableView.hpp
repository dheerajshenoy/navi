#pragma once

#include <QTableView>

class TableView : public QTableView
{
    Q_OBJECT

public:
    TableView(QWidget *parent = nullptr);

    void highlightNext();
    void highlightPrev();

    // Disable the built-in type-to-select; keys go through KeyHandler instead
    void keyboardSearch(const QString &search) override
    {
        Q_UNUSED(search);
    }

signals:
    void currentIndexChanged(const QModelIndex &current,
                             const QModelIndex &previous);

private:
};
