#pragma once

#include <QTabWidget>

class TabWidget : public QTabWidget
{
    Q_OBJECT
public:
    TabWidget(QWidget *parent = nullptr);

    // Each tab has a mode ("files", "marks", ...) that selects its key
    // bindings, like an Emacs major mode. Stored on the page widget, so it
    // follows the tab when tabs are moved or closed.
    void setMode(QWidget *page, const QString &mode);
    QString mode(int index) const;
    QString currentMode() const
    {
        return mode(currentIndex());
    }
};
