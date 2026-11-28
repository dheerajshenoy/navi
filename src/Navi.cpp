#include "Navi.hpp"

#include "ModelFilter.hpp"
#include "PathBar.hpp"
#include "PreviewPanel.hpp"
#include "SearchBar.hpp"
#include "TableView.hpp"

#include <QDir>
#include <QKeySequence>
#include <QLineEdit>
#include <QShortcut>
#include <QSplitter>
#include <QVBoxLayout>
#include <dirent.h>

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
    m_pathBar           = new PathBar(this);
    m_listView          = new TableView(this);
    m_previewPanel      = new PreviewPanel(this);
    m_searchBar         = new SearchBar(this);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);

    splitter->addWidget(m_listView);
    splitter->addWidget(m_previewPanel);

    splitter->setStretchFactor(0, 1);

    layout->setContentsMargins(0, 0, 0, 0);

    layout->addWidget(m_pathBar);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_searchBar);
    widget->setLayout(layout);
    setCentralWidget(widget);

    m_model = new Model(this);
    m_model->setPath(QDir::homePath(), "");

    m_proxy = new ModelFilter(this);
    m_proxy->setSourceModel(m_model);
    m_listView->setModel(m_proxy);

    // m_listView->setModel(m_model);
    m_listView->setFocusPolicy(Qt::StrongFocus);
    m_listView->setCurrentIndex(m_model->index(0, 0));
}

void
Navi::initConnections()
{
    connect(m_listView, &TableView::clicked, this, &Navi::gotoChild);
    connect(m_model, &Model::dirLoaded, this,
            [this]() { m_pathBar->setPath(m_model->path()); });

    connect(m_model, &Model::rowReady, this, [this](int row)
    {
        const QModelIndex src = m_model->index(row, 0);
        const QModelIndex idx = m_proxy->mapFromSource(src);
        if (!idx.isValid())
            return; // filtered out, so nothing to select
        m_listView->setCurrentIndex(idx);
        m_listView->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    });

    connect(m_pathBar, &PathBar::pathRequested, this,
            [this](const QString &path) { m_model->setPath(path); });

    connect(m_listView->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &Navi::handleCurrentIndexChanged);

    connect(m_searchBar, &SearchBar::searchTextChanged, this,
            [this](const QString &text)
    { m_proxy->setFilterFixedString(text); });
}

void
Navi::gotoParent()
{
    m_model->gotoParent();
}

void
Navi::gotoChild(QModelIndex index)
{
    m_model->gotoChild(m_proxy->mapToSource(index));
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

        m_model->gotoChild(m_proxy->mapToSource(index));
    });

    QKeySequence firstKey(Qt::Key_G, Qt::Key_G);
    QShortcut *firstShortcut = new QShortcut(firstKey, this);
    connect(firstShortcut, &QShortcut::activated, this, &Navi::gotoFirstEntry);

    QKeySequence lastKey(Qt::Key_G | Qt::ShiftModifier);
    QShortcut *lastShortcut = new QShortcut(lastKey, this);
    connect(lastShortcut, &QShortcut::activated, this, &Navi::gotoLastEntry);

    QKeySequence searchKey(Qt::Key_Slash);
    QShortcut *searchShortcut = new QShortcut(searchKey, this);
    connect(searchShortcut, &QShortcut::activated, this, [this]()
    {
        QLineEdit *lineEdit = m_searchBar->findChild<QLineEdit *>();
        lineEdit->setFocus();
        lineEdit->selectAll();
    });
}

void
Navi::gotoLastEntry()
{
    QModelIndex index = m_model->index(m_model->rowCount() - 1, 0);
    m_listView->setCurrentIndex(index);
    m_listView->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void
Navi::gotoFirstEntry()
{
    QModelIndex index = m_model->index(0, 0);
    m_listView->setCurrentIndex(index);
    m_listView->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void
Navi::handleCurrentIndexChanged(const QModelIndex &current,
                                const QModelIndex &previous)
{
    Q_UNUSED(previous);
    if (!current.isValid())
        return;

    m_previewPanel->setPath(
        m_model->path() + "/"
        + m_model->data(current, Qt::DisplayRole).toString());
}
