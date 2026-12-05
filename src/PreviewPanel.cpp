#include "PreviewPanel.hpp"

#include <QFileInfo>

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

#ifdef NAVI_HAS_LIBARCHIVE
    #include <QTreeWidget>
    #include <archive.h>
    #include <archive_entry.h>
#endif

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
#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
    #include <KSyntaxHighlighting/Definition>
    #include <KSyntaxHighlighting/Repository>
    #include <KSyntaxHighlighting/SyntaxHighlighter>
    #include <KSyntaxHighlighting/Theme>
#endif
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

[[maybe_unused]] bool
isComicArchive(const QString &path)
{
    // Comic archives have no content marker (a cbt is a plain tar, a cbz a
    // plain zip), so the MIME database can't tell them apart: go by suffix.
    static const QStringList suffixes = {"cbz", "cbt", "cbr", "cb7"};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

[[maybe_unused]] bool
isArchive(const QString &mimeName)
{
    static const QStringList types = {
        "application/zip",
        "application/x-tar",
        "application/x-compressed-tar",
        "application/x-bzip2-compressed-tar",
        "application/x-xz-compressed-tar",
        "application/x-zstd-compressed-tar",
        "application/x-7z-compressed",
        "application/x-zip-compressed-fb2",
        "application/vnd.rar",
        "application/x-rar",
        "application/x-cpio",
        "application/x-iso9660-image",
        "application/vnd.comicbook+zip",
        "application/vnd.comicbook-rar",
    };
    return types.contains(mimeName);
}

} // namespace
#endif

PreviewPanel::PreviewPanel(const Config &config, QWidget *parent)
    : m_config(config), QStackedWidget(parent)
{
    initUI();
    initConnections();

    if (!m_config.preview.visible)
        hide();
}

PreviewPanel::~PreviewPanel()
{
#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
    delete m_highlighter; // before the repository its definitions come from
    delete m_repo;
#endif
}

void
PreviewPanel::initUI()
{
    m_emptyWidget = new QWidget(this);
    m_textEdit    = new QTextEdit(this);
    m_imageWidget = new ImageWidget(this);

    m_textEdit->setReadOnly(true);

    if (!m_config.preview.wrapText)
        m_textEdit->setLineWrapMode(QTextEdit::LineWrapMode::NoWrap);
    else
        m_textEdit->setLineWrapMode(QTextEdit::WidgetWidth);

    if (!m_config.preview.font.empty())
        m_textEdit->setFontFamily(
            QString::fromStdString(m_config.preview.font));

    if (m_config.preview.fontSize > 0)
        m_textEdit->setFontPointSize(m_config.preview.fontSize);

#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
    if (m_config.preview.syntaxHighlight)
    {
        m_repo        = new KSyntaxHighlighting::Repository;
        m_highlighter = new KSyntaxHighlighting::SyntaxHighlighter(
            m_textEdit->document());
        const bool dark = palette().color(QPalette::Base).lightness() < 128;
        m_highlighter->setTheme(m_repo->defaultTheme(
            dark ? KSyntaxHighlighting::Repository::DarkTheme
                 : KSyntaxHighlighting::Repository::LightTheme));
    }
#endif

    auto *layout = new QVBoxLayout();

    m_fileTypeLabel = new QLabel(this);
    layout->addWidget(m_fileTypeLabel);
    m_emptyWidget->setLayout(layout);

    m_archiveTreeWidget = new QTreeWidget(this);

    addWidget(m_emptyWidget);
    addWidget(m_textEdit);
    addWidget(m_imageWidget);
    addWidget(m_archiveTreeWidget);

    if (m_config.preview.maxWidth > 0)
        setMaximumWidth(m_config.preview.maxWidth);

    if (m_config.preview.maxHeight > 0)
        setMaximumHeight(m_config.preview.maxHeight);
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
#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
        // Set before the text so it is highlighted in one pass. An empty
        // definition (unknown type) clears the previous file's rules.
        if (m_config.preview.syntaxHighlight)
        {
            auto def = m_repo->definitionForFileName(m_path);
            if (!def.isValid())
                def = m_repo->definitionForMimeType(
                    QMimeDatabase().mimeTypeForFile(m_path).name());
            // Drop the old text first: setDefinition() rehighlights the
            // existing document, and stale per-block state from another
            // definition can be invalid for the new one.
            m_textEdit->clear();
            m_highlighter->setDefinition(def);
        }
#endif
        m_textEdit->setPlainText(contents);

        // The read is capped at fileReadMaxBytes; tell the user when the
        // file is bigger than what is shown.
        const qint64 size = QFileInfo(m_path).size();
        if (size > m_config.preview.fileReadMaxBytes)
        {
            QTextCursor cur(m_textEdit->document());
            cur.movePosition(QTextCursor::End);
            QTextCharFormat fmt;
            fmt.setForeground(
                palette().color(QPalette::Disabled, QPalette::Text));
            fmt.setFontItalic(true);
            if (m_config.preview.fontSize > 0)
                fmt.setFontPointSize(m_config.preview.fontSize);
            cur.insertText(QString("\n… truncated (showing %1 of %2 bytes)")
                               .arg(m_config.preview.fileReadMaxBytes)
                               .arg(size),
                           fmt);
        }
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

#ifdef NAVI_HAS_LIBARCHIVE
    m_archiveContentsWatcher = new QFutureWatcher<ArchivePreview>(this);
    connect(m_archiveContentsWatcher, &QFutureWatcher<ArchivePreview>::finished,
            this, [this]()
    {
        // Selection moved on while reading: drop the result
        if (m_archivePath != m_path)
            return;

        const ArchivePreview preview = m_archiveContentsWatcher->result();
        if (!preview.error.isEmpty())
        {
            showFileInfo();
            return;
        }

        m_archiveTreeWidget->clear();

        for (const ArchiveEntry &entry : preview.entries)
        {
            QTreeWidgetItem *item = new QTreeWidgetItem();
            item->setText(0, entry.path);
            item->setText(1,
                          entry.isDir ? "<dir>" : QString::number(entry.size));
            m_archiveTreeWidget->addTopLevelItem(item);
        }

        setCurrentWidget(m_archiveTreeWidget);
    });
#endif
}

void
PreviewPanel::loadImageThumbnailAsync(const QString &path)
{
    m_imagePath = path;

#ifdef NAVI_HAS_IMAGEMAGICK
    m_imageWatcher->setFuture(QtConcurrent::run([path]() -> QImage
    {
        constexpr int targetWidth = 1024; // same as video/PDF previews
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
        QtConcurrent::run([path, maxBytes = m_config.preview.fileReadMaxBytes]()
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
        {
            n = ::read(fd.get(), buf.data(), size_t(buf.size()));
        } while (n < 0 && errno == EINTR);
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

    const QString mimeName = QMimeDatabase().mimeTypeForFile(m_path).name();

#ifdef NAVI_HAS_MUPDF
    if (isComicArchive(m_path) || isMuPdfDocument(mimeName))
    {
        loadMuPDFThumbnailAsync(m_path);
        return;
    }
#endif

#ifdef NAVI_HAS_DJVU
    if (mimeName.startsWith("image/vnd.djvu"))
    {
        m_isDjVu = true;
        loadDjVuThumbnailAsync(m_path);
        return;
    }
#endif

    // Animated GIFs play in the image widget; a single-frame one falls
    // through to the regular still-image path
    if (mimeName == "image/gif" && m_imageWidget->setMovie(m_path))
    {
        setCurrentWidget(m_imageWidget);
        return;
    }

    if (mimeName.startsWith("image/"))
    {
        loadImageThumbnailAsync(m_path);
        return;
    }

#ifdef NAVI_HAS_FFMPEG
    if (mimeName.startsWith("video/"))
    {
        loadVideoThumbnailAsync(m_path);
        return;
    }
#endif

#ifdef NAVI_HAS_LIBARCHIVE
    if (isArchive(mimeName))
    {
        loadArchiveContentsAsync(m_path);
        return;
    }
#endif

    if (isTextDocument(mimeName))
    {
        loadFileContentsAsync(m_path);
        return;
    }

    showFileInfo();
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

void
PreviewPanel::loadArchiveContentsAsync(const QString &path)
{
#ifdef NAVI_HAS_LIBARCHIVE
    m_archivePath = path;

    m_archiveContentsWatcher->setFuture(
        QtConcurrent::run([path]() -> ArchivePreview
    {
        ArchivePreview ap;
        UniqueFd fd{
            ::open(path.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC)};
        if (!fd)
        {
            return ap;
        }

        archive *a = archive_read_new();
        if (!a)
        {
            return ap;
        }
        archive_read_support_format_all(a);
        archive_read_support_filter_all(a);

        if (archive_read_open_fd(a, fd.get(), 10240) != ARCHIVE_OK)
        {
            archive_read_free(a);
            return ap;
        }

        archive_entry *entry = nullptr;
        while (ap.entries.size() < 50
               && archive_read_next_header(a, &entry) == ARCHIVE_OK)
        {
            ArchiveEntry e;
            e.path  = QString(archive_entry_pathname_utf8(entry)
                                  ? archive_entry_pathname_utf8(entry)
                                  : archive_entry_pathname(entry));
            e.size  = archive_entry_size(entry);
            e.isDir = archive_entry_filetype(entry) == AE_IFDIR;
            ap.entries.push_back(e);
            archive_read_data_skip(a);
        }

        archive_read_close(a);
        archive_read_free(a);

        return ap;
    }));
#endif
}

void
PreviewPanel::populateArchiveTree(const ArchivePreview &preview)
{
#ifdef NAVI_HAS_LIBARCHIVE
    m_archiveTreeWidget->clear();
    QHash<QString, QTreeWidgetItem *> dirs; // dir path -> item

    // Returns the item for a directory, creating missing parents on the way.
    std::function<QTreeWidgetItem *(const QString &)> dirItem
        = [&](const QString &dirPath) -> QTreeWidgetItem *
    {
        if (dirPath.isEmpty())
            return nullptr; // top level
        if (auto it = dirs.find(dirPath); it != dirs.end())
            return *it;

        const int slash = dirPath.lastIndexOf('/');
        auto *parent    = dirItem(slash < 0 ? QString() : dirPath.left(slash));
        const QString name = dirPath.mid(slash + 1);

        auto *item = parent ? new QTreeWidgetItem(parent)
                            : new QTreeWidgetItem(m_archiveTreeWidget);
        item->setText(0, name);
        item->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
        dirs.insert(dirPath, item);
        return item;
    };

    for (const ArchiveEntry &e : preview.entries)
    {
        QString path = e.path;
        if (path.endsWith('/'))
            path.chop(1);

        if (e.isDir)
        {
            dirItem(path);
            continue;
        }

        const int slash = path.lastIndexOf('/');
        auto *parent    = dirItem(slash < 0 ? QString() : path.left(slash));
        auto *item      = parent ? new QTreeWidgetItem(parent)
                                 : new QTreeWidgetItem(m_archiveTreeWidget);
        item->setText(0, path.mid(slash + 1));
        item->setText(1, QLocale().formattedDataSize(e.size));
        item->setIcon(0, style()->standardIcon(QStyle::SP_FileIcon));
    }

    if (preview.truncated)
        new QTreeWidgetItem(m_archiveTreeWidget, {QStringLiteral("…")});
#endif
}
