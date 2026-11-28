#include "SearchBar.hpp"

#include <QHBoxLayout>
#include <QLineEdit>

SearchBar::SearchBar(QWidget *parent) : QWidget(parent)
{
    initUI();
    initConnections();

    setFocusPolicy(Qt::ClickFocus);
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
}
