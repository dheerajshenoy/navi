#pragma once

#include <QWidget>

class JobList : public QWidget
{
    Q_OBJECT
public:
    JobList(QWidget *parent = nullptr);
    ~JobList();

    void addJob(const QString &jobName);
    void removeJob(const QString &jobName);
    void clearJobs();
    QStringList getJobs() const;
};
