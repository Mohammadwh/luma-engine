#include "Tray.h"

#include <QDBusConnectionInterface>
#include <memory>
#include <QDBusMetaType>
#include <QDBusPendingReply>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

struct ImageData {
    int width = 0, height = 0;
    QByteArray bytes;
};
using Images = QList<ImageData>;
Q_DECLARE_METATYPE(ImageData)
Q_DECLARE_METATYPE(Images)

QDBusArgument &operator<<(QDBusArgument &arg, const ImageData &value) {
    arg.beginStructure();
    arg << value.width << value.height << value.bytes;
    arg.endStructure();
    return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, ImageData &value) {
    arg.beginStructure();
    arg >> value.width >> value.height >> value.bytes;
    arg.endStructure();
    return arg;
}

class Probe final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Title MEMBER title)
    Q_PROPERTY(QString Id MEMBER appId)
    Q_PROPERTY(QString Status MEMBER status)
    Q_PROPERTY(Images IconPixmap READ icon)
    Q_PROPERTY(Images AttentionIconPixmap READ attention)
    Q_PROPERTY(QDBusObjectPath Menu READ menu)
    Q_PROPERTY(bool ItemIsMenu MEMBER menuOnly)
  public:
    QString title = "Test application", status = "Active";
    QString appId = "org.example.TrayProbe";
    bool menuOnly = false;
    QStringList calls;
    Images icon() const { return {{-1, -1, {}}, {1, 1, QByteArray::fromHex("fffe77aa")}}; }
    Images attention() const { return {{1, 1, QByteArray::fromHex("ff00fe33")}}; }
    QDBusObjectPath menu() const { return QDBusObjectPath("/TestMenu"); }
  public slots:
    void Activate(int x, int y) { calls << QString("left %1 %2").arg(x).arg(y); }
    void SecondaryActivate(int, int) { calls << "middle"; }
    void ContextMenu(int, int) { calls << "right"; }
    void Scroll(int delta, const QString &axis) { calls << QString::number(delta) + axis; }
  signals:
    void NewTitle();
    void NewStatus(const QString &status);
};

class ApplicationProbe final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.gtk.Actions")
  public:
    QStringList actions;
  public slots:
    void Activate(const QString &name, const QVariantList &, const QVariantMap &) { actions << name; }
};

class TrayTest final : public QObject {
    Q_OBJECT

  private slots:
    void registrationAndLifecycle() {
        qDBusRegisterMetaType<ImageData>();
        qDBusRegisterMetaType<Images>();
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
            QSKIP("No private D-Bus daemon available");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto stop = qScopeGuard([&] {
            for (const auto *name : {"tray-server", "tray-client", "tray-follower"})
                QDBusConnection::disconnectFromBus(name);
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) {
            if (daemon.readAllStandardError().contains("Operation not permitted"))
                QSKIP("No local socket support in this test environment");
            QFAIL("Could not start a private daemon");
        }
        const auto address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto server = QDBusConnection::connectToBus(address, "tray-server");
        auto client = QDBusConnection::connectToBus(address, "tray-client");
        auto other = QDBusConnection::connectToBus(address, "tray-follower");
        auto primary = std::make_unique<Tray>(server);
        QVERIFY(primary->start());
        QVERIFY(primary->start());
        Probe item;
        const QString service = "org.example.TrayProbe";
        QVERIFY(client.registerService(service));
        const auto flags = QDBusConnection::ExportAllContents;
        QVERIFY(client.registerObject("/StatusNotifierItem", &item, flags));
        const auto publish = [&](const QString &value) {
            auto request = QDBusMessage::createMethodCall("org.kde.StatusNotifierWatcher",
                "/StatusNotifierWatcher", "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem");
            request << value;
            QDBusPendingCallWatcher pending(client.asyncCall(request, 2000));
            QTRY_VERIFY(pending.isFinished());
            QVERIFY2(!pending.isError(), qPrintable(pending.error().message()));
        };
        publish(service);
        QTRY_COMPARE(primary->items().size(), 1);
        // Both names are on this test's private bus, never the login bus.
        ApplicationProbe application;
        const QString telegram = "org.telegram.desktop";
        QVERIFY(client.registerService(telegram));
        QVERIFY(client.registerObject("/org/telegram/desktop", &application, flags));
        int finishes = 0;
        const auto finish = [&] { ++finishes; };
        primary->prepareLogout(finish);
        QCOMPARE(finishes, 1); // Registration without a local window must never quit.
        primary->noteTelegramWindow();
        QVERIFY(client.unregisterService(telegram));
        QVERIFY(other.registerService(telegram));
        QVERIFY(other.registerObject("/org/telegram/desktop", &application, flags));
        primary->prepareLogout(finish);
        QCOMPARE(finishes, 2); // A different owner cannot inherit the request.
        primary->noteTelegramWindow();
        primary->prepareLogout(finish);
        QCOMPARE(finishes, 2);
        QTRY_COMPARE(application.actions, QStringList({"quit"}));
        QTRY_COMPARE_WITH_TIMEOUT(finishes, 3, 2600); // Unresponsive apps cannot block logout.
        QVERIFY(other.unregisterService(telegram));
        other.unregisterObject("/org/telegram/desktop");
        QVERIFY(client.registerService(telegram));
        primary->noteTelegramWindow();
        const auto first = primary->items().first().toMap();
        QCOMPARE(first["service"].toString(), client.baseService());
        QCOMPARE(first["menu"].toString(), QStringLiteral("/TestMenu"));
        auto color = [](const QVariantMap &row) {
            const auto png = row.value("icon").toString().section(',', 1).toLatin1();
            return QImage::fromData(QByteArray::fromBase64(png)).pixelColor(0, 0);
        };
        QCOMPARE(color(first), QColor("#fe77aa"));
        const auto id = first["id"].toString();
        QVERIFY(!first["pinned"].toBool());
        QVERIFY(primary->pinnedItems().isEmpty());
        QVERIFY(!primary->setPinned("unknown", true));
        QVERIFY(primary->setPinned(id, true));
        QVERIFY(primary->setPinned(id, true));
        QCOMPARE(primary->pinnedItems().size(), 1);
        QCOMPARE(primary->pinnedItems().first().toMap()["id"].toString(), id);
        QVERIFY(primary->items().first().toMap()["pinned"].toBool());
        Tray follower(other);
        QVERIFY(follower.start());
        QTRY_COMPARE(follower.items(), primary->items());
        QCOMPARE(follower.pinnedItems(), primary->pinnedItems());
        publish(service);
        publish("/StatusNotifierItem");
        QCOMPARE(primary->items().size(), 1);
        follower.activate(id, -5, 10);
        follower.secondaryActivate(id, 1, 2);
        follower.contextMenu(id, 3, 4);
        follower.scroll(id, 120, "vertical");
        QTRY_COMPARE(item.calls, QStringList({"left -5 10", "middle", "right", "120vertical"}));
        item.title = "Changed";
        item.status = "NeedsAttention";
        item.menuOnly = true;
        emit item.NewTitle();
        emit item.NewStatus(item.status);
        QTRY_COMPARE(primary->items().first().toMap()["title"].toString(), item.title);
        QTRY_COMPARE(follower.items(), primary->items());
        QVERIFY(follower.items().first().toMap()["menuOnly"].toBool());
        QCOMPARE(color(follower.items().first().toMap()), QColor("#00fe33"));
        QCOMPARE(color(primary->pinnedItems().first().toMap()), QColor("#00fe33"));
        QVERIFY(client.unregisterService(service));
        QTRY_VERIFY(primary->items().isEmpty());
        QTRY_VERIFY(follower.items().isEmpty());
        QVERIFY(primary->pinnedItems().isEmpty());
        QVERIFY(!primary->setPinned(id, false));
        primary->prepareLogout(finish);
        QCOMPARE(finishes, 4); // A local window with no tray entry is left alone.
        publish("/StatusNotifierItem");
        QTRY_COMPARE(primary->items().size(), 1);
        QTRY_COMPARE(follower.items().size(), 1);
        QCOMPARE(primary->pinnedItems().size(), 1);
        QCOMPARE(primary->pinnedItems().first().toMap()["title"].toString(), item.title);
        QVERIFY(primary->setPinned(id, false));
        QVERIFY(primary->pinnedItems().isEmpty());
        QVERIFY(!primary->items().first().toMap()["pinned"].toBool());
        primary->prepareLogout(finish);
        QTRY_COMPARE(application.actions.size(), 2);
        QDBusConnection::disconnectFromBus("tray-client");
        client = QDBusConnection("closed-test-connection");
        QTRY_COMPARE_WITH_TIMEOUT(finishes, 5, 1100);
        primary.reset();
        QTRY_COMPARE(other.interface()->serviceOwner("org.kde.StatusNotifierWatcher").value(), other.baseService());
        QTRY_VERIFY(follower.items().isEmpty());
    }
};

int main(int argc, char **argv) {
    QTemporaryDir config;
    if (!config.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
    QGuiApplication app(argc, argv);
    TrayTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "TrayTest.moc"
