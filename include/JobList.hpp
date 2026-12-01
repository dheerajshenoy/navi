#pragma once

#include <QWidget>

class Job;
class JobModel;
class QListView;

// View of the job queue: one row per job with a progress bar and a Cancel
// button. Hidden while there are no jobs.
class JobList : public QWidget
{
    Q_OBJECT
public:
    explicit JobList(QWidget *parent = nullptr);

    // Takes ownership
    void enqueue(Job *job);
    void cancelRunning();

signals:
    void jobStarted(Job *job);
    void jobFinished(Job *job); // only for jobs that ran

private:
    void updateVisibility();

    JobModel *m_model = nullptr;
    QListView *m_view = nullptr;
};
