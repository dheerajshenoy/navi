#pragma once

#include <QImage>
#include <QPixmap>
#include <QWidget>

class ImageWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ImageWidget(QWidget *parent = nullptr);
    void setImage(const QImage &image);
    void clear();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QImage m_image;
    QPixmap m_cache;     // m_image scaled to m_cacheSize
    QSize m_cacheSize;   // in device pixels
};
