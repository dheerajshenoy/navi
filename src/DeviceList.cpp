#include "DeviceList.hpp"

#include <QMessageBox>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtDBus/QtDBus>

DeviceList::DeviceList(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();
    setFocusPolicy(Qt::ClickFocus);
    loadDrives();
}

void
DeviceList::initUI()
{
    QVBoxLayout *layout = new QVBoxLayout();
    m_treeView          = new QTreeView(this);

    m_treeView->setHeaderHidden(true);
    m_treeView->setIconSize(QSize(20, 20));
    m_treeView->setRootIsDecorated(false);
    m_treeView->setSelectionMode(QAbstractItemView::NoSelection);
    m_treeView->setFocusPolicy(Qt::NoFocus);

    m_model = new DeviceModel(this);
    m_treeView->setModel(m_model);

    layout->addWidget(m_treeView);
    setLayout(layout);
}

void
DeviceList::initConnections()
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
            &DeviceList::deviceActivated);

    connect(m_model, &DeviceModel::mountFailed, this, [](const QString &msg)
    { QMessageBox::critical(nullptr, "Mount failed", msg); });
}

void
DeviceList::loadDrives()
{
}
