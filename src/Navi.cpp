#include "Navi.hpp"

#include "BookmarkList.hpp"
#include "BookmarkManager.hpp"
#include "CommandBar.hpp"
#include "DeviceList.hpp"
#include "Events.hpp"
#include "FileOps.hpp"
#include "Job.hpp"
#include "JobList.hpp"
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
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QDrag>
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
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

using namespace fileops;

namespace
{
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

} // namespace

Navi::Navi(const argparse::ArgumentParser &parser, QWidget *parent)
    : QMainWindow(parent)
{
    parseArgs(parser);
    show();
    loadConfig(); // before the UI, so widgets are built with the user's options
    initUI();
    initConnections();
    initCommandMap();
    initShortcuts();

    if (!m_configError.isEmpty())
        m_statusBar->showMessage("Config error: " + m_configError, 10000);

    m_eventBus.dispatch(EventType::Startup);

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
            if (p == ".")
                m_initialPaths << QDir::currentPath();
            else
                m_initialPaths << QString::fromStdString(p);
    }
}

void
Navi::initUI()
{
    QWidget *widget     = new QWidget();
    QVBoxLayout *layout = new QVBoxLayout();
    m_pathBar           = new PathBar(m_config, this);
    m_previewPanel      = new PreviewPanel(m_config, this);
    m_statusBar         = new StatusBar(this);
    m_searchBar         = new SearchBar(this);
    m_searchBar->hide();
    m_commandBar = new CommandBar(this);
    m_commandBar->hide();
    m_markList  = new MarkList(this);
    m_jobList   = new JobList(this);
    m_tabWidget = new TabWidget(this);
    m_tabWidget->setMode(m_markList, "marks");

    m_bookmarkManager = new BookmarkManager(this);
    m_bookmarkManager->load(bookmarkFile());
    m_bookmarkList = new BookmarkList(m_bookmarkManager, this);
    m_tabWidget->setMode(m_bookmarkList, "bookmarks");
    m_deviceList = new DeviceList(this);

    // One preview shared by all tabs; each tab is a View (Model + TableView)
    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(m_tabWidget);
    splitter->addWidget(m_previewPanel);
    splitter->setStretchFactor(0, 1);

    setStatusBar(m_statusBar);

    layout->addWidget(m_pathBar);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_jobList);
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
    model->setShowHidden(m_config.showHiddenFiles);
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

    if (m_config.doubleClickToOpen)
    {
        connect(tv, &TableView::doubleClicked, this,
                [this](const QModelIndex &idx) { gotoChild(idx); });
    }
    else
    {
        connect(tv, &TableView::activated, this,
                [this](const QModelIndex &idx) { gotoChild(idx); });
    }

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
        updateNavButtons();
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

        if (m_tabWidget->widget(index) == m_bookmarkList)
            m_bookmarkList->focusList();

        return;
    }
    m_activeView = view;

    clearSearchMatches();
    m_pathBar->setPath(view->model()->path());
    updateNavButtons();
    m_statusBar->setMarkCount(view->model()->markCount());

    const QModelIndex cur = view->tableView()->currentIndex();
    handleCurrentIndexChanged(cur, QModelIndex());
    view->tableView()->setFocus();
}

void
Navi::initConnections()
{
    connect(m_deviceList, &DeviceList::deviceActivated, this,
            [this](const QString &mountPoint)
    {
        model()->setPath(mountPoint);
        focusView();
    });

    connect(m_bookmarkList, &BookmarkList::bookmarkActivated, this,
            [this](const QString &path)
    {
        const QFileInfo info(path);
        if (!info.exists())
            return;
        if (info.isDir())
            model()->setPath(path);
        else
            model()->setPath(info.absolutePath(), info.fileName());
        focusView();
    });

    connect(m_bookmarkList, &BookmarkList::bookmarkRemoveRequested,
            m_bookmarkManager, &BookmarkManager::removeBookmark);

    connect(m_bookmarkManager, &BookmarkManager::changed, this,
            [this]() { m_bookmarkManager->save(bookmarkFile()); });

    connect(m_tabWidget, &TabWidget::tabCloseRequested, this,
            &Navi::onTabCloseRequested);

    connect(m_tabWidget, &TabWidget::currentChanged, this,
            &Navi::onCurrentTabChanged);

    connect(m_pathBar, &PathBar::pathRequested, this,
            [this](const QString &path)
    {
        if (!path.isEmpty())
        {
            model()->setPath(QDir::rootPath());
        }
        else
        {
            model()->setPath(path);
        }
        focusView();
    });

    connect(m_pathBar, &PathBar::refreshRequested, this,
            [this]() { reloadKeepCursor(); });

    connect(m_pathBar, &PathBar::backRequested, this, [this]()
    {
        model()->goBack();
        focusView();
    });

    connect(m_pathBar, &PathBar::forwardRequested, this, [this]()
    {
        model()->goForward();
        focusView();
    });

    connect(m_pathBar, &PathBar::upRequested, this, [this]()
    {
        model()->gotoParent();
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
        const bool shell   = text.startsWith('!');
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
        if (QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>())
            lineEdit->clear();
        focusView();
    });

    connect(m_jobList, &JobList::jobStarted, this, [this](Job *job)
    {
        connect(job, &Job::changed, this, [this, job]()
        {
            if (job->state() == Job::State::Running)
                m_statusBar->showMessage(job->title() + ": "
                                         + job->statusText());
        });
    });
    connect(m_jobList, &JobList::jobFinished, this, [this](Job *job)
    {
        const QStringList failures = job->failures();
        m_statusBar->clearMessage();
        reloadKeepCursor();
        if (!failures.isEmpty())
            QMessageBox::warning(this, "Operation failed", failures.join("\n"));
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
    m_keys->bind("r", "rename");

    const auto files = [this](const QString &keys, const QString &cmd)
    {
        m_keys->bind(keys, cmd, QString(), "files");
    };

    const auto marks = [this](const QString &keys, const QString &cmd)
    {
        m_keys->bind(keys, cmd, QString(), "marks");
    };

    const auto bookmarks = [this](const QString &keys, const QString &cmd)
    {
        m_keys->bind(keys, cmd, QString(), "bookmarks");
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
    files("<C-l>", "focus_pathbar");
    files("n", "search_next");
    files("N", "search_prev");
    files(".", "toggle_hidden");
    files("o", "open");
    files("y", "copy");
    files("x", "move");
    files("p", "paste");
    files("d", "trash");
    files("D", "delete");

    marks("d", "unmark");

    bookmarks("D", "remove_bookmark");

    // From the user's config; bound last so they replace the defaults
    for (const PendingBind &b : m_pendingBinds)
        m_keys->bind(b.keys, b.command, b.args, b.mode);
    m_pendingBinds.clear();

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
Navi::onCommandRequested()
{
    m_commandBar->show();
    QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>();
    lineEdit->setFocus();
    lineEdit->selectAll();
}

// Reload the current directory and put the cursor back on the same entry
void
Navi::reloadKeepCursor(QModelIndex index)
{
    if (!index.isValid())
        index = tableView()->currentIndex();
    const QString name = model()->data(index, Model::NameRole).toString();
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

// Back / forward / up are enabled according to the current tab's history
void
Navi::updateNavButtons()
{
    const Model *m = model();
    m_pathBar->setBackEnabled(m->canGoBack());
    m_pathBar->setForwardEnabled(m->canGoForward());
    m_pathBar->setUpEnabled(m->canGoUp());
}

void
Navi::startJob(Operation op, const QStringList &paths, const QString &dstDir)
{
    m_jobList->enqueue(new Job(op, paths, dstDir, this));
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
    m_commandMap["quit"] = [this](int count, const QString &)
    {
        (void)count;
        quit();
    };

    m_commandMap["preview"] = [this](int count, const QString &)
    {
        (void)count;
        m_previewPanel->setVisible(!m_previewPanel->isVisible());
    };

    m_commandMap["list_devices"] = [this](int count, const QString &)
    {
        (void)count;
        openOrSwitch(m_deviceList, "Devices");
    };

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
        model()->gotoParent();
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

    m_commandMap["list_bookmarks"] = [this](int count, const QString &)
    {
        (void)count;
        openOrSwitch(m_bookmarkList, "Bookmarks");
    };

    m_commandMap["bookmark_add"] = [this](int, const QString &)
    {
        const QModelIndex idx = tableView()->currentIndex();
        if (!idx.isValid())
            return;
        const QString name = model()->data(idx, Model::NameRole).toString();
        m_bookmarkManager->addBookmark(
            QDir(model()->path()).filePath(name));
    };

    m_commandMap["remove_bookmark"] = [this](int, const QString &)
    {
        if (m_tabWidget->currentWidget() == m_bookmarkList)
            m_bookmarkList->removeCurrent();
    };

    m_commandMap["command"] = [this](int count, const QString &)
    {
        (void)count;
        onCommandRequested();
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

    m_commandMap["list_marks"] = [this](int count, const QString &)
    {
        (void)count;
        openOrSwitch(m_markList, "Mark List");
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

    m_commandMap["list_jobs"] = [this](int count, const QString &)
    {
        (void)count;
        m_jobList->show();
    };

    m_commandMap["cancel_job"] = [this](int, const QString &)
    {
        m_jobList->cancelRunning();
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
        if (!entry.first.startsWith(QLatin1String("lua:")))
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
        QString("<b>Trash</b> %1 file(s)?").arg(markedFiles.size()),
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

        QModelIndex index = tableView()->currentIndex().siblingAtRow(
            qMax(0, tableView()->currentIndex().row() - 1));
        reloadKeepCursor(index);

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

    QMessageBox::StandardButton reply
        = QMessageBox::question(this, "Confirm Delete",
                                QString("<b>Permanently delete</b> %1 file(s)?")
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
    {
        v->setPath(path);
        m_eventBus.dispatch(EventType::PathChanged,
                            PathChanged{path.toStdString()});
    }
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

    auto add = [&](const QString &label, const QString &command,
                   const QString &arg = QString())
    {
        QAction *a = menu.addAction(label);
        connect(a, &QAction::triggered, this,
                [this, command] { m_commandMap.at(command)(0, QString()); });
        return a;
    };

    auto addF = [&](const QString &label, std::function<void()> func)
    {
        QAction *a = menu.addAction(label);
        connect(a, &QAction::triggered, this, func);
        return a;
    };

    add("Open", "open");
    add("Copy", "copy")->setEnabled(!model()->marks().isEmpty());
    add("Rename", "rename");
    add("Paste", "paste")->setEnabled(m_pendingOp != Operation::None);
    menu.addSeparator();
    add("Trash", "trash")->setEnabled(!model()->marks().isEmpty());
    menu.addSeparator();
    addF("Open Terminal Here", [this]
    {
        const QString dir = model()->path();
        QProcess::startDetached(getenv("TERMINAL"), QStringList() << dir);
    });

    add("Properties", "properties");

    menu.exec(globalPos);
}

void
Navi::quit()
{
    close();
}

void
Navi::closeEvent(QCloseEvent *event)
{
    m_eventBus.dispatch(EventType::Quit);
    QMainWindow::closeEvent(event);
}

QString
Navi::bookmarkFile() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
           + QStringLiteral("/bookmarks.json");
}

void
Navi::openOrSwitch(QWidget *widget, const QString &title)
{
    int index = m_tabWidget->indexOf(widget);
    if (index == -1)
        index = m_tabWidget->addTab(widget, title);
    m_tabWidget->setCurrentIndex(index);
    widget->show(); // hidden when its tab was closed
}
