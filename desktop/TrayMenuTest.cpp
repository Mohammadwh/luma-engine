#include "TrayMenu.h"
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

namespace {
QVariant node(int id, const QVariantMap &props, const QVariantList &children = {}) {
    QDBusArgument arg;
    arg.beginStructure();
    arg << id << props << children;
    arg.endStructure();
    return QVariant::fromValue(arg);
}

class TestItem final : public QDBusVirtualObject {
  public:
    QVariantList clicked;
    QVariantList fallback;
    bool enabled = false;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override {
        const auto args = m.arguments();
        if (m.interface() == "org.kde.StatusNotifierItem" && m.member() == "ContextMenu") {
            fallback = args;
            return bus.send(m.createReply());
        }
        if (m.interface() != "com.canonical.dbusmenu" || m.path() != "/Menu")
            return false;
        if (m.member() == "AboutToShow")
            return bus.send(m.createReply(QVariant(false)));
        if (m.member() == "GetLayout" && m.signature() == "iias") {
            const auto id = args.at(0).toInt();
            QVariantList children;
            if (!id) {
                children << node(1, {{"label", "_Open"}})
                         << node(2, {{"label", "Hidden"}, {"visible", false}})
                         << node(3, {{"label", "Mute"}, {"enabled", enabled},
                                     {"toggle-type", "checkmark"}, {"toggle-state", 1}})
                         << node(4, {{"type", "separator"}})
                         << node(5, {{"label", "Profile__1"}, {"children-display", "submenu"}});
            } else if (id == 5) {
                children << node(6, {{"label", "پیش‌فرض"}, {"toggle-type", "radio"}});
            }
            return bus.send(m.createReply(QVariantList{1u, node(id, {}, children)}));
        }
        if (m.member() == "Event" && m.signature() == "isvu") {
            if (args.at(1).toString() == "clicked")
                clicked = args;
            return bus.send(m.createReply());
        }
        return false;
    }
};
} // namespace

class TrayMenuTest : public QObject {
    Q_OBJECT
  private slots:
    void exportedMenu() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
            QSKIP("No private D-Bus daemon available");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto cleanup = qScopeGuard([&] {
            QDBusConnection::disconnectFromBus("tray-menu-fixture");
            QDBusConnection::disconnectFromBus("tray-menu-client");
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) {
            if (daemon.readAllStandardError().contains("Operation not permitted"))
                QSKIP("The test sandbox does not support a local D-Bus socket");
            QFAIL("Private D-Bus daemon failed to start");
        }
        const QString address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto server = QDBusConnection::connectToBus(address, "tray-menu-fixture");
        auto client = QDBusConnection::connectToBus(address, "tray-menu-client");
        TestItem app;
        QVERIFY(server.registerVirtualObject("/", &app, QDBusConnection::SubPath));
        QVariantMap item{{"service", server.baseService()}, {"path", "/Item"}, {"menu", "/Menu"},
                         {"title", "Demo"}};
        TrayMenu menu(client);
        QSignalSpy opened(&menu, &TrayMenu::opened);
        QSignalSpy dismissed(&menu, &TrayMenu::dismissed);
        menu.open(item, 123, 42);
        QCOMPARE(menu.itemId(), server.baseService() + "/Item");
        QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, 2500);
        const auto row = [&](int i) { return menu.entries().value(i).toMap(); };
        QCOMPARE(menu.entries().size(), 4);
        QCOMPARE(row(0).value("text").toString(), "Open");
        QVERIFY(!row(1).value("enabled").toBool());
        QVERIFY(row(1).value("checked").toBool());
        QVERIFY(row(2).value("separator").toBool());
        QCOMPARE(row(3).value("text").toString(), "Profile_1");
        menu.trigger(3); // disabled
        menu.trigger(4); // separator
        menu.trigger(2); // invisible
        QCOMPARE(dismissed.size(), 0);
        app.enabled = true;
        auto signal = QDBusMessage::createSignal("/Menu", "com.canonical.dbusmenu", "LayoutUpdated");
        signal << 2u << 0;
        QVERIFY(server.send(signal));
        QTRY_VERIFY_WITH_TIMEOUT(row(1).value("enabled").toBool(), 2000);
        menu.trigger(5);
        QTRY_VERIFY_WITH_TIMEOUT(!menu.busy(), 2000);
        QVERIFY(menu.canGoBack());
        QVERIFY(row(0).value("radio").toBool());
        QCOMPARE(row(0).value("text").toString(), "پیش‌فرض");
        menu.back();
        QTRY_VERIFY_WITH_TIMEOUT(!menu.busy(), 2000);
        QVERIFY(!menu.canGoBack());
        menu.trigger(1);
        QCOMPARE(dismissed.size(), 1);
        QVERIFY(menu.itemId().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(app.clicked.value(0).toInt(), 1, 2000);
        menu.open(item, 50, 50);
        menu.close(); // A late GetLayout response cannot reopen the popup.
        item["menu"] = "/NO_DBUSMENU";
        menu.open(item, 123, 42);
        QTRY_COMPARE_WITH_TIMEOUT(app.fallback, QVariantList({123, 42}), 2000);
        QCOMPARE(opened.size(), 1);
        QVERIFY(menu.entries().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TrayMenuTest)
#include "TrayMenuTest.moc"
