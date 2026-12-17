#include "Config.h"
#include "Layout.h"
#include "Plugins.h"
#include "Runtime.h"
#include "Windows.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#define VERIFY(expr)                                                                                    \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            qCritical() << "Failed at line" << __LINE__ << #expr;                                       \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

QQuickItem *findVisual(QQuickItem *root, const QString &name) {
    if (root->objectName() == name)
        return root;
    for (auto *child : root->childItems())
        if (auto *match = findVisual(child, name))
            return match;
    return nullptr;
}
int main(int argc, char **argv) {
    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    qunsetenv("NIRI_SOCKET");
    QTemporaryDir dir;
    VERIFY(dir.isValid());
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    Config config(dir.filePath("studio.toml"));
    Runtime runtime;
    Layout layout;
    Plugins plugins(dir.filePath("plugins"));
    Windows windows;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("configStore", &config);
    engine.rootContext()->setContextProperty("runtimeSource", &runtime);
    engine.rootContext()->setContextProperty("layoutEngine", &layout);
    engine.rootContext()->setContextProperty("windowController", &windows);
    engine.rootContext()->setContextProperty("pluginsStore", &plugins);
    engine.load(QUrl("qrc:/qml/Main.qml"));
    VERIFY(!engine.rootObjects().isEmpty());
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    VERIFY(window != nullptr);
    window->requestActivate();
    VERIFY(QTest::qWaitForWindowActive(window));
    auto find = [&](const QString &name) { return findVisual(window->contentItem(), name); };
    auto click = [&](const QString &name) {
        auto *item = find(name);
        if (!item || !item->isVisible() || !item->isEnabled())
            return false;
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        if (!window->contentItem()->boundingRect().contains(point))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        QTest::qWait(35);
        return config.error().isEmpty();
    };
    VERIFY(config.values()["layout"] == "floating");
    QTest::keyClick(window, Qt::Key_F1);
    VERIFY(config.values()["layout"] == "classic");
    QTest::keyClick(window, Qt::Key_F3);
    VERIFY(config.values()["layout"] == "tiling");
    VERIFY(click("layout-Floating"));
    VERIFY(config.values()["layout"] == "floating");
    VERIFY(click("switch-animations"));
    VERIFY(config.values()["animations"] == false);
    VERIFY(click("accent-2"));
    VERIFY(config.values()["accent"] == "#C249AA");
    VERIFY(click("slider-gap"));
    VERIFY(config.values()["gap"].toInt() == 16);
    VERIFY(click("switch-dock"));
    VERIFY(!config.values()["dock"].toBool());
    QTest::keyClick(window, Qt::Key_F1);
    QTest::keyClick(window, Qt::Key_F2);
    QTest::qWait(260);
    VERIFY(config.values()["layout"] == "floating");
    auto *file = find("surface-Home");
    VERIFY(file);
    auto drag = [&] {
        QPoint at = file->mapToScene(QPointF(195, 23)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseMove(window, at + QPoint(38, 22), 40);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at + QPoint(38, 22));
        QTest::qWait(35);
    };
    auto x = file->mapToScene(QPointF()).x();
    drag();
    VERIFY(file->mapToScene(QPointF()).x() > x + 20);
    QTest::keyClick(window, Qt::Key_F3);
    QTest::qWait(50);
    x = file->mapToScene(QPointF()).x();
    drag();
    VERIFY(qFuzzyCompare(file->mapToScene(QPointF()).x(), x));
    VERIFY(click("resetBtn"));
    auto *dialog = window->findChild<QObject *>("confirmReset");
    VERIFY(dialog && dialog->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    VERIFY(QTest::qWaitFor([&] { return !dialog->property("visible").toBool(); }));
    window->resize(800, 544);
    QTest::qWait(80);
    VERIFY(click("nav-1"));
    VERIFY(QTest::qWaitFor([&] { return !windows.busy(); }));
    VERIFY(click("win-refresh"));
    VERIFY(QTest::qWaitFor([&] { return !windows.busy(); }));
    VERIFY(windows.items().isEmpty());
    for (const auto *name : {"win-focus", "win-left", "win-right", "win-center", "win-fill", "win-float",
                             "win-tile", "win-undo"}) {
        auto *button = find(name);
        VERIFY(button && button->isVisible() && !button->isEnabled());
    }
    VERIFY(click("nav-2"));
    VERIFY(plugins.error().isEmpty());
    VERIFY(plugins.renderEnabled(runtime.data(), config.values()).isEmpty());
    VERIFY(click("plugin-desk-stats"));
    VERIFY(plugins.error().isEmpty());
    Plugins restored(plugins.directory());
    VERIFY(restored.error().isEmpty());
    const auto enabled = restored.renderEnabled(runtime.data(), config.values());
    VERIFY(enabled.size() == 1 && enabled.first().toMap().value("id") == "desk-stats");
    VERIFY(click("nav-0"));
    VERIFY(find("surface-Home") && find("surface-Home")->isVisible());
    VERIFY(config.values()["layout"] == "tiling");
    VERIFY(find("panelPlugins") &&
           find("panelPlugins")->property("text").toString().contains("Windows"));
    window->resize(417, 469);
    QTest::qWait(100);
    VERIFY(find("compactMenu") && find("compactMenu")->isVisible());
    VERIFY(click("layout-Classic"));
    VERIFY(config.values()["layout"] == "classic");
    VERIFY(click("nav-2"));
    VERIFY(click("plugin-desk-stats"));
    VERIFY(plugins.renderEnabled(runtime.data(), config.values()).isEmpty());
    QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
    QTest::qWait(90);
    VERIFY(click("win-refresh"));
    QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
    QTest::qWait(80);
    VERIFY(find("surface-Home")->isVisible());
    VERIFY(Config::validate(config.path()));
    return 0;
}
