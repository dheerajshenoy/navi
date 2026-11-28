#pragma once

#include <QWidget>

class QLineEdit;

class PathBar : public QWidget
{
    Q_OBJECT
public:
    PathBar(QWidget *parent = nullptr);
    void setPath(const QString &path);

signals:
    void pathRequested(const QString &path);

private:
    void initUI();
    void initConnections();

    QLineEdit *m_pathEdit = nullptr;
};
