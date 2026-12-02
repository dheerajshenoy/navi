#include "DeviceModel.hpp"

using InterfaceMap   = QMap<QString, QVariantMap>;
using ManagedObjects = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ManagedObjects)

DeviceModel::DeviceModel(QObject *parent) : QStandardItemModel(parent)
{
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ManagedObjects>();

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);

    connect(&m_debounce, &QTimer::timeout, this, &DeviceModel::refresh);

    auto bus = QDBusConnection::systemBus();

    // Plug / unplug
    bus.connect("org.freedesktop.UDisks2", "/org/freedesktop/UDisks2",
                "org.freedesktop.DBus.ObjectManager", "InterfacesAdded",
                &m_debounce, SLOT(start()));
    bus.connect("org.freedesktop.UDisks2", "/org/freedesktop/UDisks2",
                "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved",
                &m_debounce, SLOT(start()));

    // Mount / unmount (empty path = any object)
    bus.connect("org.freedesktop.UDisks2", QString(),
                "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));

    refresh();
}

void
DeviceModel::refresh()
{
    clear();

    QDBusInterface om("org.freedesktop.UDisks2", "/org/freedesktop/UDisks2",
                      "org.freedesktop.DBus.ObjectManager",
                      QDBusConnection::systemBus(), this);

    QDBusReply<ManagedObjects> reply = om.call("GetManagedObjects");
    if (!reply.isValid())
    {
        qWarning() << "Failed to get managed objects from UDisks2:"
                   << reply.error().message();
        return;
    }

    const ManagedObjects objs = reply.value();

    for (auto it = objs.cbegin(); it != objs.cend(); ++it)
    {
        const InterfaceMap &ifaces = it.value();
        if (!ifaces.contains("org.freedesktop.UDisks2.Filesystem"))
            continue;

        const QByteArrayList mounts = qdbus_cast<QByteArrayList>(
            ifaces["org.freedesktop.UDisks2.Filesystem"]["MountPoints"]);
        if (mounts.isEmpty())
            continue;

        const QVariantMap &blk = ifaces["org.freedesktop.UDisks2.Block"];
        if (blk["HintSystem"].toBool() || blk["HintIgnore"].toBool())
            continue; // external drives only

        const QString dev   = QString::fromUtf8(blk["Device"].toByteArray());
        const QString label = blk["IdLabel"].toString();
        const QString mp    = QString::fromUtf8(mounts.first());

        auto *item = new QStandardItem(label.isEmpty() ? dev : label);
        item->setEditable(false);
        item->setToolTip(dev + "  →  " + mp);
        item->setData(mp, MountPointRole);
        item->setData(it.key().path(), ObjectPathRole);
        item->setData(dev, DeviceRole);
        appendRow(item);
    }
}

void
DeviceModel::onPropertiesChanged(const QString &iface,
                                 const QVariantMap &changed,
                                 const QStringList &)
{
    if (iface == "org.freedesktop.UDisks2.Filesystem"
        && changed.contains("MountPoints"))
        m_debounce.start();
}
