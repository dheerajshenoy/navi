#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QStackedWidget>
#include <atomic>
#include <memory>

class ImageWidget;
class QTextEdit;
class QLabel;

class PreviewPanel : public QStackedWidget
{
    Q_OBJECT
public:
    PreviewPanel(QWidget *parent = nullptr);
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
    void loadDocumentThumbnailAsync(const QString &path);
    void loadFileContentsAsync(const QString &path);

    QString m_path;
    std::shared_ptr<std::atomic<bool>> m_docEncrypted; // current doc load
    QString m_imagePath;        // path the in-flight image load is for
    QString m_fileContentsPath; // path the in-flight file contents load is for
    QFutureWatcher<QImage> *m_imageWatcher         = nullptr;
    QFutureWatcher<QString> *m_fileContentsWatcher = nullptr;

    QLabel *m_fileTypeLabel    = nullptr;
    QWidget *m_emptyWidget     = nullptr;
    QTextEdit *m_textEdit      = nullptr;
    ImageWidget *m_imageWidget = nullptr;
};
