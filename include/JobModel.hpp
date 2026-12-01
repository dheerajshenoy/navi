#pragma once

#include <QAbstractListModel>
#include <QList>

class Job;

// The queue of file jobs, one row per job. Jobs run one at a time, in the
// order they were added. A finished job stays in the model for a few seconds
// and is then removed.
class JobModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role
    {
        JobRole = Qt::UserRole + 1 // Job *
    };

    explicit JobModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;

    // Takes ownership
    void enqueue(Job *job);
    void cancel(const QModelIndex &index);
    void cancelRunning();

signals:
    void jobStarted(Job *job);
    void jobFinished(Job *job); // only for jobs that ran

private:
    void onJobChanged(Job *job);
    void onJobFinished(Job *job);
    void removeJob(Job *job);
    void startNext();

    QList<Job *> m_jobs;
    Job *m_running = nullptr;
};
