#include "SideBar.hpp"

#include <QMessageBox>
#include <QTreeView>
#include <QtDBus/QtDBus>

SideBar::SideBar(QWidget *parent) : QDockWidget(parent)
{
    initUI();
    initConnections();
    setFocusPolicy(Qt::ClickFocus);
    loadDrives();
}

void
SideBar::initUI()
{
    m_treeView = new QTreeView(this);

    m_treeView->setHeaderHidden(true);
    m_treeView->setRootIsDecorated(false);
    m_treeView->setSelectionMode(QAbstractItemView::NoSelection);
    m_treeView->setFocusPolicy(Qt::NoFocus);

    m_model = new DeviceModel(this);
    m_treeView->setModel(m_model);

    setWidget(m_treeView);
}

void
SideBar::initConnections()
{
    connect(m_treeView, &QTreeView::doubleClicked, this,
            [this](const QModelIndex &idx)
    {
        if (idx.data(DeviceModel::MountedRole).toBool())
            emit deviceActivated(
                idx.data(DeviceModel::MountPointRole).toString());
        else
            m_model->mount(idx); // opens once mountFinished fires
    });

    connect(m_model, &DeviceModel::mountFinished, this,
            &SideBar::deviceActivated);

    connect(m_model, &DeviceModel::mountFailed, this, [](const QString &msg)
    { QMessageBox::critical(nullptr, "Mount failed", msg); });
}

void
SideBar::loadDrives()
{
}
