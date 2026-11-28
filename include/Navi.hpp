#pragma once

#include "argparse.hpp"

#include <QMainWindow>
#include <unordered_map>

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

    void setPath(const QString &path)
    {
        m_model->setPath(path);
    }

    // Interactive commands
    void gotoParent();
    void gotoChild(QModelIndex index = QModelIndex());
    void highlightNext();
    void highlightPrev();
    void gotoLastEntry();
    void gotoFirstEntry();
    void searchMatchNext();
    void searchMatchPrev();
    void open();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void initUI();
    void initConnections();
    void initShortcuts();
    void handleCurrentIndexChanged(const QModelIndex &current,
                                   const QModelIndex &previous);
    void onSearchRequested();
    void onCommandRequested();
    void onSearchTextChanged(const QString &text);
    void selectSearchMatch(int matchIndex);
    void focusView();
    void refreshStatusBar();
    void toggleHidden();
    void parseArgs(const argparse::ArgumentParser &parser);
    void initCommandMap();
    void onTabCloseRequested(int index);

private:
    TableView *m_view            = nullptr;
    Model *m_model               = nullptr;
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
    QString m_initialPath;

    void gotoRow(int row);

    KeyHandler *m_keys = nullptr;
    // count == 0 means no numeric prefix was typed
    std::unordered_map<QString, std::function<void(int count)>> m_commandMap;
};
