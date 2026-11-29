#include "TabWidget.hpp"

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QTabBar>
#include <QTimer>

namespace
{
// Switches to the tab under a drag after a short hover, so files can be
// dragged to another tab (QTabBar does not do this by itself).
class DropTabBar : public QTabBar
{
public:
    explicit DropTabBar(QWidget *parent = nullptr) : QTabBar(parent)
    {
        setAcceptDrops(true);
        m_timer.setSingleShot(true);
        m_timer.setInterval(500);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this]()
        {
            if (m_hoverTab >= 0)
                setCurrentIndex(m_hoverTab);
        });
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        const int tab = tabAt(event->position().toPoint());
        if (tab != m_hoverTab)
        {
            m_hoverTab = tab;
            m_timer.stop();
            if (tab >= 0 && tab != currentIndex())
                m_timer.start();
        }
        event->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        m_timer.stop();
        m_hoverTab = -1;
    }

    void dropEvent(QDropEvent *event) override
    {
        m_timer.stop();
        m_hoverTab = -1;
        event->ignore(); // the file list below handles the actual drop
    }

private:
    QTimer m_timer;
    int m_hoverTab = -1;
};
} // namespace

TabWidget::TabWidget(QWidget *parent) : QTabWidget(parent)
{
    setTabBar(new DropTabBar(this)); // before the tab bar is configured

    setTabsClosable(true);
    setMovable(true);
    setDocumentMode(true);
    setElideMode(Qt::ElideRight);
    setTabBarAutoHide(true);
}

void
TabWidget::setMode(QWidget *page, const QString &mode)
{
    page->setProperty("naviMode", mode);
}

QString
TabWidget::mode(int index) const
{
    const QWidget *page = widget(index);
    return page ? page->property("naviMode").toString() : QString();
}
