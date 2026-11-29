#include "Model.hpp"

extern "C"
{
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
}

#include <QtConcurrent/QtConcurrent>

Model::Model(const Config &config, QObject *parent)
    : m_config(config), QAbstractItemModel(parent)
{
    m_futureWatcher   = new QFutureWatcher<std::vector<Entry>>(this);
    m_metadataWatcher = new QFutureWatcher<std::vector<Entry>>(this);

    connect(m_futureWatcher, &QFutureWatcher<std::vector<Entry>>::finished,
            this, &Model::onEntriesLoaded);
    connect(m_metadataWatcher, &QFutureWatcher<std::vector<Entry>>::finished,
            this, &Model::onMetadataLoaded);
}

Model::~Model() {}

QModelIndex
Model::index(int row, int column, const QModelIndex &parent) const
{
    if (parent.isValid())
        return QModelIndex();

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
            return entry.type == DT_DIR ? entry.name + "/" : entry.name;

        case NameRole:
            return entry.name;

        case TypeRole:
            return entry.type;

        case SizeRole:
            return QVariant::fromValue(entry.size);

        case MtimeRole:
            return QVariant::fromValue(entry.mtime);

        case MarkedRole:
            return m_markedHere.contains(entry.name);

        case Qt::BackgroundRole:
            return m_config.mark.style == Config::MarkStyle::Background
                           && m_markedHere.contains(entry.name)
                       ? QVariant(m_markColor)
                       : QVariant();

        default:
            return QVariant();
    }
}

QVariant
Model::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Vertical || section < 0
        || section >= int(m_entries.size()))
        return QAbstractItemModel::headerData(section, orientation, role);

    // Mark style "header": tint the row-number cell instead of the row
    if (role == Qt::BackgroundRole
        && m_config.mark.style == Config::MarkStyle::Header
        && m_markedHere.contains(m_entries[section].name))
        return m_markColor;

    if (role == Qt::DisplayRole)
        return section + 1;

    return QAbstractItemModel::headerData(section, orientation, role);
}

void
Model::emitMarkChanged(int row)
{
    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx, {MarkedRole, Qt::BackgroundRole});
    emit headerDataChanged(Qt::Vertical, row, row);
}

void
Model::setPath(const QString &path, const QString &select)
{
    ++m_metadataGen; // abandon any metadata scan of the old directory
    beginResetModel();
    m_allEntries.clear();
    m_entries.clear();
    // Collapse "//", trailing slashes and "." / ".." in typed paths
    m_path = path.isEmpty() ? path : QDir::cleanPath(path);
    endResetModel();

    m_pendingSelect = select;
    asyncLoadEntries(m_path);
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
                e.type = entry->d_type;
                e.name = QString::fromUtf8(entry->d_name);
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
    if (m_path.isEmpty() || m_path == "/")
        return;

    const int slash       = m_path.lastIndexOf('/');
    const QString leaving = m_path.mid(slash + 1);
    setPath(slash <= 0 ? QStringLiteral("/") : m_path.left(slash), leaving);
}

void
Model::gotoChild(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const int row = index.row();
    if (row < 0 || row >= m_entries.size())
        return;

    const Entry &entry = m_entries[row];
    if (entry.type != DT_DIR)
        return;

    const QString child = markKey(entry.name);
    if (::access(child.toLocal8Bit().constData(), R_OK | X_OK) != 0)
        return;

    setPath(child);
}

// Call between beginResetModel() and endResetModel().
void
Model::rebuildVisibleEntries()
{
    m_entries.clear();
    m_entries.reserve(m_allEntries.size());
    for (const Entry &e : m_allEntries)
        if (m_showHidden || !e.name.startsWith('.'))
            m_entries.push_back(e);
}

void
Model::setShowHidden(bool show)
{
    if (show == m_showHidden)
        return;

    beginResetModel();
    m_showHidden = show;
    rebuildVisibleEntries();
    endResetModel();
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
    beginResetModel();
    m_allEntries = m_futureWatcher->result();
    rebuildVisibleEntries();
    endResetModel();

    // Rebuild the set of marked entries in this directory
    // to avoid QString operations in data() and isMarked() for every paint
    // call.
    m_markedHere.clear();
    for (const Entry &e : m_allEntries)
        if (m_marks.contains(markKey(e.name)))
            m_markedHere.insert(e.name);

    const int row = m_pendingSelect.isEmpty() ? -1 : rowOf(m_pendingSelect);
    m_pendingSelect.clear();
    emit rowReady(row);

    emit dirLoaded();
    asyncLoadMetadata();
}

void
Model::asyncLoadMetadata()
{
    const int gen     = ++m_metadataGen;
    const QString dir = m_path;

    // The worker gets its own snapshot; it must not touch m_allEntries,
    // which the GUI thread keeps modifying. (QString copies are cheap:
    // shared data.)
    std::vector<Entry> snapshot = m_allEntries;

    auto future = QtConcurrent::run(
        [this, gen, dir, entries = std::move(snapshot)]() mutable
    {
        for (Entry &e : entries)
        {
            if (m_metadataGen != gen)
                return std::vector<Entry>(); // newer load started, give up

            struct stat st;
            if (stat((dir + "/" + e.name).toUtf8().constData(), &st) == 0)
            {
                e.size  = st.st_size;
                e.mtime = st.st_mtime;
            }
        }
        return std::move(entries);
    });

    m_metadataWatcher->setFuture(future);
}

void
Model::onMetadataLoaded()
{
    const std::vector<Entry> loaded = m_metadataWatcher->result();
    if (loaded.empty() || loaded.size() != m_allEntries.size())
        return; // cancelled, or the directory changed underneath us

    // Update in place: a model reset here would throw away the current
    // index / selection that rowReady() just set.
    for (size_t i = 0; i < loaded.size(); ++i)
    {
        if (m_allEntries[i].name != loaded[i].name)
            return; // different listing, discard
        m_allEntries[i].size  = loaded[i].size;
        m_allEntries[i].mtime = loaded[i].mtime;
    }

    // Same rows as before, so no reset needed
    rebuildVisibleEntries();
    if (!m_entries.empty())
        emit dataChanged(index(0, 0),
                         index(int(m_entries.size()) - 1, columnCount() - 1),
                         {SizeRole, MtimeRole});
}

QString
Model::markKey(const QString &name) const
{
    return m_path.endsWith('/') ? m_path + name : m_path + "/" + name;
}

void
Model::toggleMark(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const int row = index.row();
    if (row < 0 || row >= int(m_entries.size()))
        return;

    const QString &name = m_entries[row].name;
    if (m_markedHere.contains(name))
    {
        m_markedHere.remove(name);
        m_marks.remove(markKey(name));
        emit markRemoved(markKey(name));
    }
    else
    {
        m_markedHere.insert(name);
        m_marks.insert(markKey(name));
        emit markAdded(markKey(name));
    }

    emitMarkChanged(row);
}

void
Model::toggleMarkReverse()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        const QString &name = m_entries[row].name;
        if (m_markedHere.contains(name))
        {
            m_markedHere.remove(name);
            m_marks.remove(markKey(name));
            emit markRemoved(markKey(name));
        }
        else
        {
            m_markedHere.insert(name);
            m_marks.insert(markKey(name));
            emit markAdded(markKey(name));
        }

        emitMarkChanged(row);
    }
}

void
Model::removeMark(const QString &path)
{
    // Marks can be in any folder, not just the one being viewed
    if (!m_marks.remove(path))
        return;
    emit markRemoved(path);

    // Only touch the visible state if the file is in the current folder
    const int slash = path.lastIndexOf('/');
    if (slash < 0)
        return;
    const QString dir  = slash == 0 ? QStringLiteral("/") : path.left(slash);
    const QString name = path.mid(slash + 1);
    if (dir != m_path)
        return;

    m_markedHere.remove(name);
    const int row = rowOf(name);
    if (row >= 0)
        emitMarkChanged(row);
}

void
Model::markAll()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        const QString &name = m_entries[row].name;
        if (!m_markedHere.contains(name))
        {
            m_markedHere.insert(name);
            m_marks.insert(markKey(name));
            emit markAdded(markKey(name));
            emitMarkChanged(row);
        }
    }
}

void
Model::clearMarks()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        const QString &name = m_entries[row].name;
        if (m_markedHere.contains(name))
        {
            m_markedHere.remove(name);
            m_marks.remove(markKey(name));
            emit markRemoved(markKey(name));
            emitMarkChanged(row);
        }
    }
}

void
Model::setMarkOperation(Operation op)
{
    m_markOp    = op;
    m_markColor = OperationNames.at(op);

    for (int row = 0; row < m_entries.size(); ++row)
        emitMarkChanged(row);
}
