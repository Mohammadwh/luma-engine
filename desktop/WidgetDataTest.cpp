#include "WidgetData.h"
#include <QGuiApplication>
#include <QColor>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QSignalSpy>

class WidgetDataTest final : public QObject {
    Q_OBJECT
    static QQuickItem *findItem(QQuickItem *item, const QString &name) {
        if (!item || item->objectName() == name) return item;
        for (auto *child : item->childItems())
            if (auto *found = findItem(child,name)) return found;
        return nullptr;
    }
  private slots:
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
        data.setTrack(player,":1.12345");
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
    QGuiApplication app(argc,argv);
    WidgetDataTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "WidgetDataTest.moc"
