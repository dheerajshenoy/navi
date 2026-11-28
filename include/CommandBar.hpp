#pragma once

#include <QWidget>

class QLineEdit;

class CommandBar : public QWidget
{
    Q_OBJECT
public:
    CommandBar(QWidget *parent = nullptr);

signals:
    void accepted();  // Enter
    void cancelled(); // Esc

private:
    void initUI();
    void initConnections();

    QLineEdit *m_input = nullptr;
};
