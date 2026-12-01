#include "Navi.hpp"

#include "CommandBar.hpp"
#include "KeyHandler.hpp"
#include "MarkList.hpp"
#include "OpError.hpp"
#include "PathBar.hpp"
#include "PreviewPanel.hpp"
#include "PropertiesDialog.hpp"
#include "SearchBar.hpp"
#include "StatusBar.hpp"
#include "TabWidget.hpp"
#include "TableView.hpp"
#include "UniqueFd.hpp"
#include "View.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QElapsedTimer>
#include <QFontMetrics>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <memory>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
QString
errnoString(int e)
{
    return QString::fromLocal8Bit(std::strerror(e));
}

QString
baseName(const QString &path)
{
    return path.mid(path.lastIndexOf('/') + 1);
}

QString
dirName(const QString &path)
{
    const int slash = path.lastIndexOf('/');
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

// Like `mkdir -p`
bool
makeDirs(const QString &path)
{
    const QByteArray p = path.toLocal8Bit();
    std::string partial;
    for (size_t i = 0; i <= size_t(p.size()); ++i)
    {
        if (i == size_t(p.size()) || p[i] == '/')
        {
            if (!partial.empty() && ::mkdir(partial.c_str(), 0700) < 0
                && errno != EEXIST)
                return false;
        }
        if (i < size_t(p.size()))
            partial += p[i];
    }
    return true;
}

// Creates `path` (must not exist yet) and writes `data` to it
bool
createFileExclusive(const QString &path, const QByteArray &data)
{
    const QByteArray pathC = path.toLocal8Bit();
    UniqueFd fd{::open(pathC.constData(),
                       O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)};
    if (!fd)
        return false;

    const char *p = data.constData();
    size_t left   = size_t(data.size());
    while (left > 0)
    {
        const ssize_t n = ::write(fd.get(), p, left);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            ::unlink(pathC.constData());
            return false;
        }
        p += n;
        left -= size_t(n);
    }
    return true;
}

// Returns false to abort the copy
using Progress = std::function<bool(off_t, off_t)>;

// Plain read/write copy, continuing from the current file offsets
bool
copy_read_write(int src, int dst, off_t done, off_t total,
                const Progress &on_progress)
{
    std::vector<char> buf(1 << 20); // 1 MiB
    while (done < total)
    {
        const ssize_t n = ::read(src, buf.data(), buf.size());
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            break; // source shrank / EOF

        for (ssize_t off = 0; off < n;)
        {
            const ssize_t w = ::write(dst, buf.data() + off, size_t(n - off));
            if (w < 0)
            {
                if (errno == EINTR)
                    continue;
                return false;
            }
            off += w;
        }
        done += n;
        if (!on_progress(done, total))
        {
            errno = ECANCELED;
            return false;
        }
    }
    return done == total;
}

bool
copy_with_progress(int src, int dst, off_t total, const Progress &on_progress)
{
    constexpr size_t CHUNK = 16 * 1024 * 1024; // 16 MiB
    off_t done             = 0;
    while (done < total)
    {
        size_t want = std::min<off_t>(CHUNK, total - done);
        ssize_t n   = copy_file_range(src, nullptr, dst, nullptr, want, 0);
        if (n < 0)
        {
            // Not supported for this pair of files (old kernel, other
            // filesystem, /proc, ...): finish with plain read/write
            if (errno == EXDEV || errno == ENOSYS || errno == EINVAL
                || errno == EOPNOTSUPP || errno == EPERM)
                return copy_read_write(src, dst, done, total, on_progress);
            return false;
        }
        if (n == 0)
            break; // source shrank / EOF
        done += n;
        if (!on_progress(done, total))
        {
            errno = ECANCELED;
            return false;
        }
    }
    return done == total;
}

// Copies one regular file. On failure, sets `error`, removes any partial
// destination file and returns false.
bool
copyOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error)
{
    const QByteArray srcC = srcPath.toLocal8Bit();
    const QByteArray dstC = dstPath.toLocal8Bit();

    UniqueFd src{::open(srcC.constData(), O_RDONLY | O_CLOEXEC)};
    if (!src)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    struct stat st{};
    if (::fstat(src.get(), &st) < 0)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode))
    {
        error.err = EINVAL;
        error.msg = "not a regular file (folders not supported yet)";
        return false;
    }

    UniqueFd dst{::open(dstC.constData(),
                        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                        st.st_mode & 0777)};
    if (!dst)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    // Reflink first (instant on Btrfs/XFS), else kernel copy with progress.
    bool ok        = ::ioctl(dst.get(), FICLONE, src.get()) == 0;
    int savedErrno = errno;
    if (!ok)
    {
        ok = copy_with_progress(src.get(), dst.get(), st.st_size, onProgress);
        savedErrno = errno;
    }

    if (::close(dst.release()) < 0 && ok)
    {
        ok         = false;
        savedErrno = errno;
    }

    if (!ok)
    {
        error.err = savedErrno;
        error.msg = errnoString(savedErrno);
        ::unlink(dstC.constData());
    }
    return ok;
}

bool
moveOneFile(const QString &srcPath, const QString &dstPath,
            const Progress &onProgress, OpError &error)
{
    const QByteArray srcC = srcPath.toLocal8Bit();
    const QByteArray dstC = dstPath.toLocal8Bit();

    // 1. Fast path: same filesystem → atomic rename, never overwrites
    if (::renameat2(AT_FDCWD, srcC.constData(), AT_FDCWD, dstC.constData(),
                    RENAME_NOREPLACE)
        == 0)
        return true;

    if (errno != EXDEV)
    {
        error.err = errno;
        error.msg = errnoString(errno);
        return false;
    }

    // 2. Different filesystem → copy, then remove the source
    if (!copyOneFile(srcPath, dstPath, onProgress, error))
        return false; // source untouched

    if (::unlink(srcC.constData()) < 0)
    {
        error.err = errno;
        error.msg = QStringLiteral("copied, but could not remove source: %1")
                        .arg(errnoString(errno));
        return false;
    }
    return true;
}

// Moves a file to the XDG trash (files/ + info/*.trashinfo) so file managers
// can list and restore it. Picks a unique name if one is already in the trash.
bool
trashOneFile(const QString &srcPath, QString &error)
{
    const QString absPath = QDir::cleanPath(srcPath); // always absolute

    const QString trashRoot
        = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
          + QStringLiteral("/Trash");
    const QString filesDir = trashRoot + QStringLiteral("/files");
    const QString infoDir  = trashRoot + QStringLiteral("/info");
    if (!makeDirs(filesDir) || !makeDirs(infoDir))
    {
        error = QStringLiteral("cannot create trash directory");
        return false;
    }

    const QString base  = baseName(absPath);
    const QString stamp = QDateTime::currentDateTime().toString(
        Qt::ISODate); // yyyy-MM-ddThh:mm:ss
    const QByteArray infoText
        = "[Trash Info]\nPath=" + QUrl::toPercentEncoding(absPath, "/")
          + "\nDeletionDate=" + stamp.toUtf8() + "\n";

    // Reserve a unique name by atomically creating its .trashinfo file
    QString name;
    QString infoPath;
    for (int i = 0; i < 10000; ++i)
    {
        name = i == 0 ? base : QStringLiteral("%1.%2").arg(base).arg(i);
        struct stat st{};
        if (::lstat((filesDir + '/' + name).toLocal8Bit().constData(), &st)
            == 0)
            continue;
        infoPath = infoDir + '/' + name + QStringLiteral(".trashinfo");
        if (createFileExclusive(infoPath, infoText))
            break;
        infoPath.clear();
    }
    if (infoPath.isEmpty())
    {
        error = QStringLiteral("cannot reserve a trash name");
        return false;
    }

    OpError moveErr;
    if (!moveOneFile(absPath, filesDir + '/' + name,
                     [](off_t, off_t) { return true; }, moveErr))
    {
        error = moveErr.msg;
        ::unlink(infoPath.toLocal8Bit().constData());
        return false;
    }
    return true;
}

// Permanently deletes a file. Returns false on error, with `error` set.
bool
deleteOneFile(const QString &path, QString &error)
{
    const QByteArray pathC = path.toLocal8Bit();
    if (::unlink(pathC.constData()) < 0)
    {
        error = errnoString(errno);
        return false;
    }
    return true;
}

enum class ErrorAction
{
    Ask,
    Retry,
    Skip,
    Cancel
};

// "foo.txt" -> "foo (1).txt", "foo (2).txt", ... first name that is free
QString
uniqueName(const QString &path)
{
    const QString name = baseName(path);
    const int dot      = name.lastIndexOf('.');
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString ext  = dot > 0 ? name.mid(dot) : QString();
    const QString dir  = dirName(path);

    for (int i = 1; i < 100000; ++i)
    {
        const QString candidate
            = QStringLiteral("%1/%2 (%3)%4").arg(dir, stem).arg(i).arg(ext);
        struct stat st{};
        if (::lstat(candidate.toLocal8Bit().constData(), &st) < 0)
            return candidate;
    }
    return path;
}

bool
isSameFile(const QString &a, const QString &b)
{
    struct stat sa{}, sb{};
    return ::stat(a.toLocal8Bit().constData(), &sa) == 0
           && ::stat(b.toLocal8Bit().constData(), &sb) == 0
           && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

// `applyAll` is set when the user wants the answer reused for the rest.
Conflict
askConflict(QWidget *parent, const QString &dst, bool canOverwrite,
            bool *applyAll)
{
    QMessageBox box(QMessageBox::Question, "File exists",
                    QStringLiteral("\"%1\" already exists in the destination.")
                        .arg(baseName(dst)),
                    QMessageBox::NoButton, parent);
    box.setInformativeText("What do you want to do?");
    QPushButton *overwrite
        = box.addButton("Overwrite", QMessageBox::DestructiveRole);
    overwrite->setEnabled(canOverwrite);
    QPushButton *skip   = box.addButton("Skip", QMessageBox::RejectRole);
    QPushButton *rename = box.addButton("Rename", QMessageBox::AcceptRole);
    QPushButton *cancel = box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(rename);
    box.setEscapeButton(cancel);
    QCheckBox all("Apply to all remaining files");
    box.setCheckBox(&all);

    box.exec();
    *applyAll = all.isChecked();

    const QAbstractButton *b = box.clickedButton();
    if (b == overwrite)
        return Conflict::Overwrite;
    if (b == skip)
        return Conflict::Skip;
    if (b == rename)
        return Conflict::Rename;
    return Conflict::Cancel;
}

ErrorAction
askError(QWidget *parent, const QString &src, const QString &msg,
         bool *applyAll)
{
    QMessageBox box(QMessageBox::Warning, "Operation failed",
                    QStringLiteral("\"%1\": %2").arg(baseName(src), msg),
                    QMessageBox::NoButton, parent);
    box.setInformativeText("What do you want to do?");
    QPushButton *retry  = box.addButton("Retry", QMessageBox::AcceptRole);
    QPushButton *skip   = box.addButton("Skip", QMessageBox::RejectRole);
    QPushButton *cancel = box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(retry);
    box.setEscapeButton(cancel);
    QCheckBox all("Apply to all remaining files");
    box.setCheckBox(&all);

    box.exec();
    *applyAll = all.isChecked();

    const QAbstractButton *b = box.clickedButton();
    if (b == retry)
        return ErrorAction::Retry;
    if (b == skip)
        return ErrorAction::Skip;
    return ErrorAction::Cancel;
}

struct BatchHooks
{
    std::function<Conflict(const QString &dst, bool canOverwrite, bool *all)>
        askConflict;
    std::function<ErrorAction(const QString &src, const QString &msg,
                              bool *all)>
        askError;
    std::function<void(int index, int count, const QString &name)> onFile;
    std::function<void(off_t done, off_t total)> onProgress;
    const std::atomic<bool> *cancel = nullptr;
};

// Runs `op(src, dst, progress, err)` for each path into `dstDir`, asking the
// user how to proceed on name conflicts and other errors. Returns one message
// per file that failed (user-chosen conflict skips are not failures). Meant to
// run on a worker thread: the hooks do any cross-thread work.
template <class Op>
QStringList
runBatch(const QStringList &paths, const QString &dstDir,
         const BatchHooks &hooks, Op op)
{
    const QDir dir(dstDir);
    QStringList failures;
    Conflict conflictPolicy = Conflict::Ask;
    ErrorAction errorPolicy = ErrorAction::Ask;

    const Progress progress = [&hooks](off_t done, off_t total)
    {
        if (hooks.cancel->load())
            return false;
        hooks.onProgress(done, total);
        return true;
    };

    int index = 0;
    for (const QString &src : paths)
    {
        if (hooks.cancel->load())
            break;
        hooks.onFile(++index, int(paths.size()), baseName(src));
        QString dst = dir.filePath(baseName(src));

        for (;;)
        {
            OpError e;
            if (op(src, dst, progress, e))
                break;

            if (e.err == ECANCELED)
                return failures;

            if (e.err == EEXIST)
            {
                Conflict c = conflictPolicy;
                if (c == Conflict::Ask)
                {
                    bool all = false;
                    c = hooks.askConflict(dst, !isSameFile(src, dst), &all);
                    if (all && c != Conflict::Cancel)
                        conflictPolicy = c;
                }
                // Never delete the source by "overwriting" it with itself
                if (c == Conflict::Overwrite && isSameFile(src, dst))
                    c = Conflict::Rename;

                if (c == Conflict::Cancel)
                    return failures;
                if (c == Conflict::Skip)
                    break;
                if (c == Conflict::Rename)
                {
                    dst = uniqueName(dst);
                    continue;
                }
                if (::unlink(dst.toLocal8Bit().constData()) < 0)
                {
                    failures << QStringLiteral("%1: %2").arg(
                        baseName(src), errnoString(errno));
                    break;
                }
                continue;
            }

            ErrorAction a = errorPolicy;
            if (a == ErrorAction::Ask)
            {
                bool all = false;
                a        = hooks.askError(src, e.msg, &all);
                if (all && a != ErrorAction::Cancel)
                    errorPolicy = a;
            }
            if (a == ErrorAction::Retry)
                continue;
            if (a == ErrorAction::Cancel)
                return failures;
            failures << QStringLiteral("%1: %2").arg(baseName(src), e.msg);
            break;
        }
    }
    return failures;
}

} // namespace

Navi::Navi(const argparse::ArgumentParser &parser, QWidget *parent)
    : QMainWindow(parent)
{
    parseArgs(parser);
    show();
    initUI();
    initConnections();
    initCommandMap();
    initShortcuts();

    // Application-wide so Alt bindings (tab switching) also work while another
    // tab, such as the mark list, has the focus
    qApp->installEventFilter(this);
}

void
Navi::parseArgs(const argparse::ArgumentParser &parser)
{
    if (parser.is_used("paths"))
    {
        const auto paths = parser.get<std::vector<std::string>>("paths");
        m_initialPaths.reserve(paths.size());
        for (const auto &p : paths)
            m_initialPaths << QString::fromStdString(p);
    }
}

void
Navi::initUI()
{
    QWidget *widget     = new QWidget();
    QVBoxLayout *layout = new QVBoxLayout();
    m_pathBar           = new PathBar(this);
    m_previewPanel      = new PreviewPanel(m_config, this);
    m_statusBar         = new StatusBar(this);
    m_searchBar         = new SearchBar(this);
    m_searchBar->hide();
    m_commandBar = new CommandBar(this);
    m_commandBar->hide();
    m_markList  = new MarkList(this);
    m_tabWidget = new TabWidget(this);
    m_tabWidget->setMode(m_markList, "marks");

    // One preview shared by all tabs; each tab is a View (Model + TableView)
    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(m_tabWidget);
    splitter->addWidget(m_previewPanel);
    splitter->setStretchFactor(0, 1);

    setStatusBar(m_statusBar);

    layout->addWidget(m_pathBar);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_searchBar);
    layout->addWidget(m_commandBar);
    widget->setLayout(layout);
    setCentralWidget(widget);

    // Keys go to the file list, not the tab bar
    m_tabWidget->tabBar()->setFocusPolicy(Qt::NoFocus);

    if (m_initialPaths.isEmpty())
        m_initialPaths << QDir::currentPath();

    for (const QString &path : m_initialPaths)
        addView(path);

    // The window is not shown yet: focus the list once the event loop runs
    QTimer::singleShot(0, this, &Navi::focusView);
}

// Create a tab with its own Model + TableView and wire it to the shared UI.
// Handlers that touch shared widgets only act while this View is current.
View *
Navi::addView(const QString &path)
{
    auto *view    = new View(m_config, this);
    Model *model  = view->model();
    TableView *tv = view->tableView();
    m_tabWidget->setMode(view, "files");
    const int index = m_tabWidget->addTab(view, path);
    if (!m_activeView)
        m_activeView = view;

    connect(view, &QWidget::customContextMenuRequested, this,
            [this, view](const QPoint &pos) { showContextMenu(view, pos); });

    connect(tv, &TableView::dragRequested, this,
            [this, view]() { startDrag(view); });
    connect(tv, &TableView::filesDropped, this,
            [this](const QStringList &paths, const QString &dir,
                   Qt::DropAction action) { handleDrop(paths, dir, action); });

    connect(tv, &TableView::clicked, this,
            [this](const QModelIndex &idx) { gotoChild(idx); });

    connect(model, &Model::dirLoaded, this, [this, view, model]()
    {
        const QString dirName = QDir(model->path()).dirName();
        const int i           = m_tabWidget->indexOf(view);
        if (i >= 0)
            m_tabWidget->setTabText(i, dirName.isEmpty() ? model->path()
                                                         : dirName);
        if (view != currentView())
            return;
        m_pathBar->setPath(model->path());
        // matches point at rows of the previous directory
        clearSearchMatches();
    });

    connect(model, &Model::rowReady, this, [this, view, model, tv](int row)
    {
        QModelIndex idx = model->index(row, 0);
        if (!idx.isValid()) // not found (e.g. hidden) or nothing pending
            idx = model->index(0, 0);
        if (!idx.isValid())
        {
            // Empty listing: no current index means no currentChanged signal,
            // so the preview and status bar would keep showing the old file
            if (view == currentView())
            {
                m_previewPanel->showEmptyWidget();
                m_statusBar->setEntry(nullptr);
            }
            return;
        }
        tv->setCurrentIndex(idx);
        tv->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    });

    // Size/mtime arrive after the listing (pass 2): refresh the status bar
    connect(model, &Model::dataChanged, this, [this, view]()
    {
        if (view == currentView())
            refreshStatusBar();
    });

    auto onCurrent
        = [this, view](const QModelIndex &cur, const QModelIndex &prev)
    {
        if (view == currentView())
            handleCurrentIndexChanged(cur, prev);
    };
    connect(tv, &TableView::currentIndexChanged, this, onCurrent);
    connect(tv->selectionModel(), &QItemSelectionModel::currentChanged, this,
            onCurrent);

    // The model owns the marks; the list just mirrors them
    connect(model, &Model::markAdded, m_markList,
            [this, view, model](const QString &p)
    {
        if (view == currentView())
            m_statusBar->setMarkCount(model->markCount());
        m_markList->addMark(p);
    });
    connect(model, &Model::markRemoved, m_markList,
            [this, view, model](const QString &p)
    {
        if (view == currentView())
            m_statusBar->setMarkCount(model->markCount());
        m_markList->removeMark(p);
    });

    model->setPath(path, "");
    Q_UNUSED(index);
    return view;
}

bool
Navi::markListActive() const
{
    return m_tabWidget->currentWidget() == m_markList;
}

QList<View *>
Navi::views() const
{
    QList<View *> list;
    for (int i = 0; i < m_tabWidget->count(); ++i)
        if (auto *v = qobject_cast<View *>(m_tabWidget->widget(i)))
            list << v;
    return list;
}

Model *
Navi::model() const
{
    return currentView()->model();
}

TableView *
Navi::tableView() const
{
    return currentView()->tableView();
}

// Tab switched: point the shared widgets (path bar, status bar, preview) at it
void
Navi::onCurrentTabChanged(int index)
{
    m_keys->setMode(m_tabWidget->mode(index));

    auto *view = qobject_cast<View *>(m_tabWidget->widget(index));
    if (!view)
    {
        // The mark list: keep showing the last View, give the list the keys
        if (m_tabWidget->widget(index) == m_markList)
            m_markList->focusList();
        return;
    }
    m_activeView = view;

    clearSearchMatches();
    m_pathBar->setPath(view->model()->path());
    m_statusBar->setMarkCount(view->model()->markCount());

    const QModelIndex cur = view->tableView()->currentIndex();
    handleCurrentIndexChanged(cur, QModelIndex());
    view->tableView()->setFocus();
}

void
Navi::initConnections()
{
    connect(m_tabWidget, &TabWidget::tabCloseRequested, this,
            &Navi::onTabCloseRequested);

    connect(m_tabWidget, &TabWidget::currentChanged, this,
            &Navi::onCurrentTabChanged);

    connect(m_pathBar, &PathBar::pathRequested, this,
            [this](const QString &path)
    {
        model()->setPath(path);
        focusView();
    });

    connect(m_pathBar, &PathBar::cancelled, this, [this]()
    {
        m_pathBar->setPath(model()->path());
        focusView();
    });

    connect(m_searchBar, &SearchBar::searchTextChanged, this,
            &Navi::onSearchTextChanged);

    connect(m_searchBar, &SearchBar::searchAccepted, this, [this]()
    {
        if (!m_searchBar->text().isEmpty())
        {
            m_lastSearchText     = m_searchBar->text();
            m_lastSearchBackward = m_searchBackward;
        }
        focusView();
    });

    // Esc: go back to where the search started
    connect(m_searchBar, &SearchBar::searchCancelled, this, [this]()
    {
        clearSearchMatches();
        auto *view               = currentView();
        const QModelIndex origin = view->model()->index(m_searchOriginRow, 0);
        if (origin.isValid())
        {
            view->tableView()->setCurrentIndex(origin);
            view->tableView()->scrollTo(origin,
                                        QAbstractItemView::PositionAtCenter);
        }
        focusView();
    });

    connect(m_commandBar, &CommandBar::accepted, this, [this]()
    {
        QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>();
        if (!lineEdit)
            return;
        const QString text = lineEdit->text().trimmed();
        const bool shell   = m_commandIsShell;
        m_commandIsShell   = false;
        m_commandBar->hide();
        lineEdit->clear();
        focusView();

        if (text.isEmpty())
            return;
        if (shell)
        {
            runShell(text);
            return;
        }

        // find(), not operator[]: an unknown name must not insert an empty
        // std::function that then throws when called
        // "name args...": the first word is the command, the rest its argument
        const qsizetype space = text.indexOf(QRegularExpression("\\s"));
        const QString name    = space < 0 ? text : text.left(space);
        const QString args = space < 0 ? QString() : text.mid(space).trimmed();

        auto it = m_commandMap.find(name);
        if (it != m_commandMap.end())
            it->second(0, args); // 0 = no count
    });

    // Esc: close the bar and give the keyboard back to the file list
    connect(m_commandBar, &CommandBar::cancelled, this, [this]()
    {
        m_commandIsShell = false;
        if (QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>())
            lineEdit->clear();
        focusView();
    });

    connect(m_markList, &MarkList::markRemoveRequested, this,
            [this](const QString &path)
    {
        for (View *v : views())
            v->model()->removeMark(path);
    });
    connect(m_markList, &MarkList::markActivated, this,
            [this](const QString &path)
    {
        View *view = currentView();
        m_tabWidget->setCurrentWidget(view);
        view->model()->setPath(dirName(path), baseName(path));
        focusView();
    });
}

void
Navi::gotoParent()
{
    model()->gotoParent();
}

void
Navi::gotoChild(QModelIndex index)
{
    model()->gotoChild(index.isValid() ? index : tableView()->currentIndex());
}

void
Navi::highlightNext()
{
    tableView()->highlightNext();
}

void
Navi::highlightPrev()
{
    tableView()->highlightPrev();
}

void
Navi::initShortcuts()
{
    m_keys = new KeyHandler(this);
    m_keys->setDispatcher(
        [this](const QString &cmd, int count, const QString &args)
    {
        auto it = m_commandMap.find(cmd);
        if (it != m_commandMap.end())
            it->second(count, args);
    });

    // Global: active in every tab. Commands such as highlight_next act on
    // whatever the current tab shows (file list or mark list).
    for (int i = 1; i <= 9; ++i)
        m_keys->bind("<A-" + QString::number(i) + ">", "goto_tab",
                     QString::number(i));
    m_keys->bind("<C-t>", "new_tab");
    m_keys->bind("<C-w>", "close_tab");
    m_keys->bind("<C-d>", "page_down");
    m_keys->bind("<C-u>", "page_up");
    m_keys->bind("h", "goto_parent");
    m_keys->bind("j", "highlight_next");
    m_keys->bind("k", "highlight_prev");
    m_keys->bind("G", "goto_last");
    m_keys->bind("gg", "goto_first");

    // Mode-specific: override or extend the global keys for one kind of tab
    const auto files = [this](const QString &keys, const QString &cmd)
    {
        m_keys->bind(keys, cmd, QString(), "files");
    };
    const auto marks = [this](const QString &keys, const QString &cmd)
    {
        m_keys->bind(keys, cmd, QString(), "marks");
    };

    files("J", "preview_next_page");
    files("K", "preview_prev_page");
    files("<C-a>", "mark_all");
    files("<Esc>", "clear_marks");
    files("v", "visual_selection_mode");
    files("zz", "centerscreen");
    files("<Space>", "toggle_mark");
    files("<S-Space>", "toggle_reverse_mark");
    files("l", "goto_child");
    files("?", "search_backward");
    files("/", "search");
    files(":", "command");
    files("!", "shell_command");
    files("<C-l>", "focus_pathbar");
    files("n", "search_next");
    files("N", "search_prev");
    files(".", "toggle_hidden");
    files("o", "open");
    files("y", "copy");
    files("x", "move");
    files("p", "paste");
    files("<C-c>", "cancel_job");
    files("d", "trash");
    files("D", "delete");

    marks("d", "unmark");

    m_keys->setMode(m_tabWidget->currentMode());
}

// Forget the current matches and hide the [n/total] counter
void
Navi::clearSearchMatches()
{
    m_searchMatchIndexes.clear();
    m_searchCurrentIndex = -1;
    m_statusBar->setSearchMatchCount(0, 0);
}

void
Navi::onSearchTextChanged(const QString &text)
{
    clearSearchMatches();

    if (text.isEmpty())
        return;

    m_searchMatchIndexes = model()->match(model()->index(0, 0), Model::NameRole,
                                          text, -1, Qt::MatchRegularExpression);
    if (m_searchMatchIndexes.isEmpty())
        return;

    // Forward: first match at or after the origin row (wrapping to the top).
    // Backward: last match at or before it (wrapping to the bottom).
    int first = m_searchBackward ? m_searchMatchIndexes.size() - 1 : 0;
    if (m_searchBackward)
    {
        for (int i = m_searchMatchIndexes.size() - 1; i >= 0; --i)
        {
            if (m_searchMatchIndexes.at(i).row() <= m_searchOriginRow)
            {
                first = i;
                break;
            }
        }
    }
    else
    {
        for (int i = 0; i < m_searchMatchIndexes.size(); ++i)
        {
            if (m_searchMatchIndexes.at(i).row() >= m_searchOriginRow)
            {
                first = i;
                break;
            }
        }
    }
    selectSearchMatch(first);
}

void
Navi::selectSearchMatch(int matchIndex)
{
    m_searchCurrentIndex    = matchIndex;
    const QModelIndex index = m_searchMatchIndexes.at(matchIndex);
    tableView()->setCurrentIndex(index);
    tableView()->scrollTo(index, QAbstractItemView::PositionAtCenter);
    m_statusBar->setSearchMatchCount(matchIndex + 1,
                                     m_searchMatchIndexes.size());
}

void
Navi::jumpToMatch(int steps)
{
    if (m_lastSearchText.isEmpty() || steps == 0)
        return;

    m_searchMatchIndexes
        = model()->match(model()->index(0, 0), Model::NameRole,
                         m_lastSearchText, -1, Qt::MatchRegularExpression);
    const int n = m_searchMatchIndexes.size();
    if (n == 0)
    {
        clearSearchMatches();
        return;
    }

    const int cur = tableView()->currentIndex().isValid()
                        ? tableView()->currentIndex().row()
                        : (steps > 0 ? -1 : model()->rowCount());

    // First match strictly after the cursor (forward) / last strictly before
    // it (backward), wrapping around the ends. Rows are in ascending order.
    int pos;
    if (steps > 0)
    {
        pos = 0; // wrap
        for (int i = 0; i < n; ++i)
            if (m_searchMatchIndexes.at(i).row() > cur)
            {
                pos = i;
                break;
            }
        pos = (pos + steps - 1) % n;
    }
    else
    {
        pos = n - 1; // wrap
        for (int i = n - 1; i >= 0; --i)
            if (m_searchMatchIndexes.at(i).row() < cur)
            {
                pos = i;
                break;
            }
        pos = ((pos + steps + 1) % n + n) % n;
    }
    selectSearchMatch(pos);
}

void
Navi::searchMatchNext(int count)
{
    // n repeats in the direction of the last search, like vim
    const int steps = qMax(1, count);
    jumpToMatch(m_lastSearchBackward ? -steps : steps);
}

void
Navi::searchMatchPrev(int count)
{
    const int steps = qMax(1, count);
    jumpToMatch(m_lastSearchBackward ? steps : -steps);
}

void
Navi::focusView()
{
    if (View *v = currentView())
        v->tableView()->setFocus();
}

void
Navi::gotoRow(int row)
{
    const int last = model()->rowCount() - 1;
    if (last < 0)
        return;
    QModelIndex index = model()->index(qBound(0, row, last), 0);
    tableView()->setCurrentIndex(index);
    tableView()->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void
Navi::gotoLastEntry()
{
    gotoRow(model()->rowCount() - 1);
}

void
Navi::gotoFirstEntry()
{
    gotoRow(0);
}

void
Navi::handleCurrentIndexChanged(const QModelIndex &current,
                                const QModelIndex &previous)
{
    Q_UNUSED(previous);
    if (!current.isValid())
    {
        m_previewPanel->showEmptyWidget();
        return;
    }

    m_previewPanel->setPath(
        QDir(model()->path())
            .filePath(model()->data(current, Model::NameRole).toString()));

    m_statusBar->setEntry(model()->entry(current));

    if (m_visualSelectionMode)
        model()->toggleMark(current);
}

void
Navi::toggleHidden()
{
    const QString name
        = model()
              ->data(tableView()->currentIndex(), Model::NameRole)
              .toString();

    model()->setShowHidden(!model()->showHidden());

    // rows changed, so earlier search matches point at the wrong entries
    clearSearchMatches();

    const int row = name.isEmpty() ? -1 : model()->rowOf(name);
    gotoRow(row < 0 ? 0 : row);
}

void
Navi::refreshStatusBar()
{
    m_statusBar->setEntry(model()->entry(tableView()->currentIndex()));
}

void
Navi::onSearchRequested(bool backward)
{
    m_searchBackward = backward;
    clearSearchMatches();
    m_searchOriginRow = tableView()->currentIndex().isValid()
                            ? tableView()->currentIndex().row()
                            : 0;
    m_searchBar->show();
    QLineEdit *lineEdit = m_searchBar->findChild<QLineEdit *>();
    lineEdit->setFocus();
    lineEdit->selectAll();
}

void
Navi::onCommandRequested(bool shell)
{
    m_commandIsShell = shell;
    m_commandBar->setShellMode(shell);
    m_commandBar->show();
    QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>();
    lineEdit->setPlaceholderText(shell ? "shell command (end with & to detach)"
                                       : "command");
    lineEdit->setFocus();
    lineEdit->selectAll();
}

// Reload the current directory and put the cursor back on the same entry
void
Navi::reloadKeepCursor()
{
    const QString name
        = model()
              ->data(tableView()->currentIndex(), Model::NameRole)
              .toString();
    model()->setPath(model()->path(), name);
}

// Run `command` with /bin/sh -c in the directory being viewed.
//   NAVI_FILE   the current entry (absolute path)
//   NAVI_DIR    the directory being viewed
//   NAVI_MARKS  all marked paths, one per line
// Runs asynchronously; the result is shown in the status bar and the listing
// is reloaded afterwards, since the command probably changed it. A trailing
// '&' starts it detached (GUI programs) with no result reporting.
void
Navi::runShell(const QString &command)
{
    QString cmd       = command.trimmed();
    const bool detach = cmd.endsWith('&');
    if (detach)
        cmd = cmd.chopped(1).trimmed();
    if (cmd.isEmpty())
        return;

    const QString dir = model()->path();

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("NAVI_DIR", dir);
    env.insert("NAVI_MARKS", model()->marks().join('\n'));
    const QString current
        = model()
              ->data(tableView()->currentIndex(), Model::NameRole)
              .toString();
    if (!current.isEmpty())
        env.insert("NAVI_FILE", QDir(dir).filePath(current));

    auto *p = new QProcess(this);
    p->setProgram("/bin/sh");
    p->setArguments({"-c", cmd});
    p->setWorkingDirectory(dir);
    p->setProcessEnvironment(env);
    p->setStandardInputFile(QProcess::nullDevice()); // never wait for input

    if (detach)
    {
        const bool ok = p->startDetached();
        p->deleteLater();
        m_statusBar->showMessage(
            ok ? "Started: " + cmd : "Failed to start: " + cmd, 5000);
        return;
    }

    // stdout is discarded; stderr is read as it arrives (so a chatty command
    // can't fill the pipe and stall) and only the start is kept for the status
    // bar.
    p->setStandardOutputFile(QProcess::nullDevice());
    auto errors = std::make_shared<QByteArray>();
    connect(p, &QProcess::readyReadStandardError, this, [p, errors]()
    {
        const QByteArray data = p->readAllStandardError();
        if (errors->size() < 4096)
            errors->append(data.left(4096 - errors->size()));
    });

    connect(p, &QProcess::errorOccurred, this,
            [this, p, cmd](QProcess::ProcessError error)
    {
        if (error != QProcess::FailedToStart)
            return; // other errors are followed by finished()
        m_statusBar->showMessage("Failed to start shell: " + cmd, 8000);
        p->deleteLater();
    });

    connect(p, &QProcess::finished, this,
            [this, p, cmd, dir, errors](int code, QProcess::ExitStatus status)
    {
        QString msg;
        if (status == QProcess::CrashExit)
            msg = "Crashed: " + cmd;
        else if (code == 0)
            msg = "Done: " + cmd;
        else
        {
            const QString err
                = QString::fromLocal8Bit(*errors).trimmed().section('\n', 0, 0);
            msg = QString("Exit %1: %2")
                      .arg(code)
                      .arg(err.isEmpty() ? cmd : err);
        }
        m_statusBar->showMessage(msg, 8000);
        p->deleteLater();

        // Only if the user is still looking at the directory it ran in
        if (model()->path() == dir)
            reloadKeepCursor();
    });

    m_statusBar->showMessage("Running: " + cmd);
    p->start();
}

void
Navi::paste()
{
    const Operation op = std::exchange(m_pendingOp, Operation::None);

    switch (op)
    {
        case Operation::Copy:
            copyOperation();
            break;

        case Operation::Move:
            moveOperation();
            break;

        default:
            break;
    }
}

Navi::~Navi()
{
    if (!m_jobWatcher || !m_jobWatcher->isRunning())
        return;
    m_jobWatcher->disconnect();
    m_jobCancel = true;
    // The worker may be waiting on a prompt that only the event loop answers
    while (m_jobWatcher->isRunning())
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
}

// Copies or moves `paths` into `dstDir` on a worker thread. Prompts (name
// conflicts, errors) are shown from the GUI thread while the worker waits.
void
Navi::startJob(Operation op, const QStringList &paths, const QString &dstDir)
{
    if (m_jobWatcher && m_jobWatcher->isRunning())
    {
        m_statusBar->showMessage("A file operation is already running", 3000);
        return;
    }
    if (!m_jobWatcher)
    {
        m_jobWatcher = new QFutureWatcher<QStringList>(this);
        connect(m_jobWatcher, &QFutureWatcher<QStringList>::finished, this,
                [this]() { onJobFinished(); });
    }
    m_jobCancel = false;

    const QString verb = op == Operation::Move ? QStringLiteral("Moving")
                                               : QStringLiteral("Copying");
    const auto post    = [this](const QString &text)
    {
        QMetaObject::invokeMethod(this, [this, text]()
        { m_statusBar->showMessage(text); }, Qt::QueuedConnection);
    };

    // Touched only by the worker thread
    struct Status
    {
        QString label;
        QElapsedTimer timer;
    };
    auto status = std::make_shared<Status>();
    status->timer.start();

    BatchHooks hooks;
    hooks.cancel      = &m_jobCancel;
    hooks.askConflict = [this](const QString &dst, bool canOverwrite, bool *all)
    {
        Conflict c = Conflict::Cancel;
        QMetaObject::invokeMethod(this, [&]()
        {
            if (!m_jobCancel)
                c = askConflict(this, dst, canOverwrite, all);
        }, Qt::BlockingQueuedConnection);
        return c;
    };
    hooks.askError = [this](const QString &src, const QString &msg, bool *all)
    {
        ErrorAction a = ErrorAction::Cancel;
        QMetaObject::invokeMethod(this, [&]()
        {
            if (!m_jobCancel)
                a = askError(this, src, msg, all);
        }, Qt::BlockingQueuedConnection);
        return a;
    };
    hooks.onFile = [post, status, verb](int i, int n, const QString &name)
    {
        status->label
            = QStringLiteral("%1 %2/%3: %4").arg(verb).arg(i).arg(n).arg(name);
        post(status->label);
    };
    hooks.onProgress = [post, status](off_t done, off_t total)
    {
        if (status->timer.elapsed() < 100)
            return;
        status->timer.restart();
        const int pct = total > 0 ? int(done * 100 / total) : 0;
        post(QStringLiteral("%1 (%2%)").arg(status->label).arg(pct));
    };

    m_jobWatcher->setFuture(
        QtConcurrent::run([op, paths, dstDir, hooks]() -> QStringList
    {
        if (op == Operation::Move)
            return runBatch(paths, dstDir, hooks,
                            [](const QString &src, const QString &dst,
                               const Progress &p, OpError &e)
            { return moveOneFile(src, dst, p, e); });
        return runBatch(paths, dstDir, hooks,
                        [](const QString &src, const QString &dst,
                           const Progress &p, OpError &e)
        { return copyOneFile(src, dst, p, e); });
    }));
}

void
Navi::onJobFinished()
{
    const QStringList failures = m_jobWatcher->result();
    reloadKeepCursor();

    if (m_jobCancel)
        m_statusBar->showMessage("Cancelled", 3000);
    else
        m_statusBar->clearMessage();

    if (!failures.isEmpty())
        QMessageBox::warning(this, "Operation failed", failures.join("\n"));
}

void
Navi::copyOperation()
{
    // Marks live in the tab where copy/move was issued; the destination is
    // the tab being viewed now
    View *src = m_pendingView;
    if (!src)
        return;
    const auto markedFiles = src->model()->marks();
    if (markedFiles.isEmpty())
        return;

    startJob(Operation::Copy, markedFiles, model()->path());
    src->model()->clearMarks();
}

void
Navi::moveOperation()
{
    View *src = m_pendingView;
    if (!src)
        return;
    const auto markedFiles = src->model()->marks();
    if (markedFiles.isEmpty())
        return;

    startJob(Operation::Move, markedFiles, model()->path());
    src->model()->clearMarks();
}

// Begin dragging the marked files, or the highlighted one if nothing is marked
void
Navi::startDrag(View *view)
{
    QStringList paths = view->model()->marks();
    if (paths.isEmpty())
    {
        const QModelIndex cur = view->tableView()->currentIndex();
        if (!cur.isValid())
            return;
        paths << view->model()->fullPath(cur);
    }

    QList<QUrl> urls;
    for (const QString &p : std::as_const(paths))
        urls << QUrl::fromLocalFile(p);

    auto *mime = new QMimeData;
    mime->setUrls(urls);

    // Small badge so it is clear what is being carried
    const QString label = paths.size() == 1
                              ? baseName(paths.first())
                              : QString("%1 files").arg(paths.size());
    const QFontMetrics fm(font());
    QPixmap pixmap(fm.horizontalAdvance(label) + 16, fm.height() + 8);
    pixmap.fill(palette().highlight().color());
    {
        QPainter p(&pixmap);
        p.setPen(palette().highlightedText().color());
        p.drawText(pixmap.rect(), Qt::AlignCenter, label);
    }

    auto *drag = new QDrag(view->tableView());
    drag->setMimeData(mime);
    drag->setPixmap(pixmap);
    drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::MoveAction);

    // Dropped into another app or tab: show whatever changed
    reloadKeepCursor();
}

// Files dropped on a file list. No modifier: move within a filesystem, copy
// across filesystems (like most file managers).
void
Navi::handleDrop(const QStringList &paths, const QString &dstDir,
                 Qt::DropAction action)
{
    QStringList todo;
    for (const QString &p : paths)
    {
        const QString src = QDir::cleanPath(p);
        // Dropping a folder into itself, or a file where it already is
        if (dstDir == src || dstDir.startsWith(src + '/'))
            continue;
        if (dirName(src) == QDir::cleanPath(dstDir))
            continue;
        todo << src;
    }
    if (todo.isEmpty())
        return;

    if (action == Qt::IgnoreAction)
    {
        struct stat s{}, d{};
        const bool sameFs
            = ::stat(dirName(todo.first()).toLocal8Bit().constData(), &s) == 0
              && ::stat(dstDir.toLocal8Bit().constData(), &d) == 0
              && s.st_dev == d.st_dev;
        action = sameFs ? Qt::MoveAction : Qt::CopyAction;
    }

    startJob(action == Qt::MoveAction ? Operation::Move : Operation::Copy, todo,
             dstDir);
}

void
Navi::initCommandMap()
{
    m_commandMap["properties"] = [this](int count, const QString &)
    {
        (void)count;
        showFileProperties();
    };

    m_commandMap["goto_tab"] = [this](int, const QString &tabn)
    {
        const int tab = tabn.toInt() - 1;
        if (tab >= 0 && tab < m_tabWidget->count())
            m_tabWidget->setCurrentIndex(tab);
    };

    m_commandMap["new_tab"] = [this](int, const QString &)
    {
        const QString path = model()->path();
        m_tabWidget->setCurrentWidget(addView(path));
    };

    m_commandMap["close_tab"] = [this](int, const QString &)
    {
        const int tab = m_tabWidget->currentIndex();
        if (tab >= 0 && tab < m_tabWidget->count())
            m_tabWidget->tabCloseRequested(tab);
    };

    m_commandMap["visual_selection_mode"] = [this](int count, const QString &)
    {
        (void)count;
        m_visualSelectionMode = !m_visualSelectionMode;
    };

    m_commandMap["mark_all"] = [this](int count, const QString &)
    {
        (void)count;
        model()->markAll();
    };

    m_commandMap["clear_marks"] = [this](int count, const QString &)
    {
        (void)count;
        model()->clearMarks();
    };

    m_commandMap["clear_search"] = [this](int count, const QString &)
    {
        (void)count;
        clearSearchMatches();
    };

    m_commandMap["centerscreen"] = [this](int count, const QString &)
    {
        (void)count;
        tableView()->scrollTo(tableView()->currentIndex(),
                              QAbstractItemView::PositionAtCenter);
    };

    m_commandMap["page_down"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            (void)count;
            m_markList->pageDown();
            return;
        }
        (void)count;
        tableView()->pageDown();
    };

    m_commandMap["page_up"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            (void)count;
            m_markList->pageUp();
            return;
        }
        (void)count;
        tableView()->pageUp();
    };

    m_commandMap["preview_next_page"] = [this](int count, const QString &)
    {
        (void)count;
        m_previewPanel->nextPage();
    };

    m_commandMap["preview_prev_page"] = [this](int count, const QString &)
    {
        (void)count;
        m_previewPanel->prevPage();
    };

    m_commandMap["mark"] = [this](int count, const QString &pattern)
    {
        (void)count;
        model()->addMarkRegex(pattern);
        highlightNext();
    };

    m_commandMap["toggle_mark"] = [this](int count, const QString &)
    {
        (void)count;
        model()->toggleMark(tableView()->currentIndex());
        highlightNext();
    };

    m_commandMap["toggle_reverse_mark"] = [this](int count, const QString &)
    {
        (void)count;
        model()->toggleMarkReverse();
    };

    m_commandMap["goto_parent"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            m_tabWidget->setCurrentWidget(currentView());
            return;
        }
        (void)count;
        gotoParent();
    };

    m_commandMap["unmark"] = [this](int, const QString &)
    {
        if (markListActive())
            m_markList->removeCurrent();
    };

    m_commandMap["goto_child"] = [this](int count, const QString &)
    {
        (void)count;
        gotoChild(tableView()->currentIndex());
    };

    m_commandMap["highlight_next"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            for (int i = 0; i < qMax(1, count); ++i)
                m_markList->highlightNext();
            return;
        }
        for (int i = 0; i < qMax(1, count); ++i)
            highlightNext();
    };

    m_commandMap["highlight_prev"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            for (int i = 0; i < qMax(1, count); ++i)
                m_markList->highlightPrev();
            return;
        }
        for (int i = 0; i < qMax(1, count); ++i)
            highlightPrev();
    };

    m_commandMap["goto_last"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            if (count > 0)
                m_markList->gotoRow(count - 1);
            else
                m_markList->gotoLast();
            return;
        }
        if (count > 0)
            gotoRow(count - 1);
        else
            gotoLastEntry();
    };

    m_commandMap["goto_first"] = [this](int count, const QString &)
    {
        if (markListActive())
        {
            m_markList->gotoRow(count > 0 ? count - 1 : 0);
            return;
        }
        gotoRow(count > 0 ? count - 1 : 0);
    };

    m_commandMap["search"] = [this](int count, const QString &)
    {
        (void)count;
        onSearchRequested();
    };

    m_commandMap["search_backward"] = [this](int count, const QString &)
    {
        (void)count;
        onSearchRequested(true);
    };

    m_commandMap["command"] = [this](int count, const QString &)
    {
        (void)count;
        onCommandRequested();
    };

    m_commandMap["shell_command"] = [this](int count, const QString &)
    {
        (void)count;
        onCommandRequested(true);
    };

    m_commandMap["search_next"] = [this](int count, const QString &)
    {
        searchMatchNext(count);
    };

    m_commandMap["search_prev"] = [this](int count, const QString &)
    {
        searchMatchPrev(count);
    };

    m_commandMap["rename"] = [this](int count, const QString &)
    {
        (void)count;
        rename();
    };

    m_commandMap["toggle_hidden"] = [this](int count, const QString &)
    {
        (void)count;
        toggleHidden();
    };

    m_commandMap["focus_pathbar"] = [this](int count, const QString &)
    {
        (void)count;
        m_pathBar->focusEdit();
    };

    m_commandMap["quit"] = [this](int count, const QString &)
    {
        (void)count;
        close();
    };

    m_commandMap["open"] = [this](int count, const QString &)
    {
        (void)count;
        open();
    };

    m_commandMap["refresh"] = [this](int count, const QString &)
    {
        (void)count;
        reloadKeepCursor();
    };

    m_commandMap["marks"] = [this](int count, const QString &)
    {
        (void)count;

        // Already open: just switch to it
        int index = m_tabWidget->indexOf(m_markList);
        if (index == -1)
            index = m_tabWidget->addTab(m_markList, "Mark List");
        m_tabWidget->setCurrentIndex(index);
        m_markList->show(); // hidden when its tab was closed
    };

    m_commandMap["move"] = [this](int count, const QString &)
    {
        (void)count;
        m_pendingOp   = Operation::Move;
        m_pendingView = currentView();
        model()->setMarkOperation(Operation::Move);
    };

    m_commandMap["copy"] = [this](int count, const QString &)
    {
        (void)count;
        m_pendingOp   = Operation::Copy;
        m_pendingView = currentView();
        model()->setMarkOperation(Operation::Copy);
    };

    m_commandMap["cancel_job"] = [this](int, const QString &)
    {
        if (m_jobWatcher && m_jobWatcher->isRunning())
        {
            m_jobCancel = true;
            m_statusBar->showMessage("Cancelling...");
        }
    };

    m_commandMap["paste"] = [this](int count, const QString &)
    {
        (void)count;
        paste();
    };

    m_commandMap["trash"] = [this](int count, const QString &)
    {
        (void)count;
        trash();
    };

    m_commandMap["delete"] = [this](int count, const QString &)
    {
        (void)count;
        permanentDelete();
    };

    QStringList names;
    for (const auto &entry : m_commandMap)
        names << entry.first;
    names.sort();
    m_commandBar->setCompletions(names);
}

bool
Navi::eventFilter(QObject *obj, QEvent *event)
{
    if (qobject_cast<TableView *>(obj))
    {
        if (event->type() == QEvent::KeyPress)
        {
            if (m_keys->handleKeyPress(static_cast<QKeyEvent *>(event)))
                return true;
        }
        else if (event->type() == QEvent::FocusOut)
        {
            m_keys->reset(); // don't carry a half-typed sequence elsewhere
        }
    }
    else if (auto *w = qobject_cast<QWidget *>(obj);
             w && (w == m_markList || m_markList->isAncestorOf(w)))
    {
        if (event->type() == QEvent::KeyPress)
        {
            if (m_keys->handleKeyPress(static_cast<QKeyEvent *>(event)))
                return true;
        }
        else if (event->type() == QEvent::FocusOut)
        {
            m_keys->reset();
        }
    }
    else if (event->type() == QEvent::KeyPress)
    {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        auto *widget   = qobject_cast<QWidget *>(obj);
        if ((keyEvent->modifiers() & Qt::AltModifier) && widget
            && isAncestorOf(widget) && !qobject_cast<QLineEdit *>(widget)
            && m_keys->handleKeyPress(keyEvent))
            return true;
    }

    return QMainWindow::eventFilter(obj, event);
}

void
Navi::open()
{
    const QModelIndex index = tableView()->currentIndex();
    if (!index.isValid())
        return;

    const Entry *entry = model()->entry(index);
    if (!entry)
        return;

    QDesktopServices::openUrl(
        QUrl::fromLocalFile(QDir(model()->path()).filePath(entry->name)));
}

void
Navi::onTabCloseRequested(int index)
{

    QWidget *widget = m_tabWidget->widget(index);
    if (!widget)
        return;

    // Always keep one file view open
    if (qobject_cast<View *>(widget) && views().size() <= 1)
        return;

    // Drop this tab's marks from the mark list
    if (auto *closing = qobject_cast<View *>(widget))
        for (const QString &mark : closing->model()->marks())
            m_markList->removeMark(mark);

    m_tabWidget->removeTab(index);

    if (widget == m_activeView)
    {
        const auto remaining = views();
        m_activeView = remaining.isEmpty() ? nullptr : remaining.first();
    }

    // The mark list is a member that is shown again later: keep it alive
    // (deleting it would leave m_markList dangling)
    if (widget == m_markList)
        widget->hide();
    else
        widget->deleteLater();
}

void
Navi::trash()
{
    auto markedFiles = model()->marks();
    if (markedFiles.isEmpty())
    {
        const QModelIndex cur = tableView()->currentIndex();
        if (!cur.isValid())
            return;
        markedFiles << QDir(model()->path())
                           .filePath(
                               model()->data(cur, Model::NameRole).toString());
    }

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Confirm Trash",
        QString("Are you sure you want to move %1 file(s) to trash?")
            .arg(markedFiles.size()),
        QMessageBox::Yes | QMessageBox::No);

    if (reply == QMessageBox::Yes)
    {
        QStringList failures;
        for (const QString &srcPath : markedFiles)
        {
            QString error;
            if (!trashOneFile(srcPath, error))
                failures << QStringLiteral("%1: %2").arg(baseName(srcPath),
                                                         error);
        }
        model()->clearMarks();
        reloadKeepCursor();

        if (!failures.isEmpty())
            qWarning().noquote()
                << "Trash failed for:\n  " << failures.join("\n  ");
    }
}

void
Navi::permanentDelete()
{
    auto markedFiles = model()->marks();
    if (markedFiles.isEmpty())
    {
        const QModelIndex cur = tableView()->currentIndex();
        if (!cur.isValid())
            return;
        markedFiles << QDir(model()->path())
                           .filePath(
                               model()->data(cur, Model::NameRole).toString());
    }

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Confirm Delete",
        QString("Are you sure you want to permanently delete %1 file(s)?")
            .arg(markedFiles.size()),
        QMessageBox::Yes | QMessageBox::No);

    if (reply == QMessageBox::Yes)
    {
        QStringList failures;
        for (const QString &srcPath : markedFiles)
        {
            QString error;
            if (!deleteOneFile(srcPath, error))
                failures << QStringLiteral("%1: %2").arg(baseName(srcPath),
                                                         error);
        }
        model()->clearMarks();
        reloadKeepCursor();

        if (!failures.isEmpty())
            qWarning().noquote()
                << "Delete failed for:\n  " << failures.join("\n  ");
    }
}

void
Navi::rename()
{
    const QModelIndex index = tableView()->currentIndex();
    if (!index.isValid())
        return;

    QInputDialog dialog(this);
    dialog.setWindowTitle("Rename");
    dialog.setLabelText("New name:");
    dialog.setTextValue(model()->data(index, Model::NameRole).toString());
    dialog.setOkButtonText("Rename");

    if (dialog.exec() == QDialog::Accepted)
    {
        const QString newName = dialog.textValue().trimmed();
        if (newName.isEmpty())
            return;

        const QString oldPath
            = QDir(model()->path())
                  .filePath(model()->data(index, Model::NameRole).toString());
        const QString newPath = QDir(model()->path()).filePath(newName);

        OpError error;
        if (!moveOneFile(oldPath, newPath, [](off_t, off_t) { return true; },
                         error))
        {
            QMessageBox::warning(
                this, "Rename Failed",
                QString("Could not rename %1: %2").arg(oldPath, error.msg));
            return;
        }

        reloadKeepCursor();
    }
}

void
Navi::showFileProperties()
{
    PropertiesDialog dialog(model()->fullPath(tableView()->currentIndex()),
                            this);
    dialog.exec();
}

void
Navi::setPath(const QString &path)
{
    if (auto *v = currentView())
        v->setPath(path);
}

View *
Navi::currentView() const
{
    // The mark list can be the current tab: fall back to the last file view
    if (auto *v = qobject_cast<View *>(m_tabWidget->currentWidget()))
        return v;
    return m_activeView;
}

void
Navi::showContextMenu(View *view, const QPoint &pos)
{
    TableView *tv = view->tableView();

    // `pos` is relative to the View (header included), not to the table's
    // viewport, so go through global coordinates for both uses
    const QPoint globalPos = view->mapToGlobal(pos);
    const QModelIndex idx
        = tv->indexAt(tv->viewport()->mapFromGlobal(globalPos));

    // Right-clicking a row selects it, like Explorer or Dolphin. If it's
    // marked, keep the marks so the action applies to all of them.
    if (idx.isValid())
        tv->setCurrentIndex(idx);

    QMenu menu(this);

    auto add = [&](const QString &label, const QString &command)
    {
        QAction *a = menu.addAction(label);
        connect(a, &QAction::triggered, this,
                [this, command] { m_commandMap.at(command)(0, QString()); });
        return a;
    };

    add("Open", "open");
    add("Copy", "copy")->setEnabled(!model()->marks().isEmpty());
    add("Rename", "rename");
    add("Paste", "paste")->setEnabled(m_pendingOp != Operation::None);
    menu.addSeparator();
    add("Trash", "trash")->setEnabled(!model()->marks().isEmpty());
    add("Properties", "properties");

    menu.exec(globalPos);
}
