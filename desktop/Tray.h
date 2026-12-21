#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QVariantList>
#include <functional>

class Tray;

// Export only the protocol endpoint on D-Bus, never the shell's UI controls.
class TrayWatcher final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ registrations)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ isHost)
    Q_PROPERTY(int ProtocolVersion READ version)

  public:
    explicit TrayWatcher(Tray *tray) : model(tray) {}
    QStringList registrations() const;
    bool isHost() const { return true; }
    int version() const { return 0; }

  public slots:
    void RegisterStatusNotifierItem(const QString &service);
    void RegisterStatusNotifierHost(const QString &service);

  signals:
    void StatusNotifierItemRegistered(const QString &service);
    void StatusNotifierItemUnregistered(const QString &service);
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();

  private:
    Tray *model;
};

class Tray final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QVariantList pinnedItems READ pinnedItems NOTIFY itemsChanged)

  public:
    explicit Tray(QDBusConnection bus = QDBusConnection::sessionBus(), QObject *parent = nullptr);
    ~Tray() override;
    bool start();
    void noteTelegramWindow();
    void prepareLogout(std::function<void()> finish);
    QVariantList items() const;
    QVariantList pinnedItems() const;
    Q_INVOKABLE bool setPinned(const QString &id, bool enabled);
    Q_INVOKABLE void activate(const QString &id, int x, int y);
    Q_INVOKABLE void secondaryActivate(const QString &id, int x, int y);
    Q_INVOKABLE void contextMenu(const QString &id, int x, int y);
    Q_INVOKABLE void scroll(const QString &id, int delta, const QString &orientation);

  signals:
    void itemsChanged();

  private slots:
    void changed(const QDBusMessage &message);
    void registered(const QString &name);
    void unregistered(const QString &name);
    void ownerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);

  private:
    friend class TrayWatcher;
    struct Entry {
        QString name, owner, path;
        QVariantMap row;
        quint64 generation = 0;
        int failures = 0;
        bool busy = false, dirty = false;
        QString id() const { return owner + path; }
        QString published() const { return name + path; }
        QString pinKey;
    };
    QDBusConnection bus;
    QDBusServiceWatcher names;
    TrayWatcher watcher{this};
    QString host, external, telegramOwner;
    QList<Entry> entries;
    QStringList pins;
    quint64 serial = 0;
    bool owned = false;
    void bindWatcher();
    void add(const QString &service, const QString &sender);
    void remove(int index);
    int find(const QString &id) const;
    void refresh(const QString &id);
    void send(const QString &id, const QString &method, const QVariantList &arguments);
};
