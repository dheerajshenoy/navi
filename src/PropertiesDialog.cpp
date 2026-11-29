#include "PropertiesDialog.hpp"

#include "Util.hpp"

#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QMimeDatabase>

PropertiesDialog::PropertiesDialog(const QString &path, QWidget *parent)
    : m_path(path), QDialog(parent)
{
    setWindowTitle(tr("Properties"));
    setModal(true);
    setMinimumSize(400, 300);

    initUI();
    initConnections();
}

void
PropertiesDialog::initUI()
{
    m_formLayout = new QFormLayout(this);

    QFileInfo file(m_path);
    m_formLayout->addRow(tr("Name: "), new QLabel(file.fileName(), this));
    m_formLayout->addRow(tr("Path:"),
                         new QLabel(file.absoluteFilePath(), this));
    m_formLayout->addRow(tr("Size:"), new QLabel(QString::fromStdString(
                                          Util::formatSize(file.size()))));
    m_formLayout->addRow(
        tr("Modified:"),
        new QLabel(QString::fromStdString(Util::formatTime(
                       file.lastModified().toSecsSinceEpoch())),
                   this));
    m_formLayout->addRow(
        tr("Type:"),
        new QLabel(file.isDir() ? tr("Directory") : tr("File"), this));

    QString perm;
    if (file.isReadable())
        perm += tr("Read");
    if (file.isWritable())
    {
        if (!perm.isEmpty())
            perm += ", ";
        perm += tr("Write");
    }
    if (file.isExecutable())
    {
        if (!perm.isEmpty())
            perm += ", ";
        perm += tr("Execute");
    }

    m_formLayout->addRow(tr("Permissions:"), new QLabel(perm, this));

    m_formLayout->addRow(
        tr("Mime Type:"),
        new QLabel(file.isDir()
                       ? tr("Directory")
                       : QMimeDatabase().mimeTypeForFile(m_path).name(),
                   this));

    m_formLayout->addRow(
        tr("SymLink:"),
        new QLabel(file.isSymLink() ? tr("Yes") : tr("No"), this));

    m_formLayout->addRow(
        tr("Owner:"),
        new QLabel(file.owner() + " (" + QString::number(file.ownerId()) + ")",
                   this));
}

void
PropertiesDialog::initConnections()
{
}
