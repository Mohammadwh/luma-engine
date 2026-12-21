// Run with -DLUMA_TEST_WEBGL=ON on a WebGL 2 capable display or Mesa runner.
#include "SceneSurface.h"
#include "WallpaperAudio.h"
#include "WallpaperWeb.h"
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickView>
#include <QTest>

class ScenePlaybackTest : public QObject {
    Q_OBJECT
private slots:
    void switchAndPause() {
        WallpaperWeb web;
        QQuickView view;
        view.rootContext()->setContextProperty("wallpaperWeb", &web);
        const auto root = QStringLiteral(LUMA_QML_DIR "/");
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(640,360);
        view.setSource(QUrl::fromLocalFile(root+"ScenePlayer.qml"));
        QCOMPARE(view.status(),QQuickView::Ready);
        auto *item = view.rootObject();
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const auto demo = QUrl::fromLocalFile(root+"interactive/prism-tide/scene.json");
        QVERIFY(item->setProperty("file",demo));
        QTRY_VERIFY_WITH_TIMEOUT(item->property("ready").toBool() ||
                                 !item->property("error").toString().isEmpty(),20000);
        QVERIFY2(item->property("ready").toBool(),qPrintable(item->property("error").toString()));
        QCOMPARE(item->property("skipped").toInt(),0);
        QVERIFY(item->property("reactive").toBool());
        auto *audio = item->findChild<WallpaperAudio*>();
        QVERIFY(audio && !audio->active());
        auto *browser = item->findChild<QObject*>("wall-scene-gpu");
        QVERIFY(browser);
        QTest::qWait(350);
        const auto still = view.grabWindow();
        QVERIFY(!still.isNull());
        QTest::mouseMove(&view,{535,165});
        QTRY_VERIFY_WITH_TIMEOUT(view.grabWindow() != still,4000);
        QVERIFY(item->setProperty("paused",true));
        QTRY_COMPARE(browser->property("lifecycleState").toInt(),1);
        QVERIFY(item->setProperty("paused",false));
        QTRY_COMPARE(browser->property("lifecycleState").toInt(),0);
        const auto native = QUrl::fromLocalFile(root+"interactive/moonlit-pines/scene.pkg");
        QVERIFY(item->setProperty("file",native));
        QTRY_VERIFY(item->property("ready").toBool());
        QVERIFY(!item->property("reactive").toBool());
        QTRY_VERIFY(!item->findChild<QObject*>("wall-scene-gpu"));
        // A late result must not resurrect a replaced GPU preview.
        QVERIFY(item->setProperty("file",demo));
        QVERIFY(item->setProperty("file",native));
        QTRY_VERIFY(item->property("ready").toBool());
        QVERIFY(!item->property("reactive").toBool());
    }
};

int main(int argc, char **argv) {
    WallpaperWeb::initialize();
    QGuiApplication app(argc,argv);
    qmlRegisterType<WallpaperAudio>("Luma.Scene",1,0,"WallpaperAudio");
    qmlRegisterType<SceneSurface>("Luma.Scene",1,0,"SceneSurface");
    ScenePlaybackTest suite;
    return QTest::qExec(&suite,argc,argv);
}
#include "ScenePlaybackTest.moc"
