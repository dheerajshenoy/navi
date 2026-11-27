#include "Navi.hpp"

#include "ListView.hpp"

#include <QKeySequence>
#include <QShortcut>
#include <QVBoxLayout>

Navi::Navi(QWidget *parent) : QMainWindow(parent)
{
    show();
    initUI();
    initConnections();
    initShortcuts();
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
}

void
Navi::initConnections()
{
    connect(m_listView, &ListView::clicked, this, &Navi::gotoChild);
}

void
Navi::gotoParent()
{
    m_model->gotoParent();

    m_listView->setCurrentIndex(m_model->index(0, 0));
}

void
Navi::gotoChild(QModelIndex index)
{
    if (m_model->gotoChild(index))
        m_listView->setCurrentIndex(m_model->index(0, 0));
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

void
Navi::initShortcuts()
{
    // add h, j, k, l shortcuts for navigation

    QKeySequence nextKey(Qt::Key_J);
    QShortcut *nextShortcut = new QShortcut(nextKey, this);
    connect(nextShortcut, &QShortcut::activated, this, &Navi::highlightNext);

    QKeySequence prevKey(Qt::Key_K);
    QShortcut *prevShortcut = new QShortcut(prevKey, this);
    connect(prevShortcut, &QShortcut::activated, this, &Navi::highlightPrev);

    QKeySequence parentKey(Qt::Key_H);
    QShortcut *parentShortcut = new QShortcut(parentKey, this);
    connect(parentShortcut, &QShortcut::activated, this, &Navi::gotoParent);

    QKeySequence childKey(Qt::Key_L);
    QShortcut *childShortcut = new QShortcut(childKey, this);
    connect(childShortcut, &QShortcut::activated, this, [this]()
    {
        QModelIndex index = m_listView->currentIndex();
        if (index.isValid())
            gotoChild(index);
    });

    QKeySequence firstKey(Qt::Key_G, Qt::Key_G);
    QShortcut *firstShortcut = new QShortcut(firstKey, this);
    connect(firstShortcut, &QShortcut::activated, this, &Navi::gotoFirstEntry);

    QKeySequence lastKey(Qt::Key_G | Qt::ShiftModifier);
    QShortcut *lastShortcut = new QShortcut(lastKey, this);
    connect(lastShortcut, &QShortcut::activated, this, &Navi::gotoLastEntry);
}

void
Navi::gotoLastEntry()
{
    m_listView->setCurrentIndex(m_model->index(m_model->rowCount() - 1, 0));
}

void
Navi::gotoFirstEntry()
{
    m_listView->setCurrentIndex(m_model->index(0, 0));
}
