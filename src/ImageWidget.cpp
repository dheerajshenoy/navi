#include "ImageWidget.hpp"

#include <QPainter>

ImageWidget::ImageWidget(QWidget *parent) : QWidget(parent) {}

void
ImageWidget::setImage(const QImage &image)
{
    m_image = image;
    m_cache = QPixmap();
    update();
}

void
ImageWidget::clear()
{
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

    // Center the (logical-size) pixmap in the widget
    const QSizeF s = m_cache.deviceIndependentSize();
    QPainter painter(this);
    painter.drawPixmap(
        QPointF((width() - s.width()) / 2, (height() - s.height()) / 2),
        m_cache);
}
