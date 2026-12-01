#include "JobList.hpp"

#include "Job.hpp"
#include "JobModel.hpp"

#include <QApplication>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOptionButton>
#include <QStyleOptionProgressBar>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>

namespace
{
constexpr int ROW_HEIGHT   = 28;
constexpr int MAX_ROWS     = 4;
constexpr int BAR_WIDTH    = 160;
constexpr int BUTTON_WIDTH = 70;
constexpr int PAD          = 4;

struct RowRects
{
    QRect text;
    QRect bar;
    QRect cancel;
};

RowRects
rowRects(const QRect &row)
{
    const QRect inner = row.adjusted(PAD, 2, -PAD, -2);
    RowRects r;
    r.cancel = QRect(inner.right() - BUTTON_WIDTH + 1, inner.top(),
                     BUTTON_WIDTH, inner.height());
    r.bar    = QRect(r.cancel.left() - PAD - BAR_WIDTH, inner.top(), BAR_WIDTH,
                     inner.height());
    r.text = QRect(inner.left(), inner.top(), r.bar.left() - PAD - inner.left(),
                   inner.height());
    return r;
}

class JobDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &,
                   const QModelIndex &) const override
    {
        return {0, ROW_HEIGHT};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        const Job *job = index.data(JobModel::JobRole).value<Job *>();
        if (!job)
            return;

        QStyle *style
            = option.widget ? option.widget->style() : QApplication::style();
        const RowRects r = rowRects(option.rect);

        painter->save();
        painter->setPen(option.palette.color(QPalette::Text));
        const QString text = job->title() + "  -  " + job->statusText();
        painter->drawText(r.text, Qt::AlignVCenter | Qt::AlignLeft,
                          option.fontMetrics.elidedText(text, Qt::ElideMiddle,
                                                        r.text.width()));
        painter->restore();

        QStyleOptionProgressBar bar;
        bar.rect          = r.bar;
        bar.palette       = option.palette;
        bar.state         = QStyle::State_Enabled;
        bar.minimum       = 0;
        bar.maximum       = 100;
        bar.progress      = job->percent();
        bar.textVisible   = true;
        bar.text          = QString::number(bar.progress) + "%";
        bar.textAlignment = Qt::AlignCenter;
        style->drawControl(QStyle::CE_ProgressBar, &bar, painter,
                           option.widget);

        const bool active = job->state() == Job::State::Queued
                            || job->state() == Job::State::Running;
        if (active)
        {
            QStyleOptionButton button;
            button.rect    = r.cancel;
            button.palette = option.palette;
            button.state   = QStyle::State_Enabled;
            button.text    = "Cancel";
            style->drawControl(QStyle::CE_PushButton, &button, painter,
                               option.widget);
        }
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option,
                     const QModelIndex &index) override
    {
        if (event->type() != QEvent::MouseButtonRelease)
            return false;
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (!rowRects(option.rect).cancel.contains(mouse->pos()))
            return false;

        if (auto *jobs = qobject_cast<JobModel *>(model))
            jobs->cancel(index);
        return true;
    }
};
} // namespace

JobList::JobList(QWidget *parent) : QWidget(parent)
{
    m_model = new JobModel(this);
    m_view  = new QListView(this);
    m_view->setModel(m_model);
    m_view->setItemDelegate(new JobDelegate(m_view));
    m_view->setSelectionMode(QAbstractItemView::NoSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setFocusPolicy(Qt::NoFocus);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);

    connect(m_model, &JobModel::jobStarted, this, &JobList::jobStarted);
    connect(m_model, &JobModel::jobFinished, this, &JobList::jobFinished);
    connect(m_model, &QAbstractItemModel::rowsInserted, this,
            &JobList::updateVisibility);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this,
            &JobList::updateVisibility);
    updateVisibility();
}

void
JobList::enqueue(Job *job)
{
    m_model->enqueue(job);
}

void
JobList::cancelRunning()
{
    m_model->cancelRunning();
}

void
JobList::updateVisibility()
{
    const int rows = m_model->rowCount();
    m_view->setFixedHeight(std::min(rows, MAX_ROWS) * ROW_HEIGHT + 2);
    setVisible(rows > 0);
}
