#pragma once
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantList>

// A single open StatusNotifierItem context menu, including its submenu stack.
// The application owns all action state. We never run commands supplied by it.
class TrayMenu final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY changed)
    Q_PROPERTY(QString itemId READ itemId NOTIFY changed)

  public:
    explicit TrayMenu(QDBusConnection connection = QDBusConnection::sessionBus());
    QVariantList entries() const { return rows; }
    QString title() const { return pages.isEmpty() ? QString() : pages.last().label; }
    bool busy() const { return loading; }
    bool canGoBack() const { return pages.size() > 1; }
    QString itemId() const { return pages.isEmpty() ? QString() : service + itemPath; }
    Q_INVOKABLE void open(const QVariantMap &item, int x, int y);
    Q_INVOKABLE void trigger(int id);
    Q_INVOKABLE void back();
    Q_INVOKABLE void close();

  signals:
    void changed();
    void opened();
    void dismissed();

  private slots:
    void scheduleRefresh(const QDBusMessage &message);

  private:
    struct Page {
        int id;
        QString label;
    };

    void load(bool prepare);
    void getLayout(quint64 request);
    void sendMenuEvent(int id, const QString &name);
    void fallback();

    QDBusConnection bus;
    QDBusServiceWatcher owner;
    QTimer refresh;
    QString service, itemPath, menuPath;
    int screenX = 0, screenY = 0;
    quint64 generation = 0;
    bool loading = false, shown = false;
    QList<Page> pages;
    QVariantList rows;
};
