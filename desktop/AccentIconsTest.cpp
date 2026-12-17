#include "AccentIcons.h"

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
