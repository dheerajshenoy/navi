#include "Job.hpp"

#include "FileOps.hpp"
#include "OpError.hpp"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QPushButton>
#include <QtConcurrent/QtConcurrent>
#include <cerrno>
#include <memory>
#include <unistd.h>

using namespace fileops;

namespace
{
enum class ErrorAction
{
    Ask,
    Retry,
    Skip,
    Cancel
};

// `applyAll` is set when the user wants the answer reused for the rest.
Conflict
askConflict(QWidget *parent, const QString &dst, bool canOverwrite,
            bool *applyAll)
{
    QMessageBox box(QMessageBox::Question, "File exists",
                    QStringLiteral("\"%1\" already exists in the destination.")
                        .arg(baseName(dst)),
                    QMessageBox::NoButton, parent);
    box.setInformativeText("What do you want to do?");
    QPushButton *overwrite
        = box.addButton("Overwrite", QMessageBox::DestructiveRole);
    overwrite->setEnabled(canOverwrite);
    QPushButton *skip   = box.addButton("Skip", QMessageBox::RejectRole);
    QPushButton *rename = box.addButton("Rename", QMessageBox::AcceptRole);
    QPushButton *cancel = box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(rename);
    box.setEscapeButton(cancel);
    QCheckBox all("Apply to all remaining files");
    box.setCheckBox(&all);

    box.exec();
    *applyAll = all.isChecked();

    const QAbstractButton *b = box.clickedButton();
    if (b == overwrite)
        return Conflict::Overwrite;
    if (b == skip)
        return Conflict::Skip;
    if (b == rename)
        return Conflict::Rename;
    return Conflict::Cancel;
}

ErrorAction
askError(QWidget *parent, const QString &src, const QString &msg,
         bool *applyAll)
{
    QMessageBox box(QMessageBox::Warning, "Operation failed",
                    QStringLiteral("\"%1\": %2").arg(baseName(src), msg),
                    QMessageBox::NoButton, parent);
    box.setInformativeText("What do you want to do?");
    QPushButton *retry  = box.addButton("Retry", QMessageBox::AcceptRole);
    QPushButton *skip   = box.addButton("Skip", QMessageBox::RejectRole);
    QPushButton *cancel = box.addButton("Cancel", QMessageBox::RejectRole);
    box.setDefaultButton(retry);
    box.setEscapeButton(cancel);
    QCheckBox all("Apply to all remaining files");
    box.setCheckBox(&all);

    box.exec();
    *applyAll = all.isChecked();

    const QAbstractButton *b = box.clickedButton();
    if (b == retry)
        return ErrorAction::Retry;
    if (b == skip)
        return ErrorAction::Skip;
    return ErrorAction::Cancel;
}

struct BatchHooks
{
    std::function<Conflict(const QString &dst, bool canOverwrite, bool *all)>
        askConflict;
    std::function<ErrorAction(const QString &src, const QString &msg,
                              bool *all)>
        askError;
    std::function<void(int index, int count, const QString &name)> onFile;
    std::function<void(off_t done, off_t total)> onProgress;
    const std::atomic<bool> *cancel = nullptr;
};

// Runs `op(src, dst, progress, err)` for each path into `dstDir`, asking the
// user how to proceed on name conflicts and other errors. Returns one message
// per file that failed (user-chosen conflict skips are not failures). Meant to
// run on a worker thread: the hooks do any cross-thread work.
template <class Op>
QStringList
runBatch(const QStringList &paths, const QString &dstDir,
         const BatchHooks &hooks, Op op)
{
    const QDir dir(dstDir);
    QStringList failures;
    Conflict conflictPolicy = Conflict::Ask;
    ErrorAction errorPolicy = ErrorAction::Ask;

    const Progress progress = [&hooks](off_t done, off_t total)
    {
        if (hooks.cancel->load())
            return false;
        hooks.onProgress(done, total);
        return true;
    };

    int index = 0;
    for (const QString &src : paths)
    {
        if (hooks.cancel->load())
            break;
        hooks.onFile(++index, int(paths.size()), baseName(src));
        QString dst = dir.filePath(baseName(src));

        for (;;)
        {
            OpError e;
            if (op(src, dst, progress, e))
                break;

            if (e.err == ECANCELED)
                return failures;

            if (e.err == EEXIST)
            {
                Conflict c = conflictPolicy;
                if (c == Conflict::Ask)
                {
                    bool all = false;
                    c = hooks.askConflict(dst, !isSameFile(src, dst), &all);
                    if (all && c != Conflict::Cancel)
                        conflictPolicy = c;
                }
                // Never delete the source by "overwriting" it with itself
                if (c == Conflict::Overwrite && isSameFile(src, dst))
                    c = Conflict::Rename;

                if (c == Conflict::Cancel)
                    return failures;
                if (c == Conflict::Skip)
                    break;
                if (c == Conflict::Rename)
                {
                    dst = uniqueName(dst);
                    continue;
                }
                if (::unlink(dst.toLocal8Bit().constData()) < 0)
                {
                    failures << QStringLiteral("%1: %2").arg(
                        baseName(src), errnoString(errno));
                    break;
                }
                continue;
            }

            ErrorAction a = errorPolicy;
            if (a == ErrorAction::Ask)
            {
                bool all = false;
                a        = hooks.askError(src, e.msg, &all);
                if (all && a != ErrorAction::Cancel)
                    errorPolicy = a;
            }
            if (a == ErrorAction::Retry)
                continue;
            if (a == ErrorAction::Cancel)
                return failures;
            failures << QStringLiteral("%1: %2").arg(baseName(src), e.msg);
            break;
        }
    }
    return failures;
}

} // namespace

Job::Job(Operation op, QStringList paths, QString dstDir, QWidget *dialogParent,
         QObject *parent)
    : QObject(parent), m_op(op), m_paths(std::move(paths)),
      m_dstDir(std::move(dstDir)), m_dialogParent(dialogParent)
{
    m_count = int(m_paths.size());
    connect(&m_watcher, &QFutureWatcher<QStringList>::finished, this,
            &Job::onFinished);
}

Job::~Job()
{
    if (m_state != State::Running)
        return;
    m_watcher.disconnect();
    m_cancel = true;
    // The worker may be waiting on a prompt that only the event loop answers
    while (m_watcher.isRunning())
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
}

QString
Job::title() const
{
    const QString what = m_paths.size() == 1
                             ? baseName(m_paths.first())
                             : QStringLiteral("%1 files").arg(m_paths.size());
    return QStringLiteral("%1 %2 to %3")
        .arg(m_op == Operation::Move ? "Move" : "Copy", what, m_dstDir);
}

int
Job::percent() const
{
    if (m_state == State::Done)
        return 100;
    if (m_count == 0 || m_index == 0)
        return 0;
    return ((m_index - 1) * 100 + m_filePct) / m_count;
}

QString
Job::statusText() const
{
    switch (m_state)
    {
        case State::Queued:
            return "Queued";
        case State::Running:
            if (m_cancel)
                return "Cancelling...";
            return QStringLiteral("%1/%2: %3 (%4%)")
                .arg(m_index)
                .arg(m_count)
                .arg(m_name)
                .arg(m_filePct);
        case State::Done:
            return m_failures.isEmpty() ? QStringLiteral("Done")
                                        : QStringLiteral("Done, %1 failed")
                                              .arg(m_failures.size());
        case State::Cancelled:
            return "Cancelled";
    }
    return {};
}

void
Job::cancel()
{
    if (m_state == State::Queued)
    {
        m_cancel = true;
        m_state  = State::Cancelled;
        emit changed();
        emit finished();
    }
    else if (m_state == State::Running && !m_cancel)
    {
        m_cancel = true;
        emit changed();
    }
}

void
Job::start()
{
    if (m_state != State::Queued)
        return;
    m_state = State::Running;
    emit changed();

    const auto post = [this](std::function<void()> fn)
    {
        QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection);
    };

    // Asks from the GUI thread, blocking the worker until answered
    const auto askGui = [this](auto &&ask, auto fallback)
    {
        auto answer = fallback;
        QMetaObject::invokeMethod(this, [&]()
        {
            if (!m_cancel)
                answer = ask(m_dialogParent.data());
        }, Qt::BlockingQueuedConnection);
        return answer;
    };

    BatchHooks hooks;
    hooks.cancel = &m_cancel;
    hooks.askConflict
        = [askGui](const QString &dst, bool canOverwrite, bool *all)
    {
        return askGui([&](QWidget *w)
        { return askConflict(w, dst, canOverwrite, all); }, Conflict::Cancel);
    };
    hooks.askError = [askGui](const QString &src, const QString &msg, bool *all)
    {
        return askGui([&](QWidget *w) { return askError(w, src, msg, all); },
                      ErrorAction::Cancel);
    };
    hooks.onFile = [this, post](int i, int n, const QString &name)
    {
        post([this, i, n, name]()
        {
            m_index   = i;
            m_count   = n;
            m_name    = name;
            m_filePct = 0;
            emit changed();
        });
    };
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    hooks.onProgress = [this, post, timer](off_t done, off_t total)
    {
        if (timer->elapsed() < 100)
            return;
        timer->restart();
        const int pct = total > 0 ? int(done * 100 / total) : 0;
        post([this, pct]()
        {
            m_filePct = pct;
            emit changed();
        });
    };

    m_watcher.setFuture(
        QtConcurrent::run([op = m_op, paths = m_paths, dst = m_dstDir, hooks]()
    {
        if (op == Operation::Move)
            return runBatch(paths, dst, hooks,
                            [](const QString &s, const QString &d,
                               const Progress &p, OpError &e)
            { return moveOneFile(s, d, p, e); });
        return runBatch(paths, dst, hooks,
                        [](const QString &s, const QString &d,
                           const Progress &p, OpError &e)
        { return copyOneFile(s, d, p, e); });
    }));
}

void
Job::onFinished()
{
    m_failures = m_watcher.result();
    m_state    = m_cancel ? State::Cancelled : State::Done;
    emit changed();
    emit finished();
}
