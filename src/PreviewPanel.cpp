#include "PreviewPanel.hpp"

#ifdef NAVI_HAS_MUPDF
    #include "DocumentThumbnailer.hpp"
#endif

#ifdef NAVI_HAS_FFMPEG
    #include "VideoThumbnailer.hpp"
#endif

#include "ImageWidget.hpp"
#include "UniqueFd.hpp"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#ifdef NAVI_HAS_IMAGEMAGICK
    #include "ImageThumbnailer.hpp"
#else
    #include <QImageReader>
#endif
#include <QLabel>
#include <QMimeDatabase>
#include <QSet>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <memory>

#ifdef NAVI_HAS_MUPDF
namespace
{
// Document formats MuPDF can open (SVG and plain images are handled by the
// image branch)
bool
isMuPdfDocument(const QString &mime)
{

    // clang-format off
    static const QSet<QString> mimes = {
        "application/pdf",
        "application/x-pdf",
        "application/epub+zip",
        "application/vnd.comicbook+zip",
        "application/x-cbz",
        "application/xps",
        "application/vnd.ms-xpsdocument",
        "application/oxps",
        "application/x-fictionbook",
        "application/x-fictionbook+xml",
        "application/x-mobipocket-ebook",
        "application/x-mobi8-ebook",
        "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
        "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        "application/vnd.openxmlformats-officedocument.presentationml.presentation",
    };
    // clang-format on
    return mimes.contains(mime);
}
} // namespace
#endif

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
            showFileInfo();
            return;
        }
        m_imageWidget->setImage(image);
        setCurrentWidget(m_imageWidget);
    });

    m_fileContentsWatcher = new QFutureWatcher<QString>(this);
    connect(m_fileContentsWatcher, &QFutureWatcher<QString>::finished, this,
            [this]()
    {
        // Selection moved on while reading: drop the result
        if (m_fileContentsPath != m_path)
            return;

        const QString contents = m_fileContentsWatcher->result();
        if (contents.isEmpty())
        {
            showFileInfo();
            return;
        }
        m_textEdit->setPlainText(contents);
        setCurrentWidget(m_textEdit);
    });
}

void
PreviewPanel::loadImageThumbnailAsync(const QString &path)
{
    m_imagePath = path;

#ifdef NAVI_HAS_IMAGEMAGICK
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 1024;
        return imageThumbnail(path, targetWidth);
    }));
#else
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int maxDim = 2048; // enough for any reasonable panel size
        QImageReader reader(path);
        reader.setAutoTransform(true); // honour EXIF rotation
        QSize size = reader.size();
        if (size.isValid() && (size.width() > maxDim || size.height() > maxDim))
        {
            size.scale(maxDim, maxDim, Qt::KeepAspectRatio);
            reader.setScaledSize(size);
        }
        return reader.read();
    }));
#endif
}

void
PreviewPanel::loadVideoThumbnailAsync(const QString &path)
{
#ifdef NAVI_HAS_FFMPEG
    m_imagePath = path;

    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 1024;
        return videoThumbnail(path, targetWidth);
    }));
#endif
}

void
PreviewPanel::loadDocumentThumbnailAsync(const QString &path)
{
#ifdef NAVI_HAS_MUPDF
    m_imagePath = path;

    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 1024;
        return documentThumbnail(path, targetWidth);
    }));
#endif
}

void
PreviewPanel::loadFileContentsAsync(const QString &path)
{
    m_fileContentsPath = path;

    m_fileContentsWatcher->setFuture(QtConcurrent::run([path]()
    {
        UniqueFd fd{
            ::open(path.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC)};
        if (!fd)
        {
            return QString();
        }

        QByteArray buf(64 * 1024, Qt::Uninitialized);
        ssize_t n;
        do
            n = ::read(fd.get(), buf.data(), size_t(buf.size()));
        while (n < 0 && errno == EINTR);
        if (n < 0)
        {
            return QString();
        }
        buf.truncate(int(n));

        return QString::fromUtf8(buf);
    }));
}

void
PreviewPanel::showEmptyWidget()
{
    m_textEdit->clear();
    m_imageWidget->clear();
    m_fileTypeLabel->clear();
    setCurrentWidget(m_emptyWidget);
}

// Empty preview showing info about the current file (used when it can't be
// rendered)
void
PreviewPanel::showFileInfo()
{
    showEmptyWidget();
    const QString mimeTypeName = QMimeDatabase().mimeTypeForFile(m_path).name();
    QString text               = QString("File type: %1").arg(mimeTypeName);
    if (m_docEncrypted && *m_docEncrypted)
        text.prepend("Encrypted document (password required)\n");
    m_fileTypeLabel->setText(text);
}

void
PreviewPanel::setPath(const QString &path)
{
    m_path = path;
    m_docEncrypted.reset();

    if (m_path.isEmpty())
    {
        showEmptyWidget();
        return;
    }

    QMimeDatabase mimeDatabase;
    const QMimeType mimeType   = mimeDatabase.mimeTypeForFile(m_path);
    const QString mimeTypeName = mimeType.name();

    qDebug() << "PreviewPanel::setPath" << m_path << mimeTypeName;

    if (mimeTypeName.startsWith("text/"))
    {
        loadFileContentsAsync(m_path);
    }
#ifdef NAVI_HAS_FFMPEG
    else if (mimeTypeName.startsWith("video/"))
    {
        loadVideoThumbnailAsync(m_path);
    }
#endif
    else if (mimeTypeName.startsWith("image/"))
    {
        loadImageThumbnailAsync(m_path);
    }
#ifdef NAVI_HAS_MUPDF
    else if (isMuPdfDocument(mimeTypeName))
    {
        loadDocumentThumbnailAsync(m_path);
    }
#endif
    else
    {
        showFileInfo();
    }
}

void
PreviewPanel::nextPage()
{
    if (m_imageWidget->isVisible())
    {
    }
}

void
PreviewPanel::prevPage()
{
    if (m_imageWidget->isVisible())
    {
    }
}
