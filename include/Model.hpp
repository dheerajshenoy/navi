#pragma once

#include "Entry.hpp"

#include <QAbstractItemModel>

class Model : public QAbstractItemModel
{
public:
    Model(QObject *parent = nullptr);
    ~Model();

    const QString &path() const
    {
        return m_path;
    }

    void gotoParent();
    void gotoChild(QModelIndex index = QModelIndex());

    void setPath(const QString &path);

    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index,
                  int role = Qt::DisplayRole) const override;

private:
    void asyncLoadEntries(const QString &path);

private:
    QString m_path;
    std::vector<Entry> m_entries;
    std::shared_ptr<std::atomic<int64_t>> m_gen
        = std::make_shared<std::atomic<int64_t>>(0);
};
