#include "PreviewPanel.hpp"

#ifdef NAVI_HAS_FFMPEG
    #include "VideoThumbnailer.hpp"
#endif

#ifdef NAVI_HAS_MUPDF
    #include "MuPDFThumbnailer.hpp"
#endif
#ifdef NAVI_HAS_DJVU
    #include "DjVuThumbnailer.hpp"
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
        "application/x-cbt",
        "application/x-cb7",
        "application/xps",
        "application/vnd.ms-xpsdocument",
        "application/oxps",
        "application/x-fictionbook",
        "application/x-fictionbook+xml",
        "application/x-mobipocket-ebook",
        "application/x-mobi8-ebook",
        "application/vnd.comicbook-rar",
        "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
        "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
        "application/vnd.openxmlformats-officedocument.presentationml.presentation",
        "text/html",
        "text/markdown",
    };
    // clang-format on
    return mimes.contains(mime);
}

bool
isTextDocument(const QString &mime)
{
    return mime.startsWith("text/") || mime == "application/json"
           || mime == "application/xml";
}

} // namespace
#endif

PreviewPanel::PreviewPanel(const Config &config, QWidget *parent)
    : m_config(config), QStackedWidget(parent)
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

    m_docWatcher = new QFutureWatcher<DocumentPage>(this);
    connect(m_docWatcher, &QFutureWatcher<DocumentPage>::finished, this,
            [this]()
    {
        // Selection moved on while reading: drop the result
        if (m_docPath != m_path)
            return;

        const DocumentPage docpage = m_docWatcher->result();
        if (docpage.image.isNull())
        {
            showFileInfo();
            return;
        }

        m_imageWidget->setImage(docpage.image);
        m_pageCount = docpage.pageCount;
        setCurrentWidget(m_imageWidget);
    });
}

void
PreviewPanel::loadImageThumbnailAsync(const QString &path)
{
    m_imagePath = path;

#ifdef NAVI_HAS_IMAGEMAGICK
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 256;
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
PreviewPanel::loadMuPDFThumbnailAsync(const QString &path, int pageNum)
{
#ifdef NAVI_HAS_MUPDF
    m_docPath = path;

    m_docWatcher->setFuture(QtConcurrent::run([path, pageNum]() -> DocumentPage
    {
        constexpr int targetWidth = 1024;
        return MuPDFThumbnail(path, targetWidth, pageNum);
    }));
#endif
}

void
PreviewPanel::loadDjVuThumbnailAsync(const QString &path, int pageNum)
{
#ifdef NAVI_HAS_DJVU
    m_docPath = path;

    m_docWatcher->setFuture(QtConcurrent::run([path, pageNum]() -> DocumentPage
    {
        constexpr int targetWidth = 1024;
        return DjVuThumbnail(path, targetWidth, pageNum);
    }));
#endif
}

void
PreviewPanel::loadDocumentPageAsync(int pageNum)
{
#ifdef NAVI_HAS_DJVU
    if (m_isDjVu)
    {
        loadDjVuThumbnailAsync(m_path, pageNum);
        return;
    }
#endif
#ifdef NAVI_HAS_MUPDF
    loadMuPDFThumbnailAsync(m_path, pageNum);
#else
    Q_UNUSED(pageNum);
#endif
}

void
PreviewPanel::loadFileContentsAsync(const QString &path)
{
    m_fileContentsPath = path;

    m_fileContentsWatcher->setFuture(
        QtConcurrent::run([path, maxBytes = m_config.fileReadMaxBytes]()
    {
        UniqueFd fd{
            ::open(path.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC)};
        if (!fd)
        {
            return QString();
        }

        QByteArray buf(maxBytes, Qt::Uninitialized);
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
    m_fileTypeLabel->setText(text);
}

void
PreviewPanel::setPath(const QString &path)
{
    m_path = path;
    m_imagePath.clear();
    m_fileContentsPath.clear();
    m_docPath.clear();
    m_currentPage = 0;
    m_pageCount   = 0;
    m_isDjVu      = false;

    if (m_path.isEmpty())
    {
        showEmptyWidget();
        return;
    }

    QMimeDatabase mimeDatabase;
    const QMimeType mimeType   = mimeDatabase.mimeTypeForFile(m_path);
    const QString mimeTypeName = mimeType.name();

#ifdef NAVI_HAS_MUPDF
    // Comic archives have no content marker (a cbt is a plain tar, a cbz a
    // plain zip), so the MIME database can't tell them apart: go by suffix.
    const QString suffix = QFileInfo(m_path).suffix().toLower();
    const bool isComic   = suffix == "cbz" || suffix == "cbt"
                         || suffix == "cbr" || suffix == "cb7";
    if (isComic || isMuPdfDocument(mimeTypeName))
    {
        qDebug() << "MuPDF document detected:" << mimeTypeName;
        loadMuPDFThumbnailAsync(m_path);
    }
    else
#endif
        if (isTextDocument(mimeTypeName))
    {
        loadFileContentsAsync(m_path);
    }
#ifdef NAVI_HAS_FFMPEG
    else if (mimeTypeName.startsWith("video/"))
    {
        loadVideoThumbnailAsync(m_path);
    }
#endif
#ifdef NAVI_HAS_DJVU
    else if (mimeTypeName.startsWith("image/vnd.djvu"))
    {
        m_isDjVu = true;
        loadDjVuThumbnailAsync(m_path);
    }
#endif
    else if (mimeTypeName.startsWith("image/"))
    {
        loadImageThumbnailAsync(m_path);
    }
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
        if (m_pageCount > 0)
        {
            if (m_currentPage < m_pageCount - 1)
                ++m_currentPage;
            else
                m_currentPage = 0;

            loadDocumentPageAsync(m_currentPage);
        }
    }
}

void
PreviewPanel::prevPage()
{
    if (m_imageWidget->isVisible())
    {
        if (m_pageCount > 0)
        {
            if (m_currentPage > 0)
                --m_currentPage;
            else
                m_currentPage = m_pageCount - 1;

            loadDocumentPageAsync(m_currentPage);
        }
    }
}
