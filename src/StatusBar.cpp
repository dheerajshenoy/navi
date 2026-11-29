#include "StatusBar.hpp"

#include "Entry.hpp"
#include "Util.hpp"

#include <QFontMetrics>
#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <dirent.h>

namespace
{

// QLabel that elides its text in the middle instead of forcing the window
// wider, so the extension of a long file name stays visible.
class ElidedLabel : public QLabel
{
public:
    using QLabel::QLabel;

    QSize minimumSizeHint() const override
    {
        return QSize(0, QLabel::minimumSizeHint().height());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QRect r = contentsRect();
        p.drawText(
            r, int(alignment()),
            fontMetrics().elidedText(text(), Qt::ElideMiddle, r.width()));
    }
};

const char *
typeName(uint8_t type)
{
    switch (type)
    {
        case DT_DIR:
            return "dir";
        case DT_REG:
            return "file";
        case DT_LNK:
            return "link";
        default:
            return "other";
    }
}

} // namespace

StatusBar::StatusBar(QWidget *parent) : QStatusBar(parent)
{
    initUI();
}

// A fixed-width column sized for its widest expected text, so the columns
// don't jiggle as the selection changes. A separator goes before it.
QLabel *
StatusBar::addColumn(const QString &widestText, Qt::Alignment align)
{
    auto *sep = new QFrame(this);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Plain);
    sep->setEnabled(false); // dimmed
    addPermanentWidget(sep);

    auto *label = new QLabel(this);
    label->setAlignment(align | Qt::AlignVCenter);
    label->setContentsMargins(6, 0, 6, 0);
    label->setFixedWidth(label->fontMetrics().horizontalAdvance(widestText) + 12
                         + 4);
    addPermanentWidget(label);
    return label;
}

void
StatusBar::initUI()
{
    setSizeGripEnabled(false);

    m_nameLabel = new ElidedLabel(this);
    m_nameLabel->setContentsMargins(6, 0, 6, 0);
    m_nameLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    addWidget(m_nameLabel, 1); // takes all remaining width

    m_markLabel        = addColumn("Marks: 999", Qt::AlignRight);
    m_searchMatchLabel = addColumn("[999/999]", Qt::AlignRight);
    m_sizeLabel        = addColumn("1023.9 MiB", Qt::AlignRight);
    m_mtimeLabel       = addColumn("May 28 00:00", Qt::AlignRight);
    m_typeLabel        = addColumn("other", Qt::AlignLeft);
}

void
StatusBar::setEntry(const Entry *entry)
{
    if (!entry)
    {
        m_nameLabel->clear();
        m_sizeLabel->clear();
        m_mtimeLabel->clear();
        m_typeLabel->clear();
        return;
    }

    // size / mtime are -1 until the metadata pass has run (or if stat failed);
    // the formatters give an empty string for that
    m_nameLabel->setText(entry->name);
    m_sizeLabel->setText(QString::fromStdString(
        entry->type == DT_DIR ? std::string() : Util::formatSize(entry->size)));
    m_mtimeLabel->setText(
        QString::fromStdString(Util::formatTime(entry->mtime)));
    m_typeLabel->setText(typeName(entry->type));
}

void
StatusBar::setMarkCount(int total)
{
    m_markLabel->setText(QString("Marks: %1").arg(total));
}

void
StatusBar::setSearchMatchCount(int current, int total)
{
    if (total == 0)
    {
        m_searchMatchLabel->clear();
        return;
    }

    m_searchMatchLabel->setText(QString("[%1/%2]").arg(current).arg(total));
}
