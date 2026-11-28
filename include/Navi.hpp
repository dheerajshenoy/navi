#pragma once

#include <QMainWindow>

class ModelFilter;
class SearchBar;
class TableView;
class PreviewPanel;
class PathBar;

#include "Model.hpp"

class Navi : public QMainWindow
{
public:
    Navi(QWidget *parent = nullptr);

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

private:
    void initUI();
    void initConnections();
    void initShortcuts();
    void handleCurrentIndexChanged(const QModelIndex &current,
                                   const QModelIndex &previous);

private:
    TableView *m_listView        = nullptr;
    Model *m_model               = nullptr;
    ModelFilter *m_proxy         = nullptr;
    PreviewPanel *m_previewPanel = nullptr;
    PathBar *m_pathBar           = nullptr;
    SearchBar *m_searchBar       = nullptr;
};
