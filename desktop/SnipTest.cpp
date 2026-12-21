#include "SnipLens.h"
#include <QFile>
#include <QRegularExpression>
#include <QPainter>
#include <QThread>
#include <cstdio>
#include <QGuiApplication>
#include <QBuffer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>

class TestFrame final : public QQuickImageProvider {
  public:
    TestFrame() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override {
        QImage image(1000, 750, QImage::Format_RGBA8888);
        image.fill(Qt::white);
        if (size)
            *size = image.size();
        return image;
    }
};

class ToastBus final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap options MEMBER options NOTIFY changed)
    Q_PROPERTY(QString popup MEMBER popup CONSTANT)
  public:
    QVariantMap options;
    QString popup;
    QString action;
    uint dismissed = 0;
    Q_INVOKABLE bool invoke(uint id, const QString &key) {
        if (id != 8) return false;
        action = key;
        return true;
    }
    Q_INVOKABLE void dismiss(uint id) { dismissed = id; }
    Q_INVOKABLE void setHovered(uint, bool) {}
  signals:
    void changed();
};

class SnipTest : public QObject {
    Q_OBJECT
  private slots:
    void screenshotCard() {
        ToastBus bus;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("notifications",&bus);
        engine.rootContext()->setContextProperty("desk",&bus);
        engine.rootContext()->setContextProperty("lumaAppearance",&bus);
        QQuickView view(&engine,nullptr);
        QImage sample(80,50,QImage::Format_RGB32);
        sample.fill(Qt::cyan);
        QBuffer image;
        QVERIFY(image.open(QIODevice::WriteOnly));
        QVERIFY(sample.save(&image,"PNG"));
        const auto uri = "data:image/png;base64," + QString::fromLatin1(image.data().toBase64());
        const QVariantMap data{{"app","Snipping Tool"},{"capture",true},{"id",8},{"hasDefault",true},
            {"summary","Screenshot copied to clipboard"},{"body","Saved in Pictures/Screenshots"},
            {"time","09:20"},{"thumbnail",uri},{"actions",QVariantList{}}};
        view.setInitialProperties({{"modelData",data},{"toast",true}});
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(374,340);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/NotificationCard.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto *thumb = root->findChild<QQuickItem *>("capture-thumbnail");
        QVERIFY(thumb);
        QTRY_COMPARE(thumb->property("status").toInt(),1);
        QTRY_VERIFY(thumb->height() > 0 && thumb->isVisible());
        const auto point = thumb->mapToScene(thumb->boundingRect().center()).toPoint();
        QTest::mouseClick(&view,Qt::LeftButton,{},point);
        QTRY_COMPARE(bus.action,QString("default"));
        bus.action.clear();
        bus.options["toastPrivate"] = true;
        emit bus.changed();
        QTRY_VERIFY(!thumb->isVisible());
        QVERIFY(thumb->property("source").toUrl().isEmpty());
        QTest::mouseClick(&view,Qt::LeftButton,{},point);
        QVERIFY(bus.action.isEmpty());
        auto *close = root->findChild<QQuickItem *>("dismiss-notification-8");
        QVERIFY(close && close->isVisible());
        QTest::mouseClick(&view,Qt::LeftButton,{},close->mapToScene(close->boundingRect().center()).toPoint());
        QTRY_COMPARE(bus.dismissed,8u);
    }

    void lensErrors() {
        QImage sample(320, 180, QImage::Format_RGB32);
        sample.fill(Qt::white);
        SnipLens unavailable(sample, {});
        unavailable.scan(sample.rect());
        QVERIFY(!unavailable.busy());
        QVERIFY(unavailable.text().isEmpty());
        QVERIFY(unavailable.message().contains("tesseract-data-fas"));
        unavailable.scan({-1, 0, 20, 20});
        QVERIFY(unavailable.message().contains("larger"));

        SnipLens delayed(sample, QCoreApplication::applicationFilePath(), 150);
        delayed.scan(sample.rect());
        QTRY_VERIFY(!delayed.busy());
        QVERIFY(delayed.message().contains("timed out"));
        delayed.scan(sample.rect());
        delayed.reset();
        QVERIFY(!delayed.busy());
        QTest::qWait(175);
        QVERIFY(delayed.text().isEmpty() && delayed.message().isEmpty());
    }

    void lensLocalModel() {
        if (QStandardPaths::findExecutable("tesseract").isEmpty())
            QSKIP("Optional OCR models not installed");
        QImage sample(700, 190, QImage::Format_RGB32);
        sample.fill(Qt::black);
        QPainter painter(&sample);
        QFont font(QStringLiteral("DejaVu Sans"));
        font.setPixelSize(48);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(QRect(0, 0, 700, 95), Qt::AlignCenter, "LUMA DESKTOP");
        painter.drawText(QRect(0, 95, 700, 95), Qt::AlignCenter, QStringLiteral("سلام دنیا"));
        painter.end();
        SnipLens lens(sample);
        lens.scan(sample.rect());
        QTRY_VERIFY_WITH_TIMEOUT(!lens.busy(), 10000);
        if (lens.message().contains("tesseract-data-"))
            QSKIP("The bilingual OCR test requires both fas and eng");
        QVERIFY2(lens.text().contains("LUMA", Qt::CaseInsensitive), qPrintable(lens.message()));
        QVERIFY(lens.text().contains(QRegularExpression(QStringLiteral("[\\x{0600}-\\x{06ff}]"))));
    }

    void capture_data() {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QRect>("expected");
        QTest::newRow("recognize, reselect and edit") << QString("lens") << QRect();
        QTest::newRow("cancel OCR") << QString("lens-cancel") << QRect();
        QTest::newRow("forward") << QString("forward") << QRect(100, 200, 500, 300);
        QTest::newRow("reverse") << QString("reverse") << QRect(100, 200, 500, 300);
        QTest::newRow("interrupted grab then retry") << QString("retry") << QRect(100, 200, 500, 300);
        QTest::newRow("edges") << QString("edges") << QRect(100, 200, 900, 550);
        QTest::newRow("full") << QString("full") << QRect(0, 0, 1000, 750);
        QTest::newRow("escape") << QString("escape") << QRect();
        QTest::newRow("right click") << QString("cancel") << QRect();
        QTest::newRow("record after reselect") << QString("video") << QRect(100, 200, 501, 301);
        QTest::newRow("record full screen") << QString("video-full") << QRect(0, 0, 1000, 750);
        QTest::newRow("cancel before start") << QString("video-cancel") << QRect();
        QTest::newRow("back to screenshot") << QString("switch") << QRect(100, 200, 500, 300);
        QTest::newRow("missing ffmpeg") << QString("unavailable") << QRect(100, 200, 500, 300);
    }

    void capture() {
        QFETCH(QString, action);
        QFETCH(QRect, expected);
        QImage image(1000, 750, QImage::Format_RGB32);
        image.fill(Qt::white);
        SnipLens lens(image, QCoreApplication::applicationFilePath());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaLens", &lens);
        QSignalSpy quit(&engine, &QQmlEngine::quit);
        engine.addImageProvider("snip", new TestFrame);
        engine.rootContext()->setContextProperty("framePixels", QSize(1000, 750));
        engine.rootContext()->setContextProperty("recorderAvailable", action != "unavailable");
        QQuickView view(&engine, nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(800, 600); // 125% scale
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Snip.qml")));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.isActive());
        auto *root = view.rootObject();
        QVERIFY(root);
        auto click = [&](const char *name) {
            auto *button = root->findChild<QQuickItem *>(QString::fromLatin1(name));
            QVERIFY(button);
            QTRY_VERIFY(button->isVisible() && button->width() > 0 && button->isEnabled());
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                              button->mapToScene(button->boundingRect().center()).toPoint());
        };
        auto drag = [&](QPoint p, QPoint q) {
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, p);
            QTest::mouseMove(&view, q);
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, q);
        };
        const QPoint start(80, 160), end(480, 400);
        QVERIFY(!root->property("videoMode").toBool());
        // A click with no drag must not put a zero-sized image on the clipboard.
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, start);
        QCOMPARE(quit.count(), 0);
        if (action.startsWith("lens")) {
            click("snip-lens");
            QVERIFY(root->property("lensMode").toBool());
            QTest::keyClick(&view, Qt::Key_A, Qt::ControlModifier);
            QVERIFY(lens.busy());
            if (action == "lens-cancel") {
                QTest::keyClick(&view, Qt::Key_Escape);
                QVERIFY(root->property("copiedText").toString().isEmpty());
            } else {
                click("lens-again");
                QVERIFY(!lens.busy());
                QVERIFY(!root->property("hasArea").toBool());
                QTest::keyClick(&view, Qt::Key_S);
                QVERIFY(!root->property("lensMode").toBool());
                QTest::keyClick(&view, Qt::Key_T);
                drag(end, start);
                QTRY_VERIFY(!lens.busy());
                QCOMPARE(quit.count(), 0);
                auto *editor = root->findChild<QQuickItem *>("lens-editor");
                QVERIFY(editor && editor->isVisible());
                QCOMPARE(editor->property("text").toString(), QStringLiteral("سلام\nHello"));
                const auto edited = QStringLiteral("Persian + فارسی");
                QVERIFY(editor->setProperty("text", edited));
                click("lens-copy");
                QCOMPARE(root->property("copiedText").toString(), edited);
            }
        } else if (action == "full") {
            click("snip-full");
        } else if (action == "retry") {
            // A transient input grab can interrupt the drag over a menu. The
            // same frozen frame must still be available for a second drag.
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, start);
            QTest::mouseMove(&view, QPoint(210, 255));
            QVERIFY(root->property("dragging").toBool());
            QVERIFY(view.mouseGrabberItem());
            view.mouseGrabberItem()->ungrabMouse();
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, QPoint(210, 255));
            QTest::mouseMove(&view, QPoint(400, 320));
            QCoreApplication::processEvents();
            QCOMPARE(quit.count(), 0);
            QVERIFY(!root->property("dragging").toBool());
            QVERIFY(!root->property("hasArea").toBool());
            QVERIFY(root->property("selection").toRect().isEmpty());
            drag(start, end);
        } else if (action == "cancel") {
            QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, start);
        } else if (action == "unavailable") {
            click("snip-video");
            auto *hint = root->findChild<QQuickItem *>("snip-hint");
            QVERIFY(hint && hint->isVisible());
            QCOMPARE(hint->property("text").toString(), QString("Recording unavailable"));
            QTest::keyClick(&view, Qt::Key_A, Qt::ControlModifier);
            drag(start, end);
            QTest::keyClick(&view, Qt::Key_Return);
            QCOMPARE(quit.count(), 0);
            QVERIFY(!root->property("hasArea").toBool());
            QTest::keyClick(&view, Qt::Key_S);
            QVERIFY(!root->property("videoMode").toBool());
            drag(start, end);
        } else if (action.startsWith("video") || action == "switch") {
            if (action == "video-full")
                QTest::keyClick(&view, Qt::Key_R);
            else
                click("snip-video");
            QVERIFY(root->property("videoMode").toBool());
            QVERIFY(!root->property("canStart").toBool());
            if (action == "video-full") {
                QTest::keyClick(&view, Qt::Key_A, Qt::ControlModifier);
            } else {
                click("snip-full");
                QVERIFY(root->property("canStart").toBool());
                drag(start, start + QPoint(1, 1));
                QVERIFY(!root->property("canStart").toBool());
                QTest::keyClick(&view, Qt::Key_Return);
                drag(end + QPoint(1, 1), start); // Fractional scale, odd result, reverse drag.
            }
            QVERIFY(root->property("canStart").toBool());
            QCOMPARE(quit.count(), 0);
            QVERIFY(root->property("selection").toRect().isEmpty());
            if (action == "video-full") {
                QTest::keyClick(&view, Qt::Key_Return);
            } else if (action == "video-cancel") {
                QTest::keyClick(&view, Qt::Key_Escape);
            } else if (action == "switch") {
                click("snip-photo");
                QVERIFY(!root->property("videoMode").toBool());
                QVERIFY(!root->property("hasArea").toBool());
                drag(start, end);
            } else {
                click("snip-start");
            }
        } else {
            auto p = action == "reverse" ? end : start;
            auto q = action == "reverse" ? start : end;
            if (action == "edges") {
                p = QPoint(799, 599);
                q = start;
            }
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, p);
            QTest::mouseMove(&view, q);
            QTRY_VERIFY(root->property("dragging").toBool());
            if (action == "escape")
                QTest::keyClick(&view, Qt::Key_Escape);
            else
                QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, q);
        }
        QTRY_COMPARE(quit.count(), 1);
        QCOMPARE(root->property("selection").toRect(), expected);
    }
};

int main(int argc, char **argv) {
    // Synthetic recognizer verifies the physical crop on fractional displays.
    // All other sizes intentionally block for timeout and cancellation tests.
    if (argc > 1 && QByteArray(argv[1]) == "stdin") {
        if (argc != 9 || QByteArray(argv[4]) != "fas+eng") return 2;
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly)) return 2;
        const auto pgm = input.readAll();
        if (!pgm.startsWith("P5\n1024 624\n255\n")) {
            QThread::msleep(1500);
            return 1;
        }
        std::fputs("سلام\nHello\n", stdout);
        return 0;
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    SnipTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "SnipTest.moc"
