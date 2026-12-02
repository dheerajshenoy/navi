#include "SideBar.hpp"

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
}

void
SideBar::loadDrives()
{
}
