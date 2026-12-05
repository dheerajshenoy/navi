#include "PathCompleter.hpp"

#include "DirList.hpp"

#include <QDir>
#include <QLineEdit>
#include <QtConcurrent/QtConcurrent>

PathCompleter::PathCompleter(QObject *parent) : QCompleter(parent)
{
    setModel(&m_model);
    setCaseSensitivity(Qt::CaseSensitive); // Linux paths are
    setCompletionMode(QCompleter::PopupCompletion);
    setMaxVisibleItems(12);

    connect(&m_watcher, &QFutureWatcher<QStringList>::finished, this, [this]()
    {
        m_names  = m_watcher.result();
        m_loaded = true;
        rebuild();

        // The listing arrived after the user typed: refresh the popup
        auto *edit = qobject_cast<QLineEdit *>(widget());
        if (edit && edit->hasFocus() && edit->text().startsWith(m_typedDir))
        {
            setCompletionPrefix(edit->text());
            if (completionCount() > 0)
                QCompleter::complete();
        }
    });
}

void
PathCompleter::update(const QString &text)
{
    const qsizetype slash = text.lastIndexOf('/');
    if (slash < 0 || !(text.startsWith('/') || text.startsWith('~')))
    {
        m_typedDir.clear();
        m_realDir.clear();
        m_names.clear();
        m_loaded = false;
        m_model.setStringList({});
        return;
    }

    const QString typedDir = text.left(slash + 1);
    const bool showHidden  = text.mid(slash + 1).startsWith('.');

    if (typedDir != m_typedDir)
    {
        m_typedDir   = typedDir;
        m_realDir    = typedDir.startsWith('~')
                           ? QDir::homePath() + typedDir.mid(1)
                           : typedDir;
        m_loaded     = false;
        m_showHidden = showHidden;
        m_names.clear();
        m_model.setStringList({});

        const QString dir = m_realDir;
        m_watcher.setFuture(QtConcurrent::run([dir]() -> QStringList
        {
            QStringList names;
            for (const Entry &e : listDir(dir))
                if (e.type == DT_DIR)
                    names << e.name;
            names.sort();
            return names;
        }));
    }
    else if (showHidden != m_showHidden)
    {
        m_showHidden = showHidden;
        rebuild();
    }
}

// Full paths in the form the user is typing, so QCompleter only has to match
// prefixes. Dotfolders only appear once the name starts with '.'.
void
PathCompleter::rebuild()
{
    QStringList paths;
    paths.reserve(m_names.size());
    for (const QString &name : std::as_const(m_names))
        if (m_showHidden || !name.startsWith('.'))
            paths << m_typedDir + name + '/';
    m_model.setStringList(paths);
}

QString
PathCompleter::complete(const QString &text)
{
    update(text);
    if (!m_loaded)
        return text;

    setCompletionPrefix(text);
    const int n = completionCount();
    if (n == 0)
        return text;

    QString common;
    for (int i = 0; i < n; ++i)
    {
        if (!setCurrentRow(i))
            break;
        const QString c = currentCompletion();
        if (i == 0)
        {
            common = c;
            continue;
        }
        int k = 0;
        while (k < common.size() && k < c.size() && common[k] == c[k])
            ++k;
        common.truncate(k);
    }
    return common.size() > text.size() ? common : text;
}
