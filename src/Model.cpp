#include "Model.hpp"

#include "DirList.hpp"
#include "UniqueFd.hpp"

#include <QFileSystemWatcher>
#include <QIcon>
#include <QTimer>

extern "C"
{
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
}

#include <QtConcurrent/QtConcurrent>

Model::Model(const Config &config, QObject *parent)
    : m_config(config), QAbstractItemModel(parent)
{
    m_futureWatcher   = new QFutureWatcher<std::vector<Entry>>(this);
    m_metadataWatcher = new QFutureWatcher<std::vector<Meta>>(this);

    connect(m_futureWatcher, &QFutureWatcher<std::vector<Entry>>::finished,
            this, &Model::onEntriesLoaded);
    connect(m_metadataWatcher, &QFutureWatcher<std::vector<Meta>>::finished,
            this, &Model::onMetadataLoaded);

    m_fsWatcher   = new QFileSystemWatcher(this);
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(150);

    connect(m_fsWatcher, &QFileSystemWatcher::directoryChanged, m_reloadTimer,
            qOverload<>(&QTimer::start));
    connect(m_reloadTimer, &QTimer::timeout, this, &Model::reload);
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
            return m_markedHere.contains(entry.name);

        case Qt::BackgroundRole:
            // The header style needs the line-number header; without it,
            // tint the row so marks stay visible
            return (m_config.mark.style == Config::MarkStyle::Background
                    || !m_config.line_number.enabled)
                           && m_markedHere.contains(entry.name)
                       ? QVariant(markColor())
                       : QVariant();

        case Qt::DecorationRole:
        {
            if (m_config.showIcons)
                return iconFor(entry);
            else
                return QVariant();
        }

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
        return markColor();

    if (role == Qt::DisplayRole)
    {
        if (!m_config.line_number.relative || m_currentRow < 0)
        {
            return section + 1;
        }
        else
        {
            const int d = qAbs(section - m_currentRow);
            return d == 0 ? section + 1 : d;
        }
    }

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
Model::setPath(const QString &path, const QString &select, bool addToHistory)
{
    ++*m_metadataGen; // abandon any metadata scan of the old directory
    beginResetModel();
    m_allEntries.clear();
    m_entries.clear();
    // Collapse "//", trailing slashes and "." / ".." in typed paths
    m_path = path.isEmpty() ? path : QDir::cleanPath(path);
    endResetModel();

    const bool sameAsCurrent
        = m_folderHistoryIndex >= 0
          && m_folderHistory[m_folderHistoryIndex] == m_path;
    if (addToHistory && !m_path.isEmpty() && !sameAsCurrent)
    {
        m_folderHistory.resize(m_folderHistoryIndex + 1); // drop forward branch
        m_folderHistory.push_back(m_path);
        m_folderHistoryIndex = int(m_folderHistory.size()) - 1;
    }

    m_pendingSelect = select;
    asyncLoadEntries(m_path);
    if (!m_fsWatcher->directories().isEmpty())
        m_fsWatcher->removePaths(m_fsWatcher->directories());
    m_fsWatcher->addPath(m_path);
}

void
Model::asyncLoadEntries(const QString &path)
{
    auto future = QtConcurrent::run([path]() -> std::vector<Entry>
    {
        std::vector<Entry> entries = listDir(path);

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
    // The worker must not touch the model (it may be gone by the time it
    // runs), so it gets its own copies and a shared generation counter.
    auto gen             = m_metadataGen;
    const int my         = ++*gen;
    const QByteArray dir = m_path.toLocal8Bit();
    std::vector<QByteArray> names;
    names.reserve(m_allEntries.size());
    for (const Entry &e : m_allEntries)
        names.push_back(e.name.toLocal8Bit());

    m_metadataWatcher->setFuture(
        QtConcurrent::run([gen, my, dir, names = std::move(names)]()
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
            if (::fstatat(dfd.get(), names[i].constData(), &st, 0) == 0)
                out[i] = {.size = st.st_size, .mtime = st.st_mtime};
        }
        return out;
    }));
}

void
Model::onMetadataLoaded()
{
    auto meta = m_metadataWatcher->future().takeResult();
    if (meta.size() != m_allEntries.size())
        return; // cancelled, or the directory changed underneath us

    // Update in place: a model reset here would throw away the current
    // index / selection that rowReady() just set.
    for (size_t i = 0; i < meta.size(); ++i)
    {
        m_allEntries[i].size  = meta[i].size;
        m_allEntries[i].mtime = meta[i].mtime;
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

// Marks or unmarks the entry at `row` and tells listeners. The caller
// emits the row's dataChanged.
void
Model::setMarked(int row, bool marked)
{
    const QString &name = m_entries[row].name;
    if (marked)
    {
        m_markedHere.insert(name);
        m_marks.insert(markKey(name));
        emit markAdded(markKey(name));
    }
    else
    {
        m_markedHere.remove(name);
        m_marks.remove(markKey(name));
        emit markRemoved(markKey(name));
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

    setMarked(row, !m_markedHere.contains(m_entries[row].name));
    emitMarkChanged(row);
}

void
Model::toggleMarkReverse()
{
    for (int row = 0; row < m_entries.size(); ++row)
    {
        setMarked(row, !m_markedHere.contains(m_entries[row].name));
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
        if (!m_markedHere.contains(m_entries[row].name))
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
        if (m_markedHere.contains(m_entries[row].name))
        {
            setMarked(row, false);
            emitMarkChanged(row);
        }
    }
}

// Mark tint for the pending operation, taken from the config
QColor
Model::markColor() const
{
    const float *c = m_config.mark.markColor;
    switch (m_markOp)
    {
        case Operation::Move:
            c = m_config.mark.moveColor;
            break;
        case Operation::Copy:
            c = m_config.mark.copyColor;
            break;
        default:
            break;
    }
    return QColor::fromRgbF(c[0], c[1], c[2], c[3]);
}

void
Model::setMarkOperation(Operation op)
{
    m_markOp = op;

    for (int row = 0; row < m_entries.size(); ++row)
        emitMarkChanged(row);
}

// Regex pattern matching
void
Model::addMarkRegex(const QString &regexpattern)
{
    QRegularExpression re(regexpattern);
    if (!re.isValid())
        return;

    for (int row = 0; row < m_entries.size(); ++row)
    {
        const QString &name = m_entries[row].name;
        if (re.match(name).hasMatch() && !m_markedHere.contains(name))
        {
            setMarked(row, true);
            emitMarkChanged(row);
        }
    }
}

void
Model::reload()
{
    asyncLoadEntries(m_path);
}

QIcon
Model::iconFor(const Entry &e) const
{
    if (e.type == DT_DIR)
        return cachedIcon("dir", "inode-directory", "folder");

    static QMimeDatabase db;
    const QMimeType mt
        = db.mimeTypeForFile(e.name, QMimeDatabase::MatchExtension);

    return cachedIcon(mt.name(), mt.iconName(), mt.genericIconName());
}

const QIcon &
Model::cachedIcon(const QString &key, const QString &name,
                  const QString &fallback) const
{
    auto it = m_iconCache.find(key);
    if (it == m_iconCache.end())
        it = m_iconCache.insert(
            key, QIcon::fromTheme(name, QIcon::fromTheme(fallback)));
    return *it;
}

void
Model::setCurrentRow(int row)
{
    if (row == m_currentRow)
        return;
    m_currentRow = row;
    if (!m_entries.empty())
        emit headerDataChanged(Qt::Vertical, 0, int(m_entries.size()) - 1);
}

void
Model::goForward()
{
    if (!canGoForward())
        return;
    setPath(m_folderHistory.at(++m_folderHistoryIndex), QString(), false);
}

void
Model::goBack()
{
    if (!canGoBack())
        return;
    setPath(m_folderHistory.at(--m_folderHistoryIndex), QString(), false);
}
