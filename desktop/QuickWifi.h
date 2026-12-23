#pragma once
#include <QDBusObjectPath>
#include <QDBusConnection>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

// NetworkManager's system-bus API. A refresh only reads the cache. An active
// scan, a radio change and a connection are separate, user-initiated actions.
class QuickWifi final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(bool wired READ wired NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    Q_PROPERTY(bool canScan READ canScan NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString ssid READ ssid NOTIFY changed)
    Q_PROPERTY(QVariantList links READ links NOTIFY changed)
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY changed)
    Q_PROPERTY(QString adapterId READ adapterId NOTIFY changed)
    Q_PROPERTY(QString scanIssue READ scanIssue NOTIFY changed)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)

  public:
    explicit QuickWifi(QObject *parent = nullptr);
    explicit QuickWifi(QDBusConnection bus, QObject *parent = nullptr);
    bool available() const { return m_available; }
    bool enabled() const { return m_enabled; }
    bool wired() const { return m_wired; }
    bool scanning() const { return m_scanning; }
    bool canScan() const { return m_enabled && m_serviceIssue.isEmpty() && m_adapterIssue.isEmpty(); }
    bool busy() const { return m_busy; }
    QString ssid() const { return m_ssid; }
    QVariantList links() const { return m_links; }
    QVariantList adapters() const { return m_adapters; }
    QString adapterId() const { return m_adapter; }
    QString scanIssue() const {
        if (!m_serviceIssue.isEmpty()) return m_serviceIssue;
        return m_adapterIssue.isEmpty() ? m_scanIssue : m_adapterIssue;
    }
    QVariantList networks() const { return m_networks; }

  public slots:
    void refresh();

  public:
    Q_INVOKABLE void scan();
    Q_INVOKABLE void selectAdapter(const QString &id);
    Q_INVOKABLE void setAdapterEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void join(const QString &name, const QString &passphrase, bool autoConnect);
    Q_INVOKABLE void disconnectWifi();

  signals:
    void changed();
    void notice(const QString &message);

  private:
    friend class QuickWifiTest;
    using Settings = QMap<QString, QVariantMap>;
    using Objects = QMap<QDBusObjectPath, Settings>;
    struct AccessPoint {
        QString path, key, profile;
        int strength = 0;
        bool connected = false;
    };
    struct Adapter {
        QString path;
        bool wifi, controlsRadio, enabled, active, canToggle;
    };
    void update(const Objects &objects, const QMap<QString, Settings> &profiles);
    void requestScan(quint64 token, bool retry);
    void endScan(const QString &issue = {});
    void finish(const QString &error = {});
    void watchActivation(const QString &active, const QString &save, int attempts);
    bool m_available = false, m_enabled = false, m_wired = false;
    bool m_scanning = false, m_busy = false, m_loading = false, m_again = false;
    QDBusConnection m_bus;
    const bool m_private;
    QString m_ssid, m_device, m_adapter, m_preferred, m_scanIssue, m_serviceIssue, m_adapterIssue;
    QVariantList m_links, m_adapters;
    QMap<QString, Adapter> m_devices;
    quint64 m_scanToken = 0;
    bool m_selecting = false, m_scanQueued = false;
    QVariantList m_networks;
    QMap<QString, AccessPoint> m_points;
    QMap<QString, qint64> m_lastSeen;
    QElapsedTimer m_sinceScan;
    qint64 m_lastScan = -1;
    QTimer m_scanPoll;
    int m_polls = 0;
};
