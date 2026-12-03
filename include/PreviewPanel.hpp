#pragma once

#include "ArchivePreview.hpp"
#include "Config.hpp"
#include "DocumentPage.hpp"

#include <QFutureWatcher>
#include <QImage>
#include <QStackedWidget>

class QTreeWidget;
class ImageWidget;
class QTextEdit;
class QLabel;
#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
namespace KSyntaxHighlighting
{
class Repository;
class SyntaxHighlighter;
} // namespace KSyntaxHighlighting
#endif

class PreviewPanel : public QStackedWidget
{
    Q_OBJECT
public:
    PreviewPanel(const Config &config, QWidget *parent = nullptr);
    ~PreviewPanel() override;
    void setPath(const QString &path);
    void showEmptyWidget();
    void nextPage();
    void prevPage();

private:
    void showFileInfo();
    void initUI();
    void initConnections();
    void loadImageThumbnailAsync(const QString &path);
    void loadVideoThumbnailAsync(const QString &path);
    void loadMuPDFThumbnailAsync(const QString &path, int pageNum = 0);
    void loadDjVuThumbnailAsync(const QString &path, int pageNum = 0);
    void loadDocumentPageAsync(int pageNum);
    void loadFileContentsAsync(const QString &path);
    void loadArchiveContentsAsync(const QString &path);
    void populateArchiveTree(const ArchivePreview &preview);

    QString m_path;
    QString m_imagePath;        // path the in-flight image load is for
    QString m_fileContentsPath; // path the in-flight file contents load is for
    QString m_docPath;          // path the in-flight document load is for
    QString m_archivePath;      // path the in-flight archive load is for
    QFutureWatcher<QImage> *m_imageWatcher                   = nullptr;
    QFutureWatcher<DocumentPage> *m_docWatcher               = nullptr;
    QFutureWatcher<QString> *m_fileContentsWatcher           = nullptr;
    QFutureWatcher<ArchivePreview> *m_archiveContentsWatcher = nullptr;

    const Config &m_config;
    QLabel *m_fileTypeLabel    = nullptr;
    QWidget *m_emptyWidget     = nullptr;
    QTextEdit *m_textEdit      = nullptr;
    ImageWidget *m_imageWidget = nullptr;
#ifdef NAVI_HAS_SYNTAX_HIGHLIGHTING
    KSyntaxHighlighting::Repository *m_repo           = nullptr;
    KSyntaxHighlighting::SyntaxHighlighter *m_highlighter = nullptr;
#endif
    int m_currentPage          = 0;
    int m_pageCount            = 0;
    bool m_isDjVu              = false; // current document is DjVu (else MuPDF)
#ifdef NAVI_HAS_LIBARCHIVE
    QTreeWidget *m_archiveTreeWidget = nullptr;
#endif
};
