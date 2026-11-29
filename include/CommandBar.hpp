#pragma once

#include <QStringList>
#include <QWidget>

class QCompleter;
class QLineEdit;

class CommandBar : public QWidget
{
    Q_OBJECT
public:
    CommandBar(QWidget *parent = nullptr);

    // Names offered while typing a command (not used for shell commands)
    void setCompletions(const QStringList &words);
    void setShellMode(bool shell);

signals:
    void accepted();  // Enter
    void cancelled(); // Esc

private:
    void initUI();
    void initConnections();

    QLineEdit *m_input      = nullptr;
    QCompleter *m_completer = nullptr;
};
