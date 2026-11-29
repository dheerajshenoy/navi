#include "Model.hpp"

#include "UniqueFd.hpp"

#include <fcntl.h>

extern "C"
{
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
}

#include <QtConcurrent/QtConcurrent>
#include <climits>

Model::Model(const Config &config, QObject *parent)
    : m_config(config), QAbstractItemModel(parent)
{
    m_futureWatcher   = new QFutureWatcher<std::vector<Entry>>(this);
    m_metadataWatcher = new QFutureWatcher<std::vector<Meta>>(this);

    connect(m_futureWatcher, &QFutureWatcher<std::vector<Entry>>::finished,
            this, &Model::onEntriesLoaded);
    connect(m_metadataWatcher, &QFutureWatcher<std::vector<Meta>>::finished,
            this, &Model::onMetadataLoaded);
}

Model::~Model()
{
    m_futureWatcher->cancel();
    m_metadataWatcher->cancel();

    m_futureWatcher->waitForFinished();
    m_metadataWatcher->waitForFinished();
}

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
            return m_markedHere.contains(entry.raw);

        case Qt::BackgroundRole:
            return m_config.mark.style == Config::MarkStyle::Background
                           && m_markedHere.contains(entry.raw)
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
        && m_markedHere.contains(m_entries[section].raw))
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

// Lexically normalises a path (absolute result): collapses "//", "." and
// "..", drops a trailing slash. Works on bytes, so any file name survives.
static QByteArray
cleanPathRaw(const QByteArray &path)
{
    if (path.isEmpty())
        return path;

    QByteArray abs = path;
    if (abs[0] != '/')
    {
        char buf[PATH_MAX];
        if (::getcwd(buf, sizeof buf))
            abs = QByteArray(buf) + '/' + path;
    }

    QByteArrayList parts;
    for (const QByteArray &seg : abs.split('/'))
    {
        if (seg.isEmpty() || seg == ".")
            continue;
        if (seg == "..")
        {
            if (!parts.isEmpty())
                parts.removeLast();
            continue;
        }
        parts << seg;
    }
    return '/' + parts.join('/');
}

void
Model::setPath(const QString &path)
{
    setPath(path.toLocal8Bit());
}

void
Model::setPath(const QByteArray &path, const QByteArray &select)
{
    ++*m_metadataGen; // abandon any metadata scan of the old directory
    beginResetModel();
    m_allEntries.clear();
    m_entries.clear();
    m_path = cleanPathRaw(path);
    endResetModel();

    m_pendingSelect = select;
    asyncLoadEntries(m_path);
}

void
Model::asyncLoadEntries(const QByteArray &path)
{
    auto future = QtConcurrent::run([path]() -> std::vector<Entry>
    {
        std::vector<Entry> entries;

        if (DIR *d = ::opendir(path.constData()))
        {
            const int dfd = ::dirfd(d);
            while (dirent *de = ::readdir(d))
            {
                const char *n = de->d_name;
                if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
                    continue;

                Entry e;
                e.raw  = QByteArray(n);
                e.name = QString::fromUtf8(e.raw); // display only; may be lossy
                e.type = de->d_type;

                if (e.type == DT_UNKNOWN || e.type == DT_LNK)
                {
                    struct stat st;
                    if (::fstatat(dfd, n, &st, 0) == 0) // follows the link
                        e.type = S_ISDIR(st.st_mode) ? DT_DIR : DT_REG;
                    // broken link: leave DT_LNK / DT_UNKNOWN
                }
                entries.push_back(std::move(e));
            }
            ::closedir(d);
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

    const int slash          = m_path.lastIndexOf('/');
    const QByteArray leaving = m_path.mid(slash + 1);
    setPath(slash <= 0 ? QByteArray("/") : m_path.left(slash), leaving);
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

    const QByteArray child = pathFor(entry.raw);
    if (::access(child.constData(), R_OK | X_OK) != 0)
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
        if (m_showHidden || !e.raw.startsWith('.'))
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
Model::rowOf(const QByteArray &raw) const
{
    for (size_t i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].raw == raw)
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
        if (m_marks.contains(pathFor(e.raw)))
            m_markedHere.insert(e.raw);

    const int row = m_pendingSelect.isEmpty() ? -1 : rowOf(m_pendingSelect);
    m_pendingSelect.clear();
    emit rowReady(row);

    emit dirLoaded();
    asyncLoadMetadata();
}

void
Model::asyncLoadMetadata()
{
    auto gen             = m_metadataGen;
    const int my         = ++*gen;
    const QByteArray dir = m_path; // copy: the worker outlives this call
    std::vector<QByteArray> names;
    names.reserve(m_allEntries.size());

    for (const Entry &e : m_allEntries)
        names.push_back(e.raw);

    m_metadataWatcher->setFuture(
        QtConcurrent::run([gen, my, dir, names = std::move(names)]() mutable
    {
        std::vector<Meta> out(names.size());
        UniqueFd dfd{
            ::open(dir.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
        if (!dfd)
            return out;

        for (size_t i = 0; i < names.size(); ++i)
        {
            if (gen->load(std::memory_order_relaxed) != my)
                return std::vector<Meta>(); // newer load started, give up

            struct stat st;
            if (fstatat(dfd.get(), names[i].constData(), &st, 0) == 0)
            {
                out[i] = {.size = st.st_size, .mtime = st.st_mtime};
            }
        }

        return out;
    }));
}

void
Model::onMetadataLoaded()
{
    auto meta = m_metadataWatcher->future().takeResult(); // moves, no copy
    if (meta.size() != m_allEntries.size())
        return; // stale / cancelled
    for (size_t i = 0; i < meta.size(); ++i)
    {
        m_allEntries[i].size  = meta[i].size;
        m_allEntries[i].mtime = meta[i].mtime;
    }
    rebuildVisibleEntries();
    if (!m_entries.empty())
        emit dataChanged(index(0, 0), index(int(m_entries.size()) - 1, 0),
                         {SizeRole, MtimeRole});
}

QByteArray
Model::pathFor(const QByteArray &raw) const
{
    return m_path.endsWith('/') ? m_path + raw : m_path + '/' + raw;
}

// Marks or unmarks the entry at `row` and tells listeners. The caller
// emits the row's dataChanged.
void
Model::setMarked(int row, bool marked)
{
    const QByteArray &raw = m_entries[row].raw;
    const QByteArray key  = pathFor(raw);
    if (marked)
    {
        m_markedHere.insert(raw);
        m_marks.insert(key);
        emit markAdded(key);
    }
    else
    {
        m_markedHere.remove(raw);
        m_marks.remove(key);
        emit markRemoved(key);
    }
}

void
Model::toggleMark(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const int row = index.row();
    if (row < 0 || row >= int(m_entries.size()))
        return;

    setMarked(row, !m_markedHere.contains(m_entries[row].raw));
    emitMarkChanged(row);
}

void
Model::toggleMarkReverse()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        setMarked(row, !m_markedHere.contains(m_entries[row].raw));
        emitMarkChanged(row);
    }
}

void
Model::removeMark(const QByteArray &path)
{
    // Marks can be in any folder, not just the one being viewed
    if (!m_marks.remove(path))
        return;
    emit markRemoved(path);

    // Only touch the visible state if the file is in the current folder
    const int slash = path.lastIndexOf('/');
    if (slash < 0)
        return;
    const QByteArray dir  = slash == 0 ? QByteArray("/") : path.left(slash);
    const QByteArray name = path.mid(slash + 1);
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
        if (!m_markedHere.contains(m_entries[row].raw))
        {
            setMarked(row, true);
            emitMarkChanged(row);
        }
    }
}

void
Model::clearMarks()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        if (m_markedHere.contains(m_entries[row].raw))
        {
            setMarked(row, false);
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
