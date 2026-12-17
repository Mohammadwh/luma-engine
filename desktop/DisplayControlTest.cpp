#include "DisplayControl.h"

#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>
#include <sys/socket.h>
#include <unistd.h>

class DisplayControlTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    int server = -1;
    int client = -1;
    const QByteArray modes = " 1920,1080,60000 1920,1080,60000 1920,1080,59940 1280,720,60000";
    const QByteArray original = "\ncard0-DP-1 1920,1080,60000 100" + modes;
    const QByteArray updated = "\ncard0-DP-1 1280,720,60000 125" + modes;

    QByteArray request() {
        char bytes[256];
        auto n = ::recv(server, bytes, sizeof(bytes), 0);
        return n > 0 ? QByteArray(bytes, n) : QByteArray();
    }
    void reply(const QByteArray &data) {
        QCOMPARE(::send(server, data.constData(), data.size(), 0), data.size());
    }

  private slots:
    void initTestCase() {
        QVERIFY(dir.isValid());
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        qputenv("LUMA_PRIVATE_PREVIEW", "1");
        int pair[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair), 0);
        server = pair[0];
        client = pair[1];
    }
    void cleanupTestCase() { ::close(server); }

    void previewAndConfirm() {
        DisplayControl service;
        service.attach(client);
        QQuickView window;
        window.rootContext()->setContextProperty("lumaDisplays", &service);
        // Exercise a theme that uses a solid background before the wallpaper generator runs.
        const QVariantMap options{{"wallpaperMode", 1}};
        window.rootContext()->setContextProperty("lumaAppearance", QVariantMap{{"options", options}});
        window.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR) + "/DisplayPage.qml"));
        QCOMPARE(window.status(), QQuickView::Ready);
        auto *page = window.rootObject();
        QVERIFY(page);
        page->setWidth(660);
        window.show();
        QCOMPARE(request(), "LIST");
        reply("LIST" + original);
        QTRY_COMPARE(service.outputs().size(), 1);
        QTRY_COMPARE(page->property("mode").toString(), "1920,1080,60000");
        QVERIFY(!page->property("dirty").toBool());
        service.preview("card0-DP-1", "1280,720,60000", 300);
        service.preview("card0-DP-1", "1920,1080,144000", 100);
        service.preview("card9-DP-1", "1920,1080,60000", 100);
        QVERIFY(request().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(page, "chooseResolution", Q_ARG(QVariant, 1)));
        QCOMPARE(page->property("mode").toString(), "1280,720,60000");
        page->setProperty("selectedScale", 125);
        auto *apply = page->findChild<QObject *>("display-apply");
        QVERIFY(apply && apply->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
        QCOMPARE(request(), "PREVIEW card0-DP-1 1280,720,60000 125");
        reply("PREVIEW" + updated);
        QTRY_VERIFY(service.previewing());
        auto *confirm = page->findChild<QObject *>("display-confirm");
        QVERIFY(confirm);
        QTRY_VERIFY(confirm->property("visible").toBool());
        auto *revert = confirm->findChild<QObject *>("display-revert");
        QVERIFY(revert && QMetaObject::invokeMethod(revert, "clicked"));
        QCOMPARE(request(), "REVERT");
        reply("RESTORED" + original);
        QTRY_VERIFY(!service.previewing());
        QVERIFY(service.outputs().first().toMap()["preset"].toString().isEmpty());
        service.preview("card0-DP-1", "1280,720,60000", 125);
        QCOMPARE(request(), "PREVIEW card0-DP-1 1280,720,60000 125");
        reply("PREVIEW" + updated);
        QTRY_VERIFY(service.previewing());
        QTRY_VERIFY(confirm->property("visible").toBool());
        auto *keep = confirm->findChild<QObject *>("display-keep");
        QVERIFY(keep && QMetaObject::invokeMethod(keep, "clicked"));
        QCOMPARE(request(), "KEEP");
        reply("KEPT" + updated);
        QTRY_VERIFY(!service.previewing());
        QCOMPARE(service.outputs().first().toMap()["presetScale"].toInt(), 125);
        service.refresh();
        QCOMPARE(request(), "LIST");
        reply("LIST\ncard0-DP-1 1920,1080,60000 100 1920,1080,60000 1920,1080,60000");
        QTRY_VERIFY(!service.busy());
        QVERIFY(service.outputs().first().toMap()["preset"].toString().isEmpty());
    }
};

QTEST_MAIN(DisplayControlTest)
#include "DisplayControlTest.moc"
