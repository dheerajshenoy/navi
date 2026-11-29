#include "TabWidget.hpp"

TabWidget::TabWidget(QWidget *parent) : QTabWidget(parent)
{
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
