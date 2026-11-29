#include "PathBar.hpp"

#include <QDir>
#include <QHBoxLayout>
#include <QKeyEvent>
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
PathBar::focusEdit()
{
    m_pathEdit->setFocus();
    m_pathEdit->selectAll();
}

bool
PathBar::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_pathEdit && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
    {
        emit cancelled();
        return true;
    }
    return QWidget::eventFilter(obj, event);
}

void
PathBar::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setReadOnly(false);
    m_pathEdit->setFocusPolicy(Qt::ClickFocus);
    m_pathEdit->installEventFilter(this);

    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_pathEdit);

    setLayout(layout);
}

void
PathBar::initConnections()
{
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this]()
    {
        if (!m_pathEdit->text().isEmpty())
        {
            if (m_pathEdit->text().startsWith("~"))
                m_pathEdit->setText(
                    m_pathEdit->text().replace("~", QDir::homePath()));
        }
        emit pathRequested(m_pathEdit->text());
    });
}
