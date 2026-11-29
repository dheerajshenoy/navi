#pragma once

#include <QStatusBar>

struct Entry;
class QLabel;

// [ name (stretches, elided) ............ | size | modified | type ]
// Transient messages use QStatusBar::showMessage(), which shows over the
// name; the right-hand columns are permanent and always visible.
class StatusBar : public QStatusBar
{
    Q_OBJECT
public:
    explicit StatusBar(QWidget *parent = nullptr);
    void setEntry(const Entry *entry);
    void setMarkCount(int total);
    void setSearchMatchCount(int current, int total);

private:
    void initUI();
    QLabel *addColumn(const QString &widestText, Qt::Alignment align);

    QLabel *m_searchMatchLabel = nullptr;
    QLabel *m_markLabel        = nullptr;
    QLabel *m_nameLabel        = nullptr;
    QLabel *m_sizeLabel        = nullptr;
    QLabel *m_mtimeLabel       = nullptr;
    QLabel *m_typeLabel        = nullptr;
};
