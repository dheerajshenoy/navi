#include "Navi.hpp"

#include "ListView.hpp"

#include <QVBoxLayout>

Navi::Navi(QWidget *parent) : QMainWindow(parent)
{
    show();
    initUI();
    initConnections();
}

void
Navi::initUI()
{
    QWidget *widget     = new QWidget();
    QVBoxLayout *layout = new QVBoxLayout();

    m_listView = new ListView(this);

    layout->addWidget(m_listView);
    widget->setLayout(layout);
    setCentralWidget(widget);

    m_model = new Model(this);
    m_model->setPath("/home/dheeraj/Gits/navi");

    m_listView->setModel(m_model);
    // m_listView->setRootIndex(m_model->index(0, 0, QModelIndex()));
}

void
Navi::initConnections()
{
    connect(m_listView, &ListView::doubleClicked, this, &Navi::gotoChild);
}

void
Navi::gotoParent()
{
    m_model->gotoParent();
}

void
Navi::gotoChild()
{
    m_model->gotoChild();
}

void
Navi::highlightNext()
{
    m_listView->highlightNext();
}

void
Navi::highlightPrev()
{
    m_listView->highlightPrev();
}
