#include "WallpaperLibrary.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQuickView>
#include <QQuickItem>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QTest>

class WallpaperLibraryTest final : public QObject {
    Q_OBJECT
private slots:
    void collectionsAndPlayback() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_CONFIG_HOME",tmp.path().toUtf8());
        qputenv("HOME",tmp.path().toUtf8());
        QVERIFY(QDir().mkpath(tmp.path()+"/backgrounds"));
        Appearance store;
        WallpaperLibrary lib(&store,tmp.path(),false);
        WallpaperLibrary shell(&store,tmp.path(),true);
        QCOMPARE(lib.builtins().size(),5);
        QCOMPARE(lib.pictures().size(),5);
        QImage img(100,50,QImage::Format_RGB32);
        img.fill(Qt::blue);
        auto at=[&](int i){return lib.builtins().at(i).toMap()["url"].toUrl();};
        for(int i=0;i<5;++i) QVERIFY(img.save(at(i).toLocalFile(),"PNG"));
        QVERIFY(!lib.erase());
        QVERIFY(lib.choose(at(0)));
        QVERIFY(lib.advanceOn("DP-1"));
        QCOMPARE(store.outputWallpaperUrls().value("DP-1").toUrl(),at(1));
        QCOMPARE(store.wallpaperUrl(), at(0));
        QVERIFY(lib.playback(true));
        QVERIFY(!lib.rotation.isActive());
        QVERIFY(shell.rotation.isActive());
        QCOMPARE(shell.rotation.interval(),600000);
        QVERIFY(QFile::remove(at(1).toLocalFile()));
        QVERIFY(QMetaObject::invokeMethod(&shell.rotation,"timeout"));
        QCOMPARE(store.options()["wallpaper"].toString(),at(2).toLocalFile());
        QVERIFY(store.apply({{"rotationPeriod",0}}));
        QCOMPARE(shell.rotation.interval(),60000);
        QVERIFY(lib.choose(at(3)));
        QVERIFY(!shell.rotation.isActive());
        QVERIFY(lib.create("Test album",false));
        QVERIFY(!lib.create("Test album",false));
        QVERIFY(!lib.add({QUrl("https://example.org/a.png"),at(1)}));
        QVERIFY(lib.add({at(2),at(2)}));
        QVERIFY(!lib.playback(true));
        const auto local=QUrl::fromLocalFile(tmp.path()+"/my picture.png");
        QVERIFY(img.save(local.toLocalFile()));
        QVERIFY(lib.add({local}));
        QVERIFY(!lib.edit(0,-1));
        QVERIFY(lib.edit(1,-1));
        QVERIFY(lib.create("شب",true));
        WallpaperLibrary second(&store,tmp.path(),false);
        QCOMPARE(second.title,QStringLiteral("شب"));
        QCOMPARE(second.pictures().size(),2);
        QCOMPARE(second.pictures().first().toMap()["url"].toUrl(),local);
        QVERIFY(lib.playback(true));
        QCOMPARE(store.options()["wallpaper"].toString(),local.toLocalFile());
        QVERIFY(lib.edit(0,0));
        QVERIFY(!store.options()["rotationEnabled"].toBool());
        QVERIFY(!second.erase());
        QCOMPARE(second.pictures().size(),1);
        QVERIFY(second.erase());
        QVERIFY(QFileInfo::exists(local.toLocalFile()));
        QVERIFY(second.select(0));
        QVERIFY(second.create("Gone",false));
        QVERIFY(second.add({at(2),local}));
        QVERIFY(second.select(second.names().indexOf("Luma")));
        QVERIFY(second.playback(true));
        QVERIFY(QFile::remove(local.toLocalFile()));
        QVERIFY(second.select(second.names().indexOf("Gone")));
        QVERIFY(!store.options()["rotationEnabled"].toBool());
        QVERIFY(!second.message().isEmpty());
        QVERIFY(!second.select(-1));
        QVERIFY(store.setWallpaper({}));
        QFile broken(lib.config);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("{broken");
        broken.close();
        lib.reload();
        QVERIFY(!lib.create("Other",false));
        QVERIFY(broken.open(QIODevice::ReadOnly));
        QCOMPARE(broken.readAll(),QByteArray("{broken"));
    }
    void gallery() {
        QTemporaryDir tmp;
        qputenv("XDG_CONFIG_HOME",tmp.path().toUtf8());
        qputenv("HOME",tmp.path().toUtf8());
        Appearance store;
        QVERIFY(QDir().mkpath(tmp.path()+"/backgrounds"));
        WallpaperLibrary lib(&store,tmp.path(),false);
        QImage img(100,50,QImage::Format_RGB32);
        img.fill(Qt::green);
        for (const auto &row:lib.builtins()) QVERIFY(img.save(row.toMap()["url"].toUrl().toLocalFile(),"PNG"));
        QQuickView view;
        view.rootContext()->setContextProperty("wallpaperLibrary",&lib);
        view.rootContext()->setContextProperty("lumaAppearance",&store);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/BackgroundGallery.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        auto *item=view.rootObject();
        QVERIFY(item);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(466,900);
        view.show();
        for (auto width : {466,1120}) {
            view.resize(width,900);
            item->setWidth(width);
            for (int i=0;i<3;i++) {
                QVERIFY(item->setProperty("tab",i));
                QTest::qWait(55);
                QVERIFY(item->implicitHeight()>80);
            }
        }
    }
};
int main(int argc,char **argv) {
    QQuickStyle::setStyle("Basic");
    QGuiApplication app(argc,argv);
    WallpaperLibraryTest t;
    return QTest::qExec(&t,argc,argv);
}
#include "WallpaperLibraryTest.moc"
