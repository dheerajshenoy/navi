#pragma once

#include <QStandardItemModel>
#include <QtDBus/QtDBus>

class DeviceModel : public QStandardItemModel
{
    Q_OBJECT
public:
    enum Roles
    {
        MountPointRole = Qt::UserRole + 1,
        ObjectPathRole,
        DeviceRole
    };

    explicit DeviceModel(QObject *parent = nullptr);
    void refresh();

private slots:
    void onPropertiesChanged(const QString &iface, const QVariantMap &changed,
                             const QStringList &);

private:
    QTimer m_debounce;
};
