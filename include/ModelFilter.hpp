#pragma once

#include <QSortFilterProxyModel>

class ModelFilter : public QSortFilterProxyModel
{
public:
    bool showHidden = false;
    ModelFilter(QObject *parent = nullptr) : QSortFilterProxyModel(parent) {}

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QString name = sourceModel()
                                 ->index(row, 0, parent)
                                 .data(Qt::DisplayRole)
                                 .toString();
        if (!showHidden && name.startsWith('.'))
            return false;
        return name.contains(
            filterRegularExpression()); // keep the text filter too
    }
};
