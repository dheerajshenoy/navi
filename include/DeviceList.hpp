#pragma once

#include "DeviceModel.hpp"

#include <QStorageInfo>
#include <QWidget>

class QTreeView;

class DeviceList : public QWidget
{
    Q_OBJECT
public:
    DeviceList(QWidget *parent = nullptr);

signals:
    void deviceActivated(const QString &mountPoint);

private:
    void initUI();
    void initConnections();
    void loadDrives();

    QTreeView *m_treeView = nullptr;
    DeviceModel *m_model  = nullptr;
};
