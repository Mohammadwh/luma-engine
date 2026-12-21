#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QVariantList>

// Only the native shell calls start(). Settings can share the DND preference
// without acquiring the notification name or accessing notification contents.
class Notifications final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool dnd READ dnd WRITE setDnd NOTIFY changed)
    Q_PROPERTY(int unread READ unread NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList snoozed READ snoozed NOTIFY changed)
    Q_PROPERTY(QVariantList popups READ popups NOTIFY changed)

  public:
    explicit Notifications(QDBusConnection connection, QObject *parent = nullptr);
    ~Notifications() override;
    bool start();
    void captureResult(const QByteArray &packet);
    void setGameMode(bool active);
    void configureBanners(int seconds, int count);
    bool available() const { return owned; }
    bool dnd() const { return quiet; }
    int unread() const;
    QVariantList entries() const;
    QVariantList snoozed() const;
    QVariantList popups() const;
    Q_INVOKABLE void setDnd(bool value);
    Q_INVOKABLE void markRead();
    Q_INVOKABLE void setHovered(uint id, bool hovered);
    Q_INVOKABLE void dismiss(uint id);
    Q_INVOKABLE bool snooze(uint id, int delayMs);
    Q_INVOKABLE bool wake(uint id);
    Q_INVOKABLE bool activate(uint id);
    Q_INVOKABLE bool invoke(uint id, const QString &key = "default");
    Q_INVOKABLE void clear(bool includeSnoozed = true);

  public slots:
    Q_SCRIPTABLE QStringList GetCapabilities() const;
    Q_SCRIPTABLE void GetServerInformation(QString &name, QString &vendor, QString &version,
                                           QString &specVersion) const;
    Q_SCRIPTABLE uint Notify(const QString &appName, uint replacesId, const QString &appIcon,
                             const QString &summary, const QString &body, const QStringList &actions,
                             const QVariantMap &hints, int expireTimeout);
    Q_SCRIPTABLE void CloseNotification(uint id);

  signals:
    void changed();
    void bannerArrived();
    void saveCapture(quint64 stamp);
    void activateApplication(const QString &desktopEntry, const QString &appName, bool hasAction);
    Q_SCRIPTABLE void NotificationClosed(uint id, uint reason);
    Q_SCRIPTABLE void ActionInvoked(uint id, const QString &actionKey);

  private:
    struct Entry {
        uint id;
        QVariantMap data;
        QTimer *timer;
        int paused = -1;
        bool transient, resident, popup, unread;
        qint64 wakeAt = 0;
        bool active() const { return timer && !data.value("expired").toBool(); }
    };
    uint enqueue(const QString &appName, uint replacesId, const QString &appIcon,
                 const QString &summary, const QString &body, const QStringList &actions,
                 const QVariantMap &hints, int expireTimeout, const QVariantMap &local);
    int indexOf(uint id) const;
    void closeAt(int index, uint reason);
    void finishActivation(uint id);
    void hidePopup(Entry &entry);
    QTimer *expiryTimer(uint id);
    void limitPopups();
    void scheduleWake();
    void reload();
    QDBusConnection bus;
    QFileSystemWatcher settings;
    QTimer wakeTimer;
    QList<Entry> history;
    int defaultDuration = 6000, maxPopups = 3;
    uint nextId = 1;
    quint64 openAfterSave = 0;
    bool gaming = false;
    bool quiet = false, listening = false, owned = false;
};
