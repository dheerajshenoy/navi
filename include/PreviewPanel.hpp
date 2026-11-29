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
    void setPath(const QByteArray &path);
    void showEmptyWidget();

private:
    void showFileInfo();
    void initUI();
    void initConnections();
    void loadImageThumbnailAsync(const QByteArray &path);
    void loadVideoThumbnailAsync(const QByteArray &path);
    void loadDocumentThumbnailAsync(const QByteArray &path);

    QByteArray m_path;
    std::shared_ptr<std::atomic<bool>> m_docEncrypted; // current doc load
    QByteArray m_imagePath; // path the in-flight image load is for
    QFutureWatcher<QImage> *m_imageWatcher = nullptr;

    QLabel *m_fileTypeLabel    = nullptr;
    QWidget *m_emptyWidget     = nullptr;
    QTextEdit *m_textEdit      = nullptr;
    ImageWidget *m_imageWidget = nullptr;
};
