#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QStackedWidget>

class ImageWidget;
class QTextEdit;
class QLabel;

class PreviewPanel : public QStackedWidget
{
    Q_OBJECT
public:
    PreviewPanel(QWidget *parent = nullptr);
    void setPath(const QString &path);
    void showEmptyWidget()
    {
        setCurrentWidget(m_emptyWidget);
    }

private:
    void initUI();
    void initConnections();
    void loadImage(const QString &path);

    QString m_path;
    QString m_imagePath; // path the in-flight image load is for
    QFutureWatcher<QImage> *m_imageWatcher = nullptr;

    QLabel *m_fileTypeLabel    = nullptr;
    QWidget *m_emptyWidget     = nullptr;
    QTextEdit *m_textEdit      = nullptr;
    ImageWidget *m_imageWidget = nullptr;
};
