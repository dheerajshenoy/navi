#pragma once

#include <QWidget>

class QLineEdit;
class PathCompleter;

class PathBar : public QWidget
{
    Q_OBJECT
public:
    PathBar(QWidget *parent = nullptr);
    void setPath(const QString &path);
    void focusEdit();

signals:
    void pathRequested(const QString &path);
    void cancelled(); // Esc

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void initUI();
    void initConnections();

    QLineEdit *m_pathEdit        = nullptr;
    PathCompleter *m_completer   = nullptr;
};
