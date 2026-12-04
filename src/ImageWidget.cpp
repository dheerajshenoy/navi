#include "ImageWidget.hpp"

#include <QPainter>

ImageWidget::ImageWidget(QWidget *parent) : QWidget(parent) {}

void
ImageWidget::stopMovie()
{
    if (!m_movie)
        return;
    m_movie->stop();
    m_movie->deleteLater();
    m_movie = nullptr;
}

bool
ImageWidget::setMovie(const QString &path)
{
    stopMovie();
    auto *movie = new QMovie(path, QByteArray(), this);
    if (!movie->isValid() || movie->frameCount() == 1)
    {
        delete movie;
        return false;
    }

    m_movie = movie;
    connect(m_movie, &QMovie::frameChanged, this, [this]()
    {
        m_image = m_movie->currentImage();
        m_cache = QPixmap();
        update();
    });
    m_movie->jumpToFrame(0);
    m_image = m_movie->currentImage();
    m_cache = QPixmap();
    if (isVisible())
        m_movie->start();
    update();
    return true;
}

void
ImageWidget::hideEvent(QHideEvent *event)
{
    if (m_movie)
        m_movie->setPaused(true);
    QWidget::hideEvent(event);
}

void
ImageWidget::showEvent(QShowEvent *event)
{
    if (m_movie)
    {
        if (m_movie->state() == QMovie::NotRunning)
            m_movie->start();
        else
            m_movie->setPaused(false);
    }
    QWidget::showEvent(event);
}

void
ImageWidget::setImage(const QImage &image)
{
    stopMovie();
    m_image = image;
    m_cache = QPixmap();
    update();
}

void
ImageWidget::clear()
{
    stopMovie();
    m_image = QImage();
    m_cache = QPixmap();
    update();
}

void
ImageWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    if (m_image.isNull())
        return;

    const qreal dpr    = devicePixelRatioF();
    const QSize target = (QSizeF(size()) * dpr).toSize();
    if (target.isEmpty())
        return;

    // Rebuild only when the size changed (or the image was replaced)
    if (m_cache.isNull() || m_cacheSize != target)
    {
        m_cache = QPixmap::fromImage(m_image.scaled(target, Qt::KeepAspectRatio,
                                                    Qt::SmoothTransformation));
        m_cache.setDevicePixelRatio(dpr);
        m_cacheSize = target;
    }

    const QSizeF s = m_cache.deviceIndependentSize();
    QPainter painter(this);
    painter.drawPixmap(
        QPointF((width() - s.width()) / 2, (height() - s.height()) / 2),
        m_cache);
}
