#pragma once

#include <QImage>
#include <QMovie>
#include <QPixmap>
#include <QWidget>

class ImageWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ImageWidget(QWidget *parent = nullptr);
    void setImage(const QImage &image);
    // Plays an animated image (GIF); returns false if it can't be read
    bool setMovie(const QString &path);
    void clear();

protected:
    void paintEvent(QPaintEvent *event) override;
    // An animation only runs while the widget is shown
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void stopMovie();

    QImage m_image;
    QMovie *m_movie = nullptr;
    QPixmap m_cache;   // m_image scaled to m_cacheSize
    QSize m_cacheSize; // in device pixels
};
