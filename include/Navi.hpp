#pragma once

#include "Config.hpp"
#include "EventBus.hpp"
#include "Operation.hpp"
#include "argparse.hpp"

#include <QList>
#include <QMainWindow>
#include <QPointer>
#include <functional>
#include <unordered_map>

class BookmarkManager;
class BookmarkList;
class DeviceList;
class View;
class TabWidget;
class MarkList;
class StatusBar;
class CommandBar;
class SearchBar;
class TableView;
class PreviewPanel;
class PathBar;
class KeyHandler;
class JobList;

struct lua_State;

#include "Model.hpp"

class Navi : public QMainWindow
{
public:
    Navi(const argparse::ArgumentParser &parser, QWidget *parent = nullptr);

    bool visualSelectionMode() const
    {
        return m_visualSelectionMode;
    }

    void setVisualSelectionMode(bool enabled)
    {
        m_visualSelectionMode = enabled;
    }

    View *currentView() const;

    void setPath(const QString &path);

    void gotoChild(QModelIndex index = QModelIndex());
    void highlightNext();
    void highlightPrev();
    void gotoLastEntry();
    void gotoFirstEntry();
    void searchMatchNext(int count = 1);
    void searchMatchPrev(int count = 1);
    void open();
    void paste();
    void trash();
    void permanentDelete();
    void rename();
    void quit();

    // Used by the Lua API
    EventBus &eventBus()
    {
        return m_eventBus;
    }
    void addCommand(const QString &name,
                    std::function<void(int count, const QString &args)> fn)
    {
        m_commandMap[name] = std::move(fn);
    }
    // Queued until the key handler exists; user bindings override defaults
    void addBinding(const QString &keys, const QString &command,
                    const QString &args, const QString &mode)
    {
        m_pendingBinds.push_back({keys, command, args, mode});
    }

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void clearSearchMatches();
    void jumpToMatch(int steps); // steps > 0: forward, < 0: backward
    void initUI();
    void initConnections();
    void initShortcuts();
    void handleCurrentIndexChanged(const QModelIndex &current,
                                   const QModelIndex &previous);
    void onSearchRequested(bool backward = false);
    void onCommandRequested();
    void runShell(const QString &command);
    void reloadKeepCursor(QModelIndex index = QModelIndex());
    void updateNavButtons();
    void onSearchTextChanged(const QString &text);
    void selectSearchMatch(int matchIndex);
    void focusView();
    void refreshStatusBar();
    void toggleHidden();
    void parseArgs(const argparse::ArgumentParser &parser);
    void initCommandMap();
    void onTabCloseRequested(int index);
    void copyOperation();
    void moveOperation();
    void showFileProperties();
    void showContextMenu(View *view, const QPoint &pos);
    void initLuaBindings();
    void loadConfig();

    // File operations on explicit paths (paste and drag and drop share them)
    void startJob(Operation op, const QStringList &paths,
                  const QString &dstDir);
    void startDrag(View *view);
    void handleDrop(const QStringList &paths, const QString &dstDir,
                    Qt::DropAction action);

    // Per-tab state: the active View owns the Model and TableView
    View *addView(const QString &path);
    void onCurrentTabChanged(int index);
    QList<View *> views() const;
    bool markListActive() const;
    Model *model() const;
    TableView *tableView() const;
    QString bookmarkFile() const;
    void openOrSwitch(QWidget *widget, const QString &title);

private:
    QPointer<View> m_activeView;  // last View tab that was current
    QPointer<View> m_pendingView; // View whose marks copy/move will use
    PreviewPanel *m_previewPanel = nullptr;
    PathBar *m_pathBar           = nullptr;
    SearchBar *m_searchBar       = nullptr;
    CommandBar *m_commandBar     = nullptr;
    StatusBar *m_statusBar       = nullptr;
    MarkList *m_markList         = nullptr;
    TabWidget *m_tabWidget       = nullptr;
    int m_searchCurrentIndex     = -1; // position in m_searchMatchIndexes
    int m_searchOriginRow        = -1; // row selected when '/' was pressed
    QModelIndexList m_searchMatchIndexes;
    QStringList m_initialPaths; // initial paths from the command line
    void gotoRow(int row);

    QString m_lastSearchText; // term committed with Enter; used by n / N
    bool m_searchBackward     = false; // direction of the search being typed
    bool m_lastSearchBackward = false; // direction of the committed search

    KeyHandler *m_keys = nullptr;
    // count == 0 means no numeric prefix was typed
    std::unordered_map<QString,
                       std::function<void(int count, const QString &args)>>
        m_commandMap;
    Operation m_pendingOp              = Operation::None;
    JobList *m_jobList                 = nullptr;
    DeviceList *m_deviceList           = nullptr;
    BookmarkList *m_bookmarkList       = nullptr;
    BookmarkManager *m_bookmarkManager = nullptr;

    Config m_config;
    lua_State *m_lua = nullptr;
    QString m_configError; // set by loadConfig(), shown once the UI exists
    // EventBus m_eventBus;
    bool m_visualSelectionMode = false;
    EventBus m_eventBus;
    struct PendingBind
    {
        QString keys, command, args, mode;
    };
    QList<PendingBind> m_pendingBinds;
};
