#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QTimer>
#include <QVariantList>

class QuickBluetooth final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(QString connectedName READ connectedName NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)

  public:
    explicit QuickBluetooth(QObject *parent = nullptr);
    explicit QuickBluetooth(QDBusConnection bus, QObject *parent = nullptr);
    ~QuickBluetooth() override;
    bool available() const { return !m_adapter.isEmpty(); }
    bool enabled() const { return m_powered; }
    bool busy() const { return m_busy; }
    bool scanning() const { return !m_discovery.isEmpty(); }
    QString connectedName() const { return m_name; }
    QVariantList devices() const { return m_devices; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void scan();
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void connectDevice(const QString &id);
    Q_INVOKABLE void disconnectDevice(const QString &id);

  signals:
    void changed();
    void notice(const QString &text);

  private slots:
    void scheduleRefresh(const QDBusMessage &message);

  private:
    void perform(const QDBusMessage &request);
    void deviceAction(const QString &id, bool connect);
    QDBusConnection m_bus;
    const bool m_private;
    QString m_adapter, m_discovery, m_name;
    QVariantList m_devices;
    QTimer m_update, m_scanLimit;
    bool m_powered = false, m_busy = false, m_starting = false, m_reading = false, m_readAgain = false;
};
