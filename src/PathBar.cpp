#include "PathBar.hpp"

#include "PathCompleter.hpp"

#include <QDir>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>

PathBar::PathBar(const Config &config, QWidget *parent)
    : m_config(config), QWidget(parent)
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
    if (obj == m_pathEdit && event->type() == QEvent::KeyPress)
    {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape)
        {
            emit cancelled();
            return true;
        }
        // Shell-style Tab completion: fill in what all matches share
        if (key == Qt::Key_Tab)
        {
            const QString text = m_pathEdit->text();
            const QString done = m_completer->complete(text);
            if (done != text)
            {
                m_pathEdit->setText(done);
                m_completer->update(done);
            }
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

void
PathBar::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);

    m_backButton = new QPushButton(QIcon::fromTheme("go-previous"), "", this);
    m_backButton->setEnabled(false);

    m_forwardButton = new QPushButton(QIcon::fromTheme("go-next"), "", this);
    m_forwardButton->setEnabled(false);

    m_upButton = new QPushButton(QIcon::fromTheme("go-up"), "", this);
    m_upButton->setEnabled(false);

    m_refreshButton
        = new QPushButton(QIcon::fromTheme("view-refresh"), "", this);

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setReadOnly(false);
    m_pathEdit->setFocusPolicy(Qt::ClickFocus);
    m_pathEdit->installEventFilter(this);

    m_completer = new PathCompleter(this);
    m_pathEdit->setCompleter(m_completer);
    connect(m_pathEdit, &QLineEdit::textEdited, m_completer,
            &PathCompleter::update);

    m_backButton->setFocusPolicy(Qt::ClickFocus);
    m_upButton->setFocusPolicy(Qt::ClickFocus);
    m_forwardButton->setFocusPolicy(Qt::ClickFocus);
    m_refreshButton->setFocusPolicy(Qt::ClickFocus);

    layout->setContentsMargins(0, 0, 0, 0);

    layout->addWidget(m_backButton);
    layout->addWidget(m_forwardButton);
    layout->addWidget(m_upButton);
    layout->addWidget(m_refreshButton);
    layout->addWidget(m_pathEdit);

    if (!m_config.pathBar.backButtonVisible)
        m_backButton->hide();

    if (!m_config.pathBar.forwardButtonVisible)
        m_forwardButton->hide();

    if (!m_config.pathBar.refreshButtonVisible)
        m_refreshButton->hide();

    if (!m_config.pathBar.upButtonVisible)
        m_upButton->hide();

    if (!m_config.pathBar.pathVisible)
        m_pathEdit->hide();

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

            if (m_pathEdit->text() == "-")
            {
                emit backRequested();
                return;
            }
        }
        emit pathRequested(m_pathEdit->text());
    });

    connect(m_refreshButton, &QPushButton::clicked, this,
            [this]() { emit refreshRequested(); });

    connect(m_backButton, &QPushButton::clicked, this,
            [this]() { emit backRequested(); });

    connect(m_forwardButton, &QPushButton::clicked, this,
            [this]() { emit forwardRequested(); });

    connect(m_upButton, &QPushButton::clicked, this,
            [this]() { emit upRequested(); });
}
