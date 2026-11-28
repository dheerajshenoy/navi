#include "CommandBar.hpp"

#include <QHBoxLayout>
#include <QLineEdit>
#include <QShortcut>

CommandBar::CommandBar(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();

    setFocusPolicy(Qt::ClickFocus);
}

void
CommandBar::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);

    layout->setContentsMargins(0, 0, 0, 0);

    m_input = new QLineEdit(this);
    layout->addWidget(m_input);

    setLayout(layout);
}

void
CommandBar::initConnections()
{
    connect(m_input, &QLineEdit::returnPressed, this, [this]()
    {
        hide();
        emit accepted();
    });

    // Only active while the search input has focus
    QShortcut *escShortcut
        = new QShortcut(QKeySequence(Qt::Key_Escape), m_input);
    escShortcut->setContext(Qt::WidgetShortcut);
    connect(escShortcut, &QShortcut::activated, this, [this]()
    {
        hide();
        emit cancelled();
    });
}
