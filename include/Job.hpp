#pragma once

#include "Operation.hpp"

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <atomic>

class QWidget;

// One copy or move of several paths into a directory, run on a worker thread.
// Questions (name clash, error) are asked from the GUI thread while the worker
// waits. All members except the worker's own are used from the GUI thread.
class Job : public QObject
{
    Q_OBJECT
public:
    enum class State
    {
        Queued,
        Running,
        Done,
        Cancelled
    };

    Job(Operation op, QStringList paths, QString dstDir, QWidget *dialogParent,
        QObject *parent = nullptr);
    ~Job() override;

    void start();
    void cancel();

    State state() const
    {
        return m_state;
    }

    QString title() const;      // "Copy 5 files to /tmp"
    QString statusText() const; // "2/5: name (43%)", "Done", ...
    int percent() const;
    const QStringList &failures() const
    {
        return m_failures;
    }

signals:
    void changed();
    void finished();

private:
    void onFinished();

    Operation m_op;
    QStringList m_paths;
    QString m_dstDir;
    QPointer<QWidget> m_dialogParent;

    State m_state = State::Queued;
    std::atomic<bool> m_cancel{false};
    QFutureWatcher<QStringList> m_watcher;
    QStringList m_failures;

    int m_index   = 0;
    int m_count   = 0;
    int m_filePct = 0;
    QString m_name;
};
