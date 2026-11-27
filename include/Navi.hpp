#pragma once

#include <QMainWindow>

class ListView;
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

private:
    ListView *m_listView = nullptr;
    Model *m_model       = nullptr;
};
