#include "Notifications.h"

#include <QDBusArgument>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QtEndian>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {
const auto service = QStringLiteral("org.freedesktop.Notifications");
const auto path = QStringLiteral("/org/freedesktop/Notifications");
const QStringList actions{"default", "Open", "reply", "Reply"};

uint post(Notifications &server, int timeout, const QVariantMap &hints = {}, uint replace = 0) {
    return server.Notify("Chat", replace, "https://example.invalid/icon.svg", "Message", "سلام",
                         actions, hints, timeout);
}

QQuickItem *visibleItem(QQuickItem *parent, const QString &name) {
    if (!parent || !parent->isVisible()) return nullptr;
    if (parent->objectName() == name) return parent;
    for (auto *child : parent->childItems())
        if (auto *item = visibleItem(child, name))
            return item;
    return nullptr;
}
} // namespace

class NotificationsTest : public QObject {
    Q_OBJECT
  signals:
    void action(uint id, const QString &key);
    void closed(uint id, uint reason);

  public slots:
    void receiveAction(uint id, const QString &key) { emit action(id, key); }
    void receiveClosed(uint id, uint reason) { emit closed(id, reason); }

  private slots:
    void lifecycle() {
        Notifications server(QDBusConnection("unused"));
        QSignalSpy closes(&server, &Notifications::NotificationClosed);
        const auto id = post(server, 60);
        QVERIFY(id);
        QCOMPARE(post(server, 0, {}, id), id);
        QTest::qWait(100);
        QCOMPARE(server.popups().size(), 1);
        QVERIFY(server.popups().first().toMap()["icon"].toString().isEmpty());
        QCOMPARE(server.unread(), 1);
        server.markRead();
        QCOMPARE(server.unread(), 0);
        QVERIFY(server.popups().isEmpty());
        QCOMPARE(server.entries().size(), 1);
        QVERIFY(!server.invoke(id, "unknown"));
        QVERIFY(server.invoke(id));
        QVERIFY(server.popups().isEmpty());
        QCOMPARE(closes.takeFirst(), QVariantList({id, 2u}));
        const auto resident = post(server, 0, {{"resident", true}});
        QVERIFY(server.invoke(resident, "reply"));
        QCOMPARE(server.entries().size(), 1);
        server.CloseNotification(resident);
        QCOMPARE(closes.takeFirst(), QVariantList({resident, 3u}));

        const auto expiry = post(server, 100);
        server.setHovered(expiry, true);
        QTest::qWait(160);
        QCOMPARE(server.popups().size(), 1);
        server.markRead();
        QVERIFY(server.popups().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(closes.size(), 1, 1800);
        QCOMPARE(closes.takeFirst(), QVariantList({expiry, 1u}));
        const auto recent = server.entries().first().toMap();
        QVERIFY(recent["expired"].toBool());
        QVERIFY(recent["actions"].toList().isEmpty());
        QVERIFY(!recent["hasDefault"].toBool());
        QVERIFY(!server.invoke(expiry));
        server.dismiss(expiry);
        QVERIFY(closes.isEmpty());
        QVERIFY(server.entries().isEmpty());
    }

    void activateBody() {
        Notifications server(QDBusConnection("unused"));
        QSignalSpy focus(&server,&Notifications::activateApplication);
        QSignalSpy actionsSent(&server,&Notifications::ActionInvoked);
        QSignalSpy closedSent(&server,&Notifications::NotificationClosed);
        const QVariantMap hints{{"desktop-entry","org.telegram.desktop"}};
        const auto plainId = server.Notify("Telegram Desktop",0,{},"Message",{} ,{},hints,0);
        QVERIFY(server.popups().first().toMap().value("canFocus").toBool());
        QVERIFY(server.activate(plainId));
        QCOMPARE(focus.takeFirst(),QVariantList({"org.telegram.desktop","Telegram Desktop",false}));
        QVERIFY(actionsSent.isEmpty());
        QVERIFY(server.popups().isEmpty());

        const auto native = server.Notify("Chat",0,{},"Title",{},
            {"Open","Open","default","Read"},hints,0);
        QVERIFY(server.activate(native));
        QCOMPARE(focus.takeFirst(),QVariantList({"org.telegram.desktop","Chat",true}));
        QCOMPARE(actionsSent.takeFirst(),QVariantList({native,"default"}));
        const auto open = server.Notify("Mail",0,{},"Title",{},
            {"delete","Delete","View","View message"},{},0);
        QVERIFY(server.activate(open));
        QCOMPARE(focus.takeFirst(),QVariantList({"","Mail",true}));
        QCOMPARE(actionsSent.takeFirst(),QVariantList({open,"View"}));

        const auto noOpen = server.Notify("Mail",0,{},"Title",{},
            {"delete","Delete"},{{"desktop-entry","../../not-a-path"}},0);
        QVERIFY(server.activate(noOpen));
        QCOMPARE(focus.takeFirst(),QVariantList({"","Mail",false}));
        QVERIFY(actionsSent.isEmpty());
        const auto unsupported = server.Notify("fake; cmd",0,{},"Title",{},
            {"delete","Delete"},{{"desktop-entry","file:///tmp/a.desktop"}},0);
        QVERIFY(!server.activate(unsupported));
        QVERIFY(focus.isEmpty());
        QVERIFY(actionsSent.isEmpty());
        server.clear();

        const auto historyId = post(server,30,hints);
        QTRY_VERIFY(server.entries().first().toMap().value("expired").toBool());
        const auto closed = closedSent.count();
        QVERIFY(server.activate(historyId));
        QCOMPARE(focus.takeFirst(),QVariantList({"org.telegram.desktop","Chat",false}));
        QCOMPARE(closedSent.count(),closed);
        QVERIFY(actionsSent.isEmpty());
        QVERIFY(!server.activate(historyId));
        const auto persistent = post(server,0,{{"resident",true}});
        QVERIFY(server.activate(persistent));
        QVERIFY(server.popups().isEmpty());
        QCOMPARE(server.entries().size(),1);
        QCOMPARE(server.unread(),0);
    }

    void bannerArrival() {
        Notifications shell(QDBusConnection("unused"));
        shell.setDnd(false);
        QSignalSpy arrivals(&shell, &Notifications::bannerArrived);
        const auto id = post(shell, 0);
        QCOMPARE(arrivals.count(), 1);
        QCOMPARE(post(shell, 0, {}, id), id);
        shell.markRead();
        shell.dismiss(id);
        QCOMPARE(arrivals.count(), 1);

        shell.setDnd(true);
        post(shell, 0, {{"urgency", 2}});
        shell.setDnd(false);
        shell.setGameMode(true);
        post(shell, 0);
        shell.setGameMode(false);
        shell.clear();
        QCOMPARE(arrivals.count(), 1);

        // Transient banners still arrive even though the unread count stays zero.
        post(shell, 0, {{"transient", true}});
        QCOMPARE(shell.unread(), 0);
        QCOMPARE(arrivals.count(), 2);
    }

    void snoozeAndWake() {
        Notifications shell(QDBusConnection("unused"));
        shell.setDnd(false);
        QSignalSpy arrivals(&shell, &Notifications::bannerArrived);
        QSignalSpy closes(&shell, &Notifications::NotificationClosed);
        QSignalSpy invoked(&shell, &Notifications::ActionInvoked);
        const auto id = post(shell, 20);
        shell.setHovered(id, true);
        QVERIFY(!shell.snooze(id, 0));
        QVERIFY(!shell.snooze(id, -1));
        QVERIFY(!shell.snooze(id, 86400001));
        QVERIFY(shell.snooze(id, 120));
        shell.setHovered(id, false);
        QVERIFY(shell.entries().isEmpty());
        QVERIFY(shell.popups().isEmpty());
        QCOMPARE(shell.snoozed().size(), 1);
        QCOMPARE(shell.unread(), 0);
        QVERIFY(!shell.activate(id));
        QVERIFY(!shell.invoke(id, "reply"));
        const auto deadline = shell.snoozed().first().toMap().value("until");
        QVERIFY(deadline.isValid());
        QCOMPARE(shell.Notify("Chat",id,{},"Updated",{},actions,{},60), id);
        QCOMPARE(shell.snoozed().first().toMap().value("until"), deadline);
        QCOMPARE(arrivals.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(arrivals.count(), 2, 900);
        QVERIFY(shell.snoozed().isEmpty());
        QCOMPARE(shell.popups().size(), 1);
        QCOMPARE(shell.popups().first().toMap().value("summary").toString(), "Updated");
        QCOMPARE(shell.unread(), 1);
        QVERIFY(closes.isEmpty());
        QVERIFY(shell.invoke(id, "reply"));
        QCOMPARE(invoked.takeFirst(), QVariantList({id, QString("reply")}));
        QCOMPARE(closes.takeFirst(), QVariantList({id, 2u}));
        QVERIFY(!shell.wake(id));

        // An expired history card can be re-shown without reviving client actions.
        const auto expired = post(shell, 10);
        QTRY_COMPARE(closes.count(), 1);
        QVERIFY(shell.snooze(expired, 60000));
        QVERIFY(shell.wake(expired));
        QVERIFY(!shell.wake(expired));
        QCOMPARE(shell.popups().size(), 1);
        QVERIFY(shell.popups().first().toMap().value("expired").toBool());
        QVERIFY(!shell.invoke(expired));
        shell.CloseNotification(expired);
        QCOMPARE(shell.popups().size(), 1);
        QVERIFY(post(shell, 0, {}, expired) != expired);
        shell.dismiss(expired);
        QCOMPARE(closes.count(), 1);
        QVERIFY(invoked.isEmpty());
    }

    void snoozeCancellationAndPolicy() {
        Notifications shell(QDBusConnection("unused"));
        shell.setDnd(false);
        shell.configureBanners(5, 1);
        const auto transient = post(shell, 0, {{"transient", true}});
        QVERIFY(!shell.snooze(transient, 50));
        shell.dismiss(transient);
        const auto id = post(shell, 0);
        const auto other = post(shell, 0);
        QVERIFY(shell.snooze(id, 60));
        QVERIFY(shell.snooze(other, 60));
        QVERIFY(shell.snooze(other, 60000));
        shell.CloseNotification(id);
        post(shell, 0);
        shell.clear(false);
        QTest::qWait(100);
        QCOMPARE(shell.snoozed().size(), 1);
        QVERIFY(shell.entries().isEmpty() && shell.popups().isEmpty());
        QVERIFY(!shell.wake(id));
        shell.setDnd(true);
        QVERIFY(shell.wake(other));
        QCOMPARE(shell.unread(), 1);
        QVERIFY(shell.popups().isEmpty());
        shell.setDnd(false);
        shell.setGameMode(true);
        QVERIFY(shell.snooze(other, 500));
        QVERIFY(shell.wake(other));
        QVERIFY(shell.popups().isEmpty());
        const auto urgent = post(shell, 0, {{"urgency", 2}});
        QVERIFY(shell.snooze(urgent, 500));
        post(shell, 0, {{"urgency", 2}});
        QVERIFY(shell.wake(urgent));
        QCOMPARE(shell.popups().size(), 1);
        QCOMPARE(shell.popups().first().toMap().value("id").toUInt(), urgent);
        QVERIFY(shell.snooze(urgent, 500));
        shell.dismiss(urgent);
        QVERIFY(!shell.wake(urgent));
        QVERIFY(shell.snooze(other, 500));
        for (int i = 0; i < 48; ++i) post(shell, 0);
        QCOMPARE(shell.snoozed().size(), 1);
        QCOMPARE(shell.entries().size(), 39);
        shell.clear();
        QVERIFY(!shell.wake(other));
    }

    void snoozeControls() {
        Notifications shell(QDBusConnection("unused"));
        shell.setDnd(false);
        const auto id = QString::number(post(shell, 0));
        QQuickView view;
        view.rootContext()->setContextProperty("notifications", &shell);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(430, 554);
        const auto folder = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir();
        view.setSource(QUrl::fromLocalFile(folder.filePath("NotificationCenter.qml")));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto click = [&](const QString &name) {
            QTRY_VERIFY_WITH_TIMEOUT(visibleItem(view.contentItem(), name), 1000);
            QTest::qWait(35);
            auto *control = visibleItem(view.contentItem(), name);
            QVERIFY(control);
            const auto point = control->mapToScene(control->boundingRect().center()).toPoint();
            QTest::mouseClick(&view, Qt::LeftButton, {}, point);
        };
        click("snooze-notification-" + id);
        click("snooze-15-" + id);
        QTRY_COMPARE(shell.snoozed().size(), 1);
        QVERIFY(shell.entries().isEmpty());
        click("notifications-snoozed");
        click("wake-notification-" + id);
        QTRY_VERIFY(shell.snoozed().isEmpty());
        QCOMPARE(shell.entries().size(), 1);
        click("dismiss-notification-" + id);
        QVERIFY(shell.entries().isEmpty());
    }

    void gamingBanners() {
        Notifications shell(QDBusConnection("unused"));
        shell.setDnd(false);
        post(shell, 0);
        shell.setGameMode(true);
        QVERIFY(shell.popups().isEmpty());
        post(shell, 0);
        QCOMPARE(shell.entries().size(), 2);
        QVERIFY(shell.popups().isEmpty());
        post(shell, 0, {{"urgency", 2}});
        QCOMPARE(shell.popups().size(), 1);
        shell.setGameMode(false);
        QVERIFY(!shell.dnd());
        post(shell, 0);
        QCOMPARE(shell.popups().size(), 2);
        shell.setDnd(true);
        shell.setGameMode(true);
        post(shell, 0, {{"urgency", 2}});
        shell.setGameMode(false);
        QVERIFY(shell.dnd());
        QVERIFY(shell.popups().isEmpty());
        shell.setDnd(false);
    }

    void focusAndBounds() {
        Notifications shell(QDBusConnection("unused"));
        Notifications settings(QDBusConnection("unused"));
        post(shell, 0);
        settings.setDnd(true);
        QTRY_VERIFY(shell.dnd());
        Notifications restarted(QDBusConnection("unused"));
        QVERIFY(restarted.dnd());
        post(shell, 0);
        QVERIFY(shell.popups().isEmpty());
        QCOMPARE(shell.entries().size(), 2);
        settings.setDnd(false);
        QTRY_VERIFY(!shell.dnd());
        QVERIFY(shell.popups().isEmpty());
        shell.clear();
        post(shell, 40, {{"transient", true}});
        QVERIFY(shell.entries().isEmpty());
        QCOMPARE(shell.unread(), 0);
        QTRY_VERIFY(shell.popups().isEmpty());
        for (int i = 0; i < 55; ++i)
            post(shell, 0);
        QCOMPARE(shell.entries().size(), 40);
        QCOMPARE(shell.popups().size(), 3);
        shell.clear();
        QVERIFY(shell.popups().isEmpty());
        QVERIFY(shell.entries().isEmpty());
    }

    void captureToast() {
        Notifications shell(QDBusConnection("unused"));
        QSignalSpy saves(&shell, &Notifications::saveCapture);
        QSignalSpy external(&shell, &Notifications::ActionInvoked);
        QSignalSpy closed(&shell, &Notifications::NotificationClosed);
        QByteArray packet(13, Qt::Uninitialized);
        packet[0] = 'C';
        constexpr quint64 stamp = 1734598888677;
        qToBigEndian(stamp, packet.data() + 1);
        qToBigEndian(quint16(2), packet.data() + 9);
        qToBigEndian(quint16(1), packet.data() + 11);
        packet.append(QByteArray::fromHex("12fe42ffee88"));
        shell.captureResult("C");
        QVERIFY(shell.popups().isEmpty());
        shell.captureResult(packet);
        QCOMPARE(shell.popups().size(), 1);
        QVERIFY(shell.entries().isEmpty());
        QCOMPARE(shell.unread(), 0);
        const auto row = shell.popups().first().toMap();
        const auto id = row.value("id").toUInt();
        QVERIFY(row.value("capture").toBool());
        QVERIFY(row.value("summary").toString().contains("clipboard"));
        QVERIFY(row.value("hasDefault").toBool());
        const auto encoded = row.value("thumbnail").toString().section(',',1).toLatin1();
        const auto image = QImage::fromData(QByteArray::fromBase64(encoded),"PNG");
        QCOMPARE(image.size(),QSize(2,1));
        QCOMPARE(image.pixelColor(0,0), QColor("#12fe42"));
        QCOMPARE(image.pixelColor(1,0), QColor("#ffee88"));
        QVERIFY(!shell.invoke(id,"folder"));
        QVERIFY(shell.activate(id));
        QVERIFY(!shell.invoke(id));
        QCOMPARE(saves.count(),1);
        QCOMPARE(saves.first().first().toULongLong(),stamp);
        QVERIFY(shell.popups().isEmpty());
        QVERIFY(external.isEmpty());
        QVERIFY(closed.isEmpty());

        packet[0] = 'S';
        shell.captureResult(packet);
        auto saved = shell.popups().first().toMap();
        QVERIFY(saved.value("hasDefault").toBool());
        QCOMPARE(saved.value("actions").toList().size(),2);
        QVERIFY(saved.value("body").toString().contains("Pictures/Screenshots"));
        const auto savedId = saved.value("id").toUInt();
        // An ordinary D-Bus client cannot close, replace, or forge a local action.
        shell.CloseNotification(savedId);
        QCOMPARE(shell.popups().size(),1);
        auto other = post(shell,0,{{"capture",true},{"stamp",stamp}},savedId);
        QVERIFY(other != savedId);
        QVERIFY(!shell.popups().first().toMap().contains("capture"));
        shell.dismiss(other);
        shell.captureResult(packet.chopped(1));
        QCOMPARE(shell.popups().size(),1);
        QVERIFY(shell.popups().first().toMap().value("thumbnail").toString().isEmpty());
        QVERIFY(!shell.invoke(savedId));
        shell.clear();
        shell.setDnd(true);
        shell.captureResult(packet);
        QVERIFY(shell.popups().isEmpty());
        QVERIFY(shell.entries().isEmpty());
        shell.setDnd(false);
        shell.captureResult("F");
        QVERIFY(shell.popups().first().toMap().value("summary").toString().contains("Could not"));
        shell.dismiss(shell.popups().first().toMap().value("id").toUInt());
        QVERIFY(shell.popups().isEmpty());
    }

    void privateBus() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
            QSKIP("Private bus not available");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto stop = qScopeGuard([&] {
            QDBusConnection::disconnectFromBus("luma-notify-server");
            QDBusConnection::disconnectFromBus("luma-notify-client");
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) {
            if (daemon.readAllStandardError().contains("Operation not permitted"))
                QSKIP("Local D-Bus sockets unavailable");
            QFAIL("Private bus failed to start");
        }
        const auto address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto bus = QDBusConnection::connectToBus(address, "luma-notify-server");
        auto client = QDBusConnection::connectToBus(address, "luma-notify-client");
        QVERIFY(client.registerService(service));
        Notifications server(bus);
        QVERIFY(!server.start());
        QVERIFY(!server.available());
        QVERIFY(client.unregisterService(service));
        QTRY_VERIFY(server.available());
        QVERIFY(server.start());
        QVERIFY(client.connect(service, path, service, "ActionInvoked", this,
                               SLOT(receiveAction(uint,QString))));
        QVERIFY(client.connect(service, path, service, "NotificationClosed", this,
                               SLOT(receiveClosed(uint,uint))));
        QSignalSpy actionsSeen(this, &NotificationsTest::action);
        QSignalSpy closes(this, &NotificationsTest::closed);
        auto request = [&](const QString &method) {
            return QDBusMessage::createMethodCall(service, path, service, method);
        };
        QDBusPendingCallWatcher info(client.asyncCall(request("GetServerInformation"), 2000));
        QTRY_VERIFY(info.isFinished());
        QVERIFY2(!info.isError(), qPrintable(info.error().message()));
        QCOMPARE(info.reply().signature(), "ssss");
        QDBusPendingCallWatcher caps(client.asyncCall(request("GetCapabilities"), 2000));
        QTRY_VERIFY(caps.isFinished());
        QVERIFY(caps.reply().arguments().value(0).toStringList().contains("actions"));

        QDBusArgument pixels;
        pixels.beginStructure();
        pixels << 1 << 1 << 4 << true << 8 << 4 << QByteArray::fromHex("102030ff");
        pixels.endStructure();
        auto notify = request("Notify");
        notify << QString("Chat") << 0u << QString() << QString("New message")
               << QString("سلام") << actions
               << QVariantMap{{"image-data", QVariant::fromValue(pixels)}, {"urgency", uchar(2)}}
               << 0;
        QDBusPendingCallWatcher reply(client.asyncCall(notify, 2000));
        QTRY_VERIFY(reply.isFinished());
        QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
        const auto id = reply.reply().arguments().value(0).toUInt();
        QVERIFY(id);
        QCOMPARE(server.popups().size(), 1);
        const auto row = server.popups().first().toMap();
        QCOMPARE(row["body"].toString(), "سلام");
        QCOMPARE(row["urgency"].toInt(), 2);
        QVERIFY(row["icon"].toString().startsWith("data:image/png;base64,"));
        QVERIFY(server.invoke(id, "reply"));
        QTRY_COMPARE(actionsSeen.size(), 1);
        QCOMPARE(actionsSeen.first(), QVariantList({id, QString("reply")}));
        QTRY_COMPARE(closes.size(), 1);
        QCOMPARE(closes.first(), QVariantList({id, 2u}));

        const auto body = post(server,0);
        QVERIFY(server.activate(body));
        QTRY_COMPARE(actionsSeen.size(),2);
        QCOMPARE(actionsSeen.last(),QVariantList({body,"default"}));
        QTRY_COMPARE(closes.size(),2);
        const auto another = post(server, 0);
        QDBusPendingCallWatcher close(client.asyncCall(request("CloseNotification") << another, 2000));
        QTRY_VERIFY(close.isFinished());
        QVERIFY(!close.isError());
        QTRY_COMPARE(closes.size(), 3);
        QCOMPARE(closes.last(), QVariantList({another, 3u}));
        QVERIFY(server.popups().isEmpty());
    }
};

int main(int argc, char **argv) {
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    QGuiApplication app(argc, argv);
    NotificationsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "NotificationsTest.moc"
