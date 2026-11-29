#include "PreviewPanel.hpp"

#include "ImageWidget.hpp"
#include "VideoThumbnailer.hpp"

#include <QFile>
#include <QImageReader>
#include <QLabel>
#include <QMimeDatabase>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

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
    m_imageWidget = new ImageWidget(this);

    m_textEdit->setReadOnly(true);

    auto *layout = new QVBoxLayout();

    m_fileTypeLabel = new QLabel(this);
    layout->addWidget(m_fileTypeLabel);
    m_emptyWidget->setLayout(layout);

    addWidget(m_emptyWidget);
    addWidget(m_textEdit);
    addWidget(m_imageWidget);
}

void
PreviewPanel::initConnections()
{
    m_imageWatcher = new QFutureWatcher<QImage>(this);
    connect(m_imageWatcher, &QFutureWatcher<QImage>::finished, this, [this]()
    {
        // Selection moved on while decoding: drop the result
        if (m_imagePath != m_path)
            return;

        const QImage image = m_imageWatcher->result();
        if (image.isNull())
        {
            m_imageWidget->clear();
            setCurrentWidget(m_emptyWidget);
            return;
        }
        m_imageWidget->setImage(image);
        setCurrentWidget(m_imageWidget);
    });
}

void
PreviewPanel::loadImage(const QString &path)
{
    m_imagePath = path;

    // Decode off the GUI thread. A newer setFuture() on the watcher discards
    // the result of an older, still-running load.
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int maxDim = 2048; // enough for any reasonable panel size
        QImageReader reader(path);
        reader.setAutoTransform(true); // honour EXIF rotation
        QSize size = reader.size();
        if (size.isValid() && (size.width() > maxDim || size.height() > maxDim))
        {
            size.scale(maxDim, maxDim, Qt::KeepAspectRatio);
            reader.setScaledSize(size); // decode at reduced size
        }
        return reader.read();
    }));
}

void
PreviewPanel::setPath(const QString &path)
{
    m_path = path;

    if (m_path.isEmpty())
        return;

    QMimeDatabase mimeDatabase;
    const QMimeType mimeType   = mimeDatabase.mimeTypeForFile(m_path);
    const QString mimeTypeName = mimeType.name();

    if (mimeTypeName.startsWith("text/"))
    {
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return;

        m_textEdit->setPlainText(QString::fromUtf8(
            file.read(64 * 1024))); // Read first 64KB of text file
        setCurrentWidget(m_textEdit);
        file.close();
    }
#ifdef NAVI_HAS_FFMPEG
    else if (mimeTypeName.startsWith("video/"))
    {
        QImage thumbnail = videoThumbnail(m_path);
        if (!thumbnail.isNull())
            m_imageWidget->setImage(thumbnail);
    }
#endif
    else if (mimeTypeName.startsWith("image/"))
    {
        // Decoded asynchronously; the widget switches when it is ready
        loadImage(m_path);
    }
    else if (mimeTypeName.startsWith("application/pdf"))
    {
        // TODO: Implement PDF preview
        setCurrentWidget(m_emptyWidget);
    }
    else
    {
        // Unsupported file type, clear the preview
        m_textEdit->clear();
        m_imageWidget->clear();
        setCurrentWidget(m_emptyWidget);
        m_fileTypeLabel->setText(QString("File type: %1").arg(mimeTypeName));
    }
}
