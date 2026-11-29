#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class QKeyEvent;

// Vim-style key sequence handler.
//
// Bindings are written in vim notation and map to a command name:
//   "j", "G", "gg", "dd", "<C-l>", "<Esc>", "<A-Left>", "g<Tab>"
// Supported modifiers inside <>: C- (ctrl), A- (alt), M- (meta), S- (shift).
// Plain printable keys are matched by the character they produce, so "g" and
// "G" are distinct without any Shift handling.
//
// A numeric prefix ("12j", "3gg") is collected before a sequence and passed
// to the dispatcher as `count` (0 means no count was typed). A leading "0"
// is only treated as a count digit when a count is already in progress, so
// "0" itself can still be bound.
//
// Modes (like Emacs major modes): bind() takes an optional mode name. The
// empty mode is global and always active; setMode("files") additionally
// activates the "files" bindings, which win over global ones for the same
// keys. Switch the mode when the kind of buffer being edited changes.
//
// When a sequence is both a complete binding and a prefix of a longer one
// (e.g. "g" and "gg"), it fires after `timeout` ms if nothing else is typed.
class KeyHandler : public QObject
{
public:
    using Dispatcher = std::function<void(const QString &command, int count,
                                          const QString &args)>;

    explicit KeyHandler(QObject *parent = nullptr);

    void setDispatcher(Dispatcher dispatcher)
    {
        m_dispatcher = std::move(dispatcher);
    }

    void setTimeout(int ms)
    {
        m_timer.setInterval(ms);
    }

    // Returns false if `keys` could not be parsed.
    bool bind(const QString &keys, const QString &command,
              const QString &args = QString(), const QString &mode = QString());

    // Active mode; "" means only the global bindings.
    void setMode(const QString &mode);

    // Returns true if the event was consumed.
    bool handleKeyPress(const QKeyEvent *event);

    // Drop any pending count / partial sequence.
    void reset();

private:
    struct Node
    {
        QString command;
        QString args;
        std::map<QString, std::unique_ptr<Node>> children;
    };

    static QString tokenFor(const QKeyEvent *event);
    static QStringList parse(const QString &keys);
    void fire();
    void onTimeout();
    void resetNodes();
    const Node *pick() const; // highest-priority node with a command

    std::map<QString, Node> m_roots; // mode -> bindings ("" = global)
    QString m_mode;
    // Current position in each active keymap, highest priority first
    std::vector<Node *> m_nodes;
    bool m_pending = false; // a sequence is partly typed
    QString m_count;
    QTimer m_timer;
    Dispatcher m_dispatcher;
};
