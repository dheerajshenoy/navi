#include "SearchBar.hpp"

#include <QHBoxLayout>
#include <QLineEdit>
#include <QShortcut>

SearchBar::SearchBar(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();

    setFocusPolicy(Qt::ClickFocus);
}

QString
SearchBar::text() const
{
    return m_searchInput->text();
}

void
SearchBar::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);

    layout->setContentsMargins(0, 0, 0, 0);

    m_searchInput = new QLineEdit(this);
    layout->addWidget(m_searchInput);

    setLayout(layout);
}

void
SearchBar::initConnections()
{
    connect(m_searchInput, &QLineEdit::textChanged, this,
            [this](const QString &text) { emit searchTextChanged(text); });

    connect(m_searchInput, &QLineEdit::returnPressed, this, [this]()
    {
        hide();
        emit searchAccepted();
    });

    // Only active while the search input has focus
    QShortcut *escShortcut
        = new QShortcut(QKeySequence(Qt::Key_Escape), m_searchInput);
    escShortcut->setContext(Qt::WidgetShortcut);
    connect(escShortcut, &QShortcut::activated, this, [this]()
    {
        hide();
        emit searchCancelled();
    });
}
