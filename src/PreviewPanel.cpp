#include "PreviewPanel.hpp"

#include <QFile>
#include <QLabel>
#include <QMimeDatabase>
#include <QTextEdit>

PreviewPanel::PreviewPanel(QWidget *parent) : QStackedWidget(parent)
{
    initUI();
    initConnections();
}

void
PreviewPanel::initUI()
{
    m_emptyWidget = new QWidget(this);
    m_textEdit    = new QTextEdit(this);
    m_imageLabel  = new QLabel(this);

    addWidget(m_emptyWidget);
    addWidget(m_textEdit);
    addWidget(m_imageLabel);
}

void
PreviewPanel::initConnections()
{
}

void
PreviewPanel::setPath(const QString &path)
{
    m_path = path;

    if (m_path.isEmpty())
        return;

    QMimeDatabase mimeDatabase;
    const QMimeType mimeType = mimeDatabase.mimeTypeForFile(m_path);

    if (mimeType.name().startsWith("text/"))
    {
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return;

        m_textEdit->setPlainText(QString::fromUtf8(
            file.read(64 * 1024))); // Read first 64KB of text file
        setCurrentWidget(m_textEdit);
        file.close();
    }
    else if (mimeType.name().startsWith("image/"))
    {
        // Load image and display it, small size
        QPixmap pixmap(m_path);
        m_imageLabel->setPixmap(pixmap.scaled(400, 400, Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation));
        m_imageLabel->setAlignment(Qt::AlignCenter);
        setCurrentWidget(m_imageLabel);
    }
    else
    {
        // Unsupported file type, clear the preview
        m_textEdit->clear();
        m_imageLabel->clear();
        setCurrentWidget(m_emptyWidget);
    }
}
