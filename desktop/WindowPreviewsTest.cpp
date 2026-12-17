#include "WindowPreviews.h"
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>
#include <QtEndian>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

// Synthetic RGBA packets only. There is no connection to a user session.
class WindowPreviewsTest final : public QObject {
    Q_OBJECT
    std::unique_ptr<WindowPreviews> previews;
    int server = -1;

    static QByteArray message(quint32 key) {
        QByteArray packet(5, 'V');
        qToBigEndian(key, packet.data() + 1);
        return packet;
    }
    static QByteArray frame(quint32 key, quint16 width, quint16 height) {
        auto packet = message(key);
        packet.resize(9);
        qToBigEndian(width, packet.data() + 5);
        qToBigEndian(height, packet.data() + 7);
        packet += QByteArray::fromHex("123456ff").repeated(width * height);
        return packet;
    }
    void deliver(const QByteArray &packet) {
        QCOMPARE(::send(server, packet.constData(), packet.size(), MSG_NOSIGNAL), packet.size());
    }
    QByteArray next() {
        char bytes[16];
        const auto n = ::recv(server, bytes, sizeof(bytes), MSG_DONTWAIT);
        return n > 0 ? QByteArray(bytes, n) : QByteArray();
    }
    void expectRequest(quint32 key) {
        QByteArray packet;
        QVERIFY(QTest::qWaitFor([&] {
            if (packet.isEmpty())
                packet = next();
            return !packet.isEmpty();
        }, 1500));
        QCOMPARE(packet, message(key));
    }
    static QQuickItem *find(QQuickItem *root, const QString &name) {
        if (root->objectName() == name)
            return root;
        for (auto *child : root->childItems())
            if (auto *match = find(child, name))
                return match;
        return nullptr;
    }

  private slots:
    void init() {
        int pair[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_DGRAM, 0, pair), 0);
        server = pair[0];
        qputenv("LUMA_PREVIEW_FD", QByteArray::number(pair[1]));
        const int fd = WindowPreviews::takeSocket();
        QCOMPARE(fd, pair[1]);
        QVERIFY(!qEnvironmentVariableIsSet("LUMA_PREVIEW_FD"));
        QVERIFY(::fcntl(fd, F_GETFD) & FD_CLOEXEC);
        QVERIFY(::fcntl(fd, F_GETFL) & O_NONBLOCK);
        previews = std::make_unique<WindowPreviews>(fd);
    }
    void cleanup() {
        previews.reset();
        if (server >= 0)
            ::close(server);
        server = -1;
    }

    void qmlDeliveryAndCancellation() {
        QQmlEngine engine;
        engine.addImageProvider("lumawindows", previews->createProvider());
        engine.rootContext()->setContextProperty("windowPreviews", previews.get());
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            Image {
                cache: false
                source: windowPreviews.frames[4294967294] || ""
                readonly property bool loaded: status === Image.Ready
                Component.onCompleted: windowPreviews.show([4294967294])
            }
        )", {});
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> item(component.create());
        QVERIFY(item);
        expectRequest(0xfffffffe);
        deliver(frame(0xfffffffe, 208, 128));
        QTRY_VERIFY(item->property("loaded").toBool());
        QCOMPARE(item->property("implicitWidth").toInt(), 208);
        QCOMPARE(item->property("implicitHeight").toInt(), 128);
        previews->show({});
        QCOMPARE(next(), "C");
        QVERIFY(previews->frames().isEmpty());
        QTRY_VERIFY(item->property("source").toUrl().isEmpty());
        deliver(frame(0xfffffffe, 2, 1));
        QTest::qWait(410);
        QVERIFY(previews->frames().isEmpty());
        QVERIFY(next().isEmpty());
    }

    void refreshAndEviction() {
        std::unique_ptr<QQuickImageProvider> provider(previews->createProvider());
        QVERIFY(provider->flags().testFlag(QQuickImageProvider::ForceAsynchronousImageLoading));
        QSignalSpy changes(previews.get(), &WindowPreviews::framesChanged);
        previews->show({7, 7});
        previews->show({7});
        QCOMPARE(next(), message(7));
        QVERIFY(next().isEmpty());
        const auto pixels = frame(7, 4, 2);
        deliver(pixels);
        QTRY_COMPARE(changes.size(), 1);
        const auto token = previews->frames().value("7").toUrl().path().mid(1);
        QSize size;
        const auto image = provider->requestImage(token, &size, QSize(2, 1));
        QCOMPARE(size, QSize(4, 2));
        QCOMPARE(image.size(), QSize(2, 1));
        QCOMPARE(image.pixelColor(0, 0), QColor(0x12, 0x34, 0x56));
        expectRequest(7);
        deliver(pixels);
        expectRequest(7);
        QCOMPARE(changes.size(), 1); // Identical pixels reuse the previous texture.
        auto update = pixels;
        update[9] = 'z';
        deliver(update);
        QTRY_COMPARE(changes.size(), 2);
        const auto replacement = previews->frames().value("7").toUrl().path().mid(1);
        QVERIFY(token != replacement);
        QVERIFY(provider->requestImage(token, nullptr, {}).isNull());
        QCOMPARE(provider->requestImage(replacement, nullptr, {}).pixelColor(0, 0).red(), 122);
        expectRequest(7);
        deliver(frame(7, 0, 0));
        QTRY_COMPARE(changes.size(), 3);
        QVERIFY(previews->frames().isEmpty());
        QVERIFY(provider->requestImage(replacement, nullptr, {}).isNull());
    }

    void rejectMalformedOrUnrequestedFrames() {
        previews->show({34});
        QCOMPARE(next(), message(34));
        deliver(frame(35, 1, 1));
        deliver(frame(34, 2, 2).chopped(1));
        deliver(frame(34, 209, 1));
        deliver(frame(34, 0, 1));
        deliver(frame(34, 1, 1) + "x");
        QTest::qWait(50);
        QVERIFY(previews->frames().isEmpty());
        deliver(frame(34, 1, 1));
        QTRY_VERIFY(previews->frames().contains("34"));
        previews->show({41});
        QVERIFY(previews->frames().isEmpty());
        QCOMPARE(next(), "C");
        QCOMPARE(next(), message(41));
    }

    void boundedRequestsAndNoSocket() {
        previews->show({-1, 0, 2.5, 4294967296.0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
        for (int key = 1; key <= 8; ++key)
            QCOMPARE(next(), message(key));
        QVERIFY(next().isEmpty());
        WindowPreviews unavailable(WindowPreviews::takeSocket());
        unavailable.show({42});
        QVERIFY(unavailable.frames().isEmpty());
    }

    void largerFramesAndSmallSocketFallback() {
        previews->setRefreshMode(2);
        previews->show({42}, 2048, 1080);
        QCOMPARE(next(), frame(42, 640, 400).first(9));
        int capacity = 1024 * 1024;
        socklen_t length = sizeof(capacity);
        ::setsockopt(server, SOL_SOCKET, SO_SNDBUF, &capacity, length);
        QCOMPARE(::getsockopt(server, SOL_SOCKET, SO_SNDBUF, &capacity, &length), 0);
        const int w = capacity >= 1024009 + 4096 ? 640 : 224;
        const int h = w == 640 ? 400 : 114;
        deliver(frame(42, w, h));
        QTRY_VERIFY(previews->frames().contains("42"));
        std::unique_ptr<QQuickImageProvider> provider(previews->createProvider());
        const auto token = previews->frames().value("42").toString().mid(QString("image://lumawindows/").size());
        QCOMPARE(provider->requestImage(token, nullptr, {}).size(), QSize(w, h));
        previews->show({42}, 560, 330);
        QCOMPARE(next(), "C");
        QCOMPARE(next(), frame(42, 560, 330).first(9));
        deliver(frame(42, 208, 117));
        QTRY_VERIFY(provider->requestImage(token, nullptr, {}).isNull());
        QVERIFY(previews->frames().contains("42"));
    }

    void snapshotsAndReturnToLive() {
        previews->setRefreshMode(2);
        previews->show({11, 12});
        QCOMPARE(next(), message(11));
        QCOMPARE(next(), message(12));
        deliver(frame(11, 7, 4));
        deliver(frame(12, 0, 0));
        QTRY_VERIFY(previews->frames().contains("11"));
        QTest::qWait(480);
        QVERIFY(next().isEmpty());
        previews->show({12, 13});
        QCOMPARE(next(), "C");
        QCOMPARE(next(), message(13));
        QVERIFY(previews->frames().isEmpty());
        deliver(frame(13, 3, 3));
        QTRY_VERIFY(previews->frames().contains("13"));
        previews->setRefreshMode(0);
        expectRequest(12);
        expectRequest(13);
    }

    void presentationModes() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData(R"(import QtQuick
            QtObject {
                property var options: ({previewStyle:1, previewLimit:2})
                property string popup: "preview"
                property string selectedGroup: "browser"
                property int selectedWindow: 0
                property int taskCenter: 120
                property int action: 0
                property var tasks: [{app:"browser", label:"Browser", windows:[
                    {key:13, title:"Projects", active:true},
                    {key:15, title:"Weather", minimized:true},
                    {key:19, title:"Notes"}
                ]}]
                function previewHover(app, inside, card) {}
                function taskAction(id,close) { action = close ? -id : id }
                function taskMenu(app,x,key) { action = key+100 }
                function toggle(panel) { action = 200 }
            })", {});
        std::unique_ptr<QObject> desk(mock.create());
        QVERIFY2(desk, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("desk", desk.get());
        engine.rootContext()->setContextProperty("lumaAppearance", desk.get());
        engine.rootContext()->setContextProperty("windowPreviews", previews.get());
        engine.addImageProvider("lumawindows", previews->createProvider());
        QQuickView view(&engine, nullptr);
        view.setResizeMode(QQuickView::SizeViewToRootObject);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/TaskPreviews.qml")));
        QCOMPARE(view.status(), QQuickView::Ready);
        auto *panel = view.rootObject();
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto item = [&](const QString &name) { return find(panel, name); };
        const auto click = [&](const QString &name, Qt::MouseButton button = Qt::LeftButton) {
            auto *target = item(name);
            if (!target || !target->isVisible()) return false;
            const auto position = target->mapToScene(target->boundingRect().center()).toPoint();
            QTest::mouseClick(&view, button, {}, position);
            return true;
        };
        QCOMPARE(panel->property("listMode").toBool(), true);
        QCOMPARE(panel->property("pages").toInt(), 2);
        QVERIFY(next().isEmpty()); // list-only mode must not capture anything
        QVERIFY(click("preview-window-15"));
        QCOMPARE(desk->property("action").toInt(), 15);
        QVERIFY(click("preview-close-13"));
        QCOMPARE(desk->property("action").toInt(), -13);
        QVERIFY(click("preview-window-15", Qt::RightButton));
        QCOMPARE(desk->property("action").toInt(), 115);
        QVERIFY(click("preview-next"));
        QTRY_VERIFY(item("preview-window-19"));
        QVERIFY(click("preview-window-19", Qt::MiddleButton));
        QCOMPARE(desk->property("action").toInt(), -19);
        QVERIFY(next().isEmpty());

        QVERIFY(desk->setProperty("selectedWindow", 15));
        QVERIFY(desk->setProperty("options", QVariantMap{{"previewStyle",2}, {"previewThreshold",3},
            {"previewSizing",1}, {"previewWidth",180}, {"previewHeight",90}, {"previewClose",2},
            {"previewMiddle",false}}));
        QTRY_COMPARE(panel->property("page").toInt(), 0);
        QTRY_VERIFY(!panel->property("listMode").toBool());
        QTRY_VERIFY(item("preview-image-15"));
        QTRY_COMPARE(item("preview-image-15")->size(), QSizeF(180,90));
        QVERIFY(!item("preview-close-15")->isVisible());
        QVERIFY(click("preview-window-15", Qt::MiddleButton));
        QCOMPARE(desk->property("action").toInt(), -19);
        expectRequest(15);
        deliver(frame(15, 8, 6));
        QTRY_VERIFY(previews->frames().contains("15"));
        QVERIFY(desk->setProperty("selectedWindow", 0));
        QTRY_VERIFY(panel->property("listMode").toBool());
        QTRY_VERIFY(previews->frames().isEmpty());
        QCOMPARE(next(), "C");

        QVERIFY(desk->setProperty("options", QVariantMap{{"previewScale",60}, {"barEdge",2}}));
        QTRY_COMPARE(panel->property("columns").toInt(), 1);
        QTRY_VERIFY(!panel->property("listMode").toBool());
        QTRY_VERIFY(item("preview-image-13"));
        QTRY_COMPARE(item("preview-image-13")->size(), QSizeF(133,74));
        QVERIFY(desk->setProperty("options", QVariantMap{{"previewLayout",3}, {"previewScale",60}}));
        if (panel->property("screenWidth").toInt() >= 314)
            QTRY_COMPARE(panel->property("columns").toInt(), 2);
        QVERIFY(panel->implicitWidth() <= panel->property("screenWidth").toInt());
        QVERIFY(panel->implicitHeight() <= panel->property("screenHeight").toInt());
        QVERIFY(desk->setProperty("popup", QString()));
        QTRY_VERIFY(panel->property("keys").toString().isEmpty());
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QML_DISABLE_DISK_CACHE", "1");
    QGuiApplication app(argc, argv);
    WindowPreviewsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "WindowPreviewsTest.moc"
