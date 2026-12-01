#pragma once

#include "Config.hpp"
#include "Operation.hpp"
#include "argparse.hpp"

#include <QFutureWatcher>
#include <QList>
#include <QMainWindow>
#include <QPointer>
#include <atomic>
#include <unordered_map>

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

#include "Model.hpp"

class Navi : public QMainWindow
{
public:
    Navi(const argparse::ArgumentParser &parser, QWidget *parent = nullptr);
    ~Navi() override;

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

    void gotoParent();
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

protected:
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
    void onCommandRequested(bool shell = false);
    void runShell(const QString &command);
    void reloadKeepCursor();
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

    // File operations on explicit paths (paste and drag and drop share them)
    void startJob(Operation op, const QStringList &paths,
                  const QString &dstDir);
    void onJobFinished();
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

private:
    QPointer<View> m_activeView;  // last View tab that was current
    QPointer<View> m_pendingView; // View whose marks copy/move will use
    PreviewPanel *m_previewPanel = nullptr;
    PathBar *m_pathBar           = nullptr;
    SearchBar *m_searchBar       = nullptr;
    CommandBar *m_commandBar     = nullptr;
    bool m_commandIsShell        = false; // what Enter in the bar means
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
    Operation m_pendingOp                     = Operation::None;
    QFutureWatcher<QStringList> *m_jobWatcher = nullptr;
    std::atomic<bool> m_jobCancel{false};

    Config m_config;

    bool m_visualSelectionMode = false;
};
