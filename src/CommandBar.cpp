#include "CommandBar.hpp"

#include <QCompleter>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QShortcut>
#include <QStringListModel>

CommandBar::CommandBar(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();

    setFocusPolicy(Qt::ClickFocus);
}

void
CommandBar::setCompletions(const QStringList &words)
{
    if (!m_completer)
    {
        m_completer = new QCompleter(this);
        m_completer->setCaseSensitivity(Qt::CaseInsensitive);
        m_completer->setCompletionMode(QCompleter::PopupCompletion);
        m_input->setCompleter(m_completer);
    }
    m_completer->setModel(new QStringListModel(words, m_completer));
}

// Command names make no sense when typing a shell command
void
CommandBar::setShellMode(bool shell)
{
    m_input->setCompleter(shell ? nullptr : m_completer);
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
