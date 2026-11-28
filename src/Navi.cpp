#include "Navi.hpp"

#include "CommandBar.hpp"
#include "KeyHandler.hpp"
#include "MarkList.hpp"
#include "PathBar.hpp"
#include "PreviewPanel.hpp"
#include "SearchBar.hpp"
#include "StatusBar.hpp"
#include "TabWidget.hpp"
#include "TableView.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QSplitter>
#include <QVBoxLayout>
#include <dirent.h>

Navi::Navi(const argparse::ArgumentParser &parser, QWidget *parent)
    : QMainWindow(parent)
{
    parseArgs(parser);
    show();
    initUI();
    initConnections();
    initCommandMap();
    initShortcuts();

    m_view->installEventFilter(this);
}

void
Navi::parseArgs(const argparse::ArgumentParser &parser)
{
    if (parser.is_used("path"))
    {
        const std::string path = parser.get<std::string>("path");
        m_initialPath          = QString::fromStdString(path);
    }
}

void
Navi::initUI()
{
    QWidget *widget     = new QWidget();
    QVBoxLayout *layout = new QVBoxLayout();
    m_pathBar           = new PathBar(this);
    m_view              = new TableView(this);
    m_previewPanel      = new PreviewPanel(this);
    m_statusBar         = new StatusBar(this);
    m_searchBar         = new SearchBar(this);
    m_searchBar->hide();
    m_commandBar = new CommandBar(this);
    m_commandBar->hide();
    m_markList  = new MarkList(this);
    m_tabWidget = new TabWidget(this);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);

    splitter->addWidget(m_view);
    splitter->addWidget(m_previewPanel);

    splitter->setStretchFactor(0, 1);

    setStatusBar(m_statusBar);

    layout->addWidget(m_pathBar);
    layout->addWidget(m_tabWidget, 1);
    layout->addWidget(m_searchBar);
    layout->addWidget(m_commandBar);
    widget->setLayout(layout);
    setCentralWidget(widget);

    m_model = new Model(this);

    if (!m_initialPath.isEmpty())
        m_model->setPath(m_initialPath, "");
    else
        m_model->setPath(QDir::homePath(), "");

    m_view->setModel(m_model);
    m_view->setFocusPolicy(Qt::StrongFocus);

    m_tabWidget->addTab(splitter, m_model->path());
}

void
Navi::initConnections()
{
    connect(m_tabWidget, &TabWidget::tabCloseRequested, this,
            &Navi::onTabCloseRequested);

    connect(m_view, &TableView::clicked, this, &Navi::gotoChild);
    connect(m_model, &Model::dirLoaded, this, [this]()
    {
        m_pathBar->setPath(m_model->path());
        const QString dirName = QDir(m_model->path()).dirName();
        m_tabWidget->setTabText(0,
                                dirName.isEmpty() ? m_model->path() : dirName);
        // matches point at rows of the previous directory
        m_searchMatchIndexes.clear();
        m_searchCurrentIndex = -1;
    });

    connect(m_model, &Model::rowReady, this, [this](int row)
    {
        QModelIndex idx = m_model->index(row, 0);
        if (!idx.isValid()) // not found (e.g. hidden) or nothing pending
            idx = m_model->index(0, 0);
        if (!idx.isValid())
            return; // nothing visible to select
        m_view->setCurrentIndex(idx);
        m_view->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    });

    // Size/mtime arrive after the listing (pass 2): refresh the status bar
    connect(m_model, &Model::dataChanged, this, &Navi::refreshStatusBar);

    connect(m_pathBar, &PathBar::pathRequested, this,
            [this](const QString &path) { m_model->setPath(path); });

    connect(m_view, &TableView::currentIndexChanged, this,
            &Navi::handleCurrentIndexChanged);

    connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &Navi::handleCurrentIndexChanged);

    connect(m_searchBar, &SearchBar::searchTextChanged, this,
            &Navi::onSearchTextChanged);

    // Enter: keep the match, return to the list
    connect(m_searchBar, &SearchBar::searchAccepted, this, &Navi::focusView);

    // Esc: go back to where the search started
    connect(m_searchBar, &SearchBar::searchCancelled, this, [this]()
    {
        m_searchMatchIndexes.clear();
        m_searchCurrentIndex     = -1;
        const QModelIndex origin = m_model->index(m_searchOriginRow, 0);
        if (origin.isValid())
        {
            m_view->setCurrentIndex(origin);
            m_view->scrollTo(origin, QAbstractItemView::PositionAtCenter);
        }
        focusView();
    });

    connect(m_commandBar, &CommandBar::accepted, this, [this]()
    {
        QLineEdit *lineEdit = m_commandBar->findChild<QLineEdit *>();
        if (!lineEdit)
            return;
        const QString cmd = lineEdit->text().trimmed();
        m_commandBar->hide();
        lineEdit->clear();
        focusView();

        // find(), not operator[]: an unknown name must not insert an empty
        // std::function that then throws when called
        auto it = m_commandMap.find(cmd);
        if (it != m_commandMap.end())
            it->second(0); // 0 = no count
    });

    // The model owns the marks; the list just mirrors them
    connect(m_model, &Model::markAdded, m_markList, &MarkList::addMark);
    connect(m_model, &Model::markRemoved, m_markList, &MarkList::removeMark);
    connect(m_markList, &MarkList::markRemoveRequested, m_model,
            &Model::removeMark);
    connect(m_markList, &MarkList::markActivated, this,
            [this](const QString &path)
    {
        const QFileInfo fi(path);
        m_tabWidget->setCurrentIndex(0);
        m_model->setPath(fi.absolutePath(), fi.fileName());
        focusView();
    });
}

void
Navi::gotoParent()
{
    m_model->gotoParent();
}

void
Navi::gotoChild(QModelIndex index)
{
    m_model->gotoChild(index.isValid() ? index : m_view->currentIndex());
}

void
Navi::highlightNext()
{
    m_view->highlightNext();
}

void
Navi::highlightPrev()
{
    m_view->highlightPrev();
}

void
Navi::initShortcuts()
{
    m_keys = new KeyHandler(this);
    m_keys->setDispatcher([this](const QString &cmd, int count)
    {
        auto it = m_commandMap.find(cmd);
        if (it != m_commandMap.end())
            it->second(count);
    });

    m_keys->bind("<Space>", "toggle_mark");
    m_keys->bind("h", "goto_parent");
    m_keys->bind("j", "highlight_next");
    m_keys->bind("k", "highlight_prev");
    m_keys->bind("l", "goto_child");
    m_keys->bind("G", "goto_last");
    m_keys->bind("gg", "goto_first");
    m_keys->bind("/", "search");
    m_keys->bind(":", "command");
    m_keys->bind("<C-l>", "focus_pathbar");
    m_keys->bind("n", "search_next");
    m_keys->bind("N", "search_prev");
    m_keys->bind(".", "toggle_hidden");
    m_keys->bind("o", "open");
}

void
Navi::onSearchTextChanged(const QString &text)
{
    m_searchMatchIndexes.clear();
    m_searchCurrentIndex = -1;

    if (text.isEmpty())
        return;

    // All rows containing the text (case-insensitive), in row order
    m_searchMatchIndexes = m_model->match(m_model->index(0, 0), Model::NameRole,
                                          text, -1, Qt::MatchContains);
    if (m_searchMatchIndexes.isEmpty())
        return; // no match: leave the cursor where it is

    // Jump to the first match at or after the row the search started from,
    // wrapping to the top, so typing more characters doesn't skip ahead.
    int first = 0;
    for (int i = 0; i < m_searchMatchIndexes.size(); ++i)
    {
        if (m_searchMatchIndexes.at(i).row() >= m_searchOriginRow)
        {
            first = i;
            break;
        }
    }
    selectSearchMatch(first);
}

void
Navi::selectSearchMatch(int matchIndex)
{
    m_searchCurrentIndex    = matchIndex;
    const QModelIndex index = m_searchMatchIndexes.at(matchIndex);
    m_view->setCurrentIndex(index);
    m_view->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void
Navi::searchMatchPrev()
{
    if (m_searchMatchIndexes.isEmpty())
        return;
    const int n = m_searchMatchIndexes.size();
    selectSearchMatch((m_searchCurrentIndex - 1 + n) % n);
}

void
Navi::searchMatchNext()
{
    if (m_searchMatchIndexes.isEmpty())
        return;
    selectSearchMatch((m_searchCurrentIndex + 1) % m_searchMatchIndexes.size());
}

void
Navi::focusView()
{
    m_view->setFocus();
}

void
Navi::gotoRow(int row)
{
    const int last = m_model->rowCount() - 1;
    if (last < 0)
        return;
    QModelIndex index = m_model->index(qBound(0, row, last), 0);
    m_view->setCurrentIndex(index);
    m_view->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void
Navi::gotoLastEntry()
{
    gotoRow(m_model->rowCount() - 1);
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
        m_model->path() + "/"
        + m_model->data(current, Model::NameRole).toString());

    m_statusBar->setEntry(m_model->entry(current));
}

void
Navi::toggleHidden()
{
    const QString name
        = m_model->data(m_view->currentIndex(), Model::NameRole).toString();

    m_model->setShowHidden(!m_model->showHidden());

    // rows changed, so earlier search matches point at the wrong entries
    m_searchMatchIndexes.clear();
    m_searchCurrentIndex = -1;

    const int row = name.isEmpty() ? -1 : m_model->rowOf(name);
    gotoRow(row < 0 ? 0 : row);
}

void
Navi::refreshStatusBar()
{
    m_statusBar->setEntry(m_model->entry(m_view->currentIndex()));
}

void
Navi::onSearchRequested()
{
    m_searchCurrentIndex = -1;
    m_searchMatchIndexes.clear();
    m_searchOriginRow
        = m_view->currentIndex().isValid() ? m_view->currentIndex().row() : 0;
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

void
Navi::initCommandMap()
{
    m_commandMap["toggle_mark"] = [this](int count)
    {
        (void)count;
        m_model->toggleMark(m_view->currentIndex());
    };

    m_commandMap["goto_parent"] = [this](int count)
    {
        (void)count;
        gotoParent();
    };

    m_commandMap["goto_child"] = [this](int count)
    {
        (void)count;
        gotoChild(m_view->currentIndex());
    };

    m_commandMap["highlight_next"] = [this](int count)
    {
        for (int i = 0; i < qMax(1, count); ++i)
            highlightNext();
    };

    m_commandMap["highlight_prev"] = [this](int count)
    {
        for (int i = 0; i < qMax(1, count); ++i)
            highlightPrev();
    };

    m_commandMap["goto_last"] = [this](int count)
    {
        // [count]G goes to line count, like vim
        if (count > 0)
            gotoRow(count - 1);
        else
            gotoLastEntry();
    };

    m_commandMap["goto_first"] = [this](int count)
    {
        // [count]gg goes to line count, like vim
        gotoRow(count > 0 ? count - 1 : 0);
    };

    m_commandMap["search"] = [this](int count)
    {
        (void)count;
        onSearchRequested();
    };

    m_commandMap["command"] = [this](int count)
    {
        (void)count;
        onCommandRequested();
    };

    m_commandMap["search_next"] = [this](int count)
    {
        for (int i = 0; i < qMax(1, count); ++i)
            searchMatchNext();
    };

    m_commandMap["search_prev"] = [this](int count)
    {
        for (int i = 0; i < qMax(1, count); ++i)
            searchMatchPrev();
    };

    m_commandMap["toggle_hidden"] = [this](int count)
    {
        (void)count;
        toggleHidden();
    };

    m_commandMap["focus_pathbar"] = [this](int count)
    {
        (void)count;
        m_pathBar->setFocus();
    };

    m_commandMap["quit"] = [this](int count)
    {
        (void)count;
        close();
    };

    m_commandMap["open"] = [this](int count)
    {
        (void)count;
        open();
    };

    m_commandMap["refresh"] = [this](int count)
    {
        (void)count;
        m_model->setPath(m_model->path());
    };

    m_commandMap["mark_list"] = [this](int count)
    {
        (void)count;

        // Already open: just switch to it
        int index = m_tabWidget->indexOf(m_markList);
        if (index == -1)
            index = m_tabWidget->addTab(m_markList, "Mark List");
        m_tabWidget->setCurrentIndex(index);
        m_markList->show(); // hidden when its tab was closed
    };
}

bool
Navi::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_view)
    {
        if (event->type() == QEvent::KeyPress)
        {
            if (m_keys->handleKeyPress(static_cast<QKeyEvent *>(event)))
                return true; // consume the event
        }
        else if (event->type() == QEvent::FocusOut)
        {
            m_keys->reset(); // don't carry a half-typed sequence elsewhere
        }
    }

    return QMainWindow::eventFilter(obj, event);
}

void
Navi::open()
{
    const QModelIndex index = m_view->currentIndex();
    if (!index.isValid())
        return;

    const Entry *entry = m_model->entry(index);
    if (!entry)
        return;

    if (entry->type == DT_DIR)
        gotoChild(index);
    else
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(m_model->path() + "/" + entry->name));
}

void
Navi::onTabCloseRequested(int index)
{
    // Tab 0 is the file list (view, preview, ...): never closable
    if (index <= 0)
        return;

    QWidget *widget = m_tabWidget->widget(index);
    if (!widget)
        return;

    m_tabWidget->removeTab(index);

    // The mark list is a member that is shown again later: keep it alive
    // (deleting it would leave m_markList dangling)
    if (widget == m_markList)
        widget->hide();
    else
        widget->deleteLater();
}
