#pragma once

#include "DeviceModel.hpp"

#include <QDockWidget>
#include <QStorageInfo>

class QTreeView;

class SideBar : public QDockWidget
{
    Q_OBJECT
public:
    SideBar(QWidget *parent = nullptr);

private:
    void initUI();
    void initConnections();
    void loadDrives();

    QTreeView *m_treeView = nullptr;
    DeviceModel *m_model  = nullptr;
};
