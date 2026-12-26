#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QSignalSpy>
#include <memory>

namespace {
QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (root->objectName() == name) return root;
    for (auto *item : root->childItems())
        if (auto *match = findItem(item, name)) return match;
    return nullptr;
}
}

class UpdateCenterTest final : public QObject {
    Q_OBJECT
  private slots:
    void actions() {
        QQmlEngine engine;
        QQmlComponent fixture(&engine);
        // Only the spy below handles operations. Never use the host package manager.
        fixture.setData(R"(
            import QtQuick
            QtObject {
                signal changed()
                property bool ready: true
                property string status: "Running shell 0.17.0."
                function refresh() {}
                function restart() { request = "restart-shell" }
                property bool busy: false
                property string operation: ""
                property string notice: ""
                property string revision: "0.17.0"
                property string latest: "v1.0.0"
                property bool available: true
                property bool sessionSwitched: false
                property bool canRollback: true
                property bool automatic: false
                property string lumaMessage: ""
                property string packageMessage: ""
                property bool packagesChecked: true
                property int packageCount: 12
                property var packages: Array.from({length:12}, (_, i) => "pkg" + i + " 1 → 2")
                property bool scheduleReady: true
                property bool autoInstall: false
                property bool autoLuma: true
                property bool autoPackages: true
                property int day: 0
                property int hour: 3
                property int minute: 15
                property bool paused: false
                property string pausedUntil: ""
                property string nextRun: ""
                property string lastRun: ""
                property string request: ""
                function run(op) {
                    request = op
                    if (op === "check-luma") {
                        busy = true; operation = op; available = false; latest = ""
                        changed()
                    }
                }
                function saveSchedule(flag,luma,arch,d,h,m) {
                    request = [flag,luma,arch,d,h,m].join(",")
                    autoInstall=flag; autoLuma=luma; autoPackages=arch; day=d; hour=h; minute=m
                    changed()
                }
                function pause(h) { request = "pause-" + h; paused = h > 0; changed() }
            }
        )", QUrl());
        std::unique_ptr<QObject> service(fixture.create());
        QVERIFY2(service, qPrintable(fixture.errorString()));
        engine.rootContext()->setContextProperty("lumaUpdate",service.get());
        engine.rootContext()->setContextProperty("lumaShellControl",service.get());
        engine.rootContext()->setContextProperty("controls", QVariantMap{{"systemInfo",QVariantMap{}}});
        {
            QQuickView home(&engine,nullptr);
            home.setResizeMode(QQuickView::SizeRootObjectToView);
            home.resize(840,800);
            home.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/SettingsHome.qml")));
            QCOMPARE(home.status(),QQuickView::Ready);
            home.show();
            QVERIFY(QTest::qWaitForWindowExposed(&home));
            auto *shortcut = findItem(home.rootObject(),"home-updates");
            QVERIFY(shortcut && shortcut->isVisible());
            QSignalSpy route(home.rootObject(), SIGNAL(navigate(QString,QString)));
            QTest::mouseClick(&home,Qt::LeftButton,{},shortcut->mapToScene(shortcut->boundingRect().center()).toPoint());
            QTRY_COMPARE(route.size(),1);
            QCOMPARE(route.first().first().toString(),QString("Updates"));
            QVERIFY(service->property("request").toString().isEmpty());
        }
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(800,1100);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/UpdateCenter.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto item = [&](const QString &name){ return findItem(view.rootObject(), "updates-" + name); };
        auto click = [&](const QString &name){
            auto *control = item(name);
            QVERIFY2(control && control->isVisible() && control->isEnabled(),qPrintable(name));
            QVERIFY(QMetaObject::invokeMethod(control, "clicked"));
        };
        auto request = [&]{return service->property("request").toString();};
        QCOMPARE(request(), QString("status"));
        click("restart-shell");
        click("cancel");
        QCOMPARE(request(),QString("status"));
        click("restart-shell");
        click("confirm");
        QCOMPARE(request(),QString("restart-shell"));
        service->setProperty("available",false);
        service->setProperty("packagesChecked",false);
        QCOMPARE(item("check")->property("text").toString(), QString("Check for updates"));
        auto completeCheck = [&](bool found, const QString &version, const QString &message) {
            service->setProperty("latest", version);
            service->setProperty("available", found);
            service->setProperty("lumaMessage", message);
            service->setProperty("operation", QString());
            service->setProperty("busy", false);
            QVERIFY(QMetaObject::invokeMethod(service.get(), "changed"));
        };
        // A failed check or current installation must never offer an install.
        click("luma");
        QCOMPARE(request(), QString("check-luma"));
        QVERIFY(!item("luma")->isEnabled());
        completeCheck(false, "", "No network");
        QVERIFY(!item("install")->isVisible());
        QCOMPARE(item("luma-status")->property("text").toString(),QString("No network"));
        click("luma");
        completeCheck(false, "v0.17.0", "Luma is up to date.");
        QVERIFY(!item("install")->isVisible());
        click("luma");
        completeCheck(true, "v1.0.0", "New version");
        QCOMPARE(request(),QString("check-luma"));
        QCOMPARE(item("check")->property("text").toString(), QString("Check for updates"));
        QVERIFY(!item("check")->isEnabled());
        QVERIFY(!item("confirm")->isVisible());
        QVERIFY(item("install")->property("text").toString().contains("v1.0.0"));
        service->setProperty("latest","v1.0.1");
        QVERIFY(!item("install")->isEnabled());
        click("cancel-install");
        QCOMPARE(request(),QString("check-luma"));
        QVERIFY(item("check")->isEnabled());
        click("check");
        QCOMPARE(request(), QString("check"));
        service->setProperty("available",true);
        service->setProperty("packagesChecked",true);
        QCOMPARE(item("check")->property("text").toString(), QString("Update all"));
        QVERIFY(item("luma")->isVisible());
        QVERIFY(!item("install")->isVisible());
        click("package-details");
        QVERIFY(item("package-list")->property("text").toString().contains("pkg0 "));
        click("next");
        QVERIFY(item("package-list")->property("text").toString().contains("pkg11 "));
        click("auto-install");
        click("luma");
        completeCheck(true, "v1.0.1", "New version");
        QVERIFY(item("save")->isVisible());
        QVERIFY(item("package-list")->property("text").toString().contains("pkg11 "));
        click("install");
        QCOMPARE(request(),QString("install"));
        QVERIFY(!item("install")->isVisible());
        click("discard");
        click("check");
        QCOMPARE(request(), QString("install"));
        click("cancel");
        click("check");
        click("confirm");
        QCOMPARE(request(), QString("update-all"));
        click("rollback");
        click("confirm");
        QCOMPARE(request(), QString("rollback"));
        click("auto-install");
        QTRY_VERIFY(item("scope-luma"));
        click("scope-luma");
        click("scope-arch");
        QVERIFY(!item("save")->isEnabled());
        click("scope-arch");
        QVERIFY(QMetaObject::invokeMethod(item("day"),"activated",Q_ARG(int,5)));
        QVERIFY(QMetaObject::invokeMethod(item("hour"),"activated",Q_ARG(int,22)));
        QVERIFY(QMetaObject::invokeMethod(item("minute"),"activated",Q_ARG(int,42)));
        QCOMPARE(request(),QString("rollback"));
        click("save");
        QCOMPARE(request(),QString("true,false,true,5,22,42"));
        QVERIFY(!item("save")->isVisible());
        click("auto-install");
        click("discard");
        QVERIFY(service->property("autoInstall").toBool());
        click("notify");
        QVERIFY(service->property("automatic").toBool());
        click("pause");
        QCOMPARE(request(),QString("pause-24"));
        service->setProperty("available",false);
        service->setProperty("packagesChecked",false);
        click("check");
        QCOMPARE(request(),QString("check"));
        click("resume");
        QCOMPARE(request(),QString("pause-0"));
        service->setProperty("busy",true);
        QVERIFY(!item("check")->isEnabled());
        QVERIFY(!item("pause")->isEnabled());
        view.resize(255,1100);
        QTRY_VERIFY(!view.rootObject()->property("paired").toBool());
        QTRY_VERIFY(view.rootObject()->implicitHeight() > 0);
        service->setProperty("busy",false);
        click("luma");
        completeCheck(true, "v1.0.1", "New version");
        QTRY_VERIFY(item("install")->width() > 0);
        QVERIFY(item("install")->width() <= 231);
        click("cancel-install");
        service->setProperty("sessionSwitched",true);
        QVERIFY(!item("luma")->isEnabled());
        QVERIFY(!item("check")->isEnabled());
        QVERIFY(!item("pause")->isEnabled());
    }
};

QTEST_MAIN(UpdateCenterTest)
#include "UpdateCenterTest.moc"
