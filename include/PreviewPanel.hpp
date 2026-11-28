#pragma once

#include <QStackedWidget>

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

    QString m_path;

    QWidget *m_emptyWidget = nullptr;
    QTextEdit *m_textEdit  = nullptr;
    QLabel *m_imageLabel   = nullptr;
};
