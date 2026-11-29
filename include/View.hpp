#pragma once

#include "Model.hpp"

#include <QWidget>

class TableView;

class View : public QWidget
{
    Q_OBJECT
public:
    View(const Config &config, QWidget *parent = nullptr);
    void setPath(const QString &path, const QString &select = QString())
    {
        m_model->setPath(path, select);
    }

    Model *model() const
    {
        return m_model;
    }

    TableView *tableView() const
    {
        return m_tableView;
    }

private:
    const Config &m_config;
    Model *m_model         = nullptr;
    TableView *m_tableView = nullptr;
};
