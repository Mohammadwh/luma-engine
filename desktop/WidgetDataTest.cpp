#include "WidgetData.h"
#include "WidgetLayout.h"
#include <QQuickView>
#include <QPointer>
#include <QGuiApplication>
#include <QColor>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QFile>

class EditorFixture final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap options READ options CONSTANT)
  public:
    QVariantMap options() const {
        QVariantList cards;
        for (const auto *kind : {"ryoku_iiAiChat", "ryoku_iiEmailInbox",
                                 "ryoku_iiEasyeffectsPresetPortrait", "ryoku_iiWaterReminder"})
            cards << QVariantMap{{"kind",kind}};
        return {{"desktopWidgets",LumaWidgets::normalize(cards)}};
    }
    Q_INVOKABLE bool hasTool(const QString &name) const { return name == "effects"; }
};

class WidgetDataTest final : public QObject {
    Q_OBJECT
    static QQuickItem *findItem(QQuickItem *item, const QString &name) {
        if (!item || item->objectName() == name) return item;
        for (auto *child : item->childItems())
            if (auto *found = findItem(child,name)) return found;
        return nullptr;
    }
  private slots:
    void widgetPanels() {
        WidgetData data;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("widgetData",&data);
        for (const QString name : {"ChatSidebar","WidgetInbox","MusicLyrics","EffectPresets","WaterTracker"}) {
            QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/")+name+".qml"));
            QVERIFY2(component.isReady(),qPrintable(component.errorString()));
            QVariantMap properties{{"provider",QVariant::fromValue(static_cast<QObject *>(&data))}};
            if (name=="EffectPresets") properties.insert("quick",QVariant::fromValue(static_cast<QObject *>(nullptr)));
            if (name=="WaterTracker") {
                properties["preview"]=true;
                properties["bright"]=QColor(Qt::white);
            }
            std::unique_ptr<QObject> panel(component.createWithInitialProperties(properties));
            QVERIFY2(panel,qPrintable(component.errorString()));
            if (name=="MusicLyrics") {
                const QVariantMap metadata{{"xesam:title","Test"},{"xesam:asText","[00:01.000]First\n[00:03.5]Second"}};
                data.setTrack({{"Metadata",metadata},{"Position",qint64(4000000)}});
                QTRY_COMPARE(panel->property("lineIndex").toInt(),1);
                QCOMPARE(data.position,qint64(4000));
                data.setTrack({});
            }
            if (name=="ChatSidebar" || name=="WidgetInbox") {
                panel->setProperty("job",123);
                emit data.widgetResponse(100,{{"error","other request"}});
                QCOMPARE(panel->property("job").toInt(),123);
                emit data.widgetResponse(123,{{"error","offline"}});
                QCOMPARE(panel->property("job").toInt(),0);
                QCOMPARE(panel->property("warning").toString(),QString("offline"));
                panel->setProperty("job",124);
                emit data.widgetResponse(124,{{"text","Sample answer"},{"messages",QVariantList{QVariantMap{{"subject","Sample"},{"sender","System"},{"body","Example"},{"date","Today"}}}}});
                QCOMPARE(panel->property("job").toInt(),0);
                QVERIFY(panel->property("warning").toString().isEmpty());
            }
        }
    }

    void serviceRoundtrip() {
        const auto binary=QCoreApplication::applicationDirPath()+"/luma-widget-service";
        QVERIFY2(QFileInfo(binary).isExecutable(), "The widget helper was not staged");
        WidgetData data;
        QSignalSpy responses(&data,&WidgetData::widgetResponse);
        const auto token=data.widgetRequest({{"op","mail"}});
        QVERIFY(token);
        QTRY_VERIFY_WITH_TIMEOUT(!responses.isEmpty(),5000);
        const auto reply=responses.takeFirst();
        QCOMPARE(reply.first().toInt(),token);
        const auto fields=reply.last().toMap();
        QVERIFY(fields.contains("messages"));
        QVERIFY(fields["messages"].toList().isEmpty());
        QVERIFY(data.jobs.isEmpty());
    }

    void editorActions() {
        WidgetData data;
        EditorFixture fixture;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("widgetData",&data);
        engine.rootContext()->setContextProperty("lumaFaces",nativeCatalog());
        engine.rootContext()->setContextProperty("lumaAppearance",&fixture);
        engine.rootContext()->setContextProperty("controls",&fixture);
        QQuickView view(&engine,nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(1440,1100);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/WidgetEditor.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *editor = view.rootObject();
        auto click = [&](const QString &name) {
            QTRY_VERIFY2(findItem(editor,name),qPrintable(name));
            auto *button = findItem(editor,name);
            QTRY_VERIFY(button->isVisible() && button->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(button,"clicked"));
        };
        auto panel = [](const QString &service) -> QWindow * {
            for (auto *window : QGuiApplication::topLevelWindows())
                if (window->objectName() == "widget-panel-" + service && window->isVisible())
                    return window;
            return nullptr;
        };
        // All three actions share the same inspector, but never the same window.
        click("widget-action-run");
        QTRY_VERIFY(panel("chat"));
        QPointer<QWindow> chat = panel("chat");
        editor->setProperty("current",1);
        click("widget-action-run");
        QTRY_VERIFY(panel("mail"));
        QTRY_VERIFY_WITH_TIMEOUT(data.jobs.isEmpty(),5000);
        QVERIFY(panel("mail")->property("warning").toString().isEmpty());
        editor->setProperty("current",2);
        click("widget-action-run");
        QTRY_VERIFY(panel("effects"));
        editor->setProperty("current",0);
        click("widget-action-run");
        QVERIFY(chat);
        QCOMPARE(panel("chat"),chat.data());
        for (const auto *name : {"mail","chat","effects"}) {
            QVERIFY(panel(name));
            panel(name)->close();
            QTRY_VERIFY(!panel(name));
        }
        QTRY_VERIFY(chat.isNull());
        editor->setProperty("current",3);
        const int count = data.hydration.value("count").toInt();
        click("widget-water-log");
        QTRY_COMPARE(data.hydration.value("count").toInt(),count+1);
        click("widget-water-undo");
        QTRY_COMPARE(data.hydration.value("count").toInt(),count);
    }

    void widgetPreferences() {
        WidgetData data;
        QVERIFY(!data.setCalendar("file:///tmp/calendar.ics"));
        QVERIFY(!data.setCalendar("http://example.invalid/calendar.ics"));
        QVERIFY(!data.setCalendar("https://user:secret@example.invalid/calendar.ics"));
        QVERIFY(!data.widgetRequest({{"op","invalid"}}));
        data.waterOptions(9,0);
        data.updateWater(1,false);
        QCOMPARE(data.hydration["count"].toInt(),1);
        QCOMPARE(data.hydration["goal"].toInt(),9);
        WidgetData other;
        QCOMPARE(other.hydration["count"].toInt(),1);
        other.local.setValue("water/date",QDate::currentDate().addDays(-1).toString(Qt::ISODate));
        other.updateWater(0,true);
        QCOMPARE(other.hydration["count"].toInt(),0);
        data.updateWater(-1,false);
        QCOMPARE(data.hydration["count"].toInt(),0);
    }

    void system() {
        WidgetData data;
        QVERIFY(!data.systemTimer.isActive());
        data.watch("system",true);
        data.watch("system",true);
        QVERIFY(data.systemTimer.isActive());
        QCOMPARE(data.systemUsers,2);
        QVERIFY(data.memory() >= 0 && data.memory() <= 100);
        QTRY_VERIFY_WITH_TIMEOUT(data.cpu() >= 0 && data.cpu() <= 100,3500);
        data.watch("system",false);
        QVERIFY(data.systemTimer.isActive());
        data.watch("system",false);
        QVERIFY(!data.systemTimer.isActive());
    }

    void powerSaver() {
        WidgetData data;
        data.setPowerSaver(true);
        QVERIFY(!data.systemTimer.isActive() && !data.mediaTimer.isActive());
        data.watch("system",true);
        QCOMPARE(data.systemTimer.interval(),5000);
        data.setPowerSaver(false);
        QCOMPARE(data.systemTimer.interval(),1500);
        data.watch("system",false);
        QVERIFY(!data.systemTimer.isActive());
    }

    void levels() {
        WidgetData data;
        auto frame = QByteArray("11;").repeated(32) + '\n';
        QSignalSpy spy(&data,&WidgetData::audioChanged);
        data.readAudio(frame.left(23));
        QVERIFY(data.levels().isEmpty());
        data.readAudio(frame.mid(23) + QByteArray("73;").repeated(32) + "\n0");
        QCOMPARE(data.levels().size(),32);
        QCOMPARE(data.levels().first().toInt(),73);
        data.readAudio(QByteArray(";0").repeated(31) + "\n");
        QCOMPARE(data.levels().last().toInt(),0);
        data.readAudio(QByteArray("101;").repeated(32) + "\n");
        data.readAudio(QByteArray("xx;").repeated(32) + "\n");
        data.readAudio(QByteArray(4096,'Z'));
        QVERIFY(data.partial.isEmpty());
        QCOMPARE(spy.count(),2);
        QCOMPARE(data.visualizer.state(),QProcess::NotRunning);
    }

    void track() {
        WidgetData data;
        const QVariantMap metadata{{"xesam:title","  Night   Drive "},{"xesam:artist",QStringList{"A","B"}}};
        data.setTrack({{"PlaybackStatus","Playing"},{"Metadata",metadata}});
        QVERIFY(data.playing());
        QCOMPARE(data.title(),QString("Night Drive"));
        QCOMPARE(data.artist(),QString("A, B"));
        data.setTrack({});
        QVERIFY(!data.playing());
        QVERIFY(data.title().isEmpty());
    }

    void mediaControls() {
        WidgetData data;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("widgetData",&data);
        QQmlComponent editor(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/MediaOptions.qml")));
        QVERIFY2(editor.isReady(),qPrintable(editor.errorString()));
        QQuickWindow window;
        std::unique_ptr<QObject> controls(editor.createWithInitialProperties({
            {"spec",QVariantMap{{"kind","media"}}},{"width",330}}));
        QVERIFY2(controls,qPrintable(editor.errorString()));
        auto *panel = qobject_cast<QQuickItem *>(controls.get());
        QVERIFY(panel);
        panel->setParentItem(window.contentItem());
        QCOMPARE(data.mediaUsers,1);
        QVariantMap player{{"PlaybackStatus","Playing"},{"CanControl",true},{"CanPause",true},{"CanGoNext",true}};
        data.setTrack(player,"org.mpris.MediaPlayer2.test");
        QVERIFY(data.mediaActions().isEmpty());
        player.insert("Metadata",QVariantMap{{"xesam:title","Sample song"}});
        data.setTrack(player,":1.12345");
        QQuickItem *lyrics = nullptr;
        for (auto *item : panel->childItems()) {
            if (item->property("text").toString()=="Lyrics") {
                lyrics = item;
                break;
            }
        }
        QVERIFY(lyrics && lyrics->isEnabled() && lyrics->property("text").toString()=="Lyrics");
        QVERIFY(QMetaObject::invokeMethod(lyrics,"clicked"));
        const auto popup = [&]{ return qobject_cast<QWindow *>(panel->property("popup").value<QObject *>()); };
        QTRY_VERIFY(popup() && popup()->isVisible());
        popup()->close();
        QTRY_VERIFY(!popup());
        QVERIFY(data.mediaActions().contains("PlayPause"));
        QVERIFY(data.mediaActions().contains("Next"));
        QVERIFY(!data.mediaActions().contains("Previous"));
        data.mediaCommand("Quit"); // Unknown actions never leave the process.
        player["PlaybackStatus"] = "Paused";
        data.setTrack(player,":1.12345");
        QVERIFY(!data.mediaActions().contains("PlayPause"));
        player["CanControl"] = false;
        data.setTrack(player,":1.12345");
        QVERIFY(data.mediaActions().isEmpty());
        controls->setProperty("visible",false);
        QCOMPARE(data.mediaUsers,0);
        QVERIFY(data.playerOwner.isEmpty());
        controls->setProperty("visible",true);
        QCOMPARE(data.mediaUsers,1);
        controls.reset();
        QCOMPARE(data.mediaUsers,0);
    }

    void desktopMetrics() {
        WidgetData data;
        QVERIFY(data.zones().contains("UTC"));
        QVERIFY(data.zones().contains("Asia/Tehran"));
        const auto time = data.worldTime("Asia/Tehran",false);
        QCOMPARE(time.value("city").toString(),QString("Tehran"));
        QCOMPARE(data.worldTime("../../bad",true).value("offset").toString(),QString("UTC+00:00"));
        QCOMPARE(data.worldTime("UTC",false).value("time").toString().size(),5);
        QVERIFY(data.uptimeSeconds() >= 0);
        QVERIFY(data.refreshDue());
        QVERIFY(!data.refreshDue());
        data.recordInterval({{"Active",true}},14000);
        for (const auto &state : {QVariantMap{{"IdleHint",true}},QVariantMap{{"Active",false}},
                                   QVariantMap{{"LockedHint",true}}}) data.recordInterval(state,20000);
        QCOMPARE(data.screenSeconds(),14);
        data.recordInterval({},1000);
        QCOMPARE(data.screenSeconds(),15);
        QVERIFY(data.screenStatus().contains("included"));
        data.watch("screen",true);
        data.watch("screen",true);
        QVERIFY(data.screenTimer.isActive());
        data.watch("screen",false);
        QCOMPARE(data.screenUsers,1);
        data.watch("screen",false);
        QVERIFY(!data.screenTimer.isActive());
    }

    void systemCards() {
        WidgetData data;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("widgetData",&data);
        QQmlComponent card(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/SystemFace.qml")));
        QQmlComponent editor(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/SystemOptions.qml")));
        QVERIFY2(card.isReady(),qPrintable(card.errorString()));
        QVERIFY2(editor.isReady(),qPrintable(editor.errorString()));
        for (const QString kind : {"uptime","screen","battery","controls","world","user"}) {
            const QVariantMap spec{{"kind",kind},{"style",1},{"text",""}};
            std::unique_ptr<QObject> face(card.createWithInitialProperties({{"spec",spec},{"preview",true},
                {"bright",QColor(Qt::cyan)},{"accent",QColor(Qt::blue)},{"width",288},{"height",150}}));
            QVERIFY2(face,qPrintable(card.errorString()));
            QVERIFY(!data.screenTimer.isActive());
            if (kind=="screen") {
                face->setProperty("preview",false);
                QCOMPARE(data.screenUsers,1);
                face->setProperty("visible",false);
                QCOMPARE(data.screenUsers,0);
            }
            std::unique_ptr<QObject> options(editor.createWithInitialProperties({{"spec",spec},{"width",330}}));
            QVERIFY2(options,qPrintable(editor.errorString()));
            if (kind=="controls") {
                QVERIFY(findItem(qobject_cast<QQuickItem *>(options.get()),"widget-volume"));
                const QVariantMap audio{{"kind","controls"},{"design","nothing"}};
                face->setProperty("spec",audio);
                QVERIFY(findItem(qobject_cast<QQuickItem *>(face.get()),"widget-audio-dial"));
            }
        }
    }

    void faces() {
        WidgetData data;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("widgetData",&data);
        QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/WidgetFace.qml")));
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        for (const QString kind : {"clock","analog","calendar","spectrum","system","media","text"}) {
            for (int style = 0; style <= 2; ++style) {
                QVariantMap spec{{"kind",kind},{"style",style},{"text","<b>Test</b>"},{"color","#df77af"}};
                std::unique_ptr<QObject> face(component.createWithInitialProperties({{"spec",spec},{"preview",true}}));
                QVERIFY2(face,qPrintable(component.errorString()));
                QCOMPARE(face->property("kind").toString(),kind);
                if (kind == "analog") {
                    auto *hand = findItem(qobject_cast<QQuickItem *>(face.get()),"analog-hand-2");
                    QVERIFY(hand);
                    face->setProperty("now", QDateTime(QDate(2026,12,17),QTime(20,37,15)));
                    QCOMPARE(hand->rotation(),90.);
                }
                spec["design"] = "nothing";
                face->setProperty("spec",spec);
                QVERIFY(face->property("monochrome").toBool());
                QCOMPARE(face->property("implicitHeight").toInt(),kind == "calendar" ? 242 : 150);
                QVERIFY(face->property("watching").toString().isEmpty());
                if (kind == "system") {
                    face->setProperty("preview",false);
                    QCOMPARE(data.systemUsers,1);
                }
            }
        }
        QCOMPARE(data.systemUsers,0);
        QCOMPARE(data.audioUsers,0);
        QCOMPARE(data.mediaUsers,0);
    }
};

int main(int argc, char **argv) {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME",sandbox.path().toUtf8());
    qputenv("HOME",sandbox.path().toUtf8());
    QGuiApplication app(argc,argv);
    WidgetDataTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "WidgetDataTest.moc"
