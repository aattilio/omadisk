#pragma once

#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QMap>
#include <QObject>
#include <QVariantMap>

using UDisksInterfaces = QMap<QString, QVariantMap>;
using UDisksObjects = QMap<QDBusObjectPath, UDisksInterfaces>;
Q_DECLARE_METATYPE(UDisksObjects)

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath WRITE setSelectedPath NOTIFY selectedPathChanged)
    Q_PROPERTY(QVariantMap selectedDrive READ selectedDrive NOTIFY selectedDriveChanged)
    Q_PROPERTY(QVariantList partitions READ partitions NOTIFY selectedDriveChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool demoMode READ demoMode CONSTANT)
    Q_PROPERTY(bool systemProtectionAvailable READ systemProtectionAvailable NOTIFY drivesChanged)

public:
    explicit Backend(QObject *parent = nullptr);

    QVariantList drives() const { return m_drives; }
    QString selectedPath() const { return m_selectedPath; }
    QVariantMap selectedDrive() const;
    QVariantList partitions() const;
    QString status() const { return m_status; }
    bool busy() const { return m_busy; }
    bool demoMode() const { return m_demoMode; }
    bool systemProtectionAvailable() const { return m_systemProtectionAvailable; }

    void setSelectedPath(const QString &path);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshSmart();
    Q_INVOKABLE void startSmartTest(const QString &type);
    Q_INVOKABLE void createPartitionTable();
    Q_INVOKABLE void createPartition(const QString &filesystem, const QString &label);
    Q_INVOKABLE void formatPartition(const QString &objectPath, const QString &filesystem, const QString &label);
    Q_INVOKABLE void mountPartition(const QString &objectPath);
    Q_INVOKABLE void unmountPartition(const QString &objectPath);

signals:
    void drivesChanged();
    void selectedPathChanged();
    void selectedDriveChanged();
    void statusChanged();
    void busyChanged();

private slots:
    void finishRefresh(QDBusPendingCallWatcher *watcher);
    void finishOperation(QDBusPendingCallWatcher *watcher);
    void onInterfacesAdded(const QDBusObjectPath &path, const UDisksInterfaces &interfaces);
    void onInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void setStatus(const QString &message);
    void setBusy(bool busy);
    void updateFromObjects(const UDisksObjects &objects);
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &arguments, const QString &successMessage);
    bool ownsSelectedPartition(const QString &path) const;
    static QString deviceName(const QVariant &value);
    static QStringList mountPoints(const QVariant &value);
    static QString humanSize(quint64 bytes);

    QVariantList m_drives;
    QString m_selectedPath;
    QString m_status;
    bool m_busy = false;
    bool m_demoMode = false;
    bool m_systemProtectionAvailable = false;
    quint64 m_refreshGeneration = 0;
};
