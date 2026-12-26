#include "AccentIcons.h"
#include "IconNames.h"
#include <QScopeGuard>
#include <QTemporaryDir>

#include <QGuiApplication>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSvgRenderer>
#include <QTest>
#include <memory>

class AccentIconsTest final : public QObject {
    Q_OBJECT
    const QDir root{QStringLiteral(LUMA_QML_DIR)};
    const QDir source{root.filePath("icons")};

  private slots:
    void originalAndTint_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("folder") << QStringLiteral("folder");
        QTest::newRow("planet") << QStringLiteral("planet");
    }
    void originalAndTint() {
        QFETCH(QString, name);
        AccentIcons icons(source);
        QSvgRenderer svg(source.filePath(name + ".svg"));
        QVERIFY(svg.isValid());
        QImage baseline(svg.defaultSize(), QImage::Format_ARGB32_Premultiplied);
        baseline.fill(Qt::transparent);
        QPainter painter(&baseline);
        svg.render(&painter);
        painter.end();
        const auto original = icons.requestImage(name + "/733ed0", nullptr, {});
        QCOMPARE(original, baseline);
        const auto green = icons.requestImage(name + "/07884a", nullptr, {});
        QVERIFY(original != green);
        QCOMPARE(green.size(), original.size());
        int dark = 255, light = 0, colored = 0;
        for (int y = 0; y < green.height(); ++y) {
            for (int x = 0; x < green.width(); ++x) {
                const auto pixel = green.pixelColor(x, y);
                QCOMPARE(pixel.alpha(), original.pixelColor(x, y).alpha());
                if (pixel.alpha() > 220) {
                    colored += pixel.green() > pixel.red() + 18;
                    dark = std::min(dark, pixel.lightness());
                    light = std::max(light, pixel.lightness());
                }
            }
        }
        QVERIFY(colored > 80);
        QVERIFY(light - dark > 70);
        QCOMPARE(icons.requestImage(name + "/07884a", nullptr, {}).cacheKey(), green.cacheKey());
        QVERIFY(!icons.windowIcon(name, "#07884a").isNull());
    }

    void sizeAndBoundaries() {
        AccentIcons icons(source);
        QSize actual;
        QCOMPARE(icons.requestImage("folder/ffffff", &actual, QSize(64, 64)).size(), QSize(64, 56));
        QCOMPARE(actual, QSize(64, 56));
        QCOMPARE(icons.requestImage("folder/000000", &actual, QSize(-1, 28)).size(), QSize(32, 28));
        QCOMPARE(icons.requestImage("planet/778899", &actual, QSize(65536, 65536)).size(), QSize(512, 512));
        for (const auto *id : {"../folder/123456", "folder/abcdef1", "folder/XYZXYZ", "folder",
                               "browser/123456", "gear/123456", "photos/123456"})
            QVERIFY(icons.requestImage(id, &actual, {}).isNull());
    }

    void fluentAssets() {
        AccentIcons icons(source);
        const QDir assets(source.filePath("fluent"));
        const auto files = assets.entryList({"*.svg"}, QDir::Files);
        QCOMPARE(files.size(), 108);
        QSet<QString> keys;
        for (const auto &file : files) {
            const bool line = file.startsWith("line-");
            const auto name = QFileInfo(file).completeBaseName().section('-', 1);
            keys.insert(name);
            const auto id = line ? "line/fluent/" + name + "/ff30bd" : "app/fluent/" + name;
            const auto image = icons.requestImage(id, nullptr, QSize(40,40));
            QVERIFY2(!image.isNull(), qPrintable(id));
            bool painted = false;
            for (int y = 0; y < image.height() && !painted; ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    const auto pixel = image.pixelColor(x,y);
                    if (pixel.alpha() < 150) continue;
                    if (line) QVERIFY(pixel.red() > 240 && pixel.green() < 60 && pixel.blue() > 175);
                    painted = true;
                    break;
                }
            }
            QVERIFY2(painted, qPrintable(id));
            if (!line) {
                if (source.exists(name + ".svg"))
                    QCOMPARE(icons.sources().value("icons/" + name + ".svg").toString(), name);
                QVERIFY(!icons.windowIcon(name, "#101010", 0).isNull());
            }
        }
        const auto &expected = lumaIconNames();
        QCOMPARE(keys, QSet<QString>(expected.begin(), expected.end()));
        QVERIFY(icons.requestImage("line/fluent/volume-2/ffffff", nullptr, {}) !=
                icons.requestImage("line/fluent/volume-3/ffffff", nullptr, {}));
        const auto coverage = [&icons](const QString &name) {
            const auto image = icons.requestImage("line/fluent/" + name + "/ffffff", nullptr, {48,48});
            int pixels = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    pixels += image.pixelColor(x,y).alpha() > 128;
            return pixels;
        };
        QVERIFY(coverage("wifi") > coverage("wifi-mid"));
        QVERIFY(coverage("wifi-mid") > coverage("wifi-low"));
        for (const auto *id : {"app/foo/folder", "app/fluent/../gear", "app/fluent/external",
                               "line/fluent/bell/abc", "line/fluent/unknown/123456"})
            QVERIFY(icons.requestImage(id, nullptr, {}).isNull());
    }

    void settingsArtwork() {
        AccentIcons icons(source);
        const auto gear = icons.requestImage("app/fluent/gear", nullptr, QSize(24, 24));
        QVERIFY(!gear.isNull());
        const auto hub = gear.pixelColor(12, 8);
        QVERIFY(hub.alpha() > 225 && hub.blue() > hub.red() + 85);
        QVERIFY(gear.pixelColor(0, 0).alpha() < 15);
        QList<QImage> rendered;
        for (const auto *name : {"home", "monitor", "refresh-cw", "bluetooth", "wifi", "personalization",
                                 "apps", "user", "displays", "volume-2", "bell", "lock", "languages", "console"}) {
            const auto image = icons.requestImage(QStringLiteral("app/fluent/") + name, nullptr, {20, 20});
            QCOMPARE(image.size(), QSize(20, 20));
            QVERIFY2(!rendered.contains(image), name);
            rendered.append(image);
        }
    }

    void partialCustomPack() {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_DATA_HOME");
            else qputenv("XDG_DATA_HOME", previous);
        });
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        const QString token(64, 'b');
        const auto dir = data.filePath("luma/icon-packs/" + token);
        QVERIFY(QDir().mkpath(dir));
        QImage pic(24, 24, QImage::Format_ARGB32);
        pic.fill(Qt::magenta);
        QVERIFY(pic.save(dir + "/folder.png"));
        QVERIFY(pic.save(dir + "/download.png"));
        AccentIcons icons(source);
        const QSize bounds(48,48);
        for (const auto &id : {"app/" + token + "/folder", "line/" + token + "/folder/00ff00"}) {
            const auto image = icons.requestImage(id, nullptr, bounds);
            QCOMPARE(image.size(), bounds);
            QCOMPARE(image.pixelColor(3,3), QColor(Qt::magenta));
        }
        QCOMPARE(icons.requestImage("app/" + token + "/download", nullptr, bounds).pixelColor(3,3), QColor(Qt::magenta));
        QCOMPARE(icons.requestImage("app/" + token + "/monitor", nullptr, bounds),
                 icons.requestImage("app/fluent/monitor", nullptr, bounds));
        QCOMPARE(icons.requestImage("app/" + token + "/gear", nullptr, bounds),
                 icons.requestImage("app/fluent/gear", nullptr, bounds));
        QCOMPARE(icons.requestImage("line/" + token + "/bell/7faaaaaa", nullptr, bounds),
                 icons.requestImage("line/fluent/bell/7faaaaaa", nullptr, bounds));
    }

    void switchPacks() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData("import QtQuick\nQtObject { property var options: ({accent:'#733ed0'}) }", {});
        std::unique_ptr<QObject> appearance(mock.create());
        QVERIFY2(appearance, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("lumaAppearance", appearance.get());
        AccentIcons::install(&engine, source);
        QQmlComponent view(&engine);
        view.setData(R"QML(import QtQuick
            Item {
                readonly property url app: Theme.icon('gear')
                readonly property url place: Theme.placeIcon('download')
                readonly property url thirdParty: Theme.themedIcon('file:///other/icons/gear.svg')
                readonly property url preview: Theme.packIcon('folder', 0)
                readonly property url glyph: symbol.children[0].source
                readonly property int status: symbol.children[0].status
                readonly property bool fallback: symbol.children[1].active
                Icon { id: symbol; name: 'search'; color: '#667788' }
                Icon { id: settings; name: 'settings'; artwork: Theme.placeIcon('gear') }
                readonly property url titleIcon: settings.children[0].source
            })QML", QUrl::fromLocalFile(root.filePath("Probe.qml")));
        std::unique_ptr<QObject> item(view.create());
        QVERIFY2(item, qPrintable(view.errorString()));
        QCOMPARE(item->property("app").toUrl(), QUrl("image://lumaaccent/app/fluent/gear"));
        QCOMPARE(item->property("titleIcon").toUrl(), item->property("app").toUrl());
        QVERIFY(appearance->setProperty("options", QVariantMap{{"highContrast", true}}));
        QVERIFY(item->property("titleIcon").toUrl().toString().startsWith("image://lumaaccent/line/fluent/settings/"));
        QVERIFY(appearance->setProperty("options", QVariantMap{}));
        QCOMPARE(item->property("place").toUrl(), QUrl("image://lumaaccent/app/fluent/download"));
        QCOMPARE(item->property("glyph").toUrl(), QUrl("image://lumaaccent/line/fluent/search/667788"));
        QTRY_COMPARE(item->property("status").toInt(), 1);
        QVERIFY(!item->property("fallback").toBool());
        QVERIFY(appearance->setProperty("options", QVariantMap{{"iconPack", 1}}));
        QCOMPARE(item->property("app").toUrl(), QUrl::fromLocalFile(source.filePath("gear.svg")));
        QVERIFY(item->property("glyph").toUrl().isEmpty());
        QVERIFY(item->property("titleIcon").toUrl().isEmpty());
        QVERIFY(item->property("place").toUrl().isEmpty());
        QVERIFY(item->property("fallback").toBool());
        const QString token(64, 'd');
        QVERIFY(appearance->setProperty("options", QVariantMap{{"iconPack", 2}, {"customIconPack", token}}));
        QCOMPARE(item->property("glyph").toUrl(), QUrl("image://lumaaccent/line/" + token + "/search/667788"));
        QTRY_COMPARE(item->property("status").toInt(), 1);
        QCOMPARE(item->property("app").toUrl(), QUrl("image://lumaaccent/app/" + token + "/gear"));
        QCOMPARE(item->property("titleIcon").toUrl(), item->property("app").toUrl());
        QCOMPARE(item->property("place").toUrl(), QUrl("image://lumaaccent/app/" + token + "/download"));
        QCOMPARE(item->property("preview").toUrl(), QUrl("image://lumaaccent/app/fluent/folder"));
        QCOMPARE(item->property("thirdParty").toUrl(), QUrl("file:///other/icons/gear.svg"));
    }

    void liveBindings() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData("import QtQuick\nQtObject { property var options: ({accent:'#733ed0'}) }", {});
        std::unique_ptr<QObject> appearance(mock.create());
        QVERIFY2(appearance, qPrintable(mock.errorString()));
        auto *context = engine.rootContext();
        context->setContextProperty("lumaAppearance", appearance.get());
        const QDir deployed(root.filePath("icons/../icons"));
        context->setContextProperty("catalog", QUrl::fromLocalFile(deployed.filePath("folder.svg")));
        auto *icons = new AccentIcons(deployed);
        engine.addImageProvider("lumaaccent", icons);
        context->setContextProperty("lumaIconSources", icons->sources());
        QQmlComponent view(&engine);
        view.setData(R"QML(import QtQuick
            QtObject {
                readonly property url direct: Theme.icon('folder')
                readonly property url fromCatalog: Theme.themedIcon(catalog)
                readonly property url thirdParty: Theme.themedIcon('file:///other/icons/folder.svg')
                readonly property url original: Theme.icon('browser')
            })QML", QUrl::fromLocalFile(root.filePath("Probe.qml")));
        std::unique_ptr<QObject> object(view.create());
        QVERIFY2(object, qPrintable(view.errorString()));
        QCOMPARE(object->property("direct").toUrl(), QUrl("image://lumaaccent/folder/733ed0"));
        QVERIFY(appearance->setProperty("options", QVariantMap{{"accent", "#e37111"}}));
        const QUrl updated("image://lumaaccent/folder/e37111");
        QCOMPARE(object->property("direct").toUrl(), updated);
        QCOMPARE(object->property("fromCatalog").toUrl(), updated);
        QCOMPARE(object->property("thirdParty").toUrl(), QUrl("file:///other/icons/folder.svg"));
        QCOMPARE(object->property("original").toUrl(), QUrl::fromLocalFile(source.filePath("browser.svg")));
    }

    void fallbackWithoutProvider() {
        QQmlEngine engine;
        QQmlComponent view(&engine);
        view.setData("import QtQuick\nQtObject { property url path: Theme.icon('folder') }",
                     QUrl::fromLocalFile(root.filePath("Probe.qml")));
        std::unique_ptr<QObject> object(view.create());
        QVERIFY2(object, qPrintable(view.errorString()));
        QCOMPARE(object->property("path").toUrl(), QUrl::fromLocalFile(source.filePath("folder.svg")));
    }
};

QTEST_MAIN(AccentIconsTest)
#include "AccentIconsTest.moc"
