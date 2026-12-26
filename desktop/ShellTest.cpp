#include <QDragEnterEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QTest>
#include <QStandardPaths>
#include <QVariantMap>
#include <memory>

namespace {
QUrl qml(const QString &name) {
    return QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR) + "/" + name + ".qml");
}

// Repeater delegates are visual siblings of the repeater, not QObject children.
QQuickItem *findItem(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = findItem(child, name))
            return match;
    return nullptr;
}

bool click(QQuickWindow *window, const QString &name, Qt::MouseButton which = Qt::LeftButton) {
    auto *button = findItem(window->contentItem(), name);
    if (!button || !button->isVisible() || !button->isEnabled())
        return false;
    // A newly visible Row may still have its children stacked at (0, 0).
    if (auto *parent = button->parentItem())
        parent->ensurePolished();
    const auto pt = button->mapToScene(button->boundingRect().center()).toPoint();
    if (!window->contentItem()->boundingRect().contains(pt))
        return false;
    QTest::mouseClick(window, which, Qt::NoModifier, pt);
    return true;
}

// A clickable background alone is insufficient. Require bright ink at its center.
int ink(QQuickWindow *window, const QString &name) {
    auto *button = findItem(window->contentItem(), name);
    if (!button || !button->isVisible())
        return 0;
    const QImage image = window->grabWindow();
    // The software renderer can return a physical frame with no DPR metadata.
    if (image.isNull() || window->width() < 1)
        return 0;
    const qreal scale = qreal(image.width()) / window->width();
    const auto center = (button->mapToScene(button->boundingRect().center()) * scale).toPoint();
    const int r = qRound(10 * scale);
    const auto bounds = QRect(center - QPoint(r, r), QSize(2 * r, 2 * r)).intersected(image.rect());
    int count = 0;
    for (int y = bounds.top(); y <= bounds.bottom(); ++y)
        for (int x = bounds.left(); x <= bounds.right(); ++x)
            if (image.pixelColor(x, y).green() > 140)
                ++count;
    return count;
}
} // namespace

class ShellTest : public QObject {
    Q_OBJECT
  private slots:
    void captions() {
        QQmlEngine engine;
        QQmlComponent frame(&engine, qml("DesktopWindow"));
        std::unique_ptr<QObject> obj(frame.create());
        QVERIFY2(obj, qPrintable(frame.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(obj.get());
        QVERIFY(window);
        window->resize(594, 402);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(ink(window, "caption-minimize") >= 14);
        QTRY_VERIFY(ink(window, "caption-close") >= 14);
        const int square = ink(window, "caption-maximize");
        QVERIFY(square >= 14);
        QVERIFY(click(window, "caption-maximize"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QTRY_VERIFY(ink(window, "caption-maximize") > square);
        QVERIFY(click(window, "caption-maximize"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QVERIFY(click(window, "caption-minimize"));
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        window->showNormal();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY(click(window, "caption-close"));
        QTRY_VERIFY(!window->isVisible());
    }

    void assistance() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData(R"(import QtQuick
            QtObject {
                property string popup: "accessibility"
                property bool powerBusy: false
                property string speechNotice: ""
                property string speechMode: ""
                property bool speechReady: false
                property string inserted: ""
                signal transcriptReady(string text)
                function toggle(id) { popup = popup === id ? "" : id }
                function speechAction(id, language) { speechMode = id }
                function insertText(value) { inserted = value }
            })", QUrl());
        std::unique_ptr<QObject> service(mock.create());
        QVERIFY2(service, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("desk", service.get());
        QQuickView overlay(&engine, nullptr);
        overlay.setResizeMode(QQuickView::SizeRootObjectToView);
        overlay.resize(800, 600);
        overlay.setSource(qml("Overlay"));
        QCOMPARE(overlay.status(), QQuickView::Ready);
        overlay.show();
        QVERIFY(QTest::qWaitForWindowActive(&overlay));
        QTest::qWait(220);
        QVERIFY(click(&overlay, "accessibility-voice"));
        QCOMPARE(service->property("popup").toString(), QString("voice"));
        QTest::qWait(170);
        QVERIFY(click(&overlay, "speech-action"));
        QCOMPARE(service->property("speechMode").toString(), QString("download"));
        service->setProperty("speechReady",true);
        service->setProperty("speechMode",QString());
        QTest::qWait(170);
        QVERIFY(click(&overlay, "speech-action"));
        QCOMPARE(service->property("speechMode").toString(), QString("record"));
        service->setProperty("popup", "emoji");
        QTRY_VERIFY(findItem(overlay.contentItem(), "emoji-picker"));
        QTest::keyClick(&overlay, Qt::Key_Return);
        QTRY_VERIFY(!service->property("inserted").toString().isEmpty());
    }

    void taskbar() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData(R"(import QtQuick
            QtObject {
                property var options: ({material:false})
                property int unread: 0
                property bool dnd: false
                property bool gameModeActive: false
                signal bannerArrived()
                property int writes: 0
                property string userName: "Tester"
                property var apps: [{id:"files",name:"Files"},{id:"place:music",name:"Music"}]
                property int workspace: 1
                property int visibleApps: 0
                property string selectedGroup: ""
                property int activated: 0
                property int desktop: 0
                property int views: 0
                property int taskCenter: 0
                property point contextPoint
                property string contextTarget: ""
                property string settingsPage: ""
                property int copies: 0
                property int recordingState: 0
                property int recordingSeconds: 0
                property int stopRequests: 0
                function stopRecording() { stopRequests++ }
                property bool busy: false
                function contextMenu(target, p) { contextTarget = target; contextPoint = p; popup = "context" }
                function openSettings(page) { settingsPage = page; popup = "" }
                function copyDateTime() { copies++; popup = "" }
                function hasTool(id) { return false }
                property string closed: ""
                property string pinChanged: ""
                property var tasks: [
                    {app:"files",label:"Files",launch:"files",pinned:false,windows:[{key:37,title:"Projects",active:true}],active:true,icon:"icons/folder.svg"},
                    {app:"photos",label:"Photos",launch:"photos",pinned:true,windows:[],active:false,icon:"icons/photos.svg"}
                ]
                property string moved: ""
                property var splitApps: []
                function toggleTaskSplit(id) { popup = ""; splitApps = splitApps.includes(id) ? [] : [id] }
                function moveTaskPin(src, dst) { moved = src + ">" + dst }
                function pinFiles() { tasks = [Object.assign({}, tasks[0], {pinned:true}), tasks[1]] }
                property real selectedWindow: 0
                property real closedWindow: 0
                function apply(patch) { writes++; options = Object.assign({}, options, patch); return true }
                function addWindows() {
                    const more = [ {key: 38, title: "Images", active: false, minimized:true},
                                   {key: 39, title: "Downloads", active: false} ]
                    tasks = [ Object.assign({}, tasks[0], {windows: tasks[0].windows.concat(more)}), tasks[1] ]
                }
                function taskAction(key, close) { if (close) closedWindow = key; else activated = key }
                function showDesktop() { desktop++ }
                function overview() { views++ }
                function taskMenu(id, x, key) { selectedGroup = id; selectedWindow = key; taskCenter = x; popup = "tasks" }
                function taskPreview(id, x, key) { selectedGroup = id; selectedWindow = key; taskCenter = x; popup = "preview" }
                function previewHover(id, inside, card) {}
                function closeTasks(id) { closed = id }
                function toggleTaskPin(id) { pinChanged = id }
                property int battery: 77
                property int layoutIndex: 0
                property var inputLayouts: ["us", "ir"]
                property string popup: ""
                property string launched: ""
                property bool wired: false
                property string ssid: ""
                property bool wifi: true
                property bool muted: false
                property int volume: 65
                function available(id) { return true }
                function launch(id) { launched = id }
                function switchLayout() { layoutIndex = 1 - layoutIndex }
                function switchWorkspace(id) { workspace = id }
                function toggle(id) { popup = popup === id ? "" : id }
            })",
                     QUrl());
        std::unique_ptr<QObject> service(mock.create());
        QVERIFY2(service, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("desk", service.get());
        engine.rootContext()->setContextProperty("controls", service.get());
        engine.rootContext()->setContextProperty("lumaAppearance", service.get());
        engine.rootContext()->setContextProperty("notifications", service.get());
        QQmlComponent trayMock(&engine);
        trayMock.setData(R"(import QtQuick
            QtObject {
                property bool pinned: false
                property var items: [{id:"app", title:"Mail", icon:"", menuOnly:false, status:"Active",
                    pinnable:true, pinned:pinned}]
                property var pinnedItems: pinned ? items : []
                property string itemId: ""
                property string title: ""
                property var entries: []
                property bool busy: false
                property bool canGoBack: false
                property string calls: ""
                signal dismissed()
                function setPinned(id, value) { pinned = value; return true }
                function open(item, x, y) { itemId = item.id; title = item.title; calls += "R" }
                function activate(id, x, y) { calls += "L" }
                function secondaryActivate(id, x, y) { calls += "M" }
            })", QUrl());
        std::unique_ptr<QObject> notifier(trayMock.create());
        QVERIFY2(notifier, qPrintable(trayMock.errorString()));
        engine.rootContext()->setContextProperty("trayModel", notifier.get());
        engine.rootContext()->setContextProperty("trayMenu", notifier.get());
        QQuickView bar(&engine, nullptr);
        bar.setResizeMode(QQuickView::SizeRootObjectToView);
        bar.resize(1280, 64);
        bar.setSource(qml("Bar"));
        QCOMPARE(bar.status(), QQuickView::Ready);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        {
            QQuickView grid(&engine, nullptr);
            grid.setResizeMode(QQuickView::SizeRootObjectToView);
            grid.resize(288, 120);
            grid.setSource(qml("TrayPanel"));
            QCOMPARE(grid.status(), QQuickView::Ready);
            grid.show();
            QVERIFY(QTest::qWaitForWindowExposed(&grid));
            QTRY_VERIFY(findItem(grid.contentItem(), "tray-item-0"));
            QVERIFY(!findItem(bar.contentItem(), "bar-tray-pin-0"));
            QVERIFY(click(&grid, "tray-edit-pins"));
            QVERIFY(click(&grid, "tray-item-0"));
            QTRY_VERIFY(findItem(bar.contentItem(), "bar-tray-pin-0"));
            QVERIFY(notifier->property("calls").toString().isEmpty());
            QVERIFY(click(&grid, "tray-edit-pins"));
            QTest::qWait(50);
            for (auto button : {Qt::LeftButton, Qt::MiddleButton, Qt::RightButton})
                QVERIFY(click(&bar, "bar-tray-pin-0", button));
            QCOMPARE(notifier->property("calls").toString(), QStringLiteral("LMR"));
            QCOMPARE(service->property("popup").toString(), QStringLiteral("tray"));
            QVERIFY(click(&grid, "tray-edit-pins"));
            QTRY_VERIFY(!findItem(bar.contentItem(), "bar-tray-pin-0"));
            service->setProperty("popup", QString());
        }
        QTest::qWait(40);
        QVERIFY(click(&bar, "bar-pin-photos"));
        QCOMPARE(service->property("launched").toString(), QStringLiteral("photos"));
        auto *language = findItem(bar.contentItem(), "bar-layout");
        QVERIFY(language);
        auto *badge = findItem(bar.contentItem(), "bar-language-label");
        QVERIFY(badge);
        QCOMPARE(badge->property("text").toString(), QStringLiteral("EN"));
        QCOMPARE(language->property("text").toString(), QStringLiteral("English"));
        service->setProperty("inputLayouts", QStringList{"de","ir"});
        QCOMPARE(language->property("text").toString(), QStringLiteral("DE"));
        service->setProperty("inputLayouts", QStringList{"us","ir"});
        QVERIFY(click(&bar, "bar-layout"));
        QCOMPARE(service->property("layoutIndex").toInt(), 1);
        QCOMPARE(language->property("text").toString(), QStringLiteral("فارسی"));
        QCOMPARE(badge->property("text").toString(), QStringLiteral("FA"));
        QVERIFY(click(&bar, "bar-layout"));
        QCOMPARE(service->property("layoutIndex").toInt(), 0);
        // Tray feedback belongs to the pointer, even while a flyout is open.
        // Floating and Tiles have different idle backgrounds.
        const auto originalOptions = service->property("options");
        auto *network = findItem(bar.contentItem(), "bar-network");
        QVERIFY(network);
        service->setProperty("wired",true);
        QCOMPARE(network->property("name").toString(), QStringLiteral("ethernet"));
        for (int shape : {1, 3}) {
            service->setProperty("options", QVariantMap{{"animations", false}, {"barShape", shape},
                {"barMargin", 7}, {"barButtonRadius", 32}, {"barBattery", false},
                {"barTrayHover", shape == 3}});
            language->parentItem()->ensurePolished();
            for (const auto *id : {"bar-tray", "bar-layout", "bar-notifications"}) {
                auto *button = findItem(bar.contentItem(), id);
                auto *halo = findItem(bar.contentItem(), QString::fromLatin1(id) + "-highlight");
                QVERIFY(button && halo);
                const auto fill = [&] { return halo->property("color").value<QColor>().alpha(); };
                const auto outline = [&] { return QQmlProperty::read(halo, "border.color").value<QColor>().alpha(); };
                QTest::mouseMove(&bar, QPoint(2, 2));
                QTRY_VERIFY(!fill() && !outline());
                const auto point = button->mapToScene(button->boundingRect().center()).toPoint();
                QTest::mouseMove(&bar, point);
                QTRY_VERIFY(bar.rootObject()->property("hoveringTray").toBool());
                QTRY_VERIFY(fill() && !outline());
                QVERIFY(halo->property("radius").toReal() <= 8.);
                QVERIFY(halo->width() <= 24.);
                QVERIFY(halo->height() <= 24.);
                QVERIFY(halo->width() > 2 * halo->property("radius").toReal());
                QVERIFY(halo->height() > 2 * halo->property("radius").toReal());
                // The visible hover capsule must stay inside the hit target,
                // leaving a clear gap from the outer taskbar/window edge.
                QVERIFY(halo->width() < button->width());
                QVERIFY(halo->height() < button->height());
                const auto haloOrigin = halo->mapToItem(button, QPointF(0, 0));
                QVERIFY(haloOrigin.x() > 0);
                QVERIFY(haloOrigin.y() > 0);
                QVERIFY(haloOrigin.x() + halo->width() < button->width());
                QVERIFY(haloOrigin.y() + halo->height() < button->height());
                QVERIFY(click(&bar, id));
                const auto flyout = service->property("popup").toString();
                if (button != language) QVERIFY(!flyout.isEmpty());
                QTest::mouseMove(&bar, QPoint(2, 2));
                QTRY_VERIFY(!fill() && !outline());
                QCOMPARE(service->property("popup").toString(), flyout);
                service->setProperty("popup", QString());
            }
        }
        service->setProperty("options", originalOptions);
        service->setProperty("layoutIndex", 0);
        service->setProperty("wired", false);
        service->setProperty("ssid", "Test");
        QCOMPARE(network->property("name").toString(), QStringLiteral("wifi"));
        service->setProperty("ssid", "");
        QCOMPARE(network->property("name").toString(), QStringLiteral("globe"));
        auto *speaker = findItem(bar.contentItem(), "bar-volume");
        QVERIFY(speaker);
        for (int n : {-1, 0, 1, 33, 34, 66, 67, 100, 150}) {
            service->setProperty("volume", n);
            const QString expected = n < 0 ? "volume-x" : n == 0 ? "volume-0" :
                n <= 33 ? "volume-1" : n <= 66 ? "volume-2" : "volume-3";
            QCOMPARE(speaker->property("name").toString(), expected);
        }
        service->setProperty("volume", 65);
        service->setProperty("muted", true);
        QCOMPARE(speaker->property("name").toString(), QStringLiteral("volume-x"));
        service->setProperty("muted", false);
        auto *bell = findItem(bar.contentItem(), "bar-notifications");
        auto *dot = findItem(bar.contentItem(), "bar-unread-dot");
        QVERIFY(bell && dot);
        service->setProperty("unread", 1);
        QVERIFY(dot->isVisible() && !bell->property("ringing").toBool());
        QVERIFY(QMetaObject::invokeMethod(service.get(), "bannerArrived"));
        QTRY_VERIFY(bell->property("angle").toReal() > 0);
        QTRY_VERIFY(!bell->property("ringing").toBool());
        QCOMPARE(bell->property("angle").toReal(), 0.);
        for (auto *flag : {"dnd", "gameModeActive"}) {
            service->setProperty(flag, true);
            QVERIFY(QMetaObject::invokeMethod(service.get(), "bannerArrived"));
            QVERIFY(!bell->property("ringing").toBool());
            service->setProperty(flag, false);
        }
        service->setProperty("unread", 0);
        QVERIFY(!dot->isVisible());

        // Drive real pointer grabs over unequal widths, including a rotated
        // rail. A hidden battery keeps its slot. There is just one write per drop.
        auto *traySurface = findItem(bar.contentItem(), "bar-status-surface");
        QVERIFY(traySurface);
        auto *status = findItem(bar.contentItem(), "bar-status");
        QVERIFY(status);
        for (int side : {0, 1, 2, 3}) {
            const bool vertical = side >= 2;
            const QVariantMap prefs{{"animations", false}, {"barShape", 1}, {"barEdge", side},
                {"barTrayStyle", side}, {"barBattery", false}, {"barMargin", 7}};
            service->setProperty("options", prefs);
            bar.resize(vertical ? QSize(58,1024) : QSize(1280,58));
            QTest::qWait(40);
            QCOMPARE(traySurface->property("frosted").toBool(), side == 0 || side == 3);
            QVERIFY(QMetaObject::invokeMethod(service.get(), "bannerArrived"));
            QVERIFY(!bell->property("ringing").toBool());
            const auto center = [](QQuickItem *item) {
                return item->mapToScene(item->boundingRect().center()).toPoint();
            };
            const auto src = center(speaker), dst = center(bell);
            const int writes = service->property("writes").toInt();
            QTest::mousePress(&bar, Qt::LeftButton, Qt::NoModifier, src);
            for (int i=1; i<=6; ++i) QTest::mouseMove(&bar, src + (dst-src)*i/6, 8);
            QVERIFY(status->property("dragged").value<QObject *>());
            QCOMPARE(service->property("writes").toInt(), writes);
            QTest::mouseRelease(&bar, Qt::LeftButton, Qt::NoModifier, dst);
            QTRY_COMPARE(service->property("writes").toInt(), writes+1);
            auto *soundButton = findItem(bar.contentItem(), "bar-sound-button");
            QVERIFY(soundButton && !soundButton->property("pressed").toBool() && !soundButton->property("down").toBool());
            QCOMPARE(service->property("options").toMap()["barTrayOrder"].toStringList(),
                QStringList({"tray","layout","network","clock","battery","notifications","sound"}));
            QVERIFY(service->property("popup").toString().isEmpty());
            QVERIFY(vertical ? center(speaker).y() > center(bell).y() : center(speaker).x() > center(bell).x());
            QVERIFY(click(&bar, "bar-volume"));
            QCOMPARE(service->property("popup").toString(), QStringLiteral("quick"));
            service->setProperty("popup", QString());
            // An out-of-bounds release cancels without firing an action.
            const auto end = center(speaker);
            QTest::mousePress(&bar, Qt::LeftButton, Qt::NoModifier, end);
            QTest::mouseMove(&bar, center(bell), 12);
            QTest::mouseMove(&bar, {5,5}, 12);
            QTest::mouseRelease(&bar, Qt::LeftButton, Qt::NoModifier, {5,5});
            QCOMPARE(service->property("writes").toInt(), writes+1);
            QVERIFY(!soundButton->property("pressed").toBool() && !soundButton->property("down").toBool());
            QVERIFY(service->property("popup").toString().isEmpty());
        }
        service->setProperty("options", originalOptions);
        bar.resize(1280,64);
        QTest::qWait(50);
        QVERIFY(!findItem(bar.contentItem(), "bar-power"));
        QVERIFY(!findItem(bar.contentItem(), "bar-workspace-1"));
        QVERIFY(click(&bar, "bar-overview"));
        QCOMPARE(service->property("views").toInt(), 1);
        QVERIFY(click(&bar, "bar-pin-files"));
        QCOMPARE(service->property("activated").toInt(), 37);
        QVERIFY(click(&bar, "bar-show-desktop"));
        for (int i = 0; i < 5; ++i)
            QTest::mouseClick(&bar, Qt::LeftButton, Qt::NoModifier, QPoint(bar.width() - 1, bar.height() - 1));
        QCOMPARE(service->property("desktop").toInt(), 6);
        QVERIFY(click(&bar, "bar-clock"));
        QCOMPARE(service->property("popup").toString(), QStringLiteral("calendar"));
        QVERIFY(click(&bar, "bar-launcher"));
        QCOMPARE(service->property("popup").toString(), QStringLiteral("launcher"));
        QVERIFY(click(&bar, "bar-search"));
        QVERIFY(service->property("popup").toString().isEmpty());

        // Hover long enough for a hint, then click without moving away.
        // Tooltips inside the bar used to intercept this click.
        auto *startButton = findItem(bar.contentItem(), "bar-launcher");
        QVERIFY(startButton);
        const auto startPoint = startButton->mapToScene(startButton->boundingRect().center()).toPoint();
        QTest::mouseMove(&bar,startPoint);
        QTRY_COMPARE(bar.rootObject()->property("hintLabel").toString(), QStringLiteral("Start"));
        QTest::mouseClick(&bar, Qt::LeftButton, Qt::NoModifier, startPoint);
        QCOMPARE(service->property("popup").toString(), QStringLiteral("launcher"));
        QVERIFY(bar.rootObject()->property("hintLabel").toString().isEmpty());
        service->setProperty("popup",QString());
        auto *record = findItem(bar.contentItem(), "bar-recording");
        auto *tray = findItem(bar.contentItem(), "bar-tray");
        QVERIFY(record && tray && !record->isVisible());
        service->setProperty("recordingState", 1);
        service->setProperty("recordingSeconds", 65);
        QTRY_COMPARE(record->property("elapsed").toString(), QStringLiteral("01:05"));
        service->setProperty("recordingSeconds", 3723);
        QTRY_COMPARE(record->property("elapsed").toString(), QStringLiteral("01:02:03"));
        for (int width : {1280, 640, 320}) {
            bar.resize(width, 64);
            QTRY_VERIFY(record->mapToScene(QPointF()).x() >= 42
                        && tray->mapToScene(QPointF()).x() <= width
                        && record->mapToScene(QPointF(record->width(), 0)).x()
                               <= tray->mapToScene(QPointF()).x());
            QVERIFY(click(&bar, "bar-recording"));
        }
        QCOMPARE(service->property("stopRequests").toInt(), 3);
        service->setProperty("recordingState", 2);
        QVERIFY(record->isVisible() && !click(&bar, "bar-recording"));
        service->setProperty("recordingState", 0);
        QVERIFY(!record->isVisible());
        bar.resize(1280, 64);
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-search")->isVisible());

        auto *files = findItem(bar.contentItem(), "bar-pin-files");
        QVERIFY(files);
        QTest::mouseClick(&bar, Qt::RightButton, Qt::NoModifier,
                          files->mapToScene(files->boundingRect().center()).toPoint());
        QCOMPARE(service->property("popup").toString(), QStringLiteral("tasks"));
        QCOMPARE(service->property("selectedGroup").toString(), QStringLiteral("files"));
        QQuickView menu(&engine, nullptr);
        menu.setResizeMode(QQuickView::SizeRootObjectToView);
        menu.resize(850, 535);
        menu.setSource(qml("Overlay"));
        QCOMPARE(menu.status(), QQuickView::Ready);
        menu.show();
        QVERIFY(QTest::qWaitForWindowExposed(&menu));
        QTest::qWait(200);
        QVERIFY(click(&menu, "task-pin"));
        QCOMPARE(service->property("pinChanged").toString(), QStringLiteral("files"));
        QVERIFY(click(&menu, "task-close"));
        QCOMPARE(service->property("closed").toString(), QStringLiteral("files"));
        service->setProperty("selectedGroup", QStringLiteral("photos"));
        QTest::qWait(50);
        QVERIFY(!click(&menu, "task-close"));
        QVERIFY(click(&menu, "task-pin"));
        QCOMPARE(service->property("pinChanged").toString(), QStringLiteral("photos"));
        QCOMPARE(findItem(menu.contentItem(), "task-pin")->property("text").toString(),
                 QStringLiteral("Unpin from taskbar"));
        // Right clicks must bypass left-click actions and keep existing app menus intact.
        const auto checkContext = [&](const QString &name, const QString &target) {
            service->setProperty("popup", QString());
            QVERIFY(click(&bar, name, Qt::RightButton));
            QCOMPARE(service->property("popup").toString(), QStringLiteral("context"));
            QCOMPARE(service->property("contextTarget").toString(), target);
            QTest::qWait(95);
            auto *popup = findItem(menu.contentItem(), "shell-context");
            QVERIFY(popup);
            const auto bounds = popup->mapRectToScene(popup->boundingRect());
            QVERIFY(menu.contentItem()->boundingRect().contains(bounds));
        };
        checkContext("bar-launcher", "start");
        QVERIFY(findItem(menu.contentItem(), "shell-clipboard"));
        QVERIFY(findItem(menu.contentItem(), "shell-power"));
        checkContext("bar-search", "search");
        QVERIFY(findItem(menu.contentItem(), "shell-launcher"));
        checkContext("bar-overview", "overview");
        QVERIFY(click(&menu, "shell-workspace-3"));
        QCOMPARE(service->property("workspace").toInt(), 3);
        checkContext("bar-layout", "layout");
        QCOMPARE(service->property("layoutIndex").toInt(), 0);
        QVERIFY(click(&menu, "shell-persian"));
        QCOMPARE(service->property("layoutIndex").toInt(), 1);
        checkContext("bar-network", "network");
        QVERIFY(click(&menu, "shell-Network"));
        QCOMPARE(service->property("settingsPage").toString(), QStringLiteral("Network"));
        checkContext("bar-volume", "sound");
        QVERIFY(findItem(menu.contentItem(), "shell-muted"));
        checkContext("bar-battery", "battery");
        QVERIFY(findItem(menu.contentItem(), "shell-power"));
        checkContext("bar-clock", "clock");
        QVERIFY(click(&menu, "shell-copy-time"));
        QCOMPARE(service->property("copies").toInt(), 1);
        checkContext("bar-show-desktop", "edge");
        QCOMPARE(service->property("desktop").toInt(), 6);
        QVERIFY(click(&menu, "shell-desktop"));
        QCOMPARE(service->property("desktop").toInt(), 7);
        service->setProperty("popup", QString());
        QTest::mouseClick(&bar, Qt::RightButton, Qt::NoModifier, QPoint(5, 22));
        QCOMPARE(service->property("contextTarget").toString(), QStringLiteral("taskbar"));
        QTest::qWait(95);
        QVERIFY(click(&menu, "shell-Taskbar"));
        QCOMPARE(service->property("settingsPage").toString(), QStringLiteral("Taskbar"));

        // Emulate a desktop callback at the last pixel. Both dimensions must flip.
        service->setProperty("contextPoint", QPointF(menu.width() - 1, menu.height() - 1));
        service->setProperty("contextTarget", "desktop");
        service->setProperty("popup", "context");
        QTest::qWait(100);
        auto *popup = findItem(menu.contentItem(), "shell-context");
        QVERIFY(popup);
        QVERIFY(menu.contentItem()->boundingRect().contains(popup->mapRectToScene(popup->boundingRect())));
        QTest::keyClick(&menu, Qt::Key_End);
        QTest::keyClick(&menu, Qt::Key_Up);
        QTest::keyClick(&menu, Qt::Key_Return);
        QCOMPARE(service->property("settingsPage").toString(), QStringLiteral("Displays"));
        service->setProperty("popup", "context");
        QTest::mouseClick(&menu, Qt::RightButton, Qt::NoModifier, QPoint(10, 10));
        QVERIFY(service->property("popup").toString().isEmpty());

        // A live preference change must affect the existing surface, and
        // newly opened menus should follow its edge and initial page.
        QVariantMap options{{"material", false}, {"animations", false}, {"barHeight", 44},
                            {"barTop", true}, {"barIconSize", 46}, {"barSpacing", 32},
                            {"barIndicator", 2}, {"hoverPreviews", false}, {"showSearch", false},
                            {"showTaskView", false}, {"showTray", false}, {"showLanguage", false},
                            {"showQuick", false}, {"showBell", false}, {"showDesktopEdge", false},
                            {"clockSeconds", true}, {"clock12", true}, {"showDate", false},
                            {"startColumns", 8}, {"startPlaces", false}, {"startAllApps", true}};
        service->setProperty("options", options);
        bar.resize(1280, 44);
        QTRY_COMPARE(qRound(bar.rootObject()->implicitHeight()), 44);
        QTRY_COMPARE(bar.rootObject()->property("iconSize").toInt(), 28);
        QVERIFY(!bar.rootObject()->property("previews").toBool());
        for (const auto *name : {"bar-search", "bar-overview", "bar-tray", "bar-layout", "bar-sound-button",
                                 "bar-notifications", "bar-show-desktop", "bar-indicator-files"}) {
            auto *item = findItem(bar.contentItem(), name);
            QVERIFY2(item && !item->isVisible(), name);
        }
        auto *clock = findItem(bar.contentItem(), "bar-clock-label");
        QVERIFY(clock && clock->isVisible());
        QCOMPARE(bar.rootObject()->property("timeFormat").toString(), QStringLiteral("h:mm:ss AP"));
        auto *date = findItem(bar.contentItem(), "bar-date-label");
        QVERIFY(date && !date->isVisible());
        QVERIFY(click(&bar, "bar-launcher"));
        QTRY_VERIFY(findItem(menu.contentItem(), "start-menu"));
        auto *start = findItem(menu.contentItem(), "start-menu");
        QTRY_COMPARE(start->property("columns").toInt(), 8);
        auto *footer = findItem(start,"launcher-footer");
        QVERIFY(footer && !footer->property("color").isValid());
        for (auto *child : footer->childItems()) {
            if (child->width() == footer->width() && child->property("color").isValid())
                QVERIFY(child->height() <= 1);
        }
        QCOMPARE(start->property("page").toString(), QStringLiteral("all"));
        QTRY_COMPARE(qRound(start->mapToScene(QPointF()).y()), 12);
        QVERIFY(click(&menu, "launcher-all"));
        QCOMPARE(start->property("page").toString(), QStringLiteral("start"));
        QVERIFY(!start->property("showPlaces").toBool());
        service->setProperty("popup", QString());

        // Keep the stop control reachable with a long recording and clock
        // on a very narrow display. The two targets must not overlap.
        service->setProperty("options", QVariantMap{{"barHeight", 44}, {"barSpacing", 32},
            {"barIconSize", 46}, {"clockSeconds", true}, {"clock12", true}, {"clockDateFormat", 3}});
        service->setProperty("recordingState", 1);
        bar.resize(440, 44);
        auto *launch = findItem(bar.contentItem(), "bar-launcher");
        QVERIFY(launch);
        QTRY_VERIFY(record->isVisible() && record->mapToScene(QPointF()).x() >=
                    launch->mapToScene(QPointF(launch->width(), 0)).x() &&
                    record->mapToScene(QPointF(record->width(), 0)).x() <= bar.width());
        QVERIFY(date->isVisible() && date->y() > clock->y());
        QVERIFY(date->property("font").value<QFont>().pixelSize() < clock->property("font").value<QFont>().pixelSize());
        QVERIFY(date->property("font").value<QFont>().weight() < clock->property("font").value<QFont>().weight());
        QVERIFY(click(&bar, "bar-recording"));
        QCOMPARE(service->property("stopRequests").toInt(), 4);

        service->setProperty("recordingState", 0);
        bar.resize(1440, 64);
        QVERIFY(QMetaObject::invokeMethod(service.get(), "addWindows"));
        options = {{"animations", false}, {"barCombine", 2}, {"barLabels", true},
                   {"barLabelWidth", 160}, {"barMargin", 8}, {"barRadius", 18},
                   {"barShowIdle", false}, {"barSearch", 1}, {"barNetwork", false},
                   {"barClock", 1}, {"barPercent", true}, {"hoverPreviews", false}};
        service->setProperty("options", options);
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-window-38"));
        QTest::qWait(80);
        auto *second = findItem(bar.contentItem(), "bar-window-38");
        QVERIFY(second && !second->property("selected").toBool());
        QCOMPARE(second->property("tip").toString(), QStringLiteral("Files · Images"));
        QCOMPARE(qRound(second->width()), 160);
        auto *withLabel = findItem(bar.contentItem(), "bar-window-37-highlight");
        QVERIFY(withLabel && withLabel->width() > withLabel->height());
        QVERIFY(findItem(bar.contentItem(), "bar-window-37")->property("selected").toBool());
        QVERIFY(!findItem(bar.contentItem(), "bar-pin-photos"));
        QVERIFY(findItem(bar.contentItem(), "bar-title-38")->isVisible());
        QCOMPARE(qRound(findItem(bar.contentItem(), "bar-search")->width()), 38);
        QVERIFY(!findItem(bar.contentItem(), "bar-network")->isVisible());
        QVERIFY(findItem(bar.contentItem(), "bar-battery-label")->isVisible());
        QCOMPARE(qRound(findItem(bar.contentItem(), "bar-surface")->y()), 8);
        QVERIFY(date->isVisible() && date->x() >= clock->width());
        // Native file hover raises an inactive task after a dwell, without
        // consuming the payload or toggling the already active window.
        QMimeData file;
        file.setUrls({QUrl::fromLocalFile("/tmp/luma-test.txt")});
        const auto hoverFile = [&](QQuickItem *button) {
            const QPoint at = button->mapToScene(button->boundingRect().center()).toPoint();
            QDragEnterEvent enter(at, Qt::CopyAction, &file, Qt::LeftButton, Qt::NoModifier);
            QGuiApplication::sendEvent(&bar, &enter);
            QDragMoveEvent move(at, Qt::CopyAction, &file, Qt::LeftButton, Qt::NoModifier);
            QGuiApplication::sendEvent(&bar, &move);
        };
        service->setProperty("activated", 0);
        hoverFile(second);
        QDragLeaveEvent leave;
        QGuiApplication::sendEvent(&bar, &leave);
        hoverFile(findItem(bar.contentItem(), "bar-window-37"));
        QTest::qWait(660);
        QCOMPARE(service->property("activated").toInt(), 0);
        QGuiApplication::sendEvent(&bar, &leave);
        hoverFile(second);
        QTRY_COMPARE_WITH_TIMEOUT(service->property("activated").toInt(), 38, 1600);
        QDropEvent release(second->mapToScene(second->boundingRect().center()),
                           Qt::CopyAction, &file, Qt::LeftButton, Qt::NoModifier);
        QGuiApplication::sendEvent(&bar, &release);
        QVERIFY(!release.isAccepted());
        service->setProperty("activated", 0);
        QVERIFY(click(&bar, "bar-window-38"));
        QCOMPARE(service->property("activated").toInt(), 38);
        QVERIFY(click(&bar, "bar-window-38", Qt::RightButton));
        QTRY_COMPARE(service->property("selectedWindow").toInt(), 38);
        QTRY_VERIFY(findItem(menu.contentItem(), "task-window-38"));
        QVERIFY(!findItem(menu.contentItem(), "task-window-37"));
        QVERIFY(click(&menu, "task-close"));
        QCOMPARE(service->property("closedWindow").toInt(), 38);
        service->setProperty("popup", QString());

        options.insert("barCombine", 1);
        options.insert("barCount", true);
        options.insert("hoverPreviews", true);
        options.insert("hoverDelay", 100);
        service->setProperty("options", options);
        QTest::qWait(80);
        QQuickView previews(&engine, nullptr);
        previews.setResizeMode(QQuickView::SizeRootObjectToView);
        previews.resize(540, 180);
        previews.setSource(qml("TaskPreviews"));
        QCOMPARE(previews.status(), QQuickView::Ready);
        previews.show();
        QVERIFY(QTest::qWaitForWindowExposed(&previews));
        auto *first = findItem(bar.contentItem(), "bar-window-37");
        QVERIFY(first);
        QTest::mouseMove(&bar, first->mapToScene(first->boundingRect().center()).toPoint());
        QTRY_VERIFY(findItem(previews.contentItem(), "preview-window-37"));
        QVERIFY(!findItem(previews.contentItem(), "preview-window-38"));
        second = findItem(bar.contentItem(), "bar-window-38");
        QVERIFY(second);
        QTest::mouseMove(&bar, second->mapToScene(second->boundingRect().center()).toPoint());
        QTRY_VERIFY(findItem(previews.contentItem(), "preview-window-38"));
        QVERIFY(!findItem(previews.contentItem(), "preview-window-37"));
        service->setProperty("popup", QString());
        bar.resize(550, 64);
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-pin-files"));
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-count-files")->isVisible());
        QVERIFY(!findItem(bar.contentItem(), "bar-window-38"));
        QVERIFY(click(&bar, "bar-pin-files"));
        QTRY_VERIFY(findItem(previews.contentItem(), "preview-window-37"));
        // Small logical screens can only show one card per page.
        if (previews.rootObject()->property("pages").toInt() > 1)
            QVERIFY(click(&previews, "preview-next"));
        QTRY_VERIFY(findItem(previews.contentItem(), "preview-window-38"));
        service->setProperty("popup", QString());

        QQuickView preset(&engine, nullptr);
        preset.setResizeMode(QQuickView::SizeRootObjectToView);
        preset.resize(560, 440);
        preset.setSource(qml("TaskbarPreview"));
        QCOMPARE(preset.status(), QQuickView::Ready);
        preset.show();
        QVERIFY(QTest::qWaitForWindowExposed(&preset));
        QVERIFY(click(&preset, "bar-preset-2"));
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-window-37"));
        QVERIFY(click(&preset, "bar-preset-0"));
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-pin-files"));
        QCOMPARE(qRound(findItem(bar.contentItem(), "bar-surface")->y()), 0);

        bar.resize(1440, 64);
        QVERIFY(QMetaObject::invokeMethod(service.get(), "pinFiles"));
        service->setProperty("options", QVariantMap{{"animations",false},{"hoverPreviews",false}});
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-pin-photos"));
        QTest::qWait(80);
        QVERIFY(click(&bar, "bar-pin-files", Qt::RightButton));
        QTRY_VERIFY(findItem(menu.contentItem(), "task-split"));
        QVERIFY(click(&menu, "task-split"));
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-window-38"));
        QTest::qWait(60);
        QVERIFY(click(&bar, "bar-window-38", Qt::RightButton));
        QTRY_VERIFY(findItem(menu.contentItem(), "task-split"));
        QVERIFY(click(&menu, "task-split"));
        QTRY_VERIFY(findItem(bar.contentItem(), "bar-pin-files"));
        QTest::qWait(60);
        const auto centre = [&](const QString &name) {
            auto *item = findItem(bar.contentItem(), name);
            return item->mapToScene(item->boundingRect().center()).toPoint();
        };
        const auto src = centre("bar-pin-files"), dst = centre("bar-pin-photos");
        QTest::mousePress(&bar, Qt::LeftButton, Qt::NoModifier, src);
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(&bar, src + (dst - src) * i / 6, 12);
        QTest::mouseRelease(&bar, Qt::LeftButton, Qt::NoModifier, dst);
        QCOMPARE(service->property("moved").toString(), QStringLiteral("files>photos"));

        // All styles are patches on visible controls. A style can be edited
        // after applying, including on a vertical rail.
        service->setProperty("popup",QString());
        preset.resize(710, 1220);
        QTRY_VERIFY(findItem(preset.contentItem(), "bar-preset-5"));
        QTRY_VERIFY(findItem(preset.contentItem(), "bar-preset-7"));
        QVERIFY(!findItem(preset.contentItem(), "bar-preset-8"));
        const QVariantMap manual{{"barHeight",72},{"barStart",1},{"barStartScale",115},
                                 {"barIconSize",33},{"barFinish",2},{"barColor","#214060"},
                                 {"barPillColor","#3477aa"},{"barSpacing",14}};
        service->setProperty("options",manual);
        for (int i = 0; i < 6; ++i) {
            const QString id = "bar-preset-" + QString::number(i);
            QVERIFY2(click(&preset, id),qPrintable(id));
            QTRY_COMPARE(preset.rootObject()->property("selected").toInt(), i);
            // Check the applied edge independently of the preview's matching logic.
            const auto options = service->property("options").toMap();
            QCOMPARE(options.value("barEdge", -1).toInt(), i == 3 ? 1 : 0);
            if (i == 1) {
                QTRY_VERIFY(findItem(bar.contentItem(),"bar-pin-files-highlight"));
                auto *halo = findItem(bar.contentItem(),"bar-pin-files-highlight");
                QTRY_VERIFY(halo->width() > 0);
                QCOMPARE(halo->width(),halo->height());
                QCOMPARE(halo->property("radius").toReal(),halo->width()/2);
                auto *dot = findItem(bar.contentItem(),"bar-elastic");
                QVERIFY(dot);
                QTRY_COMPARE(dot->width(),dot->height());
            }
            if (i == 4) {
                auto *leading = findItem(bar.contentItem(), "bar-surface");
                auto *apps = findItem(bar.contentItem(), "bar-app-island");
                QVERIFY(leading && apps);
                QTRY_VERIFY(apps->isVisible());
                QTRY_VERIFY(apps->x() - (leading->x() + leading->width()) >= 5);
            }
            for (auto it=manual.cbegin();it!=manual.cend();++it)
                QCOMPARE(options.value(it.key()),it.value());
        }
        for (int i : {6, 7}) {
            QVERIFY(click(&preset,"bar-preset-" + QString::number(i)));
            QTRY_COMPARE(preset.rootObject()->property("selected").toInt(), i);
            const auto options = service->property("options").toMap();
            QCOMPARE(options.value("barAppearance").toInt(), i - 5);
            QCOMPARE(options.value("barHeight").toInt(), 48);
            QCOMPARE(options.value("barSearch").toInt(), 1);
            QCOMPARE(options.value("barIconSize").toInt(), 24);
            QVERIFY(options.value("barColor").toString().isEmpty());
            auto *surface = findItem(bar.contentItem(), "bar-surface");
            QVERIFY(surface);
            QTRY_COMPARE(surface->width(), bar.rootObject()->width());
            QTRY_COMPARE(surface->property("color").value<QColor>().lightness() > 128, i == 6);
            QTRY_COMPARE(surface->property("frosted").toBool(), i == 6);
            if (i == 7) {
                auto *line = findItem(bar.contentItem(), "bar-top-line");
                QVERIFY(line && line->isVisible());
                QCOMPARE(line->height(), 1);
                QVERIFY(line->property("color").value<QColor>().alphaF() < .10);
                const auto tint = surface->property("color").value<QColor>();
                QVERIFY(tint.alphaF() > .93 && tint.alphaF() < 1.0);
                QVERIFY(tint.lightness() < 40);
                auto custom = options;
                custom["barOpacity"] = 50;
                service->setProperty("options", custom);
                QTRY_VERIFY(surface->property("color").value<QColor>().alphaF() < .50);
                custom["barTrayStyle"] = 3;
                service->setProperty("options", custom);
                QTRY_VERIFY(surface->property("frosted").toBool());
                service->setProperty("options", options);
                QTRY_VERIFY(!surface->property("frosted").toBool());
            }
        }
        QVERIFY(click(&preset, "bar-preset-3"));
        QTRY_VERIFY(findItem(bar.contentItem(),"bar-finder")->isVisible());
        QTest::qWait(110);
        QVERIFY(click(&bar, "bar-finder-finder-go"));
        QTRY_COMPARE(service->property("contextTarget").toString(),QString("finder-go"));
        QTRY_VERIFY(findItem(menu.contentItem(), "shell-place:music"));
        QVERIFY(click(&menu, "shell-place:music"));
        QTRY_COMPARE(service->property("launched").toString(),QString("place:music"));
        service->setProperty("popup",QString());
        QVERIFY(click(&bar,"bar-finder-finder-window"));
        QTRY_VERIFY(findItem(menu.contentItem(), "shell-finder-focus-38"));
        QVERIFY(click(&menu,"shell-finder-focus-38"));
        QTRY_COMPARE(service->property("activated").toInt(),38);
        service->setProperty("popup",QString());
        for (const int side : {2,3}) {
            bar.resize(64,1024);
            service->setProperty("options",QVariantMap{{"barEdge",side},{"barHeight",64},
                {"barTrayHover",true},{"barShape",1},{"barMargin",6},{"animations",false},
                {"barElastic",true},{"barPillWidth",23},{"barPillHeight",4},{"hoverPreviews",false}});
            QTRY_VERIFY(bar.rootObject()->property("vertical").toBool());
            QTest::qWait(110);
            for (const auto *id : {"bar-layout","bar-pin-files","bar-pin-photos","bar-sound-button",
                                  "bar-clock","bar-tray","bar-notifications","bar-show-desktop"}) {
                auto *item = findItem(bar.contentItem(), id);
                QVERIFY2(item && item->isVisible(),id);
                QVERIFY2(QRect(0,0,64,1024).contains(centre(id)),id);
            }
            auto *highlight = findItem(bar.contentItem(),"bar-pin-files-highlight");
            QVERIFY(highlight);
            QCOMPARE(highlight->width(),highlight->height());
            QCOMPARE(highlight->property("radius").toReal(),highlight->width()/2);
            const auto photo = centre("bar-pin-photos"), folder = centre("bar-pin-files");
            QVERIFY(photo.y() > folder.y());
            QVERIFY(qAbs(photo.x()-32) < 3);
            QTest::mouseMove(&bar,folder);
            QTRY_VERIFY(!bar.rootObject()->property("hoveringTray").toBool());
            QTRY_VERIFY(findItem(bar.contentItem(),"bar-tray-handle")->isVisible());
            QTest::mouseMove(&bar,centre("bar-clock"));
            QTRY_VERIFY(bar.rootObject()->property("hoveringTray").toBool());
            QVERIFY(click(&bar,"bar-clock"));
            QCOMPARE(service->property("popup").toString(),QString("calendar"));
            service->setProperty("popup",QString());
            QVERIFY(click(&bar,"bar-network",Qt::RightButton));
            QCOMPARE(service->property("contextTarget").toString(),QString("network"));
            const auto anchor = service->property("contextPoint").toPoint();
            QVERIFY((anchor-centre("bar-network")).manhattanLength() <= 2);
            service->setProperty("popup",QString());
            QVERIFY(click(&bar,"bar-pin-files",Qt::RightButton));
            QCOMPARE(service->property("taskCenter").toInt(),folder.y());
            service->setProperty("popup",QString());
            QVERIFY(click(&bar,"bar-pin-files"));
            QCOMPARE(service->property("popup").toString(),QString("preview"));
            QCOMPARE(service->property("taskCenter").toInt(),folder.y());
            service->setProperty("popup",QString());
            auto *marker = findItem(bar.contentItem(),"bar-elastic");
            QVERIFY(marker && marker->isVisible());
            QCOMPARE(qRound(marker->width()),23);
            QCOMPARE(qRound(marker->height()),4);
            QCOMPARE(centre("bar-elastic").y(),folder.y());
            service->setProperty("moved",QString());
            QTest::mousePress(&bar, Qt::LeftButton, Qt::NoModifier, folder);
            for (int i = 1; i <= 6; ++i)
                QTest::mouseMove(&bar, folder + (photo-folder) * i / 6, 15);
            QTest::mouseRelease(&bar, Qt::LeftButton, Qt::NoModifier, photo);
            QCOMPARE(service->property("moved").toString(),QString("files>photos"));
        }
    }

    void powerMenu_data() {
        QTest::addColumn<QString>("action");
        QTest::newRow("logout") << QStringLiteral("logout");
        QTest::newRow("reboot") << QStringLiteral("reboot");
        QTest::newRow("restart-shell") << QStringLiteral("restart-shell");
        QTest::newRow("reload-compositor") << QStringLiteral("reload-compositor");
        QTest::newRow("poweroff") << QStringLiteral("poweroff");
        QTest::newRow("suspend") << QStringLiteral("suspend");
        QTest::newRow("hibernate") << QStringLiteral("hibernate");
        QTest::newRow("lock") << QStringLiteral("lock");
    }

    void powerMenu() {
        QFETCH(QString, action);
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        // This service only records requests. The session backend is never constructed.
        mock.setData(R"(import QtQuick
            QtObject {
                property string popup: "launcher"
                property var apps: [{id:"files",name:"Luma Files",icon:"icons/folder.svg"}]
                property string userName: "Luma"
                property string powerChoice: ""
                function openPower(id) { powerChoice = id; popup = "power" }
                property bool powerBusy: false
                property bool canSuspend: true
                property bool canHibernate: true
                property bool canReloadCompositor: false
                function lockSession() { requested = "lock"; calls++ }
                property string powerError: ""
                property string requested: ""
                property int calls: 0
                function available(id) { return true }
                function taskPinned(id) { return false }
                function toggleTaskPin(id) {}
                function toggle(id) { popup = popup === id ? "" : id }
                function powerAction(id) { requested = id; calls++; powerBusy = true }
            })",
                     QUrl());
        std::unique_ptr<QObject> service(mock.create());
        QVERIFY2(service, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("desk", service.get());
        QQuickView overlay(&engine, nullptr);
        overlay.setResizeMode(QQuickView::SizeRootObjectToView);
        overlay.resize(850, 535);
        overlay.setSource(qml("Overlay"));
        QCOMPARE(overlay.status(), QQuickView::Ready);
        overlay.show();
        QVERIFY(QTest::qWaitForWindowActive(&overlay));
        QTest::qWait(195);
        const bool reload = action == "reload-compositor";
        service->setProperty("canReloadCompositor", reload);
        QVERIFY(click(&overlay, "launcher-power"));
        QCOMPARE(service->property("popup").toString(), QStringLiteral("launcher"));
        QCOMPARE(findItem(overlay.contentItem(), "launcher-reload-compositor") != nullptr, reload);
        QVERIFY(click(&overlay, QStringLiteral("launcher-") + action));
        if (action == "lock") {
            QCOMPARE(service->property("requested").toString(), action);
            QCOMPARE(service->property("calls").toInt(), 1);
            QVERIFY(service->property("popup").toString() != "power");
            return;
        }
        QCOMPARE(service->property("popup").toString(), QStringLiteral("power"));
        QCOMPARE(service->property("powerChoice").toString(), action);
        const QString button = QStringLiteral("power-") + action;
        QTest::qWait(195);
        auto *cancel = findItem(overlay.contentItem(), "power-cancel");
        QVERIFY(cancel);
        QTRY_VERIFY(cancel->hasActiveFocus());
        auto *dialog = findItem(overlay.contentItem(), "power-dialog");
        auto *backdrop = findItem(overlay.contentItem(), "power-backdrop");
        auto *body = findItem(overlay.contentItem(), "power-message");
        QVERIFY(dialog && backdrop && body);
        QVERIFY(backdrop->isVisible());
        QCOMPARE(backdrop->size(), QSizeF(overlay.size()));
        const auto center = dialog->mapToScene(dialog->boundingRect().center());
        QVERIFY(qAbs(center.x() - overlay.width() / 2.0) <= 0.5);
        QVERIFY(qAbs(center.y() - overlay.height() / 2.0) <= 0.5);
        QVERIFY(!body->property("truncated").toBool());
        if (action == "logout") {
            const auto gap = cancel->mapToScene(QPointF()).y() -
                             body->mapToScene(QPointF(0, body->implicitHeight())).y();
            QVERIFY(gap >= 20 && gap < 45);
        }
        if (reload || action == "restart-shell") {
            auto *title = findItem(overlay.contentItem(), "power-title");
            auto *warning = findItem(overlay.contentItem(), "power-message");
            QVERIFY(title && warning);
            QCOMPARE(title->property("text").toString(), reload ? QStringLiteral("Restart compositor?")
                                                                : QStringLiteral("Restart shell?"));
            const auto text = warning->property("text").toString();
            QVERIFY(text.contains("clipboard history"));
            QVERIFY(text.contains(reload ? "Close all apps" : "Apps stay open"));
            if (reload) QVERIFY(text.contains("background clients will disconnect"));
            QVERIFY(!warning->property("truncated").toBool());
        }
        if (action == "hibernate" || action == "suspend") {
            auto *title = findItem(overlay.contentItem(), "power-title");
            QVERIFY(title);
            QCOMPARE(title->property("text").toString(), action == "hibernate"
                     ? QStringLiteral("Hibernate this computer?") : QStringLiteral("Put this computer to sleep?"));
        }
        QTest::keyClick(&overlay, Qt::Key_Return);
        auto *reloadButton = findItem(overlay.contentItem(), "power-reload-compositor");
        QVERIFY(reloadButton);
        QCOMPARE(reloadButton->isVisible(), reload);
        QVERIFY(click(&overlay, button));
        QTest::keyClick(&overlay, Qt::Key_Escape);
        QVERIFY(click(&overlay, button));
        QVERIFY(click(&overlay, "power-cancel"));
        QVERIFY(click(&overlay, button));
        QCOMPARE(service->property("calls").toInt(), 0);

        QVERIFY(click(&overlay, "power-confirm"));
        QCOMPARE(service->property("requested").toString(), action);
        QVERIFY(!click(&overlay, "power-confirm"));
        QTest::keyClick(&overlay, Qt::Key_Escape);
        QCOMPARE(service->property("popup").toString(), QStringLiteral("power"));
        QCOMPARE(service->property("calls").toInt(), 1);

        const QString error = QStringLiteral("Request denied");
        service->setProperty("powerError", error);
        service->setProperty("powerBusy", false);
        auto *message = findItem(overlay.contentItem(), "power-message");
        QVERIFY(message);
        QCOMPARE(message->property("text").toString(), error);
        QVERIFY(click(&overlay, "power-cancel"));
        QVERIFY(click(&overlay, button));
        QVERIFY(message->property("text").toString() != error);
        QVERIFY(click(&overlay, "power-close"));
        QVERIFY(service->property("popup").toString().isEmpty());
        QCOMPARE(service->property("calls").toInt(), 1);
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");
    ShellTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "ShellTest.moc"
