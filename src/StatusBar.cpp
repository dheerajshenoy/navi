#include "StatusBar.hpp"

#include "Entry.hpp"
#include "Util.hpp"

#include <QLabel>

StatusBar::StatusBar(QWidget *parent) : QStatusBar(parent)
{
    initUI();
}

void
StatusBar::initUI()
{
    m_messageLabel   = new QLabel(this);
    m_filePathLabel  = new QLabel(this);
    m_fileSizeLabel  = new QLabel(this);
    m_fileMTimeLabel = new QLabel(this);
    m_fileTypeLabel  = new QLabel(this);

    addWidget(m_messageLabel, 1);
    addWidget(m_filePathLabel, 2);
    addWidget(m_fileSizeLabel, 1);
    addWidget(m_fileMTimeLabel, 1);
    addWidget(m_fileTypeLabel, 1);
}

void
StatusBar::setEntry(const Entry *entry)
{
    if (!entry)
    {
        m_filePathLabel->clear();
        m_fileSizeLabel->clear();
        m_fileMTimeLabel->clear();
        m_fileTypeLabel->clear();
        return;
    }

    // size / mtime are -1 until the metadata pass has run (or if stat failed);
    // the formatters give an empty string for that
    m_filePathLabel->setText(entry->name);
    m_fileSizeLabel->setText(
        QString::fromStdString(Util::formatSize(entry->size)));
    m_fileMTimeLabel->setText(
        QString::fromStdString(Util::formatTime(entry->mtime)));
    m_fileTypeLabel->setText(QString::number(entry->type));
}
