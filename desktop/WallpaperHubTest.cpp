#include "WallpaperHub.h"
#include "WebAccess.h"
#include "PhotoInbox.h"
#include "WallpaperLibrary.h"

#include <QImage>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

class WallpaperHubTest final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> home;
    QUrl visited;

    static bool photo(const QString &path) {
        QImage image(120, 72, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        return image.save(path);
    }

public:
    Q_INVOKABLE void recordLink(const QUrl &url) { visited = url; }

private slots:
    void init() {
        home = std::make_unique<QTemporaryDir>();
        QVERIFY(home->isValid());
        qputenv("HOME", home->path().toUtf8());
        qputenv("XDG_CONFIG_HOME", home->filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", home->filePath("data").toUtf8());
        qputenv("XDG_CACHE_HOME", home->filePath("cache").toUtf8());
    }

    void saveAndOrganizePhoto() {
        Appearance store;
        WallpaperLibrary library(&store, home->path(), false);
        WallpaperHub hub(&store, &library);
        const auto original = store.wallpaperUrl();
        const auto file = QUrl::fromLocalFile(home->filePath("Northern lights.png"));
        QVERIFY(photo(file.toLocalFile()));
        QVERIFY(hub.create("Travel", false));
        QVERIFY(!hub.create(" Saved ", false));
        QVERIFY(!hub.create("  ", false));
        QVERIFY(!hub.create("Travel", false));
        hub.openFile(file);
        QTRY_COMPARE(hub.media(), file);
        QVERIFY(!hub.saved());
        QVERIFY(!hub.current().value("live").toBool());

        QSignalSpy saved(&hub, &WallpaperHub::savedNow);
        hub.save();
        QTRY_COMPARE(saved.size(), 1);
        QVERIFY(hub.saved());
        QCOMPARE(library.entries("Saved").size(), 1);
        const auto local = library.entries("Saved").first().toMap()["url"].toUrl();
        QVERIFY(local != file && QFileInfo::exists(local.toLocalFile()));
        QCOMPARE(QImage(local.toLocalFile()).size(), QSize(120, 72));
        hub.save();
        QTRY_VERIFY(!hub.busy());
        QCOMPARE(library.entries("Saved").size(), 1);
        QVERIFY(hub.create("شب", true));
        QCOMPARE(library.entries("شب").size(), 1);
        QCOMPARE(library.entries("شب").first().toMap()["url"].toUrl(), local);
        QVERIFY(hub.toggle("Travel"));
        QVERIFY(hub.albums().contains("Travel"));
        QVERIFY(hub.toggle("Travel"));
        QVERIFY(library.entries("Travel").isEmpty());
        QVERIFY(hub.saved());
        QCOMPARE(store.wallpaperUrl(), original);

        hub.closePreview();
        QVERIFY(hub.media().isEmpty());
        QVERIFY(QFile::remove(file.toLocalFile()));
        WallpaperLibrary reopened(&store, home->path(), false);
        WallpaperHub second(&store, &reopened);
        second.openEntry("شب", 0);
        QTRY_COMPARE(second.media(), local);
        QVERIFY(second.saved());
        QSignalSpy applied(&second, &WallpaperHub::applied);
        second.apply();
        QTRY_COMPARE(applied.size(), 1);
        QCOMPARE(store.wallpaperUrl(), local);
        QVERIFY(!store.options()["rotationEnabled"].toBool());
    }

    void rejectUnsupportedInput() {
        Appearance store;
        WallpaperLibrary library(&store, home->path(), false);
        WallpaperHub hub(&store, &library);
        const auto before = store.wallpaperUrl();
        const auto source = home->filePath("real.png");
        const auto link = home->filePath("link.png");
        QVERIFY(photo(source));
        QVERIFY(QFile::link(source, link));
        hub.openFile(QUrl::fromLocalFile(source));
        QVERIFY(!hub.media().isEmpty());
        for (const auto &url : {QUrl("https://example.org/a.png"), QUrl::fromLocalFile(link),
                                QUrl::fromLocalFile(home->filePath("missing.png"))}) {
            hub.openFile(url);
            QVERIFY(hub.media().isEmpty());
        }
        hub.openLive(-1);
        hub.openEntry("Unavailable", 0);
        hub.save();
        hub.apply();
        QVERIFY(!hub.busy());
        QCOMPARE(store.wallpaperUrl(), before);
        QVERIFY(library.entries("Saved").isEmpty());
    }

    void steamLinksSurviveRestartWithoutCopyingMedia() {
        const auto dir = home->filePath("SteamLibrary/steamapps/workshop/content/431960/123456/");
        QVERIFY(QDir().mkpath(dir));
        QFile project(dir + "project.json");
        QVERIFY(project.open(QIODevice::WriteOnly));
        project.write(R"({"title":"Nightfall","type":"video","file":"Night sky.mp4","preview":"cover.jpg"})");
        project.close();
        QVERIFY(photo(dir + "cover.jpg"));
        const auto media = QUrl::fromLocalFile(dir + "Night sky.mp4");
        QVERIFY(QFile::copy(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"), media.toLocalFile()));
        Appearance store;
        const auto before = store.wallpaperUrl();
        {
            WallpaperLibrary library(&store, home->path(), false);
            WallpaperHub hub(&store, &library);
            hub.steamLibrary()->choose(QUrl::fromLocalFile(home->filePath("SteamLibrary")));
            QTRY_COMPARE(hub.steamLibrary()->items().size(), 1);
            hub.openSteam(media);
            QCOMPARE(hub.media(), media);
            QVERIFY(!hub.busy());
            hub.save();
            QVERIFY(hub.saved());
            QVERIFY(hub.bookmarked(media));
            QVERIFY(hub.create("Sky", true));
            QCOMPARE(store.wallpaperUrl(), before);
            QCOMPARE(library.entries("Sky").first().toMap()["url"].toUrl(), media);
        }
        WallpaperLibrary library(&store, home->path(), false);
        WallpaperHub hub(&store, &library);
        QCOMPARE(hub.entries("Saved").first().toMap()["name"].toString(), QString("Nightfall"));
        hub.openEntry("Sky", 0);
        QCOMPARE(hub.media(), media);
        QCOMPARE(hub.current()["steamId"].toString(), QString("123456"));
        QVERIFY(hub.saved());
        hub.apply();
        QCOMPARE(store.wallpaperUrl(), media);
        QVERIFY(store.setOutputWallpaper("DP-1", media));
        QVERIFY(!QFileInfo::exists(home->filePath("data/luma/wallpapers/library")));

        QSignalSpy finished(&store, &Appearance::transferDone);
        store.transferProfile("Local", {});
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QFile backup(store.lastExport());
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QVERIFY(backup.size() < QFileInfo(media.toLocalFile()).size());
        QVERIFY(!backup.readAll().contains("Night sky.mp4"));

        QVERIFY(QFile::remove(media.toLocalFile()));
        hub.apply();
        QVERIFY(!hub.error().isEmpty());
        hub.closePreview();
        hub.openEntry("Saved", 0);
        QVERIFY(hub.media().isEmpty());
        QVERIFY(!hub.error().isEmpty());
    }

    void interactiveFilesRequireExplicitChoice() {
        Appearance store;
        WallpaperLibrary library(&store, home->path(), false);
        WallpaperHub hub(&store,&library);
        QCOMPARE(hub.interactive().size(),4);
        QCOMPARE(hub.interactive().last().toMap().value("name").toString(), "Prism Tide");
        const auto steam = home->filePath("data/Steam/steamapps/workshop/content/431960/");
        const auto dir = steam + "12345/";
        QVERIFY(QDir().mkpath(dir));
        auto write = [](const QString &path, QByteArray contents) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
        };
        QVERIFY(write(dir+"project.json",R"({"type":"web","file":"sky.html","title":"Sky"})"));
        QVERIFY(write(dir+"sky.html","<!doctype html><title>Scene 1</title>"));
        const auto page = QUrl::fromLocalFile(dir+"sky.html");
        QVERIFY(!store.setWallpaper(page));
        const auto packaged = steam + "22222/";
        QVERIFY(QDir().mkpath(packaged));
        QVERIFY(write(packaged+"project.json",R"({"type":"scene","file":"scene.json","title":"Forest"})"));
        QVERIFY(QFile::copy(WebAccess::base()+"moonlit-pines/scene.pkg", packaged+"scene.pkg"));
        hub.steamLibrary()->refresh();
        QTRY_COMPARE(hub.steamLibrary()->items().size(),2);
        hub.openSteam(page);
        QVERIFY(hub.current()["web"].toBool());
        QVERIFY(!hub.current()["trusted"].toBool());
        hub.save();
        QVERIFY(hub.saved());
        QVERIFY(!WebAccess::approved(page));
        hub.apply();
        QCOMPARE(store.wallpaperUrl(),page);
        QVERIFY(WebAccess::approved(page));
        hub.closePreview();
        hub.openEntry("Saved",0);
        QVERIFY(hub.current()["trusted"].toBool());
        QVERIFY(write(dir+"sky.html", "<!doctype html><title>Scene 2</title>"));
        QVERIFY(!WebAccess::approved(page));
        hub.openInteractive(QUrl::fromLocalFile(packaged+"project.json"));
        QCOMPARE(hub.current()["name"].toString(), QString("Forest"));
        QVERIFY(hub.current()["scene"].toBool());
        hub.apply();
        QCOMPARE(store.wallpaperUrl(),QUrl::fromLocalFile(packaged+"scene.pkg"));
        hub.save();
        QVERIFY(hub.saved());
        hub.closePreview();
        hub.openEntry("Saved",0);
        QCOMPARE(hub.media(),store.wallpaperUrl());
        QVERIFY(library.select(library.names().indexOf("Saved")));
        QVERIFY(!library.playback(true));
        QSignalSpy finished(&store,&Appearance::transferDone);
        store.transferProfile("Interactive",{});
        QTRY_COMPARE(finished.size(),1);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QFile archive(store.lastExport());
        QVERIFY(archive.open(QFile::ReadOnly));
        const auto data = archive.readAll();
        QVERIFY(!data.contains("sky.html"));
        QVERIFY(!data.contains("scene.pkg"));
        QVERIFY(!data.contains("PKGV0001"));
    }

    void publicWorkshopDownloads() {
        Appearance store;
        WallpaperLibrary library(&store,home->path(),false);
        WallpaperHub hub(&store,&library);
        const auto cache = home->filePath("cache/luma/wallpapers/");
        QVERIFY(QDir().mkpath(cache));
        QVERIFY(QFile::copy(WebAccess::base()+"moonlit-pines/scene.pkg",cache+"1.pkg"));
        QVERIFY(QFile::copy(WebAccess::base()+"tidal-glass/index.html",cache+"2.html"));
        QVERIFY(QFile::copy(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"),cache+"3.mp4"));
        QFile helper(home->filePath("gallery"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(#!/usr/bin/python3 -I
import json,os,sys
from pathlib import Path
command, item = sys.argv[1:]
assert command == "workshop"
folder = Path(os.environ["XDG_CACHE_HOME"])/"luma/wallpapers"
file = next(folder.glob(item+".*"))
print(json.dumps(dict(path=str(file),name="Night",id=item)))
)PY");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        hub.helper = helper.fileName();
        hub.downloadWorkshop("x1&arg");
        QVERIFY(!hub.busy() && !hub.error().isEmpty());
        const auto original = store.wallpaperUrl();
        QSignalSpy saved(&hub,&WallpaperHub::downloaded);
        for (int i=1;i<=3;++i) {
            const auto id = QString::number(i);
            hub.downloadWorkshop(id);
            QTRY_VERIFY(!hub.busy());
            QVERIFY2(hub.error().isEmpty(),qPrintable(hub.error()));
            QCOMPARE(saved.size(),i);
            QVERIFY(hub.saved());
            QVERIFY(!hub.media().toLocalFile().startsWith(cache));
            QCOMPARE(store.wallpaperUrl(),original);
            const auto url = hub.media();
            hub.closePreview();
            hub.openEntry("Saved",0);
            QCOMPARE(hub.media(),url);
            QVERIFY(hub.current()["workshop"].toString().endsWith("?id="+id));
            if (i == 2) QVERIFY(!hub.current()["trusted"].toBool());
            hub.closePreview();
        }
    }

    void livePreviewAndOriginal() {
        Appearance store;
        WallpaperLibrary library(&store, home->path(), false);
        WallpaperHub hub(&store, &library);
        const auto cache = home->filePath("cache/luma/wallpapers/");
        QVERIFY(QDir().mkpath(cache));
        QVERIFY(photo(cache + "cover.jpg"));
        QVERIFY(QFile::copy(QStringLiteral(LUMA_QML_DIR "/motion/eclipse.mp4"), cache + "preview.mp4"));
        QVERIFY(QFile::copy(QStringLiteral(LUMA_QML_DIR "/motion/borealis.mp4"), cache + "download.mp4"));

        // Exercise the real subprocess and JSON boundary without network access.
        QFile helper(home->filePath("gallery"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(#!/usr/bin/python3 -I
import json, os, sys
from pathlib import Path
folder = Path(os.environ['XDG_CACHE_HOME']) / 'luma/wallpapers'
url = 'https://livelywallpaper.app/live-wallpapers/eclipse/'
if sys.argv[1:] == ['live', 'night sky', '1']:
    row = dict(name='Eclipse', url=url, thumb=(folder/'cover.jpg').as_uri())
    invalid = dict(row, url='https://example.org/wallpaper/')
    print(json.dumps(dict(items=[invalid, row], more=True)))
elif sys.argv[1] in ('preview', 'download') and sys.argv[2] == url:
    print(json.dumps(dict(path=str(folder/(sys.argv[1]+'.mp4')))))
else:
    sys.exit(1)
)PY");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        hub.helper = helper.fileName();
        hub.search("canceled", false);
        hub.cancel();
        QVERIFY(!hub.busy());
        hub.search("night sky", false);
        QTRY_VERIFY(!hub.busy());
        QVERIFY2(hub.error().isEmpty(), qPrintable(hub.error()));
        QCOMPARE(hub.items().size(), 1);
        QVERIFY(hub.more());
        const auto original = store.wallpaperUrl();
        hub.openLive(0);
        QTRY_VERIFY(!hub.busy());
        QCOMPARE(hub.media(), QUrl::fromLocalFile(cache + "preview.mp4"));
        QVERIFY(hub.current().value("live").toBool());
        QCOMPARE(store.wallpaperUrl(), original);
        QSignalSpy applied(&hub, &WallpaperHub::applied);
        hub.apply();
        QTRY_COMPARE(applied.size(), 1);
        const auto local = store.wallpaperUrl();
        QVERIFY(local.isLocalFile());
        QVERIFY(!local.toLocalFile().startsWith(cache));
        QCOMPARE(QFileInfo(local.toLocalFile()).size(), QFileInfo(cache + "download.mp4").size());
        QVERIFY(QDir(cache).removeRecursively());
        QVERIFY(QFileInfo::exists(local.toLocalFile()));
        hub.save();
        QTRY_VERIFY(hub.saved());
        QCOMPARE(library.entries("Saved").size(), 1);
        QVERIFY(QFileInfo::exists(library.entries("Saved").first().toMap()["thumb"].toUrl().toLocalFile()));
        QCOMPARE(library.entries("Saved").first().toMap()["url"].toUrl(), local);
        hub.closePreview();
        hub.openEntry("Saved", 0);
        QTRY_COMPARE(hub.media(), local);
        QCOMPARE(hub.current()["lively"].toString(), QString("https://livelywallpaper.app/live-wallpapers/eclipse/"));
        QFile source(local.toLocalFile() + ".source");
        QVERIFY(source.open(QIODevice::WriteOnly));
        source.write("https://example.com/changed");
        source.close();
        hub.openEntry("Saved", 0);
        QVERIFY(hub.current()["lively"].toString().isEmpty());
    }

    void browserReturnsOneCompletedPhoto() {
        const auto downloads = home->filePath("Downloads/");
        QVERIFY(QDir().mkpath(downloads));
        QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                 home->filePath("Downloads"));
        QVERIFY(photo(downloads + "old.png"));
        QDesktopServices::setUrlHandler("https", this, "recordLink");
        const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        PhotoInbox inbox;
        QCOMPARE(inbox.items().size(), 1);
        QVERIFY(!inbox.browse("https://example.org"));
        QVERIFY(visited.isEmpty());
        QSignalSpy arrival(&inbox, &PhotoInbox::arrived);
        QVERIFY(inbox.browse("nature"));
        QCOMPARE(visited, QUrl("https://hdqwalls.com/category/nature-wallpapers"));
        QVERIFY(inbox.watching());
        const auto path = downloads + "new.png";
        QVERIFY(photo(path));
        QFile incomplete(path);
        QVERIFY(incomplete.resize(incomplete.size() - 8));
        inbox.refresh();
        QCOMPARE(inbox.items().size(), 1);
        QVERIFY(arrival.isEmpty());
        QVERIFY(photo(path));
        inbox.refresh();
        QTRY_COMPARE(arrival.size(), 1);
        QCOMPARE(arrival.first().first().toUrl(), QUrl::fromLocalFile(path));
        QVERIFY(!inbox.watching());
        QCOMPARE(inbox.items().size(), 2);
    }
};

QTEST_MAIN(WallpaperHubTest)
#include "WallpaperHubTest.moc"
