#pragma once

#include <QPushButton>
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

    void setBackEnabled(bool enabled)
    {
        m_backButton->setEnabled(enabled);
    }

    void setForwardEnabled(bool enabled)
    {
        m_forwardButton->setEnabled(enabled);
    }

    void setUpEnabled(bool enabled)
    {
        m_upButton->setEnabled(enabled);
    }

signals:
    void pathRequested(const QString &path);
    void backRequested();
    void forwardRequested();
    void upRequested();
    void cancelled(); // Esc

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    void initUI();
    void initConnections();

    QPushButton *m_backButton    = nullptr;
    QPushButton *m_forwardButton = nullptr;
    QPushButton *m_upButton      = nullptr;
    QLineEdit *m_pathEdit        = nullptr;
    PathCompleter *m_completer   = nullptr;
};
