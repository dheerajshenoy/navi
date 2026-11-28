#include "PathBar.hpp"

#include <QHBoxLayout>
#include <QLineEdit>

PathBar::PathBar(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();
}

void
PathBar::setPath(const QString &path)
{
    m_pathEdit->setText(path);
}

void
PathBar::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setReadOnly(false);
    m_pathEdit->setFocusPolicy(Qt::ClickFocus);

    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_pathEdit);

    setLayout(layout);
}

void
PathBar::initConnections()
{
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this]()
    {
        // Remove focus
        m_pathEdit->clearFocus();
        emit pathRequested(m_pathEdit->text());
    });
}
