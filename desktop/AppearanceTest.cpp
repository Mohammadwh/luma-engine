#include "SessionPreferences.h"
#include "Appearance.h"
#include "WallpaperFrames.h"
#include "CustomIconPack.h"
#include "GameMode.h"
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickView>
#include "CursorThemes.h"
#include <QTemporaryDir>
#include <QTest>
#include <QSettings>
#include <QSignalSpy>

namespace {
QQuickItem *findItem(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = findItem(child, name))
            return match;
    return nullptr;
}
} // namespace

class AppearanceTest : public QObject {
    Q_OBJECT
  private slots:
    void defaultBlue() {
        Appearance store;
        QVERIFY(store.reset());
        QCOMPARE(store.options().value("accent").toString(), QString("#2aabee"));
        QCOMPARE(store.options().value("barAppearance").toInt(), 1);
        QCOMPARE(store.options().value("barSearch").toInt(), 1);
    }
    void switchMovies() {
        Appearance store;
        QVERIFY(store.reset());
        const auto root=QStringLiteral(LUMA_QML_DIR "/");
        QQuickView view;
        view.rootContext()->setContextProperty("lumaAppearance",&store);
        view.rootContext()->setContextProperty("wallpaperFrames", new WallpaperFrames(&view));
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(320,180);
        view.setSource(QUrl::fromLocalFile(root+"WallpaperView.qml"));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        for (auto clip : {"eclipse","win-glow-1","win-sunrise-1","blue-bloom","silk"}) {
            const auto url=QUrl::fromLocalFile(root+"motion/"+clip+".mp4");
            QVERIFY(store.setWallpaper(url));
            QTRY_VERIFY(view.findChild<QObject*>("wallpaperPlayer"));
            auto *player=view.findChild<QObject*>("wallpaperPlayer");
            QTRY_COMPARE(player->property("source").toUrl(),url);
            const auto start=player->property("position").toLongLong();
            QTRY_VERIFY_WITH_TIMEOUT(player->property("position").toLongLong()>start+120,6000);
            // A moving clock alone does not prove that the scene graph drew the movie.
            if (view.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
                QVERIFY(view.findChild<QObject*>("wallpaper-software-surface"));
                const auto first = view.grabWindow();
                QVERIFY(!first.isNull());
                QTRY_VERIFY_WITH_TIMEOUT(view.grabWindow() != first, 3000);
            }
            view.rootObject()->setProperty("suspended", true);
            QTRY_COMPARE(player->property("playbackState").toInt(), 2); // PausedState
            const auto paused = player->property("position").toLongLong();
            QTest::qWait(180);
            QCOMPARE(player->property("position").toLongLong(), paused);
            view.rootObject()->setProperty("suspended", false);
            QTRY_VERIFY_WITH_TIMEOUT(player->property("position").toLongLong()>paused+120,6000);
        }
        QVERIFY(store.reset());
    }
    void perDisplayWallpapers() {
        Appearance store;
        QVERIFY(store.reset());
        const auto root = QStringLiteral(LUMA_QML_DIR "/");
        const auto image = QUrl::fromLocalFile(root + "backgrounds/arch.webp");
        const auto clip = QUrl::fromLocalFile(root + "motion/eclipse.mp4");
        const auto shared = QUrl::fromLocalFile(QDir::home().filePath("wallpaper.png"));
        QVERIFY(store.setWallpaper(shared));
        Appearance other;
        QVERIFY(store.setOutputWallpaper("DP-1", image));
        QVERIFY(other.setOutputWallpaper("HDMI-A-1", clip));
        QTRY_COMPARE(store.outputWallpaperUrls().size(), 2);
        QCOMPARE(store.wallpaperUrl(), shared);
        QCOMPARE(store.outputWallpaperUrls()["DP-1"].toUrl(), image);
        QCOMPARE(store.outputWallpaperUrls()["HDMI-A-1"].toUrl(), clip);
        QVERIFY(!store.setOutputWallpaper("../bad", image));
        QVERIFY(!store.setOutputWallpaper("DP-1", QUrl("https://example.org/u.png")));
        QVERIFY(store.apply({{"outputWallpapers",QVariantMap{}}}));
        QCOMPARE(store.outputWallpaperUrls().size(), 2);
        QQuickView view;
        view.rootContext()->setContextProperty("lumaAppearance",&store);
        view.setSource(QUrl::fromLocalFile(root + "WallpaperView.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        auto *item = view.rootObject();
        item->setProperty("sample", true);
        item->setProperty("outputName", "DP-1");
        QTRY_COMPARE(item->property("sourceUrl").toUrl(), image);
        item->setProperty("outputName", "HDMI-A-1");
        QTRY_COMPARE(item->property("sourceUrl").toUrl(), clip);
        QVERIFY(item->property("video").toBool());
        QVERIFY(store.setOutputWallpaper("HDMI-A-1", {}));
        QTRY_COMPARE(item->property("sourceUrl").toUrl(), shared);
        QVERIFY(!item->property("video").toBool());
        QVERIFY(store.undo());
        QTRY_COMPARE(item->property("sourceUrl").toUrl(), clip);
        QVERIFY(store.resetKeys({"outputWallpapers"}));
        QCOMPARE(store.outputWallpaperUrls().size(), 0);
        QCOMPARE(store.wallpaperUrl(), shared);
        QVERIFY(store.reset());
    }
    void visualPresets() {
        Appearance store;
        QVERIFY(store.reset());
        const auto root=QStringLiteral(LUMA_QML_DIR "/");
        QQuickView view;
        view.rootContext()->setContextProperty("lumaAppearance",&store);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(970,860);
        view.setSource(QUrl::fromLocalFile(root+"TerminalLogo.qml"));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        auto click=[&](QString name) {
            auto *item=findItem(view.rootObject(),name);
            QVERIFY2(item,qPrintable(name));
            QVERIFY(QMetaObject::invokeMethod(item,"clicked"));
        };
        for (auto name : {"arch","cachyos","nixos","debian","ubuntu","fedora","manjaro","gentoo",
                          "linuxmint","opensuse","endeavouros","freebsd"}) {
            click("preset-logo-"+QString(name));
            QCOMPARE(view.rootObject()->property("chosen").toString(),QString(name));
        }
        click("art-small");
        QVERIFY(view.rootObject()->property("compact").toBool());
        click("art-tint-Lavender");
        QCOMPARE(view.rootObject()->property("tint").toString(),QString("#c7a6fa"));
        view.setSource(QUrl::fromLocalFile(root+"Personalization.qml"));
        QCOMPARE(view.status(),QQuickView::Ready);
        // The palette cards and saved overrides must agree with the rendered
        // surface. A white user-selected background used to be clamped dark.
        auto renderedColor = [&](const char *name) {
            QQmlExpression expr(qmlContext(view.rootObject()),view.rootObject(),QString::fromLatin1(name));
            return expr.evaluate().value<QColor>();
        };
        QVERIFY(store.apply({{"barInk","#ffffff"}}));
        click("appearance-preset-8");
        QCOMPARE(renderedColor("Theme.base"), QColor("#f3f5fa"));
        QVERIFY(renderedColor("Theme.text").lightness() < 80);
        QVERIFY(store.options()["barInk"].toString().isEmpty());
        click("appearance-preset-9");
        QCOMPARE(renderedColor("Theme.base"), QColor("#202126"));
        QVERIFY(renderedColor("Theme.text").lightness() > 200);
        QCOMPARE(store.options()["barAppearance"].toInt(),2);
        QVERIFY(store.apply({{"baseColor","#ffffff"},{"panelColor","#fcfcfc"},{"barColor","#ffffff"}}));
        QCOMPARE(renderedColor("Theme.base"), QColor("#ffffff"));
        QCOMPARE(renderedColor("Theme.panel"), QColor("#fcfcfc"));
        QCOMPARE(renderedColor("Theme.barColor"), QColor("#ffffff"));
        QVERIFY(renderedColor("Theme.text").lightness() < 80);
        QVERIFY(store.reset());
        view.rootObject()->setProperty("active","effects");
        auto themes=store.cursorThemes();
        qInfo()<<"Xcursor designs"<<themes.size();
        QVERIFY(!CursorThemes::valid("../foo"));
        if (!themes.isEmpty()) {
            auto name=themes.first().toMap()["name"].toString();
            click("preset-cursor-"+name);
            QCOMPARE(store.options()["cursorTheme"].toString(),name);
            QVERIFY(store.apply({{"pointerSize",100}}));
            QCOMPARE(store.options()["pointerSize"].toInt(),64);
        }
        view.rootObject()->setProperty("active","background");
        int section = 0;
        for (const QString family : {"bloom","glow","captured","sunrise","flow"}) {
            click("win-motion-" + QString::number(section++));
            const QStringList variants = family == "bloom" ? QStringList{"light","dark"}
                                                            : QStringList{"1","2","3","4"};
            for (const auto &variant : variants) {
                const bool still = family == "bloom" || family == "captured";
                const auto base = root + (still ? "backgrounds/" : "motion/") + "win-" + family + "-" + variant;
                const auto path = QUrl::fromLocalFile(base + (still ? ".jpg" : ".mp4"));
                QVERIFY(QFile::exists(base + (still ? ".jpg" : ".webp")));
                click((still ? "preset-picture-" : "preset-motion-") + path.toString());
                QCOMPARE(store.wallpaperUrl(),path);
                QCOMPARE(store.options()["wallpaperMode"].toInt(),0);
            }
        }
        view.rootObject()->setProperty("active","color");
        view.rootObject()->setProperty("active","background");
        auto *flow = findItem(view.rootObject(),"win-motion-4");
        QVERIFY(flow && flow->property("primary").toBool());
        for (auto name : {"borealis","eclipse","solstice","silk","eclipse-night","blue-bloom"}) {
            const auto path=QUrl::fromLocalFile(root+"motion/"+name+".mp4");
            click("preset-motion-"+path.toString());
            QCOMPARE(store.wallpaperUrl(),path);
            QCOMPARE(store.options()["wallpaperMode"].toInt(),0);
            QVERIFY(!store.options()["rotationEnabled"].toBool());
        }
        QVERIFY(store.reset());
    }

    void material() {
        GlassProvider provider;
        const auto image = provider.requestImage("111024/733ed0/9", nullptr, {});
        QVERIFY(!image.isNull());
        QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
        QCOMPARE(qAlpha(image.pixel(25, 25)), 255);
        // A banded shader would produce long constant runs along a row.
        int changes = 0;
        for (int x = 100; x < 700; ++x)
            changes += image.pixel(x, 200) != image.pixel(x + 1, 200);
        QVERIFY(changes > 120);
    }

    void independentPreferences() {
        SessionPreferences ui, other;
        QVERIFY(ui.setName("   نام   کاربر "));
        QVERIFY(ui.setAnonymous(true));
        QVERIFY(ui.setCapture(false));
        QVERIFY(ui.setMonogram(true));
        QCOMPARE(ui.displayName(), QString("نام کاربر"));
        QVERIFY(Appearance().reset());
        QTRY_VERIFY(other.anonymous() && !other.capture() && other.monogram());
        QCOMPARE(other.displayName(), ui.displayName());
        QVERIFY(!Appearance().options().contains("name"));
        QVERIFY(other.setCapture(true));
        QTRY_VERIFY(ui.capture());
        QVERIFY(other.resources().value("memory").toDouble() > 0);
    }

    void liquid() {
        Appearance store;
        QVERIFY(store.reset());
        QVERIFY(!store.options()["liquidGlass"].toBool());
        QVERIFY(store.apply({{"liquidGlass",true},{"glassStrength",180}}));
        QCOMPARE(store.options()["glassStrength"].toInt(),100);
        for (int p = 0; p < 10; ++p) {
            QVERIFY(store.apply({{"palette",p},{"accent","#087860"}}));
            QCOMPARE(store.options()["palette"].toInt(),p);
            QVERIFY(store.options()["liquidGlass"].toBool());
        }
        GlassProvider provider;
        const auto first = provider.requestImage("frost/222233/115599/14/2/426789/222222/0/10/0/-",nullptr,{});
        const auto second = provider.requestImage("frost/242226/665512/14/2/367198/550022/1/10/0/-",nullptr,{});
        QVERIFY(!first.isNull() && !second.isNull());
        QCOMPARE(qAlpha(first.pixel(0,0)),0);
        QCOMPARE(qAlpha(first.pixel(20,20)),255);
        QVERIFY(first.pixel(100,100) != second.pixel(100,100));
        const auto plain = provider.requestImage("frost/222233/115599/14/2/426789/222222/0/10/0/-/plain",nullptr,{});
        QCOMPARE(plain.size(), first.size());
        QCOMPARE(qAlpha(plain.pixel(0,0)),0);
        QCOMPARE(first.pixel(100,100),plain.pixel(100,100));
        QVERIFY(qRed(first.pixel(100,0)) > qRed(plain.pixel(100,0)));
        QVERIFY(provider.requestImage("frost/invalid",nullptr,{}).isNull());
        QVERIFY(store.apply({{"shortcutKeys","ZIDRAMVNBQ------"}}));
        QCOMPARE(store.options()["shortcutKeys"].toString(),QString("-IDRAMVNBQ------"));
        QVERIFY(store.reset());
    }

    void shapedGlass() {
        GlassProvider provider;
        const QString base = "frost/222233/115599/27/2/426789/222222/0/10/0/-/380/56/76/48/";
        const auto lit = provider.requestImage(base+"80/500/980/220/52/0",nullptr,{});
        const auto plain = provider.requestImage(base+"0/500/980/220/52/0",nullptr,{});
        QCOMPARE(lit.size(),QSize(380,56));
        QCOMPARE(qAlpha(lit.pixel(0,0)),0);
        QCOMPARE(qAlpha(lit.pixel(190,27)),255);
        QVERIFY(qRed(lit.pixel(190,0)) > qRed(plain.pixel(190,0)));
    }

    void startLogo() {
        QFile prefs(QDir::home().filePath("luma/appearance.json"));
        QVERIFY(prefs.open(QIODevice::WriteOnly));
        prefs.write(QJsonDocument(QJsonObject{{"barStart",3},{"barColor","#304058"},
                                               {"barHeight",80},{"barFinish",3}}).toJson());
        prefs.close();
        Appearance store;
        QCOMPARE(store.options()["barStart"].toInt(),0);
        QCOMPARE(store.options()["barHeight"].toInt(),80);
        QVERIFY(store.apply({{"barStart",3}}));
        QCOMPARE(Appearance().options()["barStart"].toInt(),3);
        QVERIFY(!store.setStartLogo(QUrl("https://invalid.invalid/picture.png")));
        QVERIFY(!store.setStartLogo(QUrl::fromLocalFile(prefs.fileName())));
        QVERIFY(store.setStartLogo(QUrl::fromLocalFile(QDir::home().filePath("wallpaper.png"))));
        QVERIFY(!store.startLogoUrl().isEmpty());
        QCOMPARE(store.startLogoUrl().scheme(),QString("data"));
        QCOMPARE(Appearance().options()["barStart"].toInt(),4);
        QVERIFY(store.exportProfile("MyLogo"));
        QFile exported(store.lastExport());
        QVERIFY(exported.open(QIODevice::ReadOnly));
        const auto blob = exported.readAll();
        QVERIFY(!blob.contains("barStartPicture"));
        QVERIFY(!blob.contains("wallpaper.png"));
        QVERIFY(store.reset());
    }

    void customIconPacks() {
        Appearance store;
        QVERIFY(store.reset());
        QCOMPARE(store.options()["iconPack"].toInt(), 0);
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto source = QUrl::fromLocalFile(folder.path() + "/");
        const auto sample = QDir::home().filePath("wallpaper.png");
        QVERIFY(!store.importIconPack(QUrl("https://invalid.invalid/icons")));
        QVERIFY(QFile::copy(sample, folder.filePath("unlisted.png")));
        QVERIFY(QFile::link(sample, folder.filePath("search.png")));
        QFile unsafe(folder.filePath("gear.svg"));
        QVERIFY(unsafe.open(QIODevice::WriteOnly));
        unsafe.write("<svg width='24' height='24'><rect width='24' height='24'/>"
                     "<image href='file:///tmp/untrusted.png'/></svg>");
        unsafe.close();
        QImage blank(24, 24, QImage::Format_ARGB32);
        blank.fill(Qt::transparent);
        QVERIFY(blank.save(folder.filePath("bell.png")));
        QVERIFY(!store.importIconPack(source));
        QCOMPARE(store.options()["iconPack"].toInt(), 0);

        QFile svg(folder.filePath("folder.svg"));
        QVERIFY(svg.open(QIODevice::WriteOnly));
        svg.write("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'>"
                  "<circle cx='5' cy='5' r='4' fill='red'/></svg>");
        svg.close();
        QVERIFY2(store.importIconPack(source), qPrintable(store.error()));
        QCOMPARE(store.customIconCount(), 1);
        QCOMPARE(store.customIconName(), QFileInfo(folder.path()).fileName());
        QCOMPARE(store.options()["iconPack"].toInt(), 2);
        const auto id = store.options()["customIconPack"].toString();
        QVERIFY(CustomIconPack::validId(id));
        QVERIFY(!CustomIconPack::validId(QString(64, 'A')));
        QVERIFY(CustomIconPack::iconPath(id, "../folder").isEmpty());
        QVERIFY(CustomIconPack::iconPath(id, "search").isEmpty());
        const QImage raster(CustomIconPack::iconPath(id, "folder"));
        QCOMPARE(raster.size(), QSize(256, 256));
        QCOMPARE(raster.pixelColor(128, 128), QColor(Qt::red));
        QVERIFY(store.importIconPack(source));
        QCOMPARE(store.options()["customIconPack"].toString(), id);
        QVERIFY(store.saveProfile("Icons"));

        QVERIFY(QFile::remove(folder.filePath("search.png")));
        QVERIFY(QFile::copy(sample, folder.filePath("search.png")));
        QVERIFY(store.importIconPack(source));
        QCOMPARE(store.customIconCount(), 2);
        QVERIFY(store.options()["customIconPack"].toString() != id);
        QVERIFY(folder.remove());
        QCOMPARE(Appearance().customIconCount(), 2);
        QVERIFY(store.undo());
        QCOMPARE(store.options()["customIconPack"].toString(), id);
        QCOMPARE(store.customIconCount(), 1);
        QVERIFY(store.resetKeys({"iconPack"}));
        QCOMPARE(store.options()["iconPack"].toInt(), 0);
        QCOMPARE(store.customIconCount(), 1);
        QVERIFY(store.reset());
        QCOMPARE(store.customIconCount(), 0);
        QVERIFY(store.loadProfile("Icons"));
        QCOMPARE(store.options()["iconPack"].toInt(), 2);
        QCOMPARE(store.options()["customIconPack"].toString(), id);
        QVERIFY(store.removeProfile("Icons"));
        QVERIFY(store.exportProfile("Portable icons"));
        QFile exported(store.lastExport());
        QVERIFY(exported.open(QIODevice::ReadOnly));
        const auto options = QJsonDocument::fromJson(exported.readAll()).object()["options"].toObject();
        QVERIFY(!options.contains("customIconPack"));
        QCOMPARE(options.value("iconPack").toInt(-1), 0);
        QVERIFY(store.reset());
    }

    void preferences() {
        Appearance first, second;
        QVERIFY(first.reset());
        QVERIFY(first.apply({{"accent", "#118855"}, {"radius", 160}}));
        QTRY_COMPARE(second.options().value("accent").toString(), QString("#118855"));
        QCOMPARE(second.options().value("radius").toInt(), 18);
        QVERIFY(!first.setWallpaper(QUrl("https://invalid.invalid/not-a-picture")));
        QVERIFY(first.setWallpaper(QUrl::fromLocalFile(QDir::home().filePath("wallpaper.png"))));
        QTRY_COMPARE(second.wallpaperUrl(), first.wallpaperUrl());
        Appearance restored;
        QCOMPARE(restored.options(), first.options());
        QVERIFY(first.reset());
        QTRY_COMPARE(second.options(), first.options());
    }

    void oldDefaultsAndCustomSize() {
        QDir().mkpath(QDir::home().filePath("luma"));
        QFile file(QDir::home().filePath("luma/appearance.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"barHeight":64,"barIconSize":31,"liquidGlass":true})");
        file.close();
        Appearance store;
        QCOMPARE(store.options()["barHeight"].toInt(), 48);
        QCOMPARE(store.options()["barIconSize"].toInt(), 24);
        QVERIFY(store.options()["liquidGlass"].toBool());
        QVERIFY(store.apply({{"barHeight",64},{"barIconSize",31}}));
        QCOMPARE(Appearance().options()["barHeight"].toInt(), 64);
        QVERIFY(store.reset());
    }

    void legacyBarAndMotion() {
        QFile file(QDir::home().filePath("luma/appearance.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"barTop":true,"barHeight":56,"palette":3})");
        file.close();
        Appearance store;
        QCOMPARE(store.options().value("barEdge").toInt(), 1);
        QCOMPARE(store.options().value("barAppearance").toInt(), 0);
        QCOMPARE(store.options().value("barSearch").toInt(), 0);
        QCOMPARE(store.options().value("barAutoHide").toInt(), 0);
        QVERIFY(store.apply({{"barEdge",3}, {"cursorMode",3}, {"barAutoHide",1},
                             {"cursorDuration",900}, {"windowClose",42}}));
        const auto current = Appearance().options();
        QVERIFY(!current.value("barTop").toBool());
        QCOMPARE(current.value("barEdge").toInt(), 3);
        QCOMPARE(current.value("cursorDuration").toInt(), 300);
        QCOMPARE(current.value("windowClose").toInt(), 8);
        QCOMPARE(current.value("barHeight").toInt(), 56);
        QVERIFY(store.undo());
        QCOMPARE(store.options().value("barEdge").toInt(), 1);
        QVERIFY(store.options().value("barTop").toBool());
        QVERIFY(store.apply({{"barTop",false}}));
        QCOMPARE(store.options().value("barEdge").toInt(), 0);
        QVERIFY(store.reset());
    }

    void gameModeIsReversible() {
        Appearance store;
        QVERIFY(store.reset());
        QVERIFY(!GameMode::active(store.options(), true));
        QVERIFY(store.apply({{"gameMode",1}, {"animations",true}, {"liquidGlass",true},
                             {"altMotion",210}, {"cursorMode",2}, {"barFinish",3}, {"quickTiles","game,focus"}}));
        const auto prefs = store.options();
        QCOMPARE(prefs.value("quickTiles").toString(), QString("game,focus"));
        QVERIFY(!GameMode::active(prefs, false));
        QVERIFY(GameMode::active(prefs, true));
        const auto reduced = GameMode::effective(prefs, true);
        QVERIFY(!reduced.value("animations").toBool());
        QVERIFY(!reduced.value("liquidGlass").toBool());
        QCOMPARE(reduced.value("barFinish").toInt(), 0);
        QCOMPARE(reduced.value("altMotion").toInt(), 0);
        QCOMPARE(reduced.value("cursorMode").toInt(), 0);
        QCOMPARE(GameMode::effective(prefs,false),prefs);
        QCOMPARE(prefs.value("cursorMode").toInt(),2);
        QVERIFY(store.apply({{"gameMode",2}}));
        QVERIFY(GameMode::active(store.options(), false));
        QVERIFY(store.reset());
    }

    void quickTiles() {
        Appearance store;
        QVERIFY(store.reset());
        const QString order = "mic,wifi,sound";
        QVERIFY(store.apply({{"quickTiles", order}}));
        QCOMPARE(Appearance().options()["quickTiles"].toString(), order);
        QVERIFY(store.reset());
        for (const auto *bad : {"", "wifi,mic,mic", "sound,unknown", "wifi,,mic"}) {
            store.apply({{"quickTiles", bad}});
            QCOMPARE(store.options()["quickTiles"], store.defaults()["quickTiles"]);
        }
    }

    void trayPreferences() {
        Appearance store;
        QVERIFY(store.reset());
        const QStringList original{"tray", "layout", "network", "sound", "battery", "clock", "notifications"};
        QCOMPARE(store.options().value("barTrayStyle").toInt(), 0);
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), original);
        auto moved = original;
        moved.move(6, 0);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("store", &store);
        QQmlExpression drag(engine.rootContext(), nullptr, QStringLiteral(
            "store.apply({barTrayOrder: ['notifications','tray','layout','network','sound','battery','clock']})"));
        QVERIFY2(drag.evaluate().toBool(), qPrintable(drag.error().toString()));
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), moved);
        QCOMPARE(Appearance().options(), store.options());
        QVERIFY(store.undo());
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), original);

        // Preserve valid entries, discard duplicates and fill missing slots.
        const QVariantList partial{"notifications", "unknown", "notifications", 42, "tray"};
        QVERIFY(store.apply({{"barTrayOrder", partial}, {"barTrayStyle", 3}, {"barBattery", false}}));
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), moved);
        QVERIFY(store.saveProfile("Custom tray"));
        QVERIFY(store.resetKeys({"barTrayStyle", "barTrayOrder"}));
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), original);
        QCOMPARE(store.options().value("barTrayStyle").toInt(), 0);
        QVERIFY(!store.options().value("barBattery").toBool());
        QVERIFY(store.loadProfile("Custom tray"));
        QCOMPARE(store.options().value("barTrayOrder").toStringList(), moved);
        QCOMPARE(store.options().value("barTrayStyle").toInt(), 3);
        QVERIFY(store.removeProfile("Custom tray"));
        QVERIFY(store.reset());
    }

    void liveEditsAndUndo() {
        Appearance first, second;
        QVERIFY(first.reset());
        QCOMPARE(first.defaults().value("barHeight").toInt(), 48);
        QVERIFY(first.defaults().value("showClock").toBool());
        QVERIFY(!first.categories().isEmpty());
        QVERIFY(first.apply({{"barHeight", 48}}));
        QVERIFY(first.apply({{"barHeight", 53}}));
        QVERIFY(first.apply({{"barHeight", 59}}));
        QVERIFY(first.canUndo());
        QVERIFY(first.undo());
        QCOMPARE(first.options(), first.defaults());
        QVERIFY(!first.canUndo());
        // The second process has not received a watcher event yet.
        QVERIFY(first.apply({{"barHeight", 74}, {"palette", 7}}));
        QVERIFY(second.apply({{"showClock", false}}));
        QCOMPARE(second.options().value("barHeight").toInt(), 74);
        QCOMPARE(second.options().value("palette").toInt(), 7);
        QVERIFY(first.undo());
        QCOMPARE(first.options().value("barHeight").toInt(), 48);
        QVERIFY(!first.options().value("showClock").toBool());
        QVERIFY(first.apply({{"barHeight", 61}}));
        QVERIFY(second.apply({{"barHeight", 48}}));
        QVERIFY(!first.undo());
        QCOMPARE(first.options().value("barHeight").toInt(), 48);
        QVERIFY(first.resetKeys({"barHeight"}));
        QCOMPARE(first.options().value("barHeight").toInt(), 48);
        QVERIFY(!first.options().value("showClock").toBool());
        QVERIFY(first.reset());
        QCOMPARE(first.options(), first.defaults());
        QVERIFY(first.undo());
        QVERIFY(!first.options().value("showClock").toBool());
        QVERIFY(first.reset());
    }

    void profiles() {
        Appearance first, second;
        const auto wallpaper = QUrl::fromLocalFile(QDir::home().filePath("wallpaper.png"));
        const auto name = QStringLiteral("شب آبی");
        QVERIFY(first.apply({{"barHeight", 52}, {"showClock", false}, {"wallpaperMode", 2},
                             {"folderColor", "#009966"}}));
        QVERIFY(first.setWallpaper(wallpaper));
        QCOMPARE(first.options().value("wallpaperMode").toInt(), 0);
        QVERIFY(!first.saveProfile("../outside"));
        QVERIFY(!first.saveProfile("hidden/file"));
        QVERIFY(!first.saveProfile("   "));
        QVERIFY(!first.saveProfile(QString(70, 'x')));
        QVERIFY(first.saveProfile(name));
        QVERIFY(!first.saveProfile(name));
        QTRY_COMPARE(second.profiles(), QStringList{name});
        QVERIFY(second.reset());
        QVERIFY(second.loadProfile(name));
        QCOMPARE(second.options().value("barHeight").toInt(), 52);
        QCOMPARE(second.options().value("folderColor").toString(), QStringLiteral("#009966"));
        QVERIFY(!second.options().value("showClock").toBool());
        QCOMPARE(second.wallpaperUrl(), wallpaper);
        QVERIFY(second.apply({{"barHeight", 76}}));
        QVERIFY(second.saveProfile(name, true));
        Appearance restored;
        QVERIFY(restored.reset());
        QVERIFY(restored.loadProfile(name));
        QCOMPARE(restored.options().value("barHeight").toInt(), 76);
        QVERIFY(restored.removeProfile(name));
        QVERIFY(!restored.removeProfile(name));
        QVERIFY(!restored.loadProfile(name));
        QTRY_VERIFY(first.profiles().isEmpty());
        QVERIFY(restored.reset());
    }

    void portableWidgets() {
        Appearance appearance;
        QVERIFY(appearance.reset());
        QVariantList widgets{
            QVariantMap{{"kind","image"},{"picture","/private/family.png"}},
            QVariantMap{{"kind","todo"},{"tasks",QVariantList{QVariantMap{{"title","privateTask"}}}}},
            QVariantMap{{"kind","weather"},{"text","privateCity"}},
            QVariantMap{{"kind","user"},{"text","privateUser"}},
            QVariantMap{{"kind","timer"},{"until",4000},{"duration",60},{"seconds",11}}};
        QVERIFY(appearance.apply({{"desktopWidgets",widgets}}));
        const auto initial = appearance.options().value("desktopWidgets").toList();
        QCOMPARE(initial.size(),5);
        QCOMPARE(initial.first().toMap().value("picture").toString(),QString("/private/family.png"));
        QVERIFY(appearance.exportProfile("Widgets"));
        QCOMPARE(appearance.options().value("desktopWidgets").toList(),initial);
        QFile file(appearance.lastExport());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        file.close();
        QVERIFY(!bytes.contains("private"));
        QVERIFY(appearance.reset());
        QVERIFY(appearance.importProfile(QUrl::fromLocalFile(file.fileName())));
        const auto shared = appearance.options().value("desktopWidgets").toList();
        QCOMPARE(shared.size(),5);
        QVERIFY(!shared.first().toMap().contains("picture"));
        QVERIFY(shared.at(1).toMap().value("tasks").toList().isEmpty());
        QCOMPARE(shared.last().toMap().value("until").toLongLong(),0);
        QCOMPARE(shared.last().toMap().value("seconds").toInt(),60);
        auto document = QJsonDocument::fromJson(bytes).object();
        document.insert("options",QJsonObject{{"desktopWidgets",QJsonValue::fromVariant(initial)}});
        QFile bad(QDir::home().filePath("bad-widget.luma.json"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write(QJsonDocument(document).toJson());
        bad.close();
        QVERIFY(!appearance.importProfile(QUrl::fromLocalFile(bad.fileName())));
        QCOMPARE(appearance.options().value("desktopWidgets").toList(),shared);
        QVERIFY(appearance.reset());
    }

    void migrateBundledMedia() {
        const QString old="/usr/local/lib/luma-0.9.0/share/luma/desktop/";
        const auto root=QStringLiteral(LUMA_QML_DIR "/");
        for (const QString stem : {"win-bloom-light","win-bloom-dark","win-captured-1",
                                   "win-captured-2","win-captured-3","win-captured-4"}) {
            const auto still = "backgrounds/" + stem + ".jpg";
            QCOMPARE(Appearance::installedMedia(old+"motion/"+stem+".mp4",root),root+still);
            QCOMPARE(Appearance::installedMedia(old+still,root),root+still);
            const auto userVideo = "/home/user/motion/" + stem + ".mp4";
            QCOMPARE(Appearance::installedMedia(userVideo,root),userVideo);
        }
        for (const auto *file : {"motion/eclipse.mp4","motion/blue-bloom.mp4","motion/win-glow-1.mp4",
                                 "logos/luma.png","backgrounds/arch.webp"})
            QCOMPARE(Appearance::installedMedia(old+file,root),QFileInfo(root+file).absoluteFilePath());
        for (const auto &file : QStringList{old+"motion/missing.mp4",old+"motion/../logos/luma.png",
                                            "/home/user/motion/eclipse.mp4",old+"icons/test.svg"})
            QCOMPARE(Appearance::installedMedia(file,root),file);
    }

    void privateTransfer() {
        Appearance appearance;
        QVERIFY(appearance.reset());
        const auto root = QDir::homePath()+"/luma/";
        auto file = QDir::home().filePath("wallpaper.png");
        auto picture = QUrl::fromLocalFile(file);
        auto clip = QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"));
        QVERIFY(appearance.setWallpaper(clip));
        QVERIFY(appearance.setOutputWallpaper("DP-1",picture));
        QVERIFY(appearance.setStartLogo(picture));
        QTemporaryDir icons;
        QVERIFY(icons.isValid());
        QVERIFY(QFile::copy(file, icons.filePath("folder.png")));
        QVERIFY(appearance.importIconPack(QUrl::fromLocalFile(icons.path())));
        QVariantMap task{{"title","Important meeting"},{"done",true}};
        QVariantList entries{QVariantMap{{"kind","image"},{"picture",file}},
                             QVariantMap{{"kind","todo"},{"tasks",QVariantList{task}}}};
        QVERIFY(appearance.apply({{"loginPicture",picture.toString()},{"desktopWidgets",entries},{"barHeight",66}}));
        QVERIFY(appearance.saveProfile("Saved"));
        {
            QSettings prefs(root+"taskbar.ini",QSettings::IniFormat);
            prefs.setValue("pins",QStringList{"files","browser"});
            prefs.setValue("accessToken","never-transfer-this");
            QFile layouts(root+"layouts");
            QVERIFY(layouts.open(QIODevice::WriteOnly));
            layouts.write("us,ir,de");
        }
        QVERIFY(QDir::home().mkpath("fastfetch"));
        QFile config(QDir::home().filePath("fastfetch/config.jsonc"));
        QVERIFY(config.open(QIODevice::WriteOnly));
        config.write("{\"logo\":{\"type\":\"builtin\",\"source\":\"arch\",\"color\":{\"1\":\"#c7a6fa\"}}}");
        config.close();
        QSignalSpy finished(&appearance,&Appearance::transferDone);
        appearance.transferProfile("Move",{});
        QTRY_COMPARE(finished.size(),1);
        QVERIFY2(appearance.error().isEmpty(),qPrintable(appearance.error()));
        const auto path=appearance.lastExport();
        QVERIFY(path.endsWith(".luma-profile"));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto bytes=saved.readAll();
        QVERIFY(!bytes.contains("never-transfer-this"));
        QVERIFY(!bytes.contains("customIconPack"));
        QVERIFY(!bytes.contains(file.toUtf8()));
        QVERIFY(!bytes.contains(clip.toLocalFile().toUtf8()));
        QVERIFY(!(saved.permissions() & (QFile::ReadGroup|QFile::ReadOther)));
        saved.close();
        QVERIFY(appearance.reset());
        QVERIFY(config.remove());
        QFile::remove(root+"layouts");
        QFile::remove(root+"taskbar.ini");
        QFile corrupt(QDir::home().filePath("corrupt.luma-profile"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write(bytes.chopped(2));
        corrupt.close();
        appearance.transferProfile({},QUrl::fromLocalFile(corrupt.fileName()));
        QTRY_COMPARE(finished.size(),2);
        QVERIFY(!appearance.error().isEmpty());
        QCOMPARE(appearance.options(),appearance.defaults());
        QVERIFY(!QFileInfo::exists(root+"layouts"));
        appearance.transferProfile({},QUrl::fromLocalFile(path));
        QTRY_COMPARE(finished.size(),3);
        QVERIFY2(appearance.error().isEmpty(),qPrintable(appearance.error()));
        const auto restored=appearance.options();
        QCOMPARE(restored.value("iconPack").toInt(), 0);
        QVERIFY(restored.value("customIconPack").toString().isEmpty());
        QVERIFY(config.open(QIODevice::ReadOnly));
        auto art = QJsonDocument::fromJson(config.readAll()).object()["logo"].toObject();
        QCOMPARE(art.value("type").toString(),QString("builtin"));
        QCOMPARE(art.value("source").toString(),QString("arch"));
        QCOMPARE(art.value("color").toObject()["1"].toString(),QString("#c7a6fa"));
        QCOMPARE(restored.value("barHeight").toInt(),66);
        QVERIFY(appearance.wallpaperUrl()!=clip);
        QVERIFY(QFileInfo::exists(appearance.wallpaperUrl().toLocalFile()));
        QVERIFY(QFileInfo::exists(QUrl(restored["loginPicture"].toString()).toLocalFile()));
        const auto widgets=restored["desktopWidgets"].toList();
        QCOMPARE(widgets.size(),2);
        QVERIFY(widgets.first().toMap()["picture"].toString()!=file);
        QCOMPARE(widgets.first().toMap()["picture"].toString(),restored["outputWallpapers"].toMap()["DP-1"].toString());
        QCOMPARE(widgets.last().toMap()["tasks"].toList().first().toMap()["title"].toString(),QString("Important meeting"));
        QVERIFY(!appearance.startLogoUrl().isEmpty());
        QCOMPARE(QSettings(root+"taskbar.ini",QSettings::IniFormat).value("pins").toStringList().size(),2);
        QVERIFY(QFileInfo::exists(root+"layouts"));
        QVERIFY(appearance.profiles().contains("Saved-2"));
        QVERIFY(appearance.removeProfile("Saved"));
        QVERIFY(appearance.removeProfile("Saved-2"));
        QVERIFY(appearance.reset());
    }

    void portableThemes() {
        Appearance appearance;
        QVERIFY(appearance.exportDirectory().startsWith(QDir::homePath() + '/'));
        QVERIFY(appearance.reset());
        QVERIFY(appearance.setWallpaper(QUrl::fromLocalFile(QDir::home().filePath("wallpaper.png"))));
        QVERIFY(appearance.apply({{"barHeight", 77}, {"showClock", false}, {"palette", 4}}));
        QVERIFY(!appearance.exportProfile("../Example"));
        QVERIFY(appearance.exportProfile("Example"));
        const auto path = appearance.lastExport();
        QVERIFY(path.endsWith("Example.luma.json"));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto data = saved.readAll();
        saved.close();
        QVERIFY(!data.contains(QDir::homePath().toUtf8()));
        const auto options = QJsonDocument::fromJson(data).object().value("options").toObject();
        QVERIFY(!options.contains("wallpaper"));
        QVERIFY(options.contains("barHeight"));
        QVERIFY(appearance.reset());
        QVERIFY(appearance.exportProfile("Example"));
        QVERIFY(path != appearance.lastExport());
        QVERIFY(appearance.importProfile(QUrl::fromLocalFile(path)));
        QCOMPARE(appearance.options().value("barHeight").toInt(), 77);
        QVERIFY(!appearance.options().value("showClock").toBool());
        QVERIFY(appearance.options().value("wallpaper").toString().isEmpty());
        QVERIFY(appearance.undo());
        QCOMPARE(appearance.options(), appearance.defaults());
        QVERIFY(!appearance.importProfile(QUrl("https://invalid.invalid/Example.luma.json")));
        for (auto invalid : {QJsonObject{{"barHeight", 234}}, QJsonObject{{"barHeight", "70"}},
                             QJsonObject{{"showClock", 1}}, QJsonObject{{"wallpaper", "/tmp/no"}},
                             QJsonObject{{"unknown", 1}}, QJsonObject{}}) {
            auto document = QJsonDocument::fromJson(data).object();
            document.insert("options", invalid);
            QFile bad(QDir::home().filePath("bad.luma.json"));
            QVERIFY(bad.open(QIODevice::WriteOnly));
            bad.write(QJsonDocument(document).toJson());
            bad.close();
            QVERIFY(!appearance.importProfile(QUrl::fromLocalFile(bad.fileName())));
            QCOMPARE(appearance.options(), appearance.defaults());
        }
    }

    void exampleTheme() {
        Appearance appearance;
        QVERIFY(appearance.reset());
        QVERIFY(appearance.apply({{"shortcutKeys", QStringLiteral("FIDRAMVNBQ------")}, {"uiFont", "Selawik"}}));
        const auto before = appearance.options();
        const auto file = QDir(QStringLiteral(LUMA_QML_DIR)).absoluteFilePath("../examples/Tide-Gold.luma.json");
        QVERIFY(appearance.importProfile(QUrl::fromLocalFile(file)));
        const auto after = appearance.options();
        QVERIFY(after.value("barTop").toBool());
        QCOMPARE(after.value("folderColor").toString(), QStringLiteral("#ffb659"));
        QCOMPARE(after.value("shortcutKeys"), before.value("shortcutKeys"));
        QCOMPARE(after.value("uiFont"), before.value("uiFont"));
        QVERIFY(appearance.undo());
        QCOMPARE(appearance.options(), before);
        QVERIFY(appearance.reset());
    }

    void futureFieldsAndDamagedFiles() {
        QFile file(QDir::home().filePath("luma/appearance.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"customSetting":{"keep":true},"showClock":false})");
        file.close();
        Appearance appearance;
        QVERIFY(appearance.apply({{"customSetting", "replace"}, {"palette", 2}}));
        QVERIFY(appearance.reset());
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto document = QJsonDocument::fromJson(file.readAll()).object();
        QVERIFY(document["customSetting"].toObject()["keep"].toBool());
        file.close();
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[");
        file.close();
        QVERIFY(!appearance.apply({{"barHeight", 75}}));
        QVERIFY(!appearance.error().isEmpty());
        QVERIFY(appearance.reset());
        QVERIFY(appearance.error().isEmpty());
    }

    void panel() {
        Appearance appearance;
        QQmlApplicationEngine engine;
        engine.addImageProvider("lumaglass", new GlassProvider);
        engine.rootContext()->setContextProperty("lumaAppearance", &appearance);
        engine.rootContext()->setContextProperty("controls", QVariantMap{{"systemInfo", QVariantMap{}},
                                                                         {"message", QString()}});
        engine.load(QUrl::fromLocalFile(QDir::home().filePath("Settings.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto item = [window](const QString &name) {
            return findItem(window->contentItem(), name);
        };
        const auto click = [&](const QString &name) {
            auto *button = item(name);
            return button && button->isVisible() && QMetaObject::invokeMethod(button, "clicked");
        };
        QTRY_VERIFY(item("settings-home-page"));
        QTRY_VERIFY(item("home-defaults"));
        QVERIFY(click("home-defaults"));
        QTRY_VERIFY(item("apps-defaults"));
        QTRY_VERIFY(item("apps-defaults")->property("selected").toBool());
        QVERIFY(click("settings-back"));
        QTRY_VERIFY(item("settings-home-page"));
        auto *global = item("settings-search");
        QVERIFY(global);
        QVERIFY(global->setProperty("text", QStringLiteral("ویجت")));
        QTRY_VERIFY(item("settings-desktop widgets"));
        QVERIFY(QMetaObject::invokeMethod(global,"accepted"));
        QTRY_VERIFY(item("widget-editor"));
        QVERIFY(item("widget-editor")->isVisible());
        QVERIFY(!item("settings-back")->isVisible());
        QVERIFY(click("appearance-back"));
        QTRY_VERIFY(findItem(window->contentItem(), "appearance-preset-1"));
        QTest::qWait(100);
        auto *button = findItem(window->contentItem(), "appearance-preset-1");
        QVERIFY(button->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(button->boundingRect().center()).toPoint());
        QTRY_COMPARE(appearance.options().value("palette").toInt(), 1);
        QTRY_VERIFY(button->property("selected").toBool());
        QVERIFY(appearance.apply({{"radius", 16}}));
        QTRY_COMPARE(window->property("frameRadius").toInt(), 16);
        QVERIFY(appearance.reset());
        QTRY_COMPARE(window->property("frameRadius").toInt(), 9);

        QCOMPARE(appearance.categories().size(), 19);
        for (const auto &entry : appearance.categories()) {
            const auto section = entry.toMap();
            const auto name = section.value("key").toString();
            QVERIFY2(click("category-" + name), qPrintable(name));
            QTRY_VERIFY(item("appearance-back")->isVisible());
            if (name == "login") {
                QTRY_VERIFY(item("login-editor"));
                QTRY_VERIFY(item("login-apply"));
                QTRY_VERIFY(item("login-preview"));
                QCOMPARE(appearance.options().value("loginTemplate").toInt(),0);
                const QList<int> placements{1,0,2};
                for (int id = 1; id <= 3; ++id) {
                    const auto card = QStringLiteral("login-template-%1").arg(id);
                    QVERIFY(click(card));
                    QTRY_COMPARE(appearance.options().value("loginTemplate").toInt(), id);
                    QCOMPARE(appearance.options().value("loginLayout").toInt(), placements.at(id-1));
                    QCOMPARE(appearance.options().value("loginClock").toBool(), id != 2);
                    QTRY_COMPARE(item("login-preview")->property("templateId").toInt(), id);
                    QTRY_VERIFY(item(card)->property("selected").toBool());
                    QVERIFY(appearance.options().value("loginPicture").toString().isEmpty());
                }
                QVERIFY(appearance.undo());
                QTRY_COMPARE(item("login-preview")->property("templateId").toInt(), 2);
            }
            if (name == "store") {
                QTRY_VERIFY(item("appearance-store"));
            }
            if (name == "icons") {
                QTRY_VERIFY(item("icon-pack-1"));
                QVERIFY(click("icon-pack-1"));
                QTRY_COMPARE(appearance.options().value("iconPack").toInt(), 1);
                QTRY_VERIFY(item("icon-pack-1")->property("selected").toBool());
                QVERIFY(click("appearance-undo"));
                QTRY_COMPARE(appearance.options().value("iconPack").toInt(), 0);
                QTRY_VERIFY(item("icon-pack-0")->property("selected").toBool());
            }
            if (name == "keys") {
                QTRY_VERIFY(item("shortcut-editor"));
                QVERIFY(click("shortcut-action-0"));
                QTRY_VERIFY(item("shortcut-key-F"));
                QTest::keyClick(window, Qt::Key_F);
                QTRY_COMPARE(appearance.options().value("shortcutKeys").toString(),
                             QStringLiteral("FIDRAMVNB-------"));
                QVERIFY(appearance.undo());
            } else if (name == "profiles") {
                QTRY_VERIFY(item("profile-manager"));
            } else {
                for (const auto &field : section.value("rows").toList()) {
                    const auto row = field.toMap();
                    const auto key = row.value("key").toString();
                    if (key.isEmpty() || key == "wallpaper" || key == "loginPicture" || key == "palette" || key == "accent")
                        continue;
                    QVERIFY(appearance.options().contains(key));
                    QVERIFY2(item("appearance-" + key), qPrintable(key));
                }
            }
            if (name == "taskbar") {
                auto realClick = [window](QQuickItem *control) {
                    QVERIFY(control);
                    for (auto *a = control->parentItem(); a; a=a->parentItem()) {
                        if (a->metaObject()->indexOfProperty("contentY") < 0) continue;
                        const auto y = control->mapToItem(a,QPointF()).y();
                        if (y < 0 || y > a->height()-96)
                            a->setProperty("contentY",qMax(0., a->property("contentY").toDouble() + y - 64.));
                        break;
                    }
                    QTest::qWait(30);
                    const auto center = control->mapToScene(control->boundingRect().center()).toPoint();
                    QTest::mouseClick(window, Qt::LeftButton, {}, center);
                };
                QTest::qWait(40);
                // A preset controls placement as part of the same undo step.
                // Reproduce Finder → Windows with actual pointer clicks.
                QVERIFY(appearance.apply({{"barHideDelay",640}, {"palette",2}}));
                realClick(item("bar-preset-3"));
                const auto finder = appearance.options();
                QCOMPARE(finder.value("barEdge").toInt(), 1);
                QVERIFY(finder.value("barTop").toBool());
                realClick(item("bar-preset-2"));
                const auto windows = appearance.options();
                QCOMPARE(windows.value("barEdge").toInt(), 0);
                QVERIFY(!windows.value("barTop").toBool());
                QCOMPARE(windows.value("barHideDelay"), finder.value("barHideDelay"));
                QCOMPARE(windows.value("palette"), finder.value("palette"));
                QCOMPARE(Appearance().options(), windows);
                QVERIFY(click("appearance-undo"));
                QTRY_COMPARE(appearance.options(), finder);
                for (int index : {0, 1}) {
                    QVERIFY(click("bar-preset-" + QString::number(index)));
                    QCOMPARE(appearance.options().value("barEdge").toInt(), 0);
                    QVERIFY(click("bar-preset-3"));
                }
                QVERIFY(click("bar-preset-2"));
                // Manual placement remains available. Reapplying the same
                // style restores its edge even after a custom vertical rail.
                for (int edge : {2,3}) {
                    QVERIFY(appearance.apply({{"barEdge",edge}}));
                    QTRY_COMPARE(item("bar-gallery")->property("selected").toInt(), -1);
                    QVERIFY(click("bar-preset-2"));
                    QTRY_COMPARE(appearance.options(), windows);
                }
                realClick(item("appearance-barEdge"));
                QTRY_VERIFY(item("appearance-barEdge-option-1"));
                QTest::qWait(35);
                realClick(item("appearance-barEdge-option-1"));
                QTRY_VERIFY(appearance.options().value("barTop").toBool());
                auto order = appearance.options().value("barTrayOrder").toStringList();
                order.move(1, 0);
                realClick(item("appearance-barTrayStyle"));
                QTRY_VERIFY(item("appearance-barTrayStyle-option-2"));
                QTest::qWait(35);
                realClick(item("appearance-barTrayStyle-option-2"));
                QTRY_COMPARE(appearance.options().value("barTrayStyle").toInt(), 2);
                QVERIFY(appearance.apply({{"barTrayOrder", order}}));
                QTRY_VERIFY(item("reset-barTrayOrder")->isVisible());
                QVERIFY(click("reset-barTrayOrder"));
                QCOMPARE(appearance.options().value("barTrayOrder"), appearance.defaults().value("barTrayOrder"));
                QCOMPARE(appearance.options().value("barTrayStyle").toInt(), 2);
                QVERIFY(click("appearance-undo"));
                QTRY_COMPARE(appearance.options().value("barTrayOrder").toStringList(), order);
                QVERIFY(click("appearance-reset"));
                QVERIFY(appearance.options().value("barTop").toBool());
                QVERIFY(click("appearance-reset"));
                QTRY_VERIFY(!appearance.options().value("barTop").toBool());
                QCOMPARE(appearance.options().value("barTrayStyle").toInt(), 0);
                QCOMPARE(appearance.options().value("barTrayOrder"), appearance.defaults().value("barTrayOrder"));
                QVERIFY(click("appearance-undo"));
                QTRY_VERIFY(appearance.options().value("barTop").toBool());
                QCOMPARE(appearance.options().value("barTrayOrder").toStringList(), order);
                QCOMPARE(appearance.options().value("barTrayStyle").toInt(), 2);
            }
            QVERIFY(click("appearance-back"));
        }
        auto *search = item("appearance-filter");
        QVERIFY(search);
        QVERIFY(search->setProperty("text", "Scroll speed"));
        QTRY_VERIFY(item("category-files"));
        QTRY_VERIFY(!item("category-fonts"));
        QVERIFY(QMetaObject::invokeMethod(search, "accepted"));
        QTRY_VERIFY(item("appearance-filesScrollSpeed"));
    }
};

int main(int argc, char **argv) {
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    qputenv("HOME", temp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", temp.path().toUtf8());
    qputenv("XDG_DATA_HOME", temp.filePath("data").toUtf8());
    qputenv("XDG_RUNTIME_DIR", temp.path().toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    QDir source(QStringLiteral(LUMA_QML_DIR));
    for (const auto &file : source.entryList({"*.qml", "qmldir", "login-*.jpg"}, QDir::Files)) {
        if (!QFile::copy(source.filePath(file), temp.filePath(file)))
            return 1;
    }
    // Load the same poster URLs as the installed gallery without copying
    // all of the HD videos into a temporary home for each test run.
    for (const QString folder : {"motion", "backgrounds", "logos"}) {
        if (!QFile::link(source.filePath(folder), temp.filePath(folder))) return 1;
    }
    if (!QDir().mkpath(temp.filePath("icons"))) return 1;
    const QDir icons(source.filePath("icons"));
    for (const auto &file : icons.entryList({"*.svg"}, QDir::Files))
        if (!QFile::copy(icons.filePath(file), temp.filePath("icons/" + file))) return 1;
    QImage pic(120, 60, QImage::Format_ARGB32);
    pic.fill(QColor("#552496"));
    if (!pic.save(temp.filePath("wallpaper.png")))
        return 1;
    AppearanceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "AppearanceTest.moc"
