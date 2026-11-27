#include "Model.hpp"

#include <QPointer>
#include <QPromise>
#include <QtConcurrent/QtConcurrent>
#include <dirent.h>

Model::Model(QObject *parent) : QAbstractItemModel(parent) {}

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
Model::setPath(const QString &path)
{
    qDebug() << "Model::setPath" << path;
    beginResetModel();
    m_entries.clear();
    m_path = path;
    endResetModel();

    const int64_t gen = m_gen->fetch_add(1) + 1;

    if (DIR *d = opendir(path.toUtf8().constData()))
    {
        std::vector<Entry> entries;
        while (dirent *entry = readdir(d))
        {
            if (entry->d_name[0] == '.' && entry->d_name[1] == 0)
                continue;
            if (entry->d_name[0] == '.' && entry->d_name[1] == '.'
                && entry->d_name[2] == 0)
                continue;

            Entry e;
            e.name = QString::fromUtf8(entry->d_name);
            e.type = entry->d_type;
            entries.push_back(e);
        }
        closedir(d);

        beginResetModel();
        m_entries = std::move(entries);
        endResetModel();
    }

    // asyncLoadEntries(path);
}

void
Model::asyncLoadEntries(const QString &path)
{
}

void
Model::gotoParent()
{
    if (m_path.isEmpty())
        return;

    const QString parentPath = QFileInfo(m_path).absolutePath();
    setPath(parentPath);
}

void
Model::gotoChild(QModelIndex index)
{
#ifdef NDEBUG
    qDebug() << "Model::gotoChild" << index.row() << index.column();
#endif
    if (!index.isValid())
        return;

    const int row = index.row();
    if (row < 0 || row >= m_entries.size())
        return;

    const Entry &entry = m_entries[row];
    if (entry.type != DT_DIR)
        return;

    const QString childPath = QDir(m_path).filePath(entry.name);
    setPath(childPath);
}
