#pragma once

#include <QHash>
#include <QQuickImageProvider>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <memory>

class QSocketNotifier;

// Shell-only controller. The compositor owns the other end of a private
// datagram socketpair. The only public identifiers are workspace task IDs.
class WindowPreviews final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap frames READ frames NOTIFY framesChanged)
  public:
    // Call before starting Qt or spawning processes. The constructor takes
    // ownership of the returned descriptor. An absent channel is supported.
    static int takeSocket();
    explicit WindowPreviews(int socketFd, QObject *parent = nullptr);
    ~WindowPreviews() override;
    QQuickImageProvider *createProvider() const; // Ownership passes to QQmlEngine.
    QVariantMap frames() const { return sources; }
    Q_INVOKABLE void show(const QVariantList &keys, int width = 208, int height = 128);
    Q_INVOKABLE void setRefreshMode(int mode);

  signals:
    void framesChanged();

  private:
    struct Store;
    class Provider;
    std::shared_ptr<Store> store;
    int fd;
    QSocketNotifier *notifier = nullptr;
    QTimer timer;
    QByteArray receiveBuffer;
    QSize bounds{208, 128};
    QList<quint32> visible;
    QHash<quint32, int> pending;
    QSet<quint32> snapshots;
    bool once = false;
    int retryBudget = 0;
    QVariantMap sources;
    quint64 serial = 0;
    bool request(quint32 key);
    void schedule();
    void refresh();
    void receive();
    bool publish(quint32 key, const QImage &image);
};
