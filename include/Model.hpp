#pragma once

#include "Config.hpp"
#include "Entry.hpp"
#include "Meta.hpp"
#include "Operation.hpp"

#include <QAbstractItemModel>
#include <QColor>
#include <QFutureWatcher>
#include <QSet>
#include <algorithm>

const std::unordered_map<Operation, QColor> OperationNames
    = {{Operation::Copy, QColor(0, 255, 0, 64)},
       {Operation::Move, QColor(255, 0, 0, 64)},
       {Operation::None, QColor(0, 0, 0, 0)}};

class Model : public QAbstractItemModel
{
    Q_OBJECT
public:
    enum Roles
    {
        TypeRole   = Qt::UserRole,
        SizeRole   = Qt::UserRole + 1,
        MtimeRole  = Qt::UserRole + 2,
        NameRole   = Qt::UserRole + 3,
        MarkedRole = Qt::UserRole + 4,
    };

    Model(const Config &config, QObject *parent = nullptr);
    ~Model();

    // Paths are raw bytes (a file name need not be valid UTF-8); QString
    // versions are for display only.
    const QByteArray &pathRaw() const
    {
        return m_path;
    }

    QString path() const
    {
        return QString::fromLocal8Bit(m_path);
    }

    // Absolute path of the entry `raw` in the current directory
    QByteArray pathFor(const QByteArray &raw) const;

    void gotoParent(const QModelIndex &hlIndex = QModelIndex());
    void gotoChild(const QModelIndex &index = QModelIndex());

    void setPath(const QByteArray &path,
                 const QByteArray &select = QByteArray());
    void setPath(const QString &path);
    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index,
                  int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    int rowOf(const QByteArray &raw) const;

    bool showHidden() const
    {
        return m_showHidden;
    }
    void setShowHidden(bool show);

    const Entry *entry(const QModelIndex &index) const
    {
        return index.isValid() ? &m_entries.at(index.row()) : nullptr;
    }

    void toggleMark(const QModelIndex &index);
    void toggleMarkReverse();

    QByteArrayList marks() const
    {
        QByteArrayList list(m_marks.begin(), m_marks.end());
        std::sort(list.begin(), list.end());
        return list;
    }

    void markAll();

    int markCount() const
    {
        return m_marks.size();
    }

    int markCountInDir() const
    {
        return m_markedHere.size();
    }

    void clearMarks();
    void removeMark(const QByteArray &path);
    void setMarkOperation(Operation op);

signals:
    void dirLoaded();
    void rowReady(int row);
    void markAdded(const QByteArray &path);
    void markRemoved(const QByteArray &path);

private:
    void asyncLoadEntries(const QByteArray &path);
    void asyncLoadMetadata();
    void onMetadataLoaded();
    void onEntriesLoaded();
    void rebuildVisibleEntries();
    void setMarked(int row, bool marked);
    void emitMarkChanged(int row);

private:
    QByteArray m_path;
    std::vector<Entry> m_allEntries; // everything read from disk, sorted
    std::vector<Entry> m_entries;    // rows shown in the view
    bool m_showHidden                                    = false;
    QFutureWatcher<std::vector<Entry>> *m_futureWatcher  = nullptr;
    QFutureWatcher<std::vector<Meta>> *m_metadataWatcher = nullptr;
    QByteArray m_pendingSelect;
    std::shared_ptr<std::atomic<int>> m_metadataGen
        = std::make_shared<std::atomic<int>>(0);
    QSet<QByteArray> m_marks;      // absolute paths, kept across directories
    QSet<QByteArray> m_markedHere; // plain names marked in m_path (for data())
    const Config &m_config;
    Operation m_markOp = Operation::None;
    QColor m_markColor = QColor(0, 255, 0, 64);
};
