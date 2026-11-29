#include "KeyHandler.hpp"

#include <QKeyEvent>
#include <QMap>
#include <QStringList>

namespace
{

// Canonical special key names (lookup is case-insensitive via toLower()).
const QMap<QString, QString> &
specialNames()
{
    static const QMap<QString, QString> names = []
    {
        QMap<QString, QString> m;
        for (const char *n :
             {"Esc", "CR", "Tab", "BS", "Space", "Up", "Down", "Left", "Right",
              "Home", "End", "PgUp", "PgDn", "Del", "Ins"})
            m.insert(QString::fromLatin1(n).toLower(), QString::fromLatin1(n));
        m.insert("enter", "CR");
        m.insert("return", "CR");
        m.insert("escape", "Esc");
        m.insert("backspace", "BS");
        m.insert("pageup", "PgUp");
        m.insert("pagedown", "PgDn");
        m.insert("delete", "Del");
        m.insert("insert", "Ins");
        return m;
    }();
    return names;
}

QString
specialNameForKey(int key)
{
    switch (key)
    {
        case Qt::Key_Escape:
            return "Esc";
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return "CR";
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            return "Tab";
        case Qt::Key_Backspace:
            return "BS";
        case Qt::Key_Space:
            return "Space";
        case Qt::Key_Up:
            return "Up";
        case Qt::Key_Down:
            return "Down";
        case Qt::Key_Left:
            return "Left";
        case Qt::Key_Right:
            return "Right";
        case Qt::Key_Home:
            return "Home";
        case Qt::Key_End:
            return "End";
        case Qt::Key_PageUp:
            return "PgUp";
        case Qt::Key_PageDown:
            return "PgDn";
        case Qt::Key_Delete:
            return "Del";
        case Qt::Key_Insert:
            return "Ins";
        default:
            return {};
    }
}

QString
makeToken(bool ctrl, bool alt, bool meta, bool shift, const QString &name)
{
    QString mods;
    if (ctrl)
        mods += "C-";
    if (alt)
        mods += "A-";
    if (meta)
        mods += "M-";
    if (shift)
        mods += "S-";
    return "<" + mods + name + ">";
}

} // namespace

KeyHandler::KeyHandler(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &KeyHandler::onTimeout);
}

QString
KeyHandler::tokenFor(const QKeyEvent *e)
{
    const int key = e->key();
    switch (key)
    {
        case Qt::Key_Shift:
        case Qt::Key_Control:
        case Qt::Key_Alt:
        case Qt::Key_Meta:
        case Qt::Key_AltGr:
        case Qt::Key_CapsLock:
        case Qt::Key_NumLock:
        case Qt::Key_ScrollLock:
        case Qt::Key_unknown:
            return {};
    }

    const auto mods  = e->modifiers();
    const bool ctrl  = mods & Qt::ControlModifier;
    const bool alt   = mods & Qt::AltModifier;
    const bool meta  = mods & Qt::MetaModifier;
    const bool shift = mods & Qt::ShiftModifier;

    const QString special = specialNameForKey(key);
    const QString text    = e->text();

    // Plain printable character: use what the layout produced ("G", "/", ...)
    if (!ctrl && !alt && !meta && special.isEmpty() && text.size() == 1
        && text.at(0).isPrint())
        return text;

    QString name = special;
    if (name.isEmpty())
    {
        if (key < 0x20 || key > 0x7e)
            return {};
        name = QString(QChar(key)).toLower();
    }

    // Shift is already encoded in the character for plain printable keys, but
    // must be explicit when combined with other modifiers or special keys.
    const bool wantShift = shift && (ctrl || alt || meta || !special.isEmpty());
    return makeToken(ctrl, alt, meta, wantShift, name);
}

QStringList
KeyHandler::parse(const QString &keys)
{
    QStringList tokens;
    for (int i = 0; i < keys.size(); ++i)
    {
        const QChar c = keys.at(i);
        if (c == '<')
        {
            const int end = keys.indexOf('>', i + 1);
            if (end > i + 1)
            {
                const QString inner = keys.mid(i + 1, end - i - 1);
                if (inner.compare("lt", Qt::CaseInsensitive) == 0)
                {
                    tokens << "<";
                    i = end;
                    continue;
                }

                bool ctrl = false, alt = false, meta = false, shift = false;
                QString rest = inner;
                while (rest.size() > 2 && rest.at(1) == '-')
                {
                    const QChar m = rest.at(0).toLower();
                    if (m == 'c')
                        ctrl = true;
                    else if (m == 'a')
                        alt = true;
                    else if (m == 'm')
                        meta = true;
                    else if (m == 's')
                        shift = true;
                    else
                        break;
                    rest = rest.mid(2);
                }

                QString name = specialNames().value(rest.toLower());
                if (name.isEmpty() && rest.size() == 1)
                    name = rest.toLower();
                if (name.isEmpty())
                    return {}; // unknown key name

                tokens << makeToken(ctrl, alt, meta, shift, name);
                i = end;
                continue;
            }
        }
        tokens << QString(c);
    }
    return tokens;
}

bool
KeyHandler::bind(const QString &keys, const QString &command,
                 const QString &args)
{
    const QStringList tokens = parse(keys);
    if (tokens.isEmpty())
        return false;

    Node *node = &m_root;
    for (const QString &t : tokens)
    {
        auto &child = node->children[t];
        if (!child)
            child = std::make_unique<Node>();
        node = child.get();
    }
    node->command = command;
    node->args    = args;
    return true;
}

void
KeyHandler::reset()
{
    m_timer.stop();
    m_node = &m_root;
    m_count.clear();
}

void
KeyHandler::fire()
{
    const QString command = m_node->command;
    const int count       = m_count.toInt();
    const QString args    = m_node->args;
    reset();
    if (m_dispatcher && !command.isEmpty())
        m_dispatcher(command, count, args);
}

void
KeyHandler::onTimeout()
{
    if (m_node != &m_root && !m_node->command.isEmpty())
        fire();
    else
        reset();
}

bool
KeyHandler::handleKeyPress(const QKeyEvent *event)
{
    const QString token = tokenFor(event);
    if (token.isEmpty())
        return false; // lone modifier etc.: don't disturb pending state

    m_timer.stop();
    const bool pending = m_node != &m_root;

    // Esc cancels a half-typed count / sequence; otherwise it is a normal key
    if (token == "<Esc>" && (pending || !m_count.isEmpty()))
    {
        reset();
        return true;
    }

    // Numeric prefix. Only at the start of a sequence, and "0" only extends
    // an existing count so it can still be bound on its own.
    if (!pending && token.size() == 1 && token.at(0).isDigit()
        && (token != "0" || !m_count.isEmpty()))
    {
        m_count += token;
        return true;
    }

    auto it = m_node->children.find(token);
    if (it == m_node->children.end())
    {
        // Unbound: swallow it if it broke a sequence/count, else let it
        // through to the view (arrows, etc.).
        const bool consumed = pending || !m_count.isEmpty();
        reset();
        return consumed;
    }

    m_node = it->second.get();
    if (m_node->children.empty())
        fire();
    else
        m_timer.start(); // wait for more keys; fires/clears on timeout
    return true;
}
