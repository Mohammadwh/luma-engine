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
    int opened = 0;
public:
    Q_INVOKABLE bool openWallpapers() { ++opened; return true; }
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
    void bookmarksKeepCurrentSlideshow() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("XDG_CONFIG_HOME",tmp.path().toUtf8());
        qputenv("HOME",tmp.path().toUtf8());
        Appearance store;
        WallpaperLibrary lib(&store,tmp.path(),false);
        QImage image(128,72,QImage::Format_RGB32);
        image.fill(Qt::cyan);
        const auto photo=QUrl::fromLocalFile(tmp.filePath("A blue morning.png"));
        const auto second=QUrl::fromLocalFile(tmp.filePath("An evening.png"));
        const auto clip=QUrl::fromLocalFile(tmp.filePath("Eclipse.mp4"));
        const auto poster=QUrl::fromLocalFile(clip.toLocalFile()+".jpg");
        QVERIFY(image.save(photo.toLocalFile()));
        QVERIFY(image.save(second.toLocalFile()));
        QVERIFY(QFile::copy(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"),clip.toLocalFile()));
        QVERIFY(lib.create("My slideshow",false));
        QVERIFY(lib.add({photo,second}));
        QVERIFY(lib.playback(true));
        const auto current=store.wallpaperUrl();
        QVERIFY(lib.makeAlbum("A new album"));
        QVERIFY(!lib.makeAlbum("A new album"));
        QVERIFY(!lib.makeAlbum("   "));
        QVERIFY(!lib.storeIn("No album",photo));
        QVERIFY(!lib.storeIn("A new album",QUrl("https://example.org/test.mp4")));
        QVERIFY(lib.storeIn("A new album",clip));
        QVERIFY(lib.storeIn("A new album",clip));
        QCOMPARE(lib.entries("A new album").size(),1);
        QVERIFY(lib.entries("A new album").first().toMap()["thumb"].toUrl().isEmpty());
        QVERIFY(image.save(poster.toLocalFile(),"PNG"));
        QVERIFY(lib.storeIn("A new album",photo));
        QCOMPARE(lib.title,QString("My slideshow"));
        QCOMPARE(store.wallpaperUrl(),current);
        QVERIFY(store.options()["rotationEnabled"].toBool());

        WallpaperLibrary reloaded(&store,tmp.path(),false);
        QCOMPARE(reloaded.title,lib.title);
        const auto rows=reloaded.entries("A new album");
        QCOMPARE(rows.size(),2);
        QCOMPARE(rows[0].toMap()["name"].toString(),QString("Eclipse"));
        QVERIFY(rows[0].toMap()["live"].toBool());
        QCOMPARE(rows[0].toMap()["thumb"].toUrl(),poster);
        QCOMPARE(rows[1].toMap()["name"].toString(),QString("A blue morning"));
        QVERIFY(!rows[1].toMap()["live"].toBool());
        QCOMPARE(rows[1].toMap()["thumb"].toUrl(),photo);
        QVERIFY(reloaded.select(reloaded.names().indexOf("A new album")));
        QVERIFY(!store.options()["rotationEnabled"].toBool());
        QVERIFY(!reloaded.playback(true)); // one image plus a video
        QVERIFY(reloaded.choose(clip));
        QCOMPARE(store.wallpaperUrl(),clip);
        QVERIFY(reloaded.storeIn("A new album",second));
        QVERIFY(reloaded.playback(true));
        QCOMPARE(store.wallpaperUrl(),photo);
        QVERIFY(reloaded.advance());
        QCOMPARE(store.wallpaperUrl(),second);
        QVERIFY(reloaded.advance());
        QCOMPARE(store.wallpaperUrl(),photo);
        QVERIFY(QFile::remove(clip.toLocalFile()));
        QVERIFY(reloaded.pictures().first().toMap()["missing"].toBool());
        QVERIFY(reloaded.storeIn("A new album",clip,true));
        QVERIFY(reloaded.storeIn("A new album",second,true));
        QVERIFY(QFileInfo::exists(second.toLocalFile()));
        QCOMPARE(reloaded.pictures().size(),1);
        QVERIFY(!store.options()["rotationEnabled"].toBool());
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
        view.rootContext()->setContextProperty("appActions",this);
        view.rootContext()->setContextProperty("lumaAppearance",&store);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/BackgroundGallery.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        auto *item=view.rootObject();
        QVERIFY(item);
        QVERIFY(!item->findChild<QObject *>("wall-search"));
        QVERIFY(!item->findChild<QObject *>("wall-go"));
        auto *openApp=item->findChild<QQuickItem *>("wall-open-app");
        QVERIFY(openApp);
        QVERIFY(openApp->isVisible());
        QVERIFY(QMetaObject::invokeMethod(openApp,"clicked"));
        QCOMPARE(opened,1);
        const auto clip=QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"));
        QVERIFY(lib.storeIn("Luma",clip));
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(466,900);
        view.show();
        for (auto width : {466,1120}) {
            view.resize(width,900);
            item->setWidth(width);
            for (int i=0;i<2;i++) {
                QVERIFY(item->setProperty("tab",i));
                QTest::qWait(55);
                QVERIFY(item->implicitHeight()>80);
                QCOMPARE(item->property("rows").toList().size(), i ? 6 : 5);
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
