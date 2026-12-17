#include "FileManagerService.h"
#include "FileModel.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {
QQuickItem *findItem(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = findItem(child, name))
            return match;
    return nullptr;
}
} // namespace

class FileManagerServiceTest : public QObject {
    Q_OBJECT
  private slots:
    void arguments() {
        const QString local = "/tmp/فایل دانلود شده #1 %23.txt";
        const auto uri = QString::fromLatin1(QUrl::fromLocalFile(local).toEncoded());
        const auto planned = FileManagerService::requests("--show-items",
            {uri, "file://localhost/tmp/2.txt", uri, "file:///var/3.txt"}, true);
        QCOMPARE(planned.size(), 2);
        QCOMPARE(planned.first(), QStringList({"--show-items", local, "/tmp/2.txt"}));
        QCOMPARE(planned.last(), QStringList({"--show-items", "/var/3.txt"}));
        QCOMPARE(FileManagerService::requests("--files", {local}, false).first().last(), local);
        QCOMPARE(FileManagerService::requests("--files", {"file:///tmp"}, false).first(),
                 QStringList({"--files", "/tmp"}));
        for (const QString &bad : {"https://example.org/doc", "file://remote/tmp", "file:///a%00b",
                                   "file:relative", "file:///tmp/%xx", "/tmp", "file:///a#b"})
            QVERIFY(FileManagerService::requests("--show-items", {uri, bad}, true).isEmpty());
    }

    void selection() {
        QDir home = QDir::home();
        QVERIFY(home.mkdir("Downloads"));
        const QDir dir(home.filePath("Downloads"));
        for (int i = 0; i < 150; ++i)
            QVERIFY(QFile(dir.filePath(QString("File%1.txt").arg(i))).open(QIODevice::NewOnly | QIODevice::WriteOnly));
        const QString target = dir.filePath("zz فایل دانلود #1.txt");
        QVERIFY(QFile(target).open(QIODevice::NewOnly | QIODevice::WriteOnly));
        const QString dot = dir.filePath(".hidden");
        QVERIFY(QFile(dot).open(QIODevice::NewOnly | QIODevice::WriteOnly));
        FileModel model;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        const auto uri = QString::fromLatin1(QUrl::fromLocalFile(target).toEncoded());
        const auto args = FileManagerService::requests("--files", {uri}, false);
        QCOMPARE(args.first().first(), "--show-items");
        QVERIFY(model.revealItems(args.first().mid(1), false));
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(window->property("cursorIndex").toInt(), 150);
        QCOMPARE(model.entryPath(150), target);
        QVERIFY(window->property("one").toBool());
        auto *list = findItem(window->contentItem(), "files-list");
        QVERIFY(list);
        auto displayed = [&] {
            auto *entry = findItem(window->contentItem(), "files-entry-150");
            return entry && entry->isVisible() && list->contains(entry->mapToItem(list, entry->boundingRect().center()));
        };
        QTRY_VERIFY_WITH_TIMEOUT(displayed(), 1400);
        QVERIFY(model.revealItems({dot}, true));
        QTRY_VERIFY(window->property("dialogOpen").toBool());
        QCOMPARE(model.entryPath(window->property("cursorIndex").toInt()), dot);
        QVERIFY(!FileModel().showHidden());
    }

    void busMethods() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
            QSKIP("No private D-Bus daemon available");
        QProcess daemon;
        daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        const auto stop = qScopeGuard([&] {
            QDBusConnection::disconnectFromBus("luma-test-service");
            QDBusConnection::disconnectFromBus("luma-test-client");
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
        auto server = QDBusConnection::connectToBus(address, "luma-test-service");
        auto client = QDBusConnection::connectToBus(address, "luma-test-client");
        QList<QStringList> launched;
        FileManagerService service(server, [&](const QStringList &arguments) {
            launched.append(arguments);
            return true;
        });
        QVERIFY(service.publish());
        FileManagerService competing(client);
        QVERIFY(!competing.publish());
        auto call = [&](const QString &method, const QString &uri, bool accepted) {
            auto request = QDBusMessage::createMethodCall("org.freedesktop.FileManager1",
                "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", method);
            request << QStringList{uri} << QString();
            QDBusPendingCallWatcher reply(client.asyncCall(request, 2000));
            QTRY_VERIFY(reply.isFinished());
            QCOMPARE(reply.isError(), !accepted);
        };
        call("ShowItems", "file:///tmp/a%20b.txt", true);
        call("ShowFolders", "file:///tmp", true);
        call("ShowItemProperties", "file:///tmp/a%20b.txt", true);
        call("ShowItems", "https://example.org", false);
        QCOMPARE(launched.size(), 3);
        QCOMPARE(launched[0], QStringList({"--show-items", "/tmp/a b.txt"}));
        QCOMPARE(launched[1], QStringList({"--files", "/tmp"}));
        QCOMPARE(launched[2], QStringList({"--show-properties", "/tmp/a b.txt"}));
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
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    FileManagerServiceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "FileManagerServiceTest.moc"
