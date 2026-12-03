#include "View.hpp"

#include "TableView.hpp"

#include <QVBoxLayout>

View::View(const Config &config, QWidget *parent)
    : QWidget(parent), m_config(config)
{
    m_model = new Model(config, this);
    m_model->setShowHidden(m_config.showHiddenFiles);
    m_tableView = new TableView(config, this);
    m_tableView->setModel(m_model);
    m_tableView->setFocusPolicy(Qt::StrongFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_tableView);

    setFocusProxy(m_tableView);
    setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_tableView->selectionModel(),
            &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &cur, const QModelIndex &)
    { m_model->setCurrentRow(cur.row()); });
}
