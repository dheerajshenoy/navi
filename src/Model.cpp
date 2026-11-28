#include "Model.hpp"

#include <QPointer>
#include <QPromise>
#include <QtConcurrent/QtConcurrent>
#include <dirent.h>

Model::Model(QObject *parent) : QAbstractItemModel(parent)
{
    m_futureWatcher = new QFutureWatcher<std::vector<Entry>>(this);
    connect(m_futureWatcher, &QFutureWatcher<std::vector<Entry>>::finished,
            this, &Model::onEntriesLoaded);
}

Model::~Model() {}

QModelIndex
Model::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || row >= m_entries.size())
        return QModelIndex();
    if (column != 0)
        return QModelIndex();

    return createIndex(row, column);
}

QModelIndex
Model::parent(const QModelIndex &index) const
{
    return QModelIndex();
}

int
Model::rowCount(const QModelIndex &parent) const
{
    return m_entries.size();
}

int
Model::columnCount(const QModelIndex &parent) const
{
    return 1;
}

QVariant
Model::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    const int row = index.row();
    if (row < 0 || row >= m_entries.size())
        return QVariant();

    const Entry &entry = m_entries[row];

    switch (role)
    {
        case Qt::DisplayRole:
            return entry.name;
        case Qt::UserRole:
            return entry.type;
        case Qt::UserRole + 1:
            return QVariant::fromValue(entry.size);
        case Qt::UserRole + 2:
            return entry.mtime;
        default:
            return QVariant();
    }
}

void
Model::setPath(const QString &path, const QString &select)
{
    beginResetModel();
    m_entries.clear();
    m_path = path;
    endResetModel();

    m_pendingSelect = select;
    asyncLoadEntries(path);
}

void
Model::asyncLoadEntries(const QString &path)
{
    auto future = QtConcurrent::run([path]() -> std::vector<Entry>
    {
        std::vector<Entry> entries;

        if (DIR *d = opendir(path.toUtf8().constData()))
        {
            while (dirent *entry = readdir(d))
            {
                if (entry->d_name[0] == '.' && entry->d_name[1] == 0)
                    continue;
                if (entry->d_name[0] == '.' && entry->d_name[1] == '.'
                    && entry->d_name[2] == 0)
                    continue;

                Entry e;
                e.type       = entry->d_type;
                QString name = QString::fromUtf8(entry->d_name);
                if (e.type == DT_DIR)
                    name = QString::fromUtf8(entry->d_name) + "/";
                e.name = name;
                entries.push_back(e);
            }
            closedir(d);
        }

        // Sort entries: directories first, then files, both alphabetically
        std::sort(entries.begin(), entries.end(),
                  [](const Entry &a, const Entry &b)
        {
            const bool ad = a.type == DT_DIR, bd = b.type == DT_DIR;
            if (ad != bd)
                return ad;
            return a.name < b.name;
        });

        return entries;
    });

    m_futureWatcher->setFuture(future);
}

void
Model::gotoParent(const QModelIndex &index)
{
    QDir dir(m_path);
    const QString leaving
        = dir.dirName() + (dir.dirName().isEmpty() ? "" : "/");
    if (!dir.cdUp())
        return;

    setPath(dir.absolutePath(), leaving);
}

bool
Model::gotoChild(const QModelIndex &index)
{
    if (!index.isValid())
        return false;

    const int row = index.row();
    if (row < 0 || row >= m_entries.size())
        return false;

    const Entry &entry = m_entries[row];
    if (entry.type != DT_DIR)
        return false;

    QDir dir(m_path);
    if (!dir.cd(entry.name))
        return false;

    setPath(dir.absolutePath());
    return true;
}

int
Model::rowOf(const QString &name) const
{
    for (size_t i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].name == name)
            return int(i);
    return -1;
}

void
Model::onEntriesLoaded()
{
    auto entries = m_futureWatcher->result();

    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();

    if (!m_pendingSelect.isEmpty())
    {
        for (int i = 0; i < int(m_entries.size()); ++i)
        {
            if (m_entries[i].name == m_pendingSelect)
            {
                emit rowReady(i);
                break;
            }
        }
        m_pendingSelect.clear();
    }
    else
    {
        emit rowReady(0);
    }

    emit dirLoaded();
}
