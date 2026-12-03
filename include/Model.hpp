#pragma once

#include "Config.hpp"
#include "Entry.hpp"
#include "Meta.hpp"
#include "Operation.hpp"

class QFileSystemWatcher;
class QTimer;

#include <QAbstractItemModel>
#include <QColor>
#include <QDir>
#include <QFutureWatcher>
#include <QSet>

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

    const QString &path() const
    {
        return m_path;
    }

    void goForward();
    void goBack();

    bool canGoBack() const
    {
        return m_folderHistoryIndex > 0;
    }

    bool canGoForward() const
    {
        return m_folderHistoryIndex + 1 < int(m_folderHistory.size());
    }

    bool canGoUp() const
    {
        return !m_path.isEmpty() && m_path != "/";
    }

    void gotoParent(const QModelIndex &hlIndex = QModelIndex());
    void gotoChild(const QModelIndex &index = QModelIndex());

    void setPath(const QString &path, const QString &select = QString(), bool addToHistory = true);
    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index,
                  int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        Qt::ItemFlags f = QAbstractItemModel::flags(index);
        if (index.isValid())
            f |= Qt::ItemIsDragEnabled; // lets the view start drags
        return f;
    }
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    int rowOf(const QString &name) const;

    bool showHidden() const
    {
        return m_showHidden;
    }

    void setShowHidden(bool show);

    const Entry *entry(const QModelIndex &index) const
    {
        return index.isValid() ? &m_entries.at(index.row()) : nullptr;
    }

    QString fullPath(const QModelIndex &index) const
    {
        return index.isValid()
                   ? QDir(m_path).filePath(m_entries.at(index.row()).name)
                   : QString();
    }

    void addMarkRegex(const QString &pattern);
    void toggleMark(const QModelIndex &index);
    void toggleMarkReverse();

    QStringList marks() const
    {
        QStringList list(m_marks.begin(), m_marks.end());
        list.sort();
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
    void removeMark(const QString &path);
    void setMarkOperation(Operation op);
    void reload();

    void setCurrentRow(int row);

signals:
    void dirLoaded();
    void rowReady(int row);
    void markAdded(const QString &path);
    void markRemoved(const QString &path);

private:
    QIcon iconFor(const Entry &e) const;
    const QIcon &cachedIcon(const QString &key, const QString &name,
                            const QString &fallback = {}) const;
    void asyncLoadEntries(const QString &path);
    void asyncLoadMetadata();
    void onMetadataLoaded();
    void onEntriesLoaded();
    void rebuildVisibleEntries();
    QString markKey(const QString &name) const;
    void setMarked(int row, bool marked);
    void emitMarkChanged(int row);

private:
    QString m_path;
    std::vector<Entry> m_allEntries; // everything read from disk, sorted
    std::vector<Entry> m_entries;    // rows shown in the view
    bool m_showHidden                                    = false;
    QFutureWatcher<std::vector<Entry>> *m_futureWatcher  = nullptr;
    QFutureWatcher<std::vector<Meta>> *m_metadataWatcher = nullptr;
    QString m_pendingSelect;
    std::shared_ptr<std::atomic<int>> m_metadataGen
        = std::make_shared<std::atomic<int>>(0);
    QSet<QString> m_marks;      // absolute paths, kept across directories
    QSet<QString> m_markedHere; // plain names marked in m_path (for data())
    const Config &m_config;
    Operation m_markOp              = Operation::None;
    QColor m_markColor              = QColor(0, 255, 0, 64);
    QFileSystemWatcher *m_fsWatcher = nullptr;
    QTimer *m_reloadTimer           = nullptr;
    int m_currentRow                = -1;
    mutable QHash<QString, QIcon> m_iconCache; // keyed by mime name or "dir"
    int m_folderHistoryIndex = -1;
    std::vector<QString> m_folderHistory;
};
