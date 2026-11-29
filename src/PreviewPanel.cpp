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
#include <atomic>
#include <memory>

#ifdef NAVI_HAS_MUPDF
namespace
{
// Document formats MuPDF can open (SVG and plain images are handled by the
// image branch)
bool
isMuPdfDocument(const QString &mime)
{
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
        "application/vnd.openxmlformats-officedocument.wordprocessingml."
        "document",
        "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        "application/vnd.openxmlformats-officedocument.presentationml."
        "presentation",
    };
    return mimes.contains(mime);
}
} // namespace
#endif

namespace
{
// By name when the name survives QString (the usual case); for names that
// are not valid text, sniff the first bytes of the file instead.
QMimeType
mimeTypeOf(const QByteArray &path)
{
    QMimeDatabase db;
    const QString text = QString::fromLocal8Bit(path);
    if (text.toLocal8Bit() == path)
        return db.mimeTypeForFile(text);

    UniqueFd fd{::open(path.constData(), O_RDONLY | O_CLOEXEC)};
    if (!fd)
        return db.mimeTypeForName("application/octet-stream");
    char buf[8192];
    const ssize_t n = ::read(fd.get(), buf, sizeof buf);
    return db.mimeTypeForData(QByteArray(buf, n > 0 ? int(n) : 0));
}
} // namespace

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
}

void
PreviewPanel::loadImageThumbnailAsync(const QByteArray &path)
{
    m_imagePath = path;

#ifdef NAVI_HAS_IMAGEMAGICK
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetSize = 256;
        return imageThumbnail(path, targetSize);
    }));
#else
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int maxDim = 2048; // enough for any reasonable panel size
        QImageReader reader(QString::fromLocal8Bit(path));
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
PreviewPanel::loadVideoThumbnailAsync(const QByteArray &path)
{
#ifdef NAVI_HAS_FFMPEG
    m_imagePath = path;

    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 256;
        return videoThumbnail(path, targetWidth);
    }));
#endif
}

void
PreviewPanel::loadDocumentThumbnailAsync(const QByteArray &path)
{
#ifdef NAVI_HAS_MUPDF
    m_imagePath = path;

    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 256;
        return documentThumbnail(path, targetWidth);
    }));
#endif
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
    const QString mimeTypeName
        = mimeTypeOf(m_path).name();
    QString text = QString("File type: %1").arg(mimeTypeName);
    if (m_docEncrypted && *m_docEncrypted)
        text.prepend("Encrypted document (password required)\n");
    m_fileTypeLabel->setText(text);
}

void
PreviewPanel::setPath(const QByteArray &path)
{
    m_path = path;
    m_docEncrypted.reset();

    if (m_path.isEmpty())
    {
        showEmptyWidget();
        return;
    }

    const QString mimeTypeName = mimeTypeOf(m_path).name();

    if (mimeTypeName.startsWith("text/"))
    {
        UniqueFd fd{::open(m_path.constData(),
                           O_RDONLY | O_CLOEXEC)};
        if (!fd)
        {
            showFileInfo();
            return;
        }

        QByteArray buf(64 * 1024, Qt::Uninitialized);
        ssize_t n;
        do
            n = ::read(fd.get(), buf.data(), size_t(buf.size()));
        while (n < 0 && errno == EINTR);
        if (n < 0)
        {
            showFileInfo();
            return;
        }
        buf.truncate(int(n));

        m_textEdit->setPlainText(QString::fromUtf8(buf));
        setCurrentWidget(m_textEdit);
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
