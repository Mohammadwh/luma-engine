#include "QuickBluetooth.h"
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

namespace {
const QString adapter = "/org/bluez/hci0";
const QString headset = adapter + "/dev_01_02_03_04_05_06";
const QString keyboard = adapter + "/dev_10_20_30_40_50_60";
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

class FakeBlueZ final : public QDBusVirtualObject {
  public:
    QStringList commands;
    bool hasAdapter = false, powered = true, connected = true, paired = false, rejectPair = true;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override {
        const auto member = msg.member();
        if (member == "GetManagedObjects") {
            Objects objects;
            if (hasAdapter) {
                objects[QDBusObjectPath(adapter)]["org.bluez.Adapter1"] = {{"Powered", powered}};
                objects[QDBusObjectPath(headset)]["org.bluez.Device1"] = {
                    {"Alias", "Studio"}, {"Icon", "audio-headphones"},
                    {"Connected", connected}, {"Paired", true}};
                objects[QDBusObjectPath(headset)]["org.bluez.Battery1"] = {{"Percentage", uchar(70)}};
                objects[QDBusObjectPath(keyboard)]["org.bluez.Device1"] = {
                    {"Alias", "Desk\nKeys"}, {"Icon", "input-keyboard"}, {"Paired", paired}};
            }
            return bus.send(msg.createReply(QVariantList{QVariant::fromValue(objects)}));
        }
        commands << member;
        if (member == "Set")
            powered = msg.arguments().value(2).value<QDBusVariant>().variant().toBool();
        if (member == "Disconnect") connected = false;
        if (member == "Pair" && rejectPair)
            return bus.send(msg.createErrorReply("org.bluez.Error.AuthenticationRejected", "Cancelled"));
        if (member == "Pair") paired = true;
        return bus.send(msg.createReply());
    }
};
} // namespace

class QuickBluetoothTest final : public QObject {
    Q_OBJECT
  private slots:
    void discoveryAndConnections() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty()) QSKIP("No private dbus-daemon");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto stop = qScopeGuard([&] {
            QDBusConnection::disconnectFromBus("bt-server");
            QDBusConnection::disconnectFromBus("bt-client");
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) {
            if (daemon.readAllStandardError().contains("Operation not permitted"))
                QSKIP("No local sockets");
            QFAIL("Private D-Bus daemon failed");
        }
        const auto address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto server = QDBusConnection::connectToBus(address, "bt-server");
        auto client = QDBusConnection::connectToBus(address, "bt-client");
        FakeBlueZ bluez;
        QVERIFY(server.registerVirtualObject("/", &bluez, QDBusConnection::SubPath));
        QVERIFY(server.registerService("org.bluez"));
        qunsetenv("LUMA_PRIVATE_PREVIEW");
        QuickBluetooth model(client);
        QSignalSpy notices(&model, &QuickBluetooth::notice);
        model.refresh();
        model.toggle();
        model.scan();
        QVERIFY(!model.available() && !model.busy() && !model.scanning());
        bluez.hasAdapter = true;
        model.refresh();
        QTRY_VERIFY(model.enabled());
        QCOMPARE(model.devices().size(), 2);
        QCOMPARE(model.connectedName(), "Studio");
        QCOMPARE(model.devices()[0].toMap()["battery"].toInt(), 70);
        QCOMPARE(model.devices()[0].toMap()["icon"].toString(), "headphones");
        QCOMPARE(model.devices()[1].toMap()["name"].toString(), "DeskKeys");
        model.connectDevice("/not/a/device");
        model.connectDevice(headset);
        model.disconnectDevice(keyboard);
        QVERIFY(bluez.commands.isEmpty());

        model.scan();
        model.scan();
        model.stopScan();
        QTRY_COMPARE(bluez.commands.size(), 2);
        QCOMPARE(bluez.commands, QStringList({"StartDiscovery", "StopDiscovery"}));
        QVERIFY(!model.scanning());
        model.disconnectDevice(headset);
        QTRY_VERIFY(model.connectedName().isEmpty());
        QCOMPARE(bluez.commands.last(), "Disconnect");
        model.connectDevice(keyboard);
        QTRY_COMPARE(notices.size(), 1);
        QCOMPARE(bluez.commands.last(), "Pair");
        bluez.rejectPair = false;
        model.connectDevice(keyboard);
        QTRY_VERIFY(!model.busy());
        QCOMPARE(bluez.commands.mid(4), QStringList({"Pair", "Connect"}));
        model.toggle();
        QTRY_VERIFY(model.available() && !model.enabled());
        QVERIFY(model.devices().isEmpty());
        bluez.hasAdapter = false;
        model.refresh();
        QTRY_VERIFY(!model.available());

        qputenv("LUMA_PRIVATE_PREVIEW", "1");
        QuickBluetooth preview(client);
        qunsetenv("LUMA_PRIVATE_PREVIEW");
        bluez.hasAdapter = true;
        preview.refresh();
        QTest::qWait(100);
        QVERIFY(!preview.available());
    }
};

QTEST_GUILESS_MAIN(QuickBluetoothTest)
#include "QuickBluetoothTest.moc"
