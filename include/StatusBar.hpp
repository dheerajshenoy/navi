#pragma once

#include <QStatusBar>

class Entry;
class QLabel;

class StatusBar : public QStatusBar
{
    Q_OBJECT
public:
    explicit StatusBar(QWidget *parent = nullptr);
    void setEntry(const Entry *entry);

private:
    void initUI();
    QLabel *m_messageLabel   = nullptr;
    QLabel *m_filePathLabel  = nullptr;
    QLabel *m_fileSizeLabel  = nullptr;
    QLabel *m_fileMTimeLabel = nullptr;
    QLabel *m_fileTypeLabel  = nullptr;
};
