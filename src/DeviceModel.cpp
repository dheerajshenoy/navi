#include "DeviceModel.hpp"

#include <QIcon>

using InterfaceMap   = QMap<QString, QVariantMap>;
using ManagedObjects = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ManagedObjects)

static QIcon
iconForDrive(const QVariantMap &drive)
{
    const QString bus    = drive["ConnectionBus"].toString();
    const bool optical   = !drive["MediaCompatibility"]
                                .toStringList()
                                .filter("optical")
                                .isEmpty();
    const bool removable = drive["Removable"].toBool();

    QString name;
    if (optical)
        name = "drive-optical";
    else if (bus == "sdio" || drive["Media"].toString().startsWith("flash_sd"))
        name = "media-flash-sd-mmc";
    else if (bus == "usb" && removable)
        name = "drive-removable-media-usb";
    else if (removable)
        name = "drive-removable-media";
    else
        name = "drive-harddisk";

    return QIcon::fromTheme(name, QIcon::fromTheme("drive-harddisk"));
}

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
        const bool isMounted = !mounts.isEmpty();

        const QVariantMap &blk = ifaces["org.freedesktop.UDisks2.Block"];
        if (blk["HintSystem"].toBool() || blk["HintIgnore"].toBool())
            continue; // external drives only

        const QString dev
            = QString::fromUtf8(blk["Device"].toByteArray().constData());
        const QString label = blk["IdLabel"].toString();
        const QString mp = isMounted
                               ? QString::fromUtf8(mounts.first().constData())
                               : QString();

        auto *item = new QStandardItem(label.isEmpty() ? dev : label);
        item->setEditable(false);
        item->setToolTip(isMounted ? dev + "  →  " + mp
                                   : dev + " (not mounted)");
        item->setData(mp, MountPointRole);
        item->setData(isMounted, MountedRole);
        item->setData(it.key().path(), ObjectPathRole);
        item->setData(dev, DeviceRole);
        const QString drivePath
            = qdbus_cast<QDBusObjectPath>(blk["Drive"]).path();
        const QVariantMap drive = objs.value(QDBusObjectPath(drivePath))
                                      .value("org.freedesktop.UDisks2.Drive");
        QIcon icon              = iconForDrive(drive);
        if (!isMounted)
        {
            item->setForeground(QBrush(QColor(128, 128, 128)));
            QIcon dimmed;
            dimmed.addPixmap(icon.pixmap(32, 32, QIcon::Disabled));
            icon = dimmed;
        }
        item->setIcon(icon);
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

void
DeviceModel::mount(const QModelIndex &idx)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.UDisks2", idx.data(ObjectPathRole).toString(),
        "org.freedesktop.UDisks2.Filesystem", "Mount");
    msg << QVariantMap(); // no options

    auto *w = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *w)
    {
        QDBusPendingReply<QString> r = *w;
        if (r.isError())
            emit mountFailed(r.error().message());
        else
            emit mountFinished(r.value());
        w->deleteLater();
    });
}
