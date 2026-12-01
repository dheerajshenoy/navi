#include "JobModel.hpp"

#include "Job.hpp"

#include <QTimer>

JobModel::JobModel(QObject *parent) : QAbstractListModel(parent) {}

int
JobModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_jobs.size());
}

QVariant
JobModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_jobs.size())
        return {};

    Job *job = m_jobs.at(index.row());
    switch (role)
    {
        case Qt::DisplayRole:
            return job->title() + "  -  " + job->statusText();
        case JobRole:
            return QVariant::fromValue(job);
    }
    return {};
}

void
JobModel::enqueue(Job *job)
{
    job->setParent(this);
    connect(job, &Job::changed, this, [this, job]() { onJobChanged(job); });
    connect(job, &Job::finished, this, [this, job]() { onJobFinished(job); });

    const int row = int(m_jobs.size());
    beginInsertRows({}, row, row);
    m_jobs.append(job);
    endInsertRows();

    startNext();
}

void
JobModel::cancel(const QModelIndex &index)
{
    if (index.isValid() && index.row() < m_jobs.size())
        m_jobs.at(index.row())->cancel();
}

void
JobModel::cancelRunning()
{
    if (m_running)
        m_running->cancel();
}

void
JobModel::onJobChanged(Job *job)
{
    const int row = int(m_jobs.indexOf(job));
    if (row >= 0)
        emit dataChanged(index(row), index(row));
}

void
JobModel::onJobFinished(Job *job)
{
    const bool ran = job == m_running;
    if (ran)
        m_running = nullptr;

    QTimer::singleShot(3000, job, [this, job]() { removeJob(job); });

    if (ran)
        emit jobFinished(job);
    startNext();
}

void
JobModel::removeJob(Job *job)
{
    const int row = int(m_jobs.indexOf(job));
    if (row >= 0)
    {
        beginRemoveRows({}, row, row);
        m_jobs.removeAt(row);
        endRemoveRows();
    }
    job->deleteLater();
}

void
JobModel::startNext()
{
    if (m_running)
        return;
    for (Job *job : std::as_const(m_jobs))
    {
        if (job->state() != Job::State::Queued)
            continue;
        m_running = job;
        emit jobStarted(job);
        job->start();
        return;
    }
}
