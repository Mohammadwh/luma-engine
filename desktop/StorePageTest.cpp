#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QImage>
#include <QFile>

namespace {
QQuickItem *findItem(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name) return parent;
    for (auto *child : parent->childItems())
        if (auto *item = findItem(child,name)) return item;
    return nullptr;
}
}

class MockStore final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
    Q_PROPERTY(QString message MEMBER message NOTIFY changed)
    Q_PROPERTY(QVariantList items MEMBER items NOTIFY changed)
  public:
    QString message,section,selected,url;
    bool busy = false;
    int requests = 0;
    QVariantList items;
    QStringList fetched;
    QString picture,animation;
    QStringList animated;
    int canceled = 0;
    bool delayed = false;
    Q_INVOKABLE bool hasMotion(const QString &id) const { return !animation.isEmpty() && id == "login:item2"; }
    Q_INVOKABLE void requestMotion(const QString &id) {
        animated << id;
        if (!delayed) emit motionReady(id,animation,{});
    }
    Q_INVOKABLE void cancelMotion() { ++canceled; }
    Q_INVOKABLE QString previewUrl(const QString &) { return {}; }
    Q_INVOKABLE void requestPreview(const QString &id, bool) {
        fetched << id;
        emit previewReady(id,picture,{});
    }
    Q_INVOKABLE void cancelPreview(const QString &) {}
    Q_INVOKABLE void cancelPreviews() {}
    Q_INVOKABLE void browse(const QString &category, bool force) {
        ++requests;
        section = category;
        busy = force;
        if (!busy) {
            items.clear();
            for (int i=0;i<120;++i) {
                const auto raw = "item" + QString::number(i);
                const QString provider = i%4 == 2 ? "login" : i%4 == 1 ? "ryoku" : "omarchy";
                const QString purpose = !i ? "Styles" : i%2 ? "Clocks" : i%4 ? "Login screens" : "System & devices";
                items << QVariantMap{{"id",provider + ":" + raw},{"rawId",raw},{"provider",provider},
                    {"section",purpose},{"desktopWidget",i==0 || i==1},{"name","Widget " + QString::number(i)},
                    {"kind", !i ? "" : i%2 ? "clock" : i%4 ? "login" : "system"},
                    {"version","1.0"},{"accent","#8b70d7"},{"author","Author"},{"installed",i == 1},
                    {"source","Ryostore"},{"summary","Local test only."},{"preview",""},{"hasPreview",i != 1},
                    {"tags", QStringList{i%2 ? "Time" : "Display","Desktop"}},
                    {"description","Original description " + QString::number(i) + "."}};
            }
        }
        emit changed();
    }
    Q_INVOKABLE void install(const QString &id) { selected = id; }
    Q_INVOKABLE void source(const QString &id) { url = id; }
    Q_INVOKABLE void cancel() { busy = false; emit changed(); }
  signals:
    void changed();
    void motionReady(const QString &id, const QString &url, const QString &error);
    void previewReady(const QString &id, const QString &url, const QString &error);
};

class StorePageTest final : public QObject {
    Q_OBJECT
  private slots:
    void widgets() {
        MockStore service;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaStore",&service);
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(1220,860);
        view.setInitialProperties({{"includeWidgets",true},{"initialSection","Widgets"}});
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto item = [&](const QString &name){ return findItem(root,name); };
        QSignalSpy used(root,SIGNAL(useWidget(QVariant)));
        QTRY_VERIFY(item("store-grid"));
        auto *grid = item("store-grid");
        QTRY_COMPARE(grid->property("count").toInt(),42);
        QTRY_VERIFY(item("store-card-ryoku:item1"));
        QVERIFY(!item("store-compatible"));
        QVERIFY(!item("store-card-omarchy:item0"));
        item("store-search")->setProperty("text",QStringLiteral("Capture Conveyor"));
        QTRY_COMPARE(grid->property("count").toInt(),1);
        QTRY_VERIFY(item("store-get-builtin:captures"));
        item("store-search")->setProperty("text",QStringLiteral("ساعت جهانی"));
        QTRY_COMPARE(grid->property("count").toInt(),1);
        QTRY_VERIFY(item("store-get-builtin:world"));
        QVERIFY(QMetaObject::invokeMethod(item("store-get-builtin:world"),"clicked"));
        QTRY_COMPARE(used.count(),1);
        QCOMPARE(used.first().first().toMap().value("kind").toString(),QString("world"));
        QVERIFY(service.selected.isEmpty());
    }

    void catalog() {
        MockStore service;
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath("preview.png");
        QImage sample(24,12,QImage::Format_RGB32);
        sample.fill(Qt::blue);
        QVERIFY(sample.save(path));
        service.picture = QUrl::fromLocalFile(path).toString();
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaStore",&service);
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(720,940);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto item = [&](const QString &name){ return findItem(view.rootObject(),name); };
        auto click = [&](const QString &name) {
            auto *control = item(name);
            QVERIFY2(control && control->isVisible() && control->isEnabled(),qPrintable(name));
            QTest::mouseClick(&view,Qt::LeftButton,{},control->mapToScene(control->boundingRect().center()).toPoint());
            QTest::qWait(28);
        };
        QTRY_COMPARE(service.section,QString("all"));
        QVERIFY(!item("store-select-omarchy") && !item("store-select-login") && !item("store-select-ryoku"));
        QTRY_VERIFY(item("store-card-ryoku:item1"));
        QCOMPARE(item("store-get-ryoku:item1")->property("text").toString(),QString("Add again"));
        auto *grid = item("store-grid");
        QVERIFY(grid);
        auto *categories = item("store-tag");
        QVERIFY(categories);
        QTRY_COMPARE(categories->property("count").toInt(),4);
        QCOMPARE(grid->property("count").toInt(),119);
        QTRY_VERIFY(service.fetched.contains("login:item2"));
        QVERIFY(!service.fetched.contains("omarchy:item88"));
        QVERIFY(!item("store-card-omarchy:item88"));
        QVERIFY(!item("store-next") && !item("store-prev"));
        click("store-open-login:item2");
        QTRY_VERIFY(item("store-detail"));
        QTRY_VERIFY(item("store-artwork")->property("picture").toBool());
        QCOMPARE(item("store-description")->property("text").toString(),QString("Original description 2."));
        QVERIFY(service.selected.isEmpty() && service.url.isEmpty());
        click("store-install");
        QCOMPARE(service.selected,QString("login:item2"));
        QVERIFY(!item("store-close"));
        QVERIFY(QMetaObject::invokeMethod(view.rootObject(),"back"));
        QTRY_VERIFY(!item("store-detail"));
        // The grid renders and fetches the next visible cards as the user scrolls.
        const auto offset = grid->property("cellHeight").toReal() * 9;
        grid->setProperty("contentY",offset);
        QTRY_VERIFY(item("store-card-omarchy:item19"));
        QTRY_VERIFY(service.fetched.contains("omarchy:item19"));
        click("store-open-omarchy:item19");
        QTRY_VERIFY(item("store-detail"));
        QVERIFY(!item("store-close"));
        QVERIFY(QMetaObject::invokeMethod(view.rootObject(),"back"));
        QCOMPARE(grid->property("contentY").toReal(),offset);
        QVERIFY(QMetaObject::invokeMethod(categories,"activated",Q_ARG(int,2)));
        QTRY_COMPARE(grid->property("count").toInt(),60);
        QTRY_VERIFY(item("store-card-ryoku:item1"));
        QCOMPARE(grid->property("contentY").toInt(),0);
        QVERIFY(QMetaObject::invokeMethod(categories,"activated",Q_ARG(int,0)));
        QTRY_COMPARE(grid->property("count").toInt(),119);
        QVERIFY(!item("store-compatible"));
        item("store-search")->setProperty("text","ITEM0");
        QTRY_COMPARE(grid->property("count").toInt(),0);
        QVERIFY(!item("store-card-omarchy:item0"));
        item("store-search")->setProperty("text","Original description 8.");
        QTRY_VERIFY(item("store-card-omarchy:item8"));
        QCOMPARE(grid->property("count").toInt(),1);
        item("store-search")->setProperty("text","");
        item("store-search")->setProperty("text",QStringLiteral("ساعت"));
        QTRY_COMPARE(grid->property("count").toInt(),60);
        item("store-search")->setProperty("text","");
        click("store-section-Clocks");
        QTRY_COMPARE(grid->property("count").toInt(),60);
        QTRY_VERIFY(item("store-card-ryoku:item1") && item("store-card-omarchy:item3"));
        QCOMPARE(categories->property("count").toInt(),3);
        click("store-get-omarchy:item3");
        QCOMPARE(service.selected,QString("omarchy:item3"));
        auto *more = item("store-category");
        QCOMPARE(more->property("displayText").toString(),QString("More categories"));
        QVERIFY(QMetaObject::invokeMethod(more,"activated",Q_ARG(int,0)));
        QTRY_COMPARE(grid->property("count").toInt(),29);
        QVERIFY(!item("store-section-Styles"));
        click("store-section-Login screens");
        QTRY_COMPARE(grid->property("count").toInt(),30);
        QCOMPARE(item("store-get-login:item2")->property("text").toString(),QString("Get style"));
        QCOMPARE(service.requests,1);
        click("store-refresh");
        QVERIFY(service.busy);
        QVERIFY(!item("store-get-login:item2")->isEnabled());
        click("store-refresh");
        QVERIFY(!service.busy);
        QCOMPARE(service.requests,2);
        QCOMPARE(service.section,QString("all"));
        view.resize(350,800);
        QTest::qWait(50);
        auto *selector = item("store-category");
        QVERIFY(selector && selector->isVisible());
        QCOMPARE(selector->property("currentIndex").toInt(),1);
        QVERIFY(QMetaObject::invokeMethod(selector,"activated",Q_ARG(int,2)));
        QTRY_COMPARE(grid->property("count").toInt(),60);
        click("store-get-ryoku:item1");
        QCOMPARE(service.selected,QString("ryoku:item1"));
        view.resize(1440,840);
        QTRY_VERIFY(item("store-section-System & devices"));
        click("store-section-System & devices");
        QTRY_COMPARE(grid->property("count").toInt(),29);
        click("store-section-All");
        QTRY_COMPARE(grid->property("count").toInt(),119);
        QCOMPARE(service.requests,2);
        auto *source = item("store-feed");
        QVERIFY(source && source->isVisible());
        QVERIFY(QMetaObject::invokeMethod(source,"activated",Q_ARG(int,1)));
        QCOMPARE(service.section,QString("community"));
        QVERIFY(QMetaObject::invokeMethod(source,"activated",Q_ARG(int,2)));
        QCOMPARE(service.section,QString("legacy"));
        QVERIFY(QMetaObject::invokeMethod(source,"activated",Q_ARG(int,0)));
        QCOMPARE(service.section,QString("all"));
        QCOMPARE(service.requests,5);
    }

    void openLoginScreens() {
        MockStore service;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaStore",&service);
        QQuickView view(&engine,nullptr);
        view.setInitialProperties({{"initialSection","Login screens"}});
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        const auto grid = findItem(view.rootObject(),"store-grid");
        QVERIFY(grid);
        QTRY_COMPARE(grid->property("count").toInt(),30);
        QCOMPARE(service.section,QString("all"));
    }

    void animatedPreview() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile gif(temp.filePath("test.gif"));
        QVERIFY(gif.open(QIODevice::WriteOnly));
        // A looping one-pixel GIF with black and white frames, 150 ms each.
        gif.write(QByteArray::fromHex("47494638396101000100800000000000ffffff"
            "21ff0b4e45545343415045322e300301000000"
            "21f904000f0000002c0000000001000100000202440100"
            "21f904000f0000002c00000000010001000002024c01003b"));
        gif.close();
        MockStore service;
        service.animation = QUrl::fromLocalFile(gif.fileName()).toString();
        QImage sample(20,10,QImage::Format_RGB32);
        sample.fill(Qt::blue);
        QVERIFY(sample.save(temp.filePath("still.png")));
        service.picture = QUrl::fromLocalFile(temp.filePath("still.png")).toString();
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaStore",&service);
        QQuickView view(&engine,nullptr);
        view.setInitialProperties({{"initialSection","Login screens"}});
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(850,810);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto item = [&](const QString &name){ return findItem(view.rootObject(),name); };
        auto click = [&](const QString &name) {
            auto *control = item(name);
            QVERIFY2(control && control->isVisible() && control->isEnabled(),qPrintable(name));
            QTest::mouseClick(&view,Qt::LeftButton,{},control->mapToScene(control->boundingRect().center()).toPoint());
            QTest::qWait(35);
        };
        QTRY_VERIFY(service.fetched.contains("login:item2"));
        QVERIFY(service.animated.isEmpty());
        click("store-open-login:item2");
        QTRY_COMPARE(service.animated.size(),1);
        auto *movie = item("store-animation");
        QVERIFY(movie);
        QTRY_VERIFY(movie->isVisible());
        QCOMPARE(movie->property("frameCount").toInt(),2);
        const auto frame = [&]{ return movie->property("currentFrame").toInt(); };
        const int initial = frame();
        QTRY_VERIFY(frame()!=initial);
        QVERIFY(!item("store-motion-play") && !item("store-motion-seek") && !item("store-motion-restart"));
        QTRY_COMPARE(frame(),initial);
        QTest::mouseClick(&view,Qt::LeftButton,{},movie->mapToScene(movie->boundingRect().center()).toPoint());
        QVERIFY(!movie->property("paused").toBool());
        QTRY_VERIFY(frame()!=initial);
        QVERIFY(!item("store-close"));
        QVERIFY(QMetaObject::invokeMethod(view.rootObject(),"back"));
        QTRY_VERIFY(!item("store-animation"));
        service.delayed = true;
        click("store-open-login:item2");
        QTRY_COMPARE(service.animated.size(),2);
        QVERIFY(!item("store-close"));
        QVERIFY(QMetaObject::invokeMethod(view.rootObject(),"back"));
        QTRY_COMPARE(service.canceled,1);
        click("store-open-login:item6");
        emit service.motionReady("login:item2",service.animation,{});
        QTest::qWait(100);
        QVERIFY(!item("store-animation")->isVisible());
        QCOMPARE(service.animated.size(),2);
    }

    void localTheme() {
        MockStore service;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaStore",&service);
        QQuickView view(&engine,nullptr);
        view.setInitialProperties({{"initialSection","Styles"},{"includeThemes",true}});
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(720,840);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        QSignalSpy used(root,SIGNAL(useTheme(int)));
        QTRY_COMPARE(findItem(root,"store-grid")->property("count").toInt(),10);
        auto *apply = findItem(root,"store-get-palette:1");
        QVERIFY(apply && apply->isVisible());
        QCOMPARE(apply->property("text").toString(),QString("Apply theme"));
        QTest::mouseClick(&view,Qt::LeftButton,{},apply->mapToScene(apply->boundingRect().center()).toPoint());
        QTRY_COMPARE(used.size(),1);
        QCOMPARE(used.first().first().toInt(),1);
        QVERIFY(service.selected.isEmpty() && service.url.isEmpty());
        QVERIFY(!service.fetched.contains("palette:1"));
    }

    void offlineWidgets() {
        QQuickView view;
        view.setInitialProperties({{"includeWidgets",true},{"initialSection","Widgets"}});
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        auto *root=view.rootObject();
        QTRY_COMPARE(findItem(root,"store-grid")->property("count").toInt(),41);
        QSignalSpy used(root,SIGNAL(useWidget(QVariant)));
        auto *add=findItem(root,"store-get-builtin:clock");
        QVERIFY(add && add->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(add,"clicked"));
        QCOMPARE(used.count(),1);
        QCOMPARE(used.first().first().toMap().value("kind").toString(),QString("clock"));
    }

    void unavailable() {
        QQuickView view;
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/StorePage.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        const auto status = findItem(view.rootObject(),"store-status");
        QVERIFY(status);
        QCOMPARE(status->property("text").toString(),QString("Store service unavailable."));
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc,argv);
    StorePageTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "StorePageTest.moc"
