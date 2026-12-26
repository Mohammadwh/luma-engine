#include "WidgetLayout.h"
#include <QColor>
#include <QFont>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>
#include <limits>

namespace {
QQuickItem *findItem(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name) return parent;
    for (auto *child : parent->childItems())
        if (auto *item = findItem(child,name)) return item;
    return nullptr;
}
QQuickItem *findText(QQuickItem *parent, const QString &text) {
    if (parent->property("text").toString() == text) return parent;
    for (auto *child : parent->childItems())
        if (auto *item = findText(child,text)) return item;
    return nullptr;
}
}

class WidgetStore final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap options MEMBER options NOTIFY changed)
    Q_PROPERTY(QStringList fullscreenOutputs MEMBER fullscreenOutputs NOTIFY changed)
  public:
    QVariantMap options{{"wallpaperMode",1},{"barHeight",48},{"barEdge",2}};
    int changes = 0;
    int contextMenus = 0;
    Q_INVOKABLE void contextMenu(const QString &, const QPoint &) { ++contextMenus; }
    QStringList fullscreenOutputs;
    Q_INVOKABLE bool apply(const QVariantMap &patch) {
        options.insert("desktopWidgets",LumaWidgets::normalize(patch.value("desktopWidgets")));
        ++changes;
        emit changed();
        return true;
    }
  signals:
    void changed();
};

class WidgetLayoutTest final : public QObject {
    Q_OBJECT
  private slots:
    void normalize() {
        QVariantList config{QVariantMap{{"kind","script"}}};
        for (int i=0;i<20;++i)
            config << QVariantMap{{"kind","clock"},{"x",-1},{"y",std::numeric_limits<double>::quiet_NaN()},
                                  {"style",25},{"scale",201},{"color","#badhex"},{"source","file.qml"},{"design","unsupported"}};
        const auto clean = LumaWidgets::normalize(config);
        QCOMPARE(clean.size(),16);
        QCOMPARE(clean.first().toMap().size(),7);
        const auto first = clean.first().toMap();
        QCOMPARE(first.value("x").toDouble(),0.);
        QCOMPARE(first.value("y").toDouble(),.06);
        QCOMPARE(first.value("scale").toInt(),170);
        QCOMPARE(first.value("style").toInt(),2);
        QVERIFY(first.value("color").toString().isEmpty());
        QVERIFY(!first.contains("source"));
        QCOMPARE(LumaWidgets::normalize(clean),clean);
    }

    void nativeProfiles() {
        for (auto it=nativeFaces().cbegin(); it!=nativeFaces().cend(); ++it) {
            const QVariantMap spec{{"kind",it.key()},{"picture","/private/photo.png"},
                {"city","Test City"},{"text","private"},{"source","file:///tmp/other.qml"}};
            auto saved=LumaWidgets::normalize(QVariantList{spec});
            QCOMPARE(saved.size(),1);
            QCOMPARE(LumaWidgets::normalize(saved),saved);
            const auto shared=LumaWidgets::portable(saved);
            QCOMPARE(shared.size(),1);
            auto clean=shared.first().toMap();
            QCOMPARE(clean["kind"].toString(),it.key());
            QVERIFY(!clean.contains("source") && !clean.contains("picture") && !clean.contains("city"));
            if (widgetBase(it.key())=="github") QVERIFY(clean["text"].toString().isEmpty());
        }
    }

    void gallery() {
        QQmlEngine engine;
        WidgetStore service;
        QVariantList hosted;
        for (const auto &face : nativeFaces()) hosted << face;
        QCOMPARE(hosted.size(),131);
        engine.rootContext()->setContextProperty("lumaFaces",hosted);
        engine.rootContext()->setContextProperty("lumaAppearance",&service);
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(1530,1100);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/WidgetEditor.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto item = [&](const QString &name){ return findItem(root,name); };
        auto selected = [&]{ return service.options.value("desktopWidgets").toList().value(0).toMap(); };
        auto trigger = [&](const QString &name){
            QTRY_VERIFY2(item(name),qPrintable(name));
            QVERIFY(QMetaObject::invokeMethod(item(name),"clicked"));
        };
        const auto kinds = QStringLiteral("clock calendar spectrum system media text analog weather image converter "
            "battery events todo timer shape date editorial uptime news japanese world user controls screen day captures goodnight waveform eq_line eq_radial eq_dots eq_wave eq_ribbon eq_curtain eq_segments eq_bars eq_split eq_aura eq_orb eq_spiral eq_frame").split(' ') + nativeFaces().keys();
        auto *gallery = item("widget-gallery");
        QVERIFY(gallery);
        QVERIFY(root->property("split").toBool());
        QTRY_VERIFY(gallery->property("contentHeight").toReal() > gallery->height());
        for (const QString &kind : kinds) {
            trigger("widget-add-" + kind);
            QTRY_COMPARE(selected().value("kind").toString(),kind);
            // The thumbnail can also have a loaded WidgetFace. Check the
            // actual canvas instead, including cards outside the viewport.
            auto *canvas = item("widget-screen");
            QVERIFY(canvas);
            QTRY_VERIFY(findItem(canvas,"widget-face-" + kind));
            QTRY_COMPARE(findItem(canvas,"widget-face-" + kind)->property("status").toInt(),1);
            if (kind=="clock") {
                trigger("widget-center");
                QTRY_COMPARE(selected().value("x").toDouble(),.5);
                QCOMPARE(selected().value("y").toDouble(),.5);
            }
            if (kind=="todo" || kind=="events" || kind=="calendar") {
                QVERIFY(item("widget-planner-title"));
                item("widget-planner-title")->setProperty("text",QStringLiteral("Test"));
                trigger("widget-planner-add");
                const QString key = kind=="todo" ? "tasks" : "events";
                QTRY_COMPARE(selected().value(key).toList().size(),1);
                if (kind=="todo") {
                    trigger("widget-task-toggle-0");
                    QTRY_VERIFY(selected().value(key).toList().first().toMap().value("done").toBool());
                }
                const auto share = LumaWidgets::portable({selected()});
                QVERIFY(share.first().toMap().value(key).toList().isEmpty());
            }
            if (kind=="timer") {
                trigger("widget-timer-toggle");
                QTRY_VERIFY(selected().value("until").toLongLong()>0);
                trigger("widget-timer-reset");
                QTRY_COMPARE(selected().value("until").toLongLong(),0);
            }
            QVERIFY(QMetaObject::invokeMethod(root,"remove"));
            QTRY_VERIFY(selected().isEmpty());
            QTRY_VERIFY(!item("widget-preview-0"));
        }
        gallery->setProperty("contentY",100);
        QVERIFY(item("widget-search"));
        item("widget-search")->setProperty("text",QStringLiteral("ساعت جهانی"));
        QTRY_VERIFY(item("widget-add-world") && !item("widget-add-battery"));
        QTRY_COMPARE(gallery->property("contentY").toReal(),0.);
        trigger("widget-library-clear");
        QTRY_VERIFY(item("widget-add-battery"));
        view.resize(360,900);
        QTRY_VERIFY(!root->property("split").toBool());
        QTRY_VERIFY(item("widget-library")->width() <= view.width());
        QTRY_VERIFY(item("widget-add-clock")->width() <= gallery->width());
        for (int i=0; i<16; ++i) trigger("widget-add-clock");
        QTRY_VERIFY(!item("widget-add-clock")->isEnabled());
        trigger("widget-remove");
        QTRY_VERIFY(item("widget-add-clock")->isEnabled());
    }

    void minimalWidgetText() {
        WidgetStore service;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaFaces",nativeCatalog());
        engine.rootContext()->setContextProperty("lumaAppearance",&service);
        service.options["palette"] = 8;
        service.options["accent"] = "#0067c0";
        const QVariantList cards{
            QVariantMap{{"kind","weather"},{"text","Tehran, IR"},{"style",2},{"scale",169},{"x",0}},
            QVariantMap{{"kind","ryoku_irisMedia"},{"style",2},{"x",1}}};
        service.apply({{"desktopWidgets",cards}});
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(900,600);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Background.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto *loader = findItem(root,"widget-face-ryoku_irisMedia");
        QVERIFY(loader);
        auto *card = loader->property("item").value<QQuickItem *>();
        QVERIFY(card);
        // Supply a long RTL title without connecting to a running media player.
        const QString track = QStringLiteral("کوچه‌های شهر در یک روز بارانی و خاطرات گذشته");
        QVERIFY(card->setProperty("dataSource",QVariantMap{{"title",track},{"artist","Example artist"}}));
        auto *title = findText(card,track);
        auto *artist = findText(card,"Example artist");
        QVERIFY(title && artist);
        QTRY_COMPARE(title->property("lineCount").toInt(),2);
        QVERIFY(title->property("font").value<QFont>().pixelSize() >= 14);
        QCOMPARE(artist->property("font").value<QFont>().weight(),QFont::Normal);
        QVERIFY(card->property("ink").value<QColor>().lightnessF() > .5);
        for (auto *text : {findText(root,"Tehran, IR"),findText(card,"Music"),title,artist}) {
            QVERIFY(text);
            QCOMPARE(text->property("style").toInt(),0); // Text.Normal
            QVERIFY(text->property("color").value<QColor>().lightnessF() < .5);
        }
        // Switch the theme with the same widgets configured.
        service.options["palette"] = 9;
        emit service.changed();
        for (auto *text : {findText(root,"Tehran, IR"),findText(root,"Music")}) {
            QVERIFY(text);
            QCOMPARE(text->property("style").toInt(),0);
            QVERIFY(text->property("color").value<QColor>().lightnessF() > .5);
        }
    }

    void desktopWidgetsAreDisplayOnly() {
        QQmlEngine engine;
        WidgetStore service;
        service.options["material"] = false;
        QVariantList hosted;
        for (const auto &face : nativeFaces()) hosted << face;
        engine.rootContext()->setContextProperty("lumaFaces",hosted);
        engine.rootContext()->setContextProperty("desk",&service);
        engine.rootContext()->setContextProperty("lumaAppearance",&service);
        QQuickView desktop(&engine,nullptr);
        desktop.setResizeMode(QQuickView::SizeRootObjectToView);
        desktop.resize(900,600);
        desktop.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Background.qml")));
        QCOMPARE(desktop.status(), QQuickView::Ready);
        desktop.show();
        QVERIFY(QTest::qWaitForWindowExposed(&desktop));
        const auto kinds = QStringLiteral("text todo weather media system controls").split(' ') + nativeFaces().keys();
        for (const auto &kind : kinds) {
            const QVariantList cards{QVariantMap{{"kind",kind},{"text","Original"},{"x",.5},{"y",.4}}};
            service.apply({{"desktopWidgets",cards}});
            auto *tile = findItem(desktop.rootObject(),"widget-desktop-0");
            QTRY_VERIFY(tile);
            QVERIFY(!tile->isEnabled());
            auto *face = findItem(tile,"widget-face-" + kind);
            QTRY_VERIFY(face);
            QTRY_COMPARE(face->property("status").toInt(),1);
            QVERIFY(!findItem(tile,"widget-open-0"));
            QVERIFY(!findItem(tile,"widget-check-0"));
            auto *outline = findItem(tile,"widget-desktop-outline-0");
            QVERIFY(outline && !outline->isVisible());
            const auto at = tile->mapToScene(tile->boundingRect().center()).toPoint();
            const int edits = service.changes;
            const int menus = service.contextMenus;
            const QVariant before = service.options.value("desktopWidgets");
            QTest::mouseMove(&desktop, at);
            QTest::mouseClick(&desktop, Qt::LeftButton, {},at);
            QTest::mouseClick(&desktop, Qt::RightButton, {},at);
            QCOMPARE(service.contextMenus,menus+1);
            QTest::mousePress(&desktop, Qt::LeftButton, {},at);
            QTest::mouseMove(&desktop,at+QPoint(20,20));
            QTest::mouseRelease(&desktop,Qt::LeftButton,{},at+QPoint(20,20));
            QCOMPARE(service.changes,edits);
            QCOMPARE(service.options.value("desktopWidgets"),before);
            QVERIFY(!outline->isVisible());
            for (auto *w : QGuiApplication::topLevelWindows())
                QVERIFY(w == &desktop || !w->isVisible());
        }
        service.apply({{"desktopWidgets",QVariantList{QVariantMap{{"kind","system"}}}}});
        QTRY_VERIFY(findItem(desktop.rootObject(), "widget-face-system"));
        // Fullscreen still tears down visual widgets and resumes subscriptions.
        service.setProperty("fullscreenOutputs",QStringList{"*"});
        QTRY_VERIFY(!findItem(desktop.rootObject(), "widget-face-system"));
        service.setProperty("fullscreenOutputs",QStringList{});
        QTRY_VERIFY(findItem(desktop.rootObject(), "widget-face-system"));
    }

    void layout() {
        QQmlEngine engine;
        WidgetStore service;
        engine.rootContext()->setContextProperty("lumaAppearance",&service);
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(740,800);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/WidgetEditor.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto item = [&](const QString &name){ return findItem(root,name); };
        auto center = [](QQuickItem *node) {
            return node->mapToScene(node->boundingRect().center()).toPoint();
        };
        QTRY_VERIFY(item("widget-add-clock"));
        QTest::mouseClick(&view,Qt::LeftButton,{},center(item("widget-add-clock")));
        QTRY_VERIFY(item("widget-preview-0"));
        const auto before = center(item("widget-preview-0"));
        const auto destination = center(item("widget-screen"));
        QTest::mousePress(&view,Qt::LeftButton,{},before);
        QTest::mouseMove(&view,destination);
        QCOMPARE(service.changes,1);
        QTest::mouseRelease(&view,Qt::LeftButton,{},destination);
        QTRY_COMPARE(service.changes,2);
        QTRY_VERIFY((center(item("widget-preview-0"))-destination).manhattanLength() <= 3);
        QQuickView desktop(&engine,nullptr);
        desktop.setResizeMode(QQuickView::SizeRootObjectToView);
        desktop.resize(900,600);
        desktop.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Background.qml")));
        QCOMPARE(desktop.status(),QQuickView::Ready);
        desktop.show();
        QVERIFY(QTest::qWaitForWindowExposed(&desktop));
        auto face = [&]{ return findItem(desktop.rootObject(),"widget-desktop-0"); };
        QTRY_VERIFY(face());
        QVERIFY(!face()->isEnabled());
        const auto location = center(face());
        QVERIFY(location.x() > 48);
        QTest::mousePress(&desktop,Qt::LeftButton,{},location);
        QTest::mouseMove(&desktop,QPoint(380,140));
        QTest::mouseRelease(&desktop,Qt::LeftButton,{},QPoint(380,140));
        QCOMPARE(center(face()),location);
        QCOMPARE(service.changes,2);
        QVERIFY(QMetaObject::invokeMethod(item("widget-replace"),"activated",Q_ARG(int,1)));
        QTRY_COMPARE(service.options.value("desktopWidgets").toList().first().toMap()["kind"].toString(),QString("calendar"));
        QVERIFY(QMetaObject::invokeMethod(item("widget-style"),"activated",Q_ARG(int,2)));
        QTRY_COMPARE(service.options.value("desktopWidgets").toList().first().toMap()["style"].toInt(),2);
        QVERIFY(QMetaObject::invokeMethod(item("widget-size"),"commit",Q_ARG(int,145)));
        QTRY_COMPARE(service.options.value("desktopWidgets").toList().first().toMap()["scale"].toInt(),145);
        QTRY_VERIFY(item("widget-remove"));
        QTest::mouseClick(&view,Qt::LeftButton,{},center(item("widget-remove")));
        QTRY_VERIFY(!face());
        QVERIFY(!item("widget-preview-0"));

        QSignalSpy storeClick(root, SIGNAL(browseStore()));
        QVERIFY(item("widget-store"));
        QTest::mouseClick(&view,Qt::LeftButton,{},center(item("widget-store")));
        QCOMPARE(storeClick.count(),1);
        const QVariant analog(QVariantMap{{"kind","analog"},{"design","nothing"},{"x",.25}});
        QVERIFY(QMetaObject::invokeMethod(root,"addTemplate",Q_ARG(QVariant,analog)));
        auto selected = [&]{ return service.options.value("desktopWidgets").toList().value(0).toMap(); };
        QTRY_COMPARE(selected().value("kind").toString(),QString("analog"));
        QCOMPARE(selected().value("design").toString(),QString("nothing"));
        QVERIFY(QMetaObject::invokeMethod(item("widget-replace"),"activated",Q_ARG(int,0)));
        QCOMPARE(selected().value("kind").toString(),QString("clock"));
        QCOMPARE(selected().value("x").toDouble(),.25);
        QVERIFY(!selected().contains("design"));
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc,argv);
    WidgetLayoutTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "WidgetLayoutTest.moc"
