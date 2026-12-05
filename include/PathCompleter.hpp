#pragma once

#include <QCompleter>
#include <QFutureWatcher>
#include <QStringList>
#include <QStringListModel>

// Completes directory paths typed in a line edit.
//
// Not backed by QFileSystemModel: a directory is read once with readdir()
// (off the UI thread) into a flat list of full paths, and QCompleter filters
// that list by prefix while the user keeps typing inside the same directory.
class PathCompleter : public QCompleter
{
    Q_OBJECT
public:
    explicit PathCompleter(QObject *parent = nullptr);

    // Call whenever the text changes
    void update(const QString &text);

    // Shell-style Tab: extend `text` to the longest common prefix of the
    // matches (a single match is completed fully). Returns the new text, or
    // `text` unchanged when there is nothing to add.
    QString complete(const QString &text);
    using QCompleter::complete;

private:
    void rebuild();

    QStringListModel m_model;
    QFutureWatcher<QStringList> m_watcher;
    QString m_typedDir;  // directory part as typed, e.g. "~/Do" -> "~/"
    QString m_realDir;   // same with "~" expanded
    QStringList m_names; // subdirectories of m_realDir
    bool m_showHidden = false;
    bool m_loaded     = false;
};
