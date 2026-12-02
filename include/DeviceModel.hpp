#pragma once

#include <QStandardItemModel>
#include <QtDBus/QtDBus>

class DeviceModel : public QStandardItemModel
{
    Q_OBJECT
public:
    explicit DeviceModel(QObject *parent = nullptr);

    enum Roles
    {
        MountPointRole = Qt::UserRole + 1,
        ObjectPathRole,
        DeviceRole,
        MountedRole
    };

    void mount(const QModelIndex &idx);
    void refresh();

private slots:
    void onPropertiesChanged(const QString &iface, const QVariantMap &changed,
                             const QStringList &);

signals:
    void mountFinished(const QString &mountPoint);
    void mountFailed(const QString &message);

private:
    QTimer m_debounce;
};
