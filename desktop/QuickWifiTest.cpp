#include "QuickWifi.h"
#include <QDBusError>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDBusVariant>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QProcess>
#include <QSignalSpy>
#include <QtTest>
#include <functional>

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
        QVERIFY(!wifi.canScan());
        all.remove(usb);
        wifi.update(all, {});
        QVERIFY(wifi.scanIssue().contains("adapter"));
        QVERIFY(wifi.wired());
    }

    void scanCompletesWhenOnlyAccessPointCacheChanges() {
        QuickWifi wifi;
        wifi.update(all, {});
        wifi.m_scanning = true;
        wifi.update(all, {});
        QVERIFY(wifi.scanning());
        add("/AP/4", "New network", 80, 0);
        wifi.update(all, {});
        QVERIFY(!wifi.scanning());
        QVERIFY(wifi.scanIssue().isEmpty());
        QCOMPARE(wifi.networks().size(), 3);
    }

    void scanDistinguishesFreshObservationsFromSignalChanges() {
        QuickWifi wifi;
        auto &point = all[Path("/AP/1")][nm + ".AccessPoint"];
        point["LastSeen"] = 100;
        wifi.update(all, {});
        wifi.m_scanning = true;
        point["Strength"] = uchar(45);
        wifi.update(all, {});
        QVERIFY(wifi.scanning());
        point["LastSeen"] = 105;
        wifi.update(all, {});
        QVERIFY(!wifi.scanning());
        QVERIFY(wifi.scanIssue().isEmpty());
        all[nic][dev]["State"] = 70u;
        wifi.update(all, {});
        QVERIFY(!wifi.canScan());
        all[nic][dev]["State"] = 100u;
        wifi.update(all, {});
        QVERIFY(wifi.canScan());
    }

  private:
    struct FakeManager final : QDBusVirtualObject {
        Objects devices;
        QStringList actions;
        std::function<QDBusMessage(const QDBusMessage &)> respond;

        QString introspect(const QString &) const override { return {}; }
        bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override {
            if (msg.member() == "GetManagedObjects")
                return bus.send(msg.createReply(QVariantList{QVariant::fromValue(devices)}));
            actions << msg.member() + " " + msg.path();
            if (respond) return bus.send(respond(msg));
            return bus.send(msg.createErrorReply("org.freedesktop.NetworkManager.PermissionDenied", "Denied"));
        }
    };

    void privateBus(const std::function<void(QuickWifi &, FakeManager &, QDBusConnection &)> &run) {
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
        FakeManager fake;
        all[nic][dev]["Interface"] = "wlan0";
        all[nic][dev]["Autoconnect"] = true;
        all[nic][dev].remove("AvailableConnections");
        fake.devices = all;
        QVERIFY(server.registerVirtualObject("/", &fake, QDBusConnection::SubPath));
        QVERIFY(server.registerService(nm));
        qunsetenv("LUMA_PRIVATE_PREVIEW");
        QuickWifi wifi(client);
        wifi.refresh();
        QTRY_COMPARE(wifi.adapterId(), "wlan0");
        run(wifi, fake, server);
    }

  private slots:
    void scanAndHotplugOnPrivateBus() {
        const Path usb("/Devices/8");
        all[usb][dev] = {{"Managed", true}, {"State", 30u}, {"Interface", "wlan1"}, {"DeviceType", 2u}};
        all[usb][radio] = {{"LastScan", qint64(128)}};
        privateBus([&](QuickWifi &wifi, FakeManager &fake, QDBusConnection &server) {
            QCOMPARE(wifi.networks().size(), 2);
            wifi.selectAdapter("x");
            wifi.selectAdapter("wlan1");
            QTRY_COMPARE(wifi.adapterId(), "wlan1");
            QTRY_VERIFY(wifi.scanIssue().contains("denied"));
            QVERIFY(!wifi.scanning());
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
        });
    }

    void scanRetriesTemporaryRejection() {
        privateBus([&](QuickWifi &wifi, FakeManager &fake, QDBusConnection &) {
            fake.respond = [&](const QDBusMessage &msg) {
                if (msg.member() != "RequestScan" || msg.path() != nic.path() || msg.signature() != "a{sv}")
                    return msg.createErrorReply(QDBusError::InvalidArgs, "Unexpected scan target or arguments");
                if (fake.actions.size() == 1)
                    return msg.createErrorReply(dev + ".NotAllowed", "Scanning not allowed immediately following previous scan");
                fake.devices[nic][radio]["LastScan"] = qint64(128);
                return msg.createReply();
            };
            QVERIFY(wifi.canScan());
            wifi.scan();
            QVERIFY(wifi.scanning());
            wifi.scan();
            QTRY_COMPARE_WITH_TIMEOUT(fake.actions.size(), 2, 6500);
            QTRY_VERIFY(!wifi.scanning());
            QVERIFY(wifi.scanIssue().isEmpty());
            QCOMPARE(wifi.m_lastScan, qint64(128));
            QCOMPARE(wifi.networks().size(), 2);
            fake.devices[nic][dev]["FirmwareMissing"] = true;
            wifi.refresh();
            QTRY_VERIFY(!wifi.canScan());
            wifi.scan();
            QVERIFY(!wifi.scanning());
            QCOMPARE(fake.actions.size(), 2);
        });
    }

    void independentAdapterSwitches() {
        const auto active = QVariant::fromValue(Path("/Active/1"));
        all[manager][nm]["PrimaryConnection"] = active;
        all[cable][dev] = {{"State", 100u}, {"DeviceType", 1u}, {"Interface", "enp4s0"},
                           {"Managed", true}, {"Autoconnect", true}, {"ActiveConnection", active}};
        all[cable][dev + ".Wired"]["Carrier"] = true;
        all[Path("/Devices/9")][dev] = {{"State", 10u}, {"DeviceType", 1u}, {"Interface", "unmanaged"},
                                        {"Managed", false}};
        privateBus([&](QuickWifi &wifi, FakeManager &fake, QDBusConnection &) {
            const auto link = [&wifi](const QString &id) {
                for (const auto &row : wifi.links())
                    if (row.toMap().value("id") == id) return row.toMap();
                return QVariantMap{};
            };
            const QString lan = "enp4s0";
            fake.respond = [&](const QDBusMessage &msg) {
                if (msg.member() == "Disconnect" && msg.path() == cable.path() && msg.interface() == dev) {
                    fake.devices[cable][dev]["State"] = 30u;
                    fake.devices[cable][dev]["Autoconnect"] = false;
                    return msg.createReply();
                }
                const auto args = msg.arguments();
                if (msg.interface() == "org.freedesktop.DBus.Properties" && msg.member() == "Set"
                    && msg.signature() == "ssv" &&
                    ((msg.path() == cable.path() && args[0] == dev && args[1] == "Autoconnect") ||
                     (msg.path() == manager.path() && args[0] == nm && args[1] == "WirelessEnabled"))) {
                    fake.devices[Path(msg.path())][args[0].toString()][args[1].toString()] =
                        args[2].value<QDBusVariant>().variant();
                    return msg.createReply();
                }
                return msg.createErrorReply(QDBusError::AccessDenied, "Unexpected adapter operation");
            };
            QVERIFY(link(lan)["primary"].toBool() && link(lan)["enabled"].toBool());
            QVERIFY(link(lan)["canToggle"].toBool() && !link("unmanaged")["canToggle"].toBool());
            wifi.setAdapterEnabled("missing", true);
            wifi.setAdapterEnabled("unmanaged", true);
            QVERIFY(!wifi.busy());
            wifi.setAdapterEnabled(lan, false);
            QTRY_VERIFY(!wifi.busy() && !wifi.wired() && !link(lan)["enabled"].toBool());
            QVERIFY(fake.actions.contains("Disconnect " + cable.path()));
            for (const auto &action : fake.actions) QVERIFY(action.endsWith(" " + cable.path()));
            QVERIFY(!fake.devices[cable][dev]["Autoconnect"].toBool());
            QVERIFY(wifi.enabled() && link("wlan0")["enabled"].toBool());

            fake.devices[cable][dev]["State"] = 20u;
            fake.devices[cable][dev + ".Wired"]["Carrier"] = false;
            wifi.refresh();
            QTRY_VERIFY(!wifi.m_loading);
            QVERIFY(link(lan)["canToggle"].toBool());
            fake.actions.clear();
            wifi.setAdapterEnabled(lan, true);
            QTRY_VERIFY(!wifi.busy() && link(lan)["enabled"].toBool());
            QVERIFY(link(lan)["status"].toString().contains("cable", Qt::CaseInsensitive));
            QVERIFY(!wifi.wired() && wifi.enabled());
            QCOMPARE(fake.actions, QStringList({"Set " + cable.path()}));
            QVERIFY(fake.devices[cable][dev]["Autoconnect"].toBool());

            fake.actions.clear();
            wifi.setAdapterEnabled("wlan0", false);
            QTRY_VERIFY(!wifi.busy() && !wifi.enabled());
            QVERIFY(!link("wlan0")["enabled"].toBool() && link(lan)["enabled"].toBool());
            wifi.setAdapterEnabled("wlan0", true);
            QTRY_VERIFY(!wifi.busy() && wifi.enabled());
            QCOMPARE(fake.actions, QStringList({"Set " + manager.path(), "Set " + manager.path()}));
            QVERIFY(link(lan)["enabled"].toBool());
        });
    }

    void independentRadiosAndDeniedSwitch() {
        const Path usb("/Devices/8");
        all[usb][dev] = {{"Managed", true}, {"State", 30u}, {"Interface", "wlan1"}, {"DeviceType", 2u}};
        all[usb][radio] = {{"LastScan", qint64(128)}};
        privateBus([&](QuickWifi &wifi, FakeManager &fake, QDBusConnection &) {
            QSignalSpy notices(&wifi, &QuickWifi::notice);
            wifi.setAdapterEnabled("wlan0", false);
            QTRY_VERIFY(!wifi.busy());
            QCOMPARE(notices.size(), 1);
            QVERIFY(wifi.enabled());
            QCOMPARE(wifi.adapterId(), "wlan0");
            fake.respond = [&](const QDBusMessage &msg) {
                const auto args = msg.arguments();
                if (msg.member() != "Set" || msg.path() != nic.path() || args.size() != 3 ||
                    args[0] != dev || args[1] != "Autoconnect")
                    return msg.createErrorReply(QDBusError::InvalidArgs, "Unexpected operation");
                fake.devices[nic][dev]["Autoconnect"] = args[2].value<QDBusVariant>().variant();
                return msg.createReply();
            };
            wifi.setAdapterEnabled("wlan0", false);
            QTRY_COMPARE(wifi.adapterId(), "wlan1");
            QVERIFY(wifi.enabled() && wifi.canScan());
            QVERIFY(!fake.devices[nic][dev]["Autoconnect"].toBool());
            QVERIFY(fake.devices[manager][nm]["WirelessEnabled"].toBool());
            QCOMPARE(fake.actions, QStringList({"Set /Devices/2", "Set /Devices/2"}));
        });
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
        wifi.setAdapterEnabled(wifi.adapterId(), false);
        wifi.disconnectWifi();
        QVERIFY(!wifi.busy() && !wifi.scanning() && !wifi.m_loading);
        QVERIFY(updates.isEmpty());
    }
};

QTEST_GUILESS_MAIN(QuickWifiTest)
#include "QuickWifiTest.moc"
