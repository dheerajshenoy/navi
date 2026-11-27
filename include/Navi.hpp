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

    void gotoParent();
    void gotoChild();
    void highlightNext();
    void highlightPrev();

private:
    void initUI();
    void initConnections();

private:
    ListView *m_listView = nullptr;
    Model *m_model       = nullptr;
};
