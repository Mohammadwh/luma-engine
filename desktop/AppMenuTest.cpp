#include "AppActions.h"
#include "PersonalizationOptions.h"
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

namespace {
QUrl qml(const QString &name) {
    return QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR) + "/" + name + ".qml");
}

QQuickItem *find(QQuickItem *item, const QString &name) {
    if (!item->isVisible())
        return nullptr;
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = find(child, name))
            return match;
    return nullptr;
}

bool click(QQuickWindow *window, const QString &name, Qt::MouseButton button = Qt::LeftButton) {
    auto *item = find(window->contentItem(), name);
    if (!item || !item->isEnabled())
        return false;
    if (auto *parent = item->parentItem())
        parent->ensurePolished();
    const auto pt = item->mapToScene(item->boundingRect().center()).toPoint();
    if (!window->contentItem()->boundingRect().contains(pt))
        return false;
    QTest::mouseClick(window, button, Qt::NoModifier, pt);
    QTest::qWait(60);
    return true;
}

void rightClick(QQuickWindow *window, int x, int y) {
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, QPoint(x, y));
    QTest::qWait(45);
}

// Exercise panel actions without talking to the host radios, audio server or display.
std::unique_ptr<QObject> panelService(QQmlEngine &engine, AppActions &actions) {
    QQmlComponent mock(&engine);
    mock.setData(R"(import QtQuick
        QtObject {
            id: state
            property var options: ({material:false, animations:false,
                                    quickTiles:"wifi,bluetooth,airplane,saver,focus,access"})
            function apply(changes) { options = Object.assign({}, options, changes); return true }
            property string lastAction: ""
            property bool wifi: true
            property bool wired: true
            property bool bluetooth: true
            property bool focus: false
            property bool airplane: false
            property bool wifiAvailable: true
            property bool bluetoothAvailable: true
            property bool focusAvailable: true
            property bool airplaneAvailable: true
            property string ssid: "Test network"
            property int volume: 50
            property int brightness: 80
            property bool muted: false
            property string message: ""
            property bool busy: false
            property string popup: "launcher"
            property string settings: ""
            property string userName: "Luma"
            property var apps: [{id:"files",name:"Files",symbol:"folder"}]
            property var tasks: []
            property var networks: [
                {name:"Test network",connected:true,secure:true,signal:78,saved:true,enterprise:false,security:"WPA2"},
                {name:"Guest",connected:false,secure:true,signal:67,saved:true,enterprise:false,security:"WPA2"},
                {name:"Studio",connected:false,secure:true,signal:52,saved:false,enterprise:false,security:"WPA3"}
            ]
            property QtObject wireless: QtObject {
                property bool scanning: false
                property bool busy: false
                function scan() {}
                function join(name, passphrase, autoConnect) { state.lastAction = "join-" + name }
                function disconnectWifi() { state.lastAction = "disconnect" }
            }
            property QtObject blue: QtObject {
                property bool scanning: false
                property bool busy: false
                property string connectedName: ""
                property var devices: [{id:"17",name:"Earbuds",connected:false,paired:true,
                                        icon:"headphones",battery:80}]
                function scan() { scanning = true }
                function stopScan() { scanning = false }
                function connectDevice(key) { state.lastAction = "connect-" + key }
                function disconnectDevice(key) { state.lastAction = "disconnect-" + key }
            }
            property QtObject audio: QtObject {
                property var outputs: [{id:"23",name:"Speakers",active:true,icon:"speaker"},
                                       {id:"87",name:"Headset",active:false,icon:"headphones"}]
                property var streams: []
                property bool micAvailable: true
                property bool micMuted: false
                property string outputName: "Speakers"
                property bool busy: false
                function refresh() {}
                function selectOutput(key) { state.lastAction = "output-" + key }
                function toggleMic() { micMuted = !micMuted }
            }
            property QtObject energy: QtObject {
                property string profile: "balanced"
                property var profiles: ["balanced","performance","power-saver"]
                property int battery: -1
                property bool charging: false
                property bool readingDisplay: false
                property bool busy: false
                function refreshDisplay() {}
                function setProfile(key) { profile = key }
            }
            function toggle(field) { lastAction = "toggle-" + field }
            function setLevel(field, level) { lastAction = field + "-" + level }
            function refresh() {}
            function hasTool(tool) { return false }
            function openSettings(page) { settings = page }
            function taskPinned(id) { return false }
        })", QUrl());
    std::unique_ptr<QObject> service(mock.create());
    if (!service) {
        qWarning() << mock.errorString();
        return {};
    }
    engine.rootContext()->setContextProperty("appActions", &actions);
    for (const auto *name : {"controls", "desk", "lumaAppearance"})
        engine.rootContext()->setContextProperty(name, service.get());
    return service;
}
} // namespace

class AppMenuTest : public QObject {
    Q_OBJECT

  private slots:
    void settingsMenus() {
        AppActions actions;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("appActions", &actions);
        engine.rootContext()->setContextProperty("initialSettingsPage", "System");
        const auto wallpaper = QDir::home().filePath("sample.png");
        QImage pic(120, 60, QImage::Format_ARGB32);
        pic.fill(QColor("#552496"));
        QVERIFY(pic.save(wallpaper));
        QVariantMap options{{"wallpaper", wallpaper}, {"material", false}, {"opacity", 98},
                                  {"dim", 0}, {"radius", 9}};
        extendOptions(options, {});
        engine.rootContext()->setContextProperty("lumaAppearance",
            QVariantMap{{"options", options}, {"wallpaperUrl", QUrl::fromLocalFile(wallpaper)},
                        {"error", QString()}, {"defaults", options}, {"canUndo", false}, {"categories", preferenceGroups()}});
        const QVariantMap info{{"system", "Linux"}, {"kernel", "6.12"}, {"qt", "6"}, {"version", "1"}};
        engine.rootContext()->setContextProperty("controls",
            QVariantMap{{"systemInfo", info}, {"message", QString()}, {"busy", false}});
        engine.rootContext()->setContextProperty("lumaFonts",
            QVariantMap{{"uiFamily", "Segoe UI"}, {"monoFamily", "Consolas"}, {"families", QStringList{"Segoe UI"}}});
        QQmlComponent frame(&engine, qml("Settings"));
        std::unique_ptr<QObject> app(frame.create());
        QVERIFY2(app, qPrintable(frame.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(app.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        QVERIFY(click(window, "setting-row-Distribution", Qt::RightButton));
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Copy value"));
        QVERIFY(click(window, "app-menu-Copy value"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Linux"));
        QVERIFY(click(window, "settings-personalization", Qt::RightButton));
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Open Personalization"));
        QVERIFY(click(window, "app-menu-Open Personalization"));
        QTRY_VERIFY(find(window->contentItem(), "appearance-filter"));
        auto *filter = find(window->contentItem(), "appearance-filter");
        QVERIFY(filter->setProperty("text", "Interface font"));
        QTest::qWait(80);
        QVERIFY(click(window, "category-fonts"));
        QTRY_VERIFY(find(window->contentItem(), "font-current"));
        QCOMPARE(find(window->contentItem(), "font-current")->property("text").toString(),
                 QStringLiteral("Segoe UI"));
        QVERIFY(click(window, "appearance-back"));
        QVERIFY(click(window, "appearance-preset-1", Qt::RightButton));
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Copy accent color"));
        QVERIFY(click(window, "app-menu-Copy accent color"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("#226ccc"));
    }

    void panelMenus() {
        AppActions actions;
        QQmlEngine engine;
        const auto service = panelService(engine, actions);
        QVERIFY(service);
        QQuickView panel(&engine, nullptr);
        panel.setResizeMode(QQuickView::SizeRootObjectToView);
        panel.resize(430, 365);
        panel.setSource(qml("CalendarPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        panel.show();
        QVERIFY(QTest::qWaitForWindowActive(&panel));
        QVERIFY(click(&panel, "calendar-day-12", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "app-menu-Copy date"));
        QVERIFY(click(&panel, "app-menu-Copy date"));
        QVERIFY(QDate::fromString(QGuiApplication::clipboard()->text(), Qt::ISODate).isValid());

        service->setProperty("popup", "quick");
        service->setProperty("bluetoothAvailable", false);
        service->setProperty("bluetooth", false);
        panel.setSource(qml("QuickPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        QTest::qWait(60);
        QVERIFY(click(&panel, "quick-tile-bluetooth", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "app-menu-Bluetooth settings"));
        QVERIFY(click(&panel, "app-menu-Bluetooth settings"));
        QCOMPARE(service->property("settings").toString(), QStringLiteral("Bluetooth"));
        QVERIFY(click(&panel, "quick-more-wifi"));
        QTRY_VERIFY(find(panel.contentItem(), "quick-network-Test network"));
        QVERIFY(click(&panel, "quick-network-Test network", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "app-menu-Copy network name"));
        QVERIFY(click(&panel, "app-menu-Copy network name"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Test network"));
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(find(panel.contentItem(), "quick-slider-volume"));
        QVERIFY(click(&panel, "quick-slider-volume", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "app-menu-Sound settings"));
        QVERIFY(click(&panel, "app-menu-Sound settings"));
        QCOMPARE(service->property("settings").toString(), QStringLiteral("Sound"));

        service->setProperty("popup", "launcher");
        panel.resize(610, 515);
        panel.setSource(qml("Launcher"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        QTest::qWait(60);
        QVERIFY(click(&panel, "launcher-account", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "launcher-copyUser"));
        QVERIFY(click(&panel, "launcher-copyUser"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Luma"));
        QVERIFY(click(&panel, "app-files", Qt::RightButton));
        QTRY_VERIFY(find(panel.contentItem(), "launcher-copyName"));
        QVERIFY(click(&panel, "launcher-copyName"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Files"));
        QTest::keyClick(&panel, Qt::Key_Down);
        QTest::keyClick(&panel, Qt::Key_F10, Qt::ShiftModifier);
        QTRY_VERIFY(find(panel.contentItem(), "launcher-copyName"));
    }

    void activeControlColors() {
        AppActions actions;
        QQmlEngine engine;
        const auto service = panelService(engine, actions);
        QVERIFY(service);
        service->setProperty("popup", "quick");
        auto palette = [&](int id, const QString &accent) {
            service->setProperty("options", QVariantMap{{"material",false},{"animations",false},
                {"quickTiles","wifi,mic,airplane"},{"palette",id},{"accent",accent}});
        };
        palette(8, "#0067c0");
        QQuickView panel(&engine, nullptr);
        panel.setResizeMode(QQuickView::SizeRootObjectToView);
        panel.resize(402, 440);
        panel.setSource(qml("QuickPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        const auto tile = [&](const char *name) { return find(panel.contentItem(), name); };
        const auto whiteOnBlue = [](QQuickWindow &view, QQuickItem *item) {
            if (!item) return false;
            const auto frame = view.grabWindow();
            if (frame.isNull()) return false;
            const qreal scale = qreal(frame.width()) / view.width();
            const auto area = item->mapRectToScene(item->boundingRect());
            const auto box = QRectF(area.topLeft()*scale, area.size()*scale).toAlignedRect() & frame.rect();
            int white = 0, blue = 0;
            for (int y = box.top(); y <= box.bottom(); ++y)
                for (int x = box.left(); x <= box.right(); ++x) {
                    const auto color = frame.pixelColor(x,y);
                    if (color.red() > 210 && color.green() > 210 && color.blue() > 210) ++white;
                    if (color.blue() > 150 && color.red() < 65 && color.green() < 145) ++blue;
                }
            return blue > 100 && white >= 3;
        };
        for (auto name : {"quick-tile-wifi","quick-more-wifi","quick-tile-mic"}) {
            QTRY_VERIFY(tile(name));
            QCOMPARE(tile(name)->property("ink").value<QColor>(), QColor(Qt::white));
            QTRY_VERIFY(whiteOnBlue(panel, tile(name)));
        }
        QVERIFY(tile("quick-tile-airplane"));
        QVERIFY(tile("quick-tile-airplane")->property("ink").value<QColor>().lightness() < 80);
        QQuickView button(&engine, nullptr);
        button.setInitialProperties({{"primary",true},{"text","LivelyWallpaper.app"}});
        button.setSource(qml("QuickButton"));
        QCOMPARE(button.status(), QQuickView::Ready);
        button.show();
        QVERIFY(QTest::qWaitForWindowExposed(&button));
        QTRY_VERIFY(whiteOnBlue(button, button.rootObject()));
        palette(9, "#4cc2ff");
        QTRY_VERIFY(button.rootObject()->property("ink").value<QColor>().lightness() < 80);
        palette(8, "#00ffee");
        QTRY_COMPARE(button.rootObject()->property("ink").value<QColor>(), QColor(Qt::white));
        palette(8, "#0067c0");
        QTRY_VERIFY(whiteOnBlue(button, button.rootObject()));
    }

    void quickSettings() {
        AppActions actions;
        QQmlEngine engine;
        const auto service = panelService(engine, actions);
        QVERIFY(service);
        service->setProperty("popup", "quick");
        QQuickView panel(&engine, nullptr);
        panel.setResizeMode(QQuickView::SizeRootObjectToView);
        panel.resize(402, 440);
        panel.setSource(qml("QuickPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        panel.show();
        QVERIFY(QTest::qWaitForWindowActive(&panel));
        const auto lastAction = [&] { return service->property("lastAction").toString(); };
        const auto visible = [&](const char *name) { return find(panel.contentItem(), name); };
        QTRY_VERIFY(visible("quick-tile-wifi"));
        QVERIFY(visible("quick-slider-volume"));
        visible("quick-slider-volume")->forceActiveFocus();
        QTest::keyClick(&panel, Qt::Key_Right);
        QTRY_COMPARE(lastAction(), QStringLiteral("volume-51"));
        for (const auto &name : {QString("volume"), QString("brightness")}) {
            auto *slider = visible(("quick-slider-" + name).toLatin1().constData());
            QVERIFY(slider);
            auto position = [&](double x) {
                return slider->mapToScene({slider->width()*x, slider->height()/2}).toPoint();
            };
            QTest::mousePress(&panel, Qt::LeftButton, {}, position(.25));
            QTest::mouseMove(&panel, position(.35));
            QTRY_VERIFY(lastAction().startsWith(name+"-"));
            const auto first = lastAction();
            QTest::mouseMove(&panel, position(.70));
            QTRY_VERIFY(lastAction() != first);
            QVERIFY(slider->property("pressed").toBool());
            QTest::mouseMove(&panel, position(.55));
            QTest::mouseRelease(&panel, Qt::LeftButton, {}, position(.55));
            QCOMPARE(lastAction(), name+"-"+QString::number(qRound(slider->property("value").toDouble())));
        }
        QVERIFY(!visible("quick-network-Guest"));
        QVERIFY(click(&panel, "quick-tile-wifi"));
        QCOMPARE(lastAction(), QStringLiteral("toggle-wifi"));
        QVERIFY(!visible("quick-network-Guest"));
        service->setProperty("lastAction", "");
        QVERIFY(click(&panel, "quick-more-wifi"));
        QTRY_VERIFY(visible("quick-network-Studio"));
        QVERIFY(click(&panel, "quick-network-Studio"));
        QTRY_VERIFY(visible("quick-password"));
        QVERIFY(visible("quick-connect") && !visible("quick-connect")->isEnabled());
        QVERIFY(visible("quick-password")->setProperty("text", QStringLiteral("test-only")));
        QTRY_VERIFY(visible("quick-connect")->isEnabled());
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(!visible("quick-password"));
        QVERIFY(click(&panel, "quick-network-Studio"));
        QTRY_VERIFY(visible("quick-password"));
        QVERIFY(visible("quick-password")->property("text").toString().isEmpty());
        QVERIFY(!visible("quick-connect")->isEnabled());
        QVERIFY(click(&panel, "quick-back"));
        QVERIFY(lastAction().isEmpty());
        QTRY_VERIFY(visible("quick-network-Guest"));
        QVERIFY(click(&panel, "quick-network-Guest"));
        QTRY_VERIFY(visible("quick-connect"));
        QVERIFY(!visible("quick-password"));
        QVERIFY(lastAction().isEmpty());
        QVERIFY(click(&panel, "quick-connect"));
        QTRY_COMPARE(lastAction(), QStringLiteral("join-Guest"));
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(visible("quick-more-bluetooth"));
        QVERIFY(click(&panel, "quick-more-bluetooth"));
        QTRY_VERIFY(visible("quick-device-17"));
        QCOMPARE(lastAction(), QStringLiteral("join-Guest"));
        QVERIFY(click(&panel, "quick-device-17"));
        QTRY_COMPARE(lastAction(), QStringLiteral("connect-17"));
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(visible("quick-more-sound"));
        QVERIFY(click(&panel, "quick-more-sound"));
        QTRY_VERIFY(visible("quick-output-87"));
        QVERIFY(click(&panel, "quick-output-87"));
        QTRY_COMPARE(lastAction(), QStringLiteral("output-87"));
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(visible("quick-more-saver"));
        auto *energy = service->property("energy").value<QObject *>();
        QVERIFY(energy);
        QVERIFY(click(&panel, "quick-more-saver"));
        QTRY_VERIFY(visible("quick-power-performance"));
        QCOMPARE(energy->property("profile").toString(), QStringLiteral("balanced"));
        QVERIFY(click(&panel, "quick-power-performance"));
        QTRY_COMPARE(energy->property("profile").toString(), QStringLiteral("performance"));
    }

    void quickSettingsEdit() {
        AppActions actions;
        QQmlEngine engine;
        const auto service = panelService(engine, actions);
        QVERIFY(service);
        service->setProperty("popup", "quick");
        QQuickView panel(&engine, nullptr);
        panel.setResizeMode(QQuickView::SizeRootObjectToView);
        panel.resize(402, 440);
        panel.setSource(qml("QuickPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        panel.show();
        QVERIFY(QTest::qWaitForWindowActive(&panel));
        const auto visible = [&](const char *name) { return find(panel.contentItem(), name); };
        QTRY_VERIFY(visible("quick-edit"));
        QVERIFY(click(&panel, "quick-edit"));
        QTRY_VERIFY(visible("quick-edit-toggle-airplane"));
        QVERIFY(click(&panel, "quick-edit-toggle-airplane"));
        QVERIFY(click(&panel, "quick-earlier-bluetooth"));
        QVERIFY(click(&panel, "quick-edit-apply"));
        QTRY_VERIFY(visible("quick-tile-bluetooth"));
        QVERIFY(visible("quick-tile-wifi"));
        QVERIFY(!visible("quick-tile-airplane"));
        QVERIFY(visible("quick-tile-bluetooth")->mapToScene(QPointF()).x()
                < visible("quick-tile-wifi")->mapToScene(QPointF()).x());
        // A shorter popup must still expose the chevron and the footer.
        panel.resize(328, 312);
        QTest::qWait(60);
        for (const auto *name : {"quick-more-wifi", "quick-settings", "quick-edit"}) {
            auto *item = visible(name);
            QVERIFY2(item && item->width() > 0 && item->height() > 0, name);
            QVERIFY2(panel.contentItem()->boundingRect().contains(item->mapRectToScene(item->boundingRect())), name);
        }
        QVERIFY(click(&panel, "quick-more-wifi"));
        QTRY_VERIFY(visible("quick-back"));
        QVERIFY(click(&panel, "quick-back"));
        QTRY_VERIFY(visible("quick-tile-wifi"));
        QVERIFY(!visible("quick-tile-airplane"));
    }

    void quickSettingsDrag() {
        AppActions actions;
        QQmlEngine engine;
        const auto service = panelService(engine, actions);
        QVERIFY(service);
        service->setProperty("popup", "quick");
        QQuickView panel(&engine, nullptr);
        panel.setResizeMode(QQuickView::SizeRootObjectToView);
        panel.resize(402, 440);
        panel.setSource(qml("QuickPanel"));
        QCOMPARE(panel.status(), QQuickView::Ready);
        panel.show();
        QVERIFY(QTest::qWaitForWindowActive(&panel));
        const auto center = [&](const char *name) {
            auto *item = find(panel.contentItem(), name);
            return item ? item->mapToScene(item->boundingRect().center()).toPoint() : QPoint();
        };
        const auto order = [&]() {
            return service->property("options").value<QJSValue>().property("quickTiles").toString();
        };
        const auto drag = [&](QPoint from, QPoint to, bool cancel = false) {
            QVERIFY(!from.isNull() && !to.isNull());
            QTest::mousePress(&panel, Qt::LeftButton, Qt::NoModifier, from);
            for (int i = 1; i <= 6; ++i)
                QTest::mouseMove(&panel, from + (to - from) * (i / 6.0), 12);
            QTRY_VERIFY_WITH_TIMEOUT(panel.rootObject()->property("dragging").toBool(), 500);
            if (cancel)
                QVERIFY(QMetaObject::invokeMethod(panel.rootObject(), "back"));
            QTest::mouseRelease(&panel, Qt::LeftButton, Qt::NoModifier, to);
            QTRY_VERIFY_WITH_TIMEOUT(!panel.rootObject()->property("dragging").toBool(), 500);
            QTest::qWait(35);
        };
        const QString original = QStringLiteral("wifi,bluetooth,airplane,saver,focus,access");
        const QString moved = QStringLiteral("bluetooth,airplane,saver,focus,wifi,access");
        QTRY_COMPARE(order(), original);
        const QPoint wifi = center("quick-tile-wifi");
        const QPoint focus = center("quick-tile-focus");
        drag(wifi, wifi + QPoint(22, 0)); // Past the drag threshold, still inside the button.
        drag(wifi, center("quick-edit")); // Outside the viewport.
        drag(wifi, focus, true);
        QCOMPARE(order(), original);
        drag(center("quick-more-wifi"), focus);
        QTRY_COMPARE(order(), moved);
        QCOMPARE(center("quick-tile-bluetooth"), wifi);
        QVERIFY(panel.rootObject()->property("page").toString().isEmpty());
        QCOMPARE(service->property("lastAction").toString(), QString());
        for (bool save : {false, true}) {
            QVERIFY(click(&panel, "quick-edit"));
            QTRY_VERIFY(!center("quick-edit-toggle-wifi").isNull());
            const QPoint first = center("quick-edit-toggle-bluetooth");
            drag(center("quick-edit-toggle-wifi"), first);
            QCOMPARE(center("quick-edit-toggle-wifi"), first);
            QCOMPARE(order(), moved);
            QVERIFY(click(&panel, save ? "quick-edit-apply" : "quick-back"));
            QTRY_COMPARE(order(), save ? original : moved);
        }
        panel.resize(328, 312);
        QTest::qWait(40);
        drag(center("quick-tile-wifi"), center("quick-tile-focus"));
        QTRY_COMPARE(order(), moved);
        QVERIFY(click(&panel, "quick-tile-wifi"));
        QTRY_COMPARE(service->property("lastAction").toString(), QStringLiteral("toggle-wifi"));

        // A clipped, three-row layout must auto-scroll into its last row.
        // Preview the insertion without saving changes until release.
        auto options = engine.newObject();
        const QString all = original + ",mic,sound,display";
        options.setProperty("quickTiles", all);
        options.setProperty("animations", false);
        QVERIFY(service->setProperty("options", QVariant::fromValue(options)));
        panel.resize(328, 272);
        QTest::qWait(50);
        const QPoint start = center("quick-tile-wifi");
        const QPoint end(center("quick-tile-airplane").x(), center("quick-tile-focus").y() + 29);
        QVERIFY(!start.isNull() && !center("quick-tile-display").isNull());
        QTest::mousePress(&panel, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&panel, start + QPoint(23, 0), 15);
        QTest::mouseMove(&panel, end, 15);
        QTRY_COMPARE_WITH_TIMEOUT(panel.rootObject()->property("dropIndex").toInt(), 8, 1200);
        QCOMPARE(order(), all);
        QVERIFY(center("quick-tile-bluetooth").x() == start.x());
        QTest::mouseRelease(&panel, Qt::LeftButton, Qt::NoModifier, end);
        QTRY_COMPARE(order(), QStringLiteral("bluetooth,airplane,saver,focus,access,mic,sound,display,wifi"));
    }

    void photoAndTitleMenus() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("small photo.png");
        QImage sample(60, 35, QImage::Format_RGB32);
        sample.fill(Qt::darkGreen);
        QVERIFY(sample.save(path));
        AppActions actions;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("appActions", &actions);
        engine.rootContext()->setContextProperty("initialPhoto", QUrl::fromLocalFile(path));
        QQmlComponent frame(&engine, qml("Photos"));
        std::unique_ptr<QObject> app(frame.create());
        QVERIFY2(app, qPrintable(frame.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(app.get());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowActive(window));
        rightClick(window, window->width() - 8, window->height() - 9);
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Copy as path"));
        QVERIFY(click(window, "app-menu-Copy as path"));
        QCOMPARE(QGuiApplication::clipboard()->text(), path);
        rightClick(window, 310, 270);
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Copy image"));
        QVERIFY(click(window, "app-menu-Copy image"));
        QTRY_COMPARE(QGuiApplication::clipboard()->image().size(), sample.size());
        rightClick(window, 300, 225);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find(window->contentItem(), "app-menu-Copy image"));
        QVERIFY(app->property("viewing").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!app->property("viewing").toBool());
        QTRY_VERIFY(find(window->contentItem(), "photo-tile-0"));
        QVERIFY(click(window, "photo-tile-0", Qt::RightButton));
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Open"));
        QVERIFY(click(window, "app-menu-Open"));
        QTRY_VERIFY(app->property("viewing").toBool());
        rightClick(window, 55, 24);
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Maximize"));
        QVERIFY(click(window, "app-menu-Maximize"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QTest::keyClick(window, Qt::Key_Space, Qt::AltModifier);
        QTRY_VERIFY(find(window->contentItem(), "app-menu-Restore"));
        QVERIFY(click(window, "app-menu-Restore"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QTemporaryDir testConfig;
    if (!testConfig.isValid())
        return 1;
    qputenv("HOME", testConfig.path().toLocal8Bit());
    qputenv("XDG_CONFIG_HOME", testConfig.path().toLocal8Bit());
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");
    AppMenuTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "AppMenuTest.moc"
