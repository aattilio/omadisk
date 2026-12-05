#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>
#include <QStringList>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QMetaType>
#include <QVariantList>
#include <algorithm>
#include <cmath>
#include <optional>
#include <sys/sysmacros.h>
#include <sys/stat.h>

namespace {
constexpr auto service = "org.freedesktop.UDisks2";
constexpr auto rootPath = "/org/freedesktop/UDisks2";
constexpr auto objectManager = "org.freedesktop.DBus.ObjectManager";
constexpr auto blockInterface = "org.freedesktop.UDisks2.Block";
constexpr auto driveInterface = "org.freedesktop.UDisks2.Drive";
constexpr auto ataInterface = "org.freedesktop.UDisks2.Drive.Ata";
constexpr auto nvmeInterface = "org.freedesktop.UDisks2.NVMe.Controller";
constexpr auto partitionInterface = "org.freedesktop.UDisks2.Partition";
constexpr auto tableInterface = "org.freedesktop.UDisks2.PartitionTable";
constexpr auto filesystemInterface = "org.freedesktop.UDisks2.Filesystem";
constexpr quint64 alignment = 1024 * 1024;

QVariant property(const QVariantMap &properties, const QString &name) {
    const auto value = properties.value(name);
    if (value.metaType().id() == QMetaType::fromType<QDBusVariant>().id())
        return value.value<QDBusVariant>().variant();
    return value;
}

QVariantMap unwrappedMap(const QVariantMap &properties) {
    QVariantMap result;
    for (auto it = properties.cbegin(); it != properties.cend(); ++it)
        result.insert(it.key(), property(properties, it.key()));
    return result;
}

QString pathString(const QVariant &value) {
    if (value.metaType().id() == QMetaType::fromType<QDBusObjectPath>().id())
        return value.value<QDBusObjectPath>().path();
    return value.toString();
}

QString bytesString(const QByteArray &bytes) {
    return QString::fromLocal8Bit(bytes.constData(), int(bytes.indexOf('\0') < 0 ? bytes.size() : bytes.indexOf('\0')));
}
std::optional<QSet<QString>> rootDeviceTopology() {
    QFile mountInfo(QStringLiteral("/proc/self/mountinfo"));
    if (!mountInfo.open(QIODevice::ReadOnly | QIODevice::Text))
        return std::nullopt;

    QString rootDevice;
    while (true) {
        const auto line = mountInfo.readLine();
        if (line.isEmpty()) break;
        const auto fields = QString::fromUtf8(line).simplified().split(QLatin1Char(' '));
        if (fields.size() > 4 && fields.at(4) == QStringLiteral("/")) {
            rootDevice = fields.at(2);
            break;
        }
    }
    if (rootDevice.isEmpty())
        return std::nullopt;

    QSet<QString> devices;
    QStringList pending{rootDevice};
    while (!pending.isEmpty()) {
        const QString device = pending.takeLast();
        if (devices.contains(device))
            continue;
        const auto parts = device.split(QLatin1Char(':'));
        if (parts.size() != 2)
            return std::nullopt;
        bool majorOk = false;
        bool minorOk = false;
        const auto majorNumber = parts.at(0).toUInt(&majorOk);
        const auto minorNumber = parts.at(1).toUInt(&minorOk);
        Q_UNUSED(majorNumber);
        Q_UNUSED(minorNumber);
        if (!majorOk || !minorOk)
            return std::nullopt;

        QString sysBlock = QStringLiteral("/sys/dev/block/") + device;
        if (!QFileInfo(sysBlock).exists()) {
            const QByteArray rootSource = QStorageInfo(QStringLiteral("/")).device();
            struct stat sourceInfo {};
            if (rootSource.isEmpty() || ::stat(rootSource.constData(), &sourceInfo) < 0 ||
                !S_ISBLK(sourceInfo.st_mode))
                return std::nullopt;
            const QString sourceDevice = QStringLiteral("%1:%2")
                .arg(static_cast<qulonglong>(major(sourceInfo.st_rdev)))
                .arg(static_cast<qulonglong>(minor(sourceInfo.st_rdev)));
            sysBlock = QStringLiteral("/sys/dev/block/") + sourceDevice;
            if (!QFileInfo(sysBlock).exists())
                return std::nullopt;
            devices.insert(sourceDevice);
        }
        if (!QFileInfo(sysBlock).exists())
            return std::nullopt;
        devices.insert(device);

        const QString slavesPath = sysBlock + QStringLiteral("/slaves");
        if (!QFileInfo(slavesPath).exists())
            continue;
        QDir slaves(slavesPath);
        if (!slaves.isReadable())
            return std::nullopt;
        for (const auto &name : slaves.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QFile slaveDevice(QStringLiteral("/sys/class/block/") + name + QStringLiteral("/dev"));
            if (!slaveDevice.open(QIODevice::ReadOnly | QIODevice::Text))
                return std::nullopt;
            const QString slave = QString::fromUtf8(slaveDevice.readLine()).trimmed();
            const auto slaveParts = slave.split(QLatin1Char(':'));
            if (slaveParts.size() != 2)
                return std::nullopt;
            bool slaveMajorOk = false;
            bool slaveMinorOk = false;
            const auto slaveMajorNumber = slaveParts.at(0).toUInt(&slaveMajorOk);
            const auto slaveMinorNumber = slaveParts.at(1).toUInt(&slaveMinorOk);
            Q_UNUSED(slaveMajorNumber);
            Q_UNUSED(slaveMinorNumber);
            if (!slaveMajorOk || !slaveMinorOk)
                return std::nullopt;
            pending.append(slave);
        }
    }
    return devices;
}

QString deviceNumberKey(const QVariant &value) {
    bool ok = false;
    const auto number = value.toULongLong(&ok);
    if (!ok || number == 0)
        return {};
    const auto device = static_cast<dev_t>(number);
    return QStringLiteral("%1:%2")
        .arg(static_cast<qulonglong>(major(device)))
        .arg(static_cast<qulonglong>(minor(device)));
}

} // namespace

Backend::Backend(QObject *parent) : QObject(parent) {
    qDBusRegisterMetaType<UDisksInterfaces>();
    qDBusRegisterMetaType<UDisksObjects>();

    if (qEnvironmentVariableIsSet("OMADISK_DEMO")) {
        QVariantMap dataPartition{{"objectPath", "/org/omarchy/demo/partition1"},
                                  {"device", "/dev/sdb1"}, {"label", "Archive"},
                                  {"filesystem", "ext4"}, {"uuid", "8e1c-demo-4b2a"},
                                  {"size", qulonglong(536870912000)}, {"sizeText", "500 GiB"},
                                  {"offset", qulonglong(1048576)}, {"mountPoints", QStringList{}},
                                  {"mountable", true}, {"system", false}};
        QVariantMap backupPartition{{"objectPath", "/org/omarchy/demo/partition2"},
                                    {"device", "/dev/sdb2"}, {"label", "Backup"},
                                    {"filesystem", "btrfs"}, {"uuid", "2f5c-demo-7d91"},
                                    {"size", qulonglong(536870912000)}, {"sizeText", "500 GiB"},
                                    {"offset", qulonglong(536872960000)}, {"mountPoints", QStringList{}},
                                    {"mountable", true}, {"system", false}};
        QVariantMap demoDrive{{"objectPath", "/org/omarchy/demo/drive"}, {"blockPath", "/org/omarchy/demo/block"},
                              {"model", "Omarchy Demo Drive"}, {"vendor", "Omarchy"}, {"serial", "DEMO-0001"},
                              {"device", "/dev/sdb"}, {"size", qulonglong(1073741824000)},
                              {"sizeText", "1000 GiB"}, {"connectionBus", "USB"}, {"removable", true},
                              {"mediaAvailable", true}, {"smartSupported", true}, {"smartUpdated", qulonglong(1)},
                              {"smartFailing", false}, {"smartTemperature", 305.15}, {"smartPowerOnHours", qulonglong(121)},
                              {"smartBadSectors", qlonglong(0)}, {"smartSelftestStatus", "success"},
                              {"smartSelftestRemaining", 0}, {"smartInterface", QString::fromLatin1(ataInterface)},
                              {"partitionTable", true}, {"canPartition", true}, {"system", false},
                              {"partitions", QVariantList{dataPartition, backupPartition}}};
        m_demoMode = true;
        m_drives = {demoDrive};
        m_selectedPath = demoDrive.value("objectPath").toString();
        m_status = tr("Demo data");
        return;
    }

    auto bus = QDBusConnection::systemBus();
    bus.connect(service, rootPath, objectManager, "InterfacesAdded", this,
                SLOT(onInterfacesAdded(QDBusObjectPath,UDisksInterfaces)));
    bus.connect(service, rootPath, objectManager, "InterfacesRemoved", this,
                SLOT(onInterfacesRemoved(QDBusObjectPath,QStringList)));
    bus.connect(service, QString(), "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));
    refresh();
}

void Backend::setSelectedPath(const QString &path) {
    if (m_selectedPath == path)
        return;
    m_selectedPath = path;
    emit selectedPathChanged();
    emit selectedDriveChanged();
}

QVariantMap Backend::selectedDrive() const {
    for (const auto &item : m_drives) {
        const auto drive = item.toMap();
        if (drive.value("objectPath").toString() == m_selectedPath)
            return drive;
    }
    return {};
}

QVariantList Backend::partitions() const {
    return selectedDrive().value("partitions").toList();
}

void Backend::refresh() {
    if (m_demoMode)
        return;
    m_systemProtectionAvailable = false;
    emit drivesChanged();
    const quint64 generation = ++m_refreshGeneration;
    auto *interface = new QDBusInterface(service, rootPath, objectManager, QDBusConnection::systemBus(), this);
    auto *watcher = new QDBusPendingCallWatcher(interface->asyncCall("GetManagedObjects"), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, interface, &QObject::deleteLater);
    watcher->setProperty("refreshGeneration", QVariant::fromValue<qulonglong>(generation));
    connect(watcher, &QDBusPendingCallWatcher::finished, this, &Backend::finishRefresh);
    setStatus(tr("Reading connected drives…"));
}

void Backend::finishRefresh(QDBusPendingCallWatcher *watcher) {
    const quint64 generation = watcher->property("refreshGeneration").toULongLong();
    QDBusPendingReply<UDisksObjects> reply = *watcher;
    watcher->deleteLater();
    if (generation != m_refreshGeneration)
        return;
    if (reply.isError()) {
        setStatus(tr("Could not read drives: %1").arg(reply.error().message()));
        return;
    }
    updateFromObjects(reply.value());
    setStatus(m_drives.isEmpty() ? tr("No drives found") :
              m_systemProtectionAvailable ? tr("Drives up to date") :
                                             tr("Cannot verify the system drive; disk changes are disabled"));
}

void Backend::updateFromObjects(const UDisksObjects &objects) {
    QMap<QString, QVariantMap> driveDetails;
    const auto systemDevices = rootDeviceTopology();
    bool mappedSystemRoot = false;
    QSet<QString> rootBtrfsIds;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const auto drive = it.value().value(QString::fromLatin1(driveInterface));
        if (drive.isEmpty())
            continue;
        const auto ata = unwrappedMap(it.value().value(QString::fromLatin1(ataInterface)));
        const auto nvme = unwrappedMap(it.value().value(QString::fromLatin1(nvmeInterface)));
        const auto details = unwrappedMap(drive);
        const bool nvmeDrive = !nvme.isEmpty();
        const auto failingWarnings = nvme.value("SmartCriticalWarning").toStringList();
        const auto path = it.key().path();
        driveDetails.insert(path, details);
        driveDetails[path].insert("objectPath", path);
        driveDetails[path].insert("model", details.value("Model"));
        driveDetails[path].insert("vendor", details.value("Vendor"));
        driveDetails[path].insert("serial", details.value("Serial"));
        driveDetails[path].insert("size", details.value("Size"));
        driveDetails[path].insert("sizeText", humanSize(details.value("Size").toULongLong()));
        driveDetails[path].insert("connectionBus", details.value("ConnectionBus"));
        driveDetails[path].insert("removable", details.value("Removable").toBool());
        driveDetails[path].insert("mediaAvailable", details.value("MediaAvailable").toBool());
        driveDetails[path].insert("smartSupported", ata.value("SmartSupported").toBool() || nvmeDrive);
        driveDetails[path].insert("smartInterface", nvmeDrive ? QString::fromLatin1(nvmeInterface)
                                                               : QString::fromLatin1(ataInterface));
        driveDetails[path].insert("smartEnabled", ata.value("SmartEnabled").toBool());
        driveDetails[path].insert("smartUpdated", (nvmeDrive ? nvme : ata).value("SmartUpdated").toULongLong());
        driveDetails[path].insert("smartFailing", nvmeDrive ? !failingWarnings.isEmpty()
                                                              : ata.value("SmartFailing").toBool());
        driveDetails[path].insert("smartTemperature", (nvmeDrive ? nvme : ata).value("SmartTemperature").toDouble());
        driveDetails[path].insert("smartPowerOnHours", nvmeDrive
            ? nvme.value("SmartPowerOnHours").toULongLong()
            : ata.value("SmartPowerOnSeconds").toULongLong() / 3600);
        driveDetails[path].insert("smartBadSectors", nvmeDrive ? qlonglong(-1)
                                                               : ata.value("SmartNumBadSectors").toLongLong());
        driveDetails[path].insert("smartSelftestStatus", (nvmeDrive ? nvme : ata).value("SmartSelftestStatus").toString());
        driveDetails[path].insert("smartSelftestRemaining", (nvmeDrive ? nvme : ata).value("SmartSelftestPercentRemaining").toInt());
        driveDetails[path].insert("partitionTable", false);
        driveDetails[path].insert("canPartition", false);
        driveDetails[path].insert("system", details.value("HintSystem").toBool());
        driveDetails[path].insert("partitions", QVariantList{});
    }

    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const auto block = unwrappedMap(it.value().value(QString::fromLatin1(blockInterface)));
        if (block.isEmpty())
            continue;
        const QString blockDeviceNumber = deviceNumberKey(block.value("DeviceNumber"));
        const bool isSystemBackingDevice = systemDevices && systemDevices->contains(blockDeviceNumber);
        if (isSystemBackingDevice && block.value("IdType").toString() == QStringLiteral("btrfs")
            && !block.value("IdUUID").toString().isEmpty())
            rootBtrfsIds.insert(block.value("IdUUID").toString());
        const auto drivePath = pathString(block.value("Drive"));
        if (!driveDetails.contains(drivePath))
            continue;
        auto &drive = driveDetails[drivePath];
        if (isSystemBackingDevice) {
            drive.insert("system", true);
            mappedSystemRoot = true;
        }
        if (it.value().contains(QString::fromLatin1(tableInterface)))
            drive.insert("partitionTable", true);
        if (!it.value().contains(QString::fromLatin1(partitionInterface))) {
            drive.insert("blockPath", it.key().path());
            drive.insert("canPartition", true);
            drive.insert("device", deviceName(block.value("Device")));
            if (block.value("Size").toULongLong() > drive.value("size").toULongLong()) {
                drive.insert("size", block.value("Size"));
                drive.insert("sizeText", humanSize(block.value("Size").toULongLong()));
            }
        }
        if (!block.value("HintSystem").toBool())
            continue;
        drive.insert("system", true);
    }

    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const auto block = unwrappedMap(it.value().value(QString::fromLatin1(blockInterface)));
        if (block.isEmpty() || block.value("IdType").toString() != QStringLiteral("btrfs")
            || !rootBtrfsIds.contains(block.value("IdUUID").toString()))
            continue;
        const auto drivePath = pathString(block.value("Drive"));
        if (!driveDetails.contains(drivePath))
            continue;
        driveDetails[drivePath].insert("system", true);
        mappedSystemRoot = true;
    }
    m_systemProtectionAvailable = systemDevices.has_value() && mappedSystemRoot;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const auto interfaces = it.value();
        const auto part = unwrappedMap(interfaces.value(QString::fromLatin1(partitionInterface)));
        const auto block = unwrappedMap(interfaces.value(QString::fromLatin1(blockInterface)));
        if (part.isEmpty() || block.isEmpty())
            continue;
        const auto drivePath = pathString(block.value("Drive"));
        if (!driveDetails.contains(drivePath))
            continue;
        auto &drive = driveDetails[drivePath];

        const auto fs = unwrappedMap(interfaces.value(QString::fromLatin1(filesystemInterface)));
        const auto size = block.value("Size").toULongLong();
        QVariantMap partition;
        partition.insert("objectPath", it.key().path());
        partition.insert("device", deviceName(block.value("Device")));
        partition.insert("label", block.value("IdLabel").toString());
        partition.insert("filesystem", block.value("IdType").toString());
        partition.insert("uuid", block.value("IdUUID").toString());
        partition.insert("size", size);
        partition.insert("sizeText", humanSize(size));
        partition.insert("offset", part.value("Offset").toULongLong());
        partition.insert("mountPoints", mountPoints(fs.value("MountPoints")));
        partition.insert("mountable", !fs.isEmpty());
        partition.insert("system", block.value("HintSystem").toBool());
        auto list = drive.value("partitions").toList();
        list.append(partition);
        drive.insert("partitions", list);
        if (partition.value("system").toBool())
            drive.insert("system", true);
        if (partition.value("mountPoints").toStringList().contains(QStringLiteral("/")))
            drive.insert("system", true);
    }

    QVariantList list;
    for (auto it = driveDetails.begin(); it != driveDetails.end(); ++it) {
        auto drive = it.value();
        auto partitions = drive.value("partitions").toList();
        std::sort(partitions.begin(), partitions.end(), [](const QVariant &left, const QVariant &right) {
            return left.toMap().value("offset").toULongLong() < right.toMap().value("offset").toULongLong();
        });
        drive.insert("partitions", partitions);
        list.append(drive);
    }

    const QString previous = m_selectedPath;
    m_drives = list;
    if (previous.isEmpty() || std::none_of(m_drives.cbegin(), m_drives.cend(), [previous](const QVariant &item) {
            return item.toMap().value("objectPath").toString() == previous;
        })) {
        m_selectedPath = m_drives.isEmpty() ? QString{} : m_drives.first().toMap().value("objectPath").toString();
        emit selectedPathChanged();
    }
    emit drivesChanged();
    emit selectedDriveChanged();
}

void Backend::refreshSmart() {
    const auto drive = selectedDrive();
    if (drive.isEmpty() || !drive.value("smartSupported").toBool()) {
        setStatus(tr("SMART is not available for this drive"));
        return;
    }
    call(drive.value("objectPath").toString(), drive.value("smartInterface").toString(), "SmartUpdate",
         {QVariantMap{}}, tr("SMART data updated"));
}

void Backend::startSmartTest(const QString &type) {
    const auto drive = selectedDrive();
    QStringList types{QStringLiteral("short"), QStringLiteral("extended")};
    if (drive.value("smartInterface").toString() == QString::fromLatin1(ataInterface))
        types.append(QStringLiteral("conveyance"));
    if (drive.isEmpty() || !drive.value("smartSupported").toBool() || !types.contains(type)) {
        setStatus(tr("This SMART test is not available"));
        return;
    }
    call(drive.value("objectPath").toString(), drive.value("smartInterface").toString(), "SmartSelftestStart",
         {type, QVariantMap{}}, tr("SMART self-test started"));
}

void Backend::createPartitionTable() {
    if (!m_systemProtectionAvailable) {
        setStatus(tr("Cannot verify the system drive; disk changes are disabled"));
        return;
    }
    const auto drive = selectedDrive();
    if (drive.isEmpty() || drive.value("system").toBool() || !drive.value("canPartition").toBool()) {
        setStatus(tr("System drives are protected"));
        return;
    }
    call(drive.value("blockPath").toString(), QString::fromLatin1(blockInterface), "Format",
         {QStringLiteral("gpt"), QVariantMap{{QStringLiteral("tear-down"), true}}},
         tr("GPT partition table created"));
}

void Backend::createPartition(const QString &filesystem, const QString &label) {
    if (!m_systemProtectionAvailable) {
        setStatus(tr("Cannot verify the system drive; disk changes are disabled"));
        return;
    }
    const auto drive = selectedDrive();
    if (drive.isEmpty() || drive.value("system").toBool() || !drive.value("canPartition").toBool()
        || !drive.value("partitionTable").toBool()) {
        setStatus(tr("Choose a non-system drive with a partition table"));
        return;
    }
    static const QStringList filesystems{QStringLiteral("ext4"), QStringLiteral("btrfs"),
                                         QStringLiteral("xfs"), QStringLiteral("vfat")};
    if (!filesystems.contains(filesystem)) {
        setStatus(tr("Choose a supported filesystem"));
        return;
    }

    const quint64 diskSize = drive.value("size").toULongLong();
    QVector<QPair<quint64, quint64>> occupied;
    for (const auto &item : drive.value("partitions").toList()) {
        const auto partition = item.toMap();
        occupied.append({partition.value("offset").toULongLong(), partition.value("size").toULongLong()});
    }
    std::sort(occupied.begin(), occupied.end(), [](const auto &left, const auto &right) {
        return left.first < right.first;
    });

    quint64 bestStart = 0;
    quint64 bestSize = 0;
    quint64 cursor = alignment;
    for (const auto &range : occupied) {
        const quint64 start = ((cursor + alignment - 1) / alignment) * alignment;
        if (range.first > start && range.first - start > bestSize) {
            bestStart = start;
            bestSize = range.first - start;
        }
        cursor = std::max(cursor, range.first + range.second);
    }
    const quint64 end = diskSize > alignment ? diskSize - alignment : 0;
    const quint64 lastStart = ((cursor + alignment - 1) / alignment) * alignment;
    if (end > lastStart && end - lastStart > bestSize) {
        bestStart = lastStart;
        bestSize = end - lastStart;
    }
    bestSize = (bestSize / alignment) * alignment;
    if (bestSize < alignment * 2) {
        setStatus(tr("There is not enough free space for a partition"));
        return;
    }

    QVariantMap options;
    if (!label.trimmed().isEmpty())
        options.insert(QStringLiteral("label"), label.trimmed());
    call(drive.value("blockPath").toString(), QString::fromLatin1(tableInterface), "CreatePartitionAndFormat",
         {QVariant::fromValue<qulonglong>(bestStart), QVariant::fromValue<qulonglong>(bestSize),
          QString{}, QString{}, QVariantMap{}, filesystem, options},
         tr("Partition created and formatted"));
}

void Backend::formatPartition(const QString &path, const QString &filesystem, const QString &label) {
    if (!m_systemProtectionAvailable) {
        setStatus(tr("Cannot verify the system drive; disk changes are disabled"));
        return;
    }
    const auto drive = selectedDrive();
    if (drive.isEmpty() || drive.value("system").toBool()) {
        setStatus(tr("System drives are protected"));
        return;
    }
    const auto partitionList = partitions();
    const auto selected = std::find_if(partitionList.cbegin(), partitionList.cend(), [path](const QVariant &item) {
        return item.toMap().value("objectPath").toString() == path;
    });
    if (selected == partitionList.cend() || !selected->toMap().value("mountPoints").toStringList().isEmpty()) {
        setStatus(tr("Unmount the partition before formatting"));
        return;
    }
    static const QStringList filesystems{QStringLiteral("ext4"), QStringLiteral("btrfs"),
                                         QStringLiteral("xfs"), QStringLiteral("vfat"), QStringLiteral("ntfs")};
    if (!filesystems.contains(filesystem)) {
        setStatus(tr("Choose a supported filesystem"));
        return;
    }
    QVariantMap options{{QStringLiteral("tear-down"), true}};
    if (!label.trimmed().isEmpty())
        options.insert(QStringLiteral("label"), label.trimmed());
    call(path, QString::fromLatin1(blockInterface), "Format", {filesystem, options}, tr("Partition formatted"));
}

void Backend::mountPartition(const QString &path) {
    if (!ownsSelectedPartition(path)) {
        setStatus(tr("Choose a partition on the selected drive"));
        return;
    }
    const auto list = partitions();
    const auto partition = std::find_if(list.cbegin(), list.cend(), [path](const QVariant &item) {
        return item.toMap().value("objectPath").toString() == path;
    });
    if (partition == list.cend() || !partition->toMap().value("mountable").toBool()) {
        setStatus(tr("This partition does not contain a mountable filesystem"));
        return;
    }
    call(path, QString::fromLatin1(filesystemInterface), "Mount", {QVariantMap{}}, tr("Partition mounted"));
}

void Backend::unmountPartition(const QString &path) {
    if (!ownsSelectedPartition(path)) {
        setStatus(tr("Choose a partition on the selected drive"));
        return;
    }
    call(path, QString::fromLatin1(filesystemInterface), "Unmount", {QVariantMap{}}, tr("Partition unmounted"));
}

bool Backend::ownsSelectedPartition(const QString &path) const {
    const auto list = partitions();
    return std::any_of(list.cbegin(), list.cend(), [path](const QVariant &item) {
        return item.toMap().value("objectPath").toString() == path;
    });
}

void Backend::call(const QString &path, const QString &interface, const QString &method,
                   const QVariantList &arguments, const QString &successMessage) {
    if (m_demoMode) {
        setStatus(tr("Demo mode is read-only"));
        return;
    }
    if (m_busy)
        return;
    auto *proxy = new QDBusInterface(service, path, interface, QDBusConnection::systemBus(), this);
    if (!proxy->isValid()) {
        setStatus(tr("UDisks is not available"));
        proxy->deleteLater();
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(proxy->asyncCallWithArgumentList(method, arguments), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, proxy, &QObject::deleteLater);
    watcher->setProperty("successMessage", successMessage);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, &Backend::finishOperation);
    setBusy(true);
    setStatus(tr("Waiting for authorization or device operation…"));
}

void Backend::finishOperation(QDBusPendingCallWatcher *watcher) {
    QDBusPendingReply<> reply = *watcher;
    const QString successMessage = watcher->property("successMessage").toString();
    watcher->deleteLater();
    setBusy(false);
    if (reply.isError()) {
        setStatus(tr("Operation failed: %1").arg(reply.error().message()));
        return;
    }
    setStatus(successMessage);
    refresh();
}

void Backend::onInterfacesAdded(const QDBusObjectPath &, const UDisksInterfaces &) {
    refresh();
}

void Backend::onInterfacesRemoved(const QDBusObjectPath &, const QStringList &) {
    refresh();
}

void Backend::onPropertiesChanged(const QString &, const QVariantMap &, const QStringList &) {
    refresh();
}

QString Backend::deviceName(const QVariant &value) {
    if (value.metaType().id() == QMetaType::fromType<QByteArray>().id())
        return bytesString(value.toByteArray());
    return value.toString();
}

QStringList Backend::mountPoints(const QVariant &value) {
    QStringList result;
    if (value.metaType().id() == QMetaType::fromType<QDBusArgument>().id()) {
        const auto paths = qdbus_cast<QList<QByteArray>>(value.value<QDBusArgument>());
        for (const auto &item : paths)
            result.append(bytesString(item));
        return result;
    }
    const auto list = value.toList();
    for (const auto &item : list) {
        if (item.metaType().id() == QMetaType::fromType<QByteArray>().id())
            result.append(bytesString(item.toByteArray()));
        else if (!item.toString().isEmpty())
            result.append(item.toString());
    }
    if (result.isEmpty() && value.canConvert<QList<QByteArray>>()) {
        const auto paths = value.value<QList<QByteArray>>();
        for (const auto &item : paths)
            result.append(bytesString(item));
    }
    return result;
}

QString Backend::humanSize(quint64 bytes) {
    static const QStringList units{QStringLiteral("B"), QStringLiteral("KiB"), QStringLiteral("MiB"),
                                   QStringLiteral("GiB"), QStringLiteral("TiB"), QStringLiteral("PiB")};
    double size = double(bytes);
    int unit = 0;
    while (size >= 1024.0 && unit < units.size() - 1) {
        size /= 1024.0;
        ++unit;
    }
    return QStringLiteral("%1 %2").arg(size, 0, 'f', unit == 0 ? 0 : 1).arg(units.at(unit));
}

void Backend::setStatus(const QString &message) {
    if (m_status == message)
        return;
    m_status = message;
    emit statusChanged();
}

void Backend::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}
