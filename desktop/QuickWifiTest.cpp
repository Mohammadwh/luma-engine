#include "QuickWifi.h"
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>

class QuickWifiTest final : public QObject {
    Q_OBJECT
    using Path = QDBusObjectPath;
    using Settings = QuickWifi::Settings;
    using Objects = QuickWifi::Objects;
    const Path manager{"/org/freedesktop/NetworkManager"}, nic{"/Devices/2"}, cable{"/Devices/1"};
    const QString nm = "org.freedesktop.NetworkManager", dev = nm + ".Device", radio = dev + ".Wireless";
    const QString saved = "/Settings/5";
    Objects all;

    void add(const QString &path, const QByteArray &name, int strength, uint flags) {
        all[Path(path)][nm + ".AccessPoint"] =
            {{"Ssid", name}, {"Strength", uchar(strength)}, {"Flags", uint(flags != 0)}, {"RsnFlags", flags}};
        auto &points = all[nic][radio]["AccessPoints"];
        points = QVariant::fromValue(points.value<QList<Path>>() + QList<Path>{Path(path)});
    }

  private slots:
    void initTestCase() { qputenv("LUMA_PRIVATE_PREVIEW", "1"); }

    void init() {
        all.clear();
        all[manager][nm] = {{"NetworkingEnabled", true}, {"WirelessHardwareEnabled", true}, {"WirelessEnabled", true}};
        all[cable][dev] = {{"State", 100u}, {"DeviceType", 1u}};
        all[nic][dev] = {{"State", 30u}, {"DeviceType", 2u}, {"Managed", true},
                         {"AvailableConnections", QVariant::fromValue(QList<Path>{Path(saved)})}};
        all[nic][radio] = {{"LastScan", qint64(23)}, {"ActiveAccessPoint", QVariant::fromValue(Path("/"))}};
        add("/AP/1", "Cafe: Wi-Fi", 75, 0);
        add("/AP/2", "شبکه", 50, 0x100);
        add("/AP/3", "شبکه", 90, 0x100);
    }

    void profileMatchAndOrdering() {
        QuickWifi wifi;
        const Settings profile{{"connection", {{"id", "This is not an SSID"}}},
                               {"802-11-wireless", {{"ssid", QByteArray("شبکه")}}},
                               {"802-11-wireless-security", {{"key-mgmt", "wpa-psk"}}}};
        wifi.update(all, {{saved, profile}});
        QVERIFY(wifi.available() && wifi.enabled() && wifi.wired());
        QCOMPARE(wifi.networks().size(), 2);
        QCOMPARE(wifi.networks()[0].toMap().value("name").toString(), "شبکه");
        QCOMPARE(wifi.networks()[0].toMap().value("signal").toInt(), 90);
        QVERIFY(wifi.networks()[0].toMap().value("saved").toBool());
        QVERIFY(!wifi.networks()[1].toMap().value("saved").toBool());
        QCOMPARE(wifi.networks()[1].toMap().value("name").toString(), "Cafe: Wi-Fi");
        QVERIFY(wifi.ssid().isEmpty());
        QVERIFY(!wifi.networks()[0].toMap().contains("psk"));
        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<Settings>())), "a{sa{sv}}");
    }

    void duplicatesAndSecurity() {
        QuickWifi wifi;
        add("/AP/4", "شبکه", 100, 0);
        add("/AP/5", "Office", 30, 0x200);
        add("/AP/6", "Office-3", 10, 0x400);
        add("/AP/7", " ", 99, 0);
        add("/AP/8", "Bad\nname", 99, 0);
        add("/AP/9", "Bad\xff", 99, 0);
        const Settings profile{{"802-11-wireless", {{"ssid", QByteArray("شبکه")}}}};
        all[nic][dev]["State"] = 100u;
        all[nic][radio]["ActiveAccessPoint"] = QVariant::fromValue(Path("/AP/2"));
        wifi.update(all, {{saved, profile}});
        QCOMPARE(wifi.networks().size(), 4);
        QCOMPARE(wifi.ssid(), "شبکه");
        QCOMPARE(wifi.networks()[0].toMap().value("signal").toInt(), 50);
        QVERIFY(wifi.networks()[0].toMap().value("connected").toBool());
        QVERIFY(!wifi.networks()[0].toMap().value("saved").toBool());
        QVERIFY(wifi.networks()[0].toMap().value("secure").toBool());
        QVERIFY(wifi.networks()[2].toMap().value("enterprise").toBool());
        QCOMPARE(wifi.networks()[3].toMap().value("security").toString(), "WPA3");
    }

    void disabledAndUnplugged() {
        QuickWifi wifi;
        wifi.update(all, {});
        wifi.m_scanning = true;
        all[nic][radio]["LastScan"] = qint64(900);
        wifi.update(all, {});
        QVERIFY(!wifi.scanning());
        all[manager][nm]["WirelessEnabled"] = false;
        wifi.update(all, {});
        QVERIFY(wifi.available() && !wifi.enabled() && wifi.wired());
        QVERIFY(wifi.networks().isEmpty());
        all.remove(nic);
        wifi.update(all, {});
        QVERIFY(!wifi.available() && wifi.wired());
        wifi.update({}, {});
        QVERIFY(!wifi.available() && !wifi.wired());
    }

    void linksAndAdapterSelection() {
        QuickWifi wifi;
        const Path usb("/Devices/8"), config("/IP4/1");
        const auto active = QVariant::fromValue(Path("/Active/1"));
        all[manager][nm]["PrimaryConnection"] = active;
        all[cable][dev]["Interface"] = "enp3s0";
        all[cable][dev]["ActiveConnection"] = active;
        all[cable][dev]["Ip4Config"] = QVariant::fromValue(config);
        all[cable][dev + ".Wired"]["Speed"] = 1000u;
        all[config][nm + ".IP4Config"] = {
            {"Gateway", "192.0.2.1"},
            {"AddressData", QVariant::fromValue(QList<QVariantMap>{{{"address", "192.0.2.2"}}})},
            {"NameserverData", QVariant::fromValue(QList<QVariantMap>{{{"address", "192.0.2.3"}}})}
        };
        all[nic][dev]["Interface"] = "wlan0";
        all[usb][dev] = {{"Managed", true}, {"State", 100u}, {"Interface", "wlan1"},
                         {"DeviceType", 2u}, {"Driver", "rtl8xxxu"}};
        all[usb][radio] = {{"LastScan", qint64(128)}};
        wifi.update(all, {});
        QCOMPARE(wifi.adapterId(), "wlan1");
        QCOMPARE(wifi.adapters().size(), 2);
        QCOMPARE(wifi.links().size(), 3);
        const auto link = wifi.links().at(0).toMap();
        QCOMPARE(link.value("type").toString(), "Ethernet");
        QVERIFY(link.value("primary").toBool());
        QCOMPARE(link.value("speed").toUInt(), 1000u);
        QCOMPARE(link.value("ipv4").toString(), "192.0.2.2");
        QCOMPARE(link.value("dns").toString(), "192.0.2.3");
        QCOMPARE(link.value("gateway").toString(), "192.0.2.1");
        wifi.m_preferred = "wlan0";
        wifi.m_scanning = true;
        add("/AP/6", "هات‌اسپات", 98, 0x100);
        add("/AP/7", "Bad\u202ename", 100, 0x100);
        all[Path("/AP/6")][nm + ".AccessPoint"]["Frequency"] = 2437u;
        wifi.update(all, {});
        QCOMPARE(wifi.adapterId(), "wlan0");
        QVERIFY(!wifi.scanning());
        QCOMPARE(wifi.networks().size(), 3);
        QCOMPARE(wifi.networks().first().toMap().value("frequency").toUInt(), 2437u);
        wifi.endScan("Scan failed");
        QVERIFY(!wifi.scanIssue().isEmpty());
        all.remove(nic);
        wifi.update(all, {});
        QCOMPARE(wifi.adapterId(), "wlan1");
        QVERIFY(wifi.scanIssue().isEmpty());
        all[usb][dev]["FirmwareMissing"] = true;
        wifi.update(all, {});
        QVERIFY(wifi.scanIssue().contains("firmware"));
        all.remove(usb);
        wifi.update(all, {});
        QVERIFY(wifi.scanIssue().contains("adapter"));
        QVERIFY(wifi.wired());
    }

    void scanAndHotplugOnPrivateBus() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty()) QSKIP("No private dbus-daemon");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto stop = qScopeGuard([&] {
            qputenv("LUMA_PRIVATE_PREVIEW", "1");
            QDBusConnection::disconnectFromBus("wifi-server");
            QDBusConnection::disconnectFromBus("wifi-client");
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) QSKIP("Cannot create private bus");
        const auto address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto server = QDBusConnection::connectToBus(address, "wifi-server");
        auto client = QDBusConnection::connectToBus(address, "wifi-client");
        struct FakeManager final : public QDBusVirtualObject {
            Objects devices;
            QStringList actions;
            QString introspect(const QString &) const override { return {}; }
            bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override {
                if (msg.member() == "GetManagedObjects")
                    return bus.send(msg.createReply(QVariantList{QVariant::fromValue(devices)}));
                actions << msg.member() + " " + msg.path();
                return bus.send(msg.createErrorReply("org.freedesktop.NetworkManager.PermissionDenied", "Denied"));
            }
        } fake;
        all[nic][dev]["Interface"] = "wlan0";
        all[nic][dev].remove("AvailableConnections");
        const Path usb("/Devices/8");
        all[usb][dev] = {{"Managed", true}, {"State", 30u}, {"Interface", "wlan1"}, {"DeviceType", 2u}};
        all[usb][radio] = {{"LastScan", qint64(128)}};
        fake.devices = all;
        QVERIFY(server.registerVirtualObject("/", &fake, QDBusConnection::SubPath));
        QVERIFY(server.registerService(nm));
        qunsetenv("LUMA_PRIVATE_PREVIEW");
        QuickWifi wifi(client);
        wifi.refresh();
        QTRY_COMPARE(wifi.adapterId(), "wlan0");
        QCOMPARE(wifi.networks().size(), 2);
        wifi.selectAdapter("x");
        wifi.selectAdapter("wlan1");
        QTRY_COMPARE(wifi.adapterId(), "wlan1");
        QTRY_VERIFY(wifi.scanIssue().contains("denied"));
        QCOMPARE(fake.actions, QStringList({"RequestScan /Devices/8"}));
        fake.devices.remove(usb);
        auto removed = QDBusMessage::createSignal(manager.path(), nm, "DeviceRemoved");
        removed << usb;
        QVERIFY(server.send(removed));
        QTRY_COMPARE(wifi.adapterId(), "wlan0");
        QVERIFY(wifi.scanIssue().isEmpty());
        QVERIFY(server.unregisterService(nm));
        QTRY_VERIFY(!wifi.available() && wifi.links().isEmpty());
        QVERIFY(wifi.scanIssue().contains("unavailable"));
    }

    void previewDoesNotChangeNetworks() {
        QuickWifi wifi;
        all[nic][dev]["State"] = 100u;
        all[nic][radio]["ActiveAccessPoint"] = QVariant::fromValue(Path("/AP/2"));
        wifi.update(all, {});
        QSignalSpy updates(&wifi, &QuickWifi::changed);
        wifi.refresh();
        wifi.scan();
        wifi.join("Cafe: Wi-Fi", {}, true);
        wifi.toggle();
        wifi.disconnectWifi();
        QVERIFY(!wifi.busy() && !wifi.scanning() && !wifi.m_loading);
        QVERIFY(updates.isEmpty());
    }
};

QTEST_GUILESS_MAIN(QuickWifiTest)
#include "QuickWifiTest.moc"
