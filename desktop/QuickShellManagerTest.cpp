#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include "QuickShellManager.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class QuickShellManagerTest final : public QObject {
    Q_OBJECT
  private slots:
    void discoverAndCreate() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        qputenv("XDG_CONFIG_HOME", root.path().toUtf8());
        qputenv("LUMA_PRIVATE_PREVIEW","1");
        QuickShellManager preview;
        QVERIFY(!preview.available());
        QVERIFY(preview.profiles().isEmpty());
        preview.createClock(0,"#aabbcc");
        QVERIFY(!QFileInfo::exists(preview.directory()));
        const auto base = preview.directory();
        QVERIFY(QDir().mkpath(base + "/Example"));
        QFile sample(base + "/Example/shell.qml");
        QVERIFY(sample.open(QIODevice::WriteOnly));
        sample.write("not executed");
        sample.close();
        preview.refresh();
        QCOMPARE(preview.profiles().size(),1);
        preview.launch(sample.fileName());
        QVERIFY(preview.running().isEmpty());

        qunsetenv("LUMA_PRIVATE_PREVIEW");
        qunsetenv("WAYLAND_DISPLAY");
        QuickShellManager manager;
        QVERIFY(!manager.available());
        const auto dir = root.path()+"/fastfetch";
        QVERIFY(QDir().mkpath(dir));
        QFile cfg(dir+"/config.jsonc");
        QVERIFY(cfg.open(QIODevice::WriteOnly));
        cfg.write(R"({"logo":{"type":"small"},"modules":["os"]})");
        cfg.close();
        const auto picture=root.path()+"/test.png";
        QImage img(100,100,QImage::Format_RGB32);
        img.fill(Qt::blue);
        QVERIFY(img.save(picture));
        manager.setTerminalLogo(QUrl::fromLocalFile(picture),28,false);
        QVERIFY(QFileInfo::exists(manager.terminalLogo().toLocalFile()));
        QVERIFY(QFile::remove(picture));
        manager.setTerminalLogo({},28,true);
        QVERIFY(cfg.open(QIODevice::ReadOnly));
        const auto restored=QJsonDocument::fromJson(cfg.readAll()).object();
        QCOMPARE(restored["logo"].toObject()["type"].toString(), "small");
        QVERIFY(restored.contains("modules"));
        manager.createClock(5,"#aabbcc");
        manager.createClock(1,"bad");
        QCOMPARE(manager.profiles().size(),1);
        manager.createClock(3,"#aabbcc");
        manager.createClock(0,"#113355",2,2,2);
        QFile big(base + "/LumaClock-2/shell.qml");
        QVERIFY(big.open(QIODevice::ReadOnly));
        const auto generated = big.readAll();
        QVERIFY(generated.contains("HH:mm:ss"));
        QVERIFY(generated.contains("SystemClock.Seconds"));
        QVERIFY(generated.contains("font.pixelSize: 49"));
        QVERIFY(!generated.contains("%"));
        QCOMPARE(manager.profiles().size(),3);
        QFile clock(base + "/LumaClock/shell.qml");
        QVERIFY(clock.open(QIODevice::ReadOnly));
        const auto body = clock.readAll();
        QVERIFY(body.contains("#aabbcc"));
        QVERIFY(body.contains("bottom: true; left: true"));
        QVERIFY(!body.contains("113355"));
        clock.close();
        manager.createClock(2,"#55ff99",0,1,1,64,12,false,clock.fileName());
        QVERIFY(clock.open(QIODevice::ReadOnly));
        const auto edited=clock.readAll();
        QVERIFY(edited.contains("bottom: 64"));
        QVERIFY(edited.contains("visible: false"));
        clock.close();
        QVERIFY(clock.open(QIODevice::Append));
        clock.write("// custom");
        clock.close();
        manager.createClock(2,"#55ff99",0,1,1,64,12,false,clock.fileName());
        QVERIFY(clock.open(QIODevice::ReadOnly));
        QVERIFY(clock.readAll().endsWith("// custom"));
        QVERIFY(manager.running().isEmpty());
        QVERIFY(sample.open(QIODevice::ReadOnly));
        QCOMPARE(sample.readAll(),QByteArray("not executed"));
    }
};
QTEST_GUILESS_MAIN(QuickShellManagerTest)
#include "QuickShellManagerTest.moc"
