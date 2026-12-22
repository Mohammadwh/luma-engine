#include "SteamWallpapers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

class SteamWallpapersTest final : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> home;
    QString workshop;

    static bool write(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
               && file.write(bytes) == bytes.size();
    }
    static bool video(const QString &path) {
        // Only the container signature is needed during discovery.
        return write(path, QByteArray::fromHex("000000206674797069736f6d0000020069736f6d69736f32617663316d703431")
                           + QByteArray(64, '\0'));
    }
    static bool project(const QString &dir, const QString &file, const QString &type = "video") {
        QJsonObject data{{"type", type}, {"file", file}, {"title", "Night sky"}, {"preview", "preview.png"}};
        return write(dir + "/project.json", QJsonDocument(data).toJson());
    }

private slots:
    void init() {
        home = std::make_unique<QTemporaryDir>();
        QVERIFY(home->isValid());
        qputenv("HOME", home->path().toUtf8());
        qputenv("XDG_CONFIG_HOME", home->filePath(".config").toUtf8());
        qputenv("XDG_DATA_HOME", home->filePath(".local/share").toUtf8());
        workshop = home->filePath(".local/share/Steam/steamapps/workshop/content/431960");
    }

    void discoverAndRevalidate() {
        const auto dir = workshop + "/1234567890";
        const auto url = QUrl::fromLocalFile(dir + "/clips/night sky.mp4");
        QVERIFY(video(url.toLocalFile()));
        QVERIFY(project(dir, "clips/night sky.mp4"));
        QImage preview(120, 72, QImage::Format_RGB32);
        preview.fill(Qt::cyan);
        QVERIFY(preview.save(dir + "/preview.png"));
        SteamWallpapers library;
        QVERIFY(library.items().isEmpty());
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.items().size(), 1);
        const auto row = library.items().first().toMap();
        QCOMPARE(row.value("url").toUrl(), url);
        QCOMPARE(row.value("thumb").toUrl(), QUrl::fromLocalFile(dir + "/preview.png"));
        QCOMPARE(row.value("name").toString(), "Night sky");
        QCOMPARE(row.value("source").toString(), "steam");
        QVERIFY(row.value("live").toBool());
        QCOMPARE(row.value("steamId").toString(), "1234567890");
        QCOMPARE(row.value("workshop").toUrl(),
                 QUrl("https://steamcommunity.com/sharedfiles/filedetails/?id=1234567890"));
        QCOMPARE(SteamWallpapers::forVideo(url).value("url").toUrl(), url);
        QVERIFY(QFile::remove(url.toLocalFile()));
        QVERIFY(SteamWallpapers::forVideo(url).isEmpty());
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.items().isEmpty());
    }

    void detectsLocalAccountWithoutTouchingCredentials() {
        const auto root = home->filePath(".local/share/Steam");
        QVERIFY(QDir().mkpath(root + "/steamapps"));
        SteamWallpapers library;
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.clientInstalled());
        QVERIFY(!library.knownAccount());
        QVERIFY(library.message().contains("Sign in"));
        QVERIFY(write(root + "/config/loginusers.vdf",
            R"({"users" { "76561198000000000" { "MostRecent" "1" } } })"));
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.knownAccount());
        QVERIFY(library.message().contains("No downloaded Workshop wallpapers"));
    }

    void manualWebMProject() {
        const auto dir = home->filePath("My project");
        const auto path = dir + "/clips/sky.webm";
        QVERIFY(write(path, QByteArray::fromHex("1a45dfa39f4286810142f7810142f2810442f381084282847765626d")));
        QVERIFY(write(dir + "/project.json",
            R"({"type":"Video","file":"clips\\sky.webm","workshopid":"9827654","title":"Evening"})"));
        SteamWallpapers library;
        library.choose(QUrl::fromLocalFile(dir));
        QTRY_COMPARE(library.items().size(), 1);
        const auto row = library.items().first().toMap();
        QCOMPARE(row.value("url").toUrl(), QUrl::fromLocalFile(path));
        QCOMPARE(row.value("steamId").toString(), QString("9827654"));
        QVERIFY(write(dir + "/project.json",
            R"({"type":"video","file":"clips/sky.webm","workshopid":"1&other=value"})"));
        QVERIFY(SteamWallpapers::forVideo(QUrl::fromLocalFile(path)).value("workshop").toUrl().isEmpty());
    }

    void secondaryLibraryAndUnsafePreview() {
        const auto root = home->filePath("Extra drive");
        const auto dir = root + "/steamapps/workshop/content/431960/3345678901";
        QVERIFY(video(dir + "/night.mp4"));
        QVERIFY(project(dir, "night.mp4"));
        QImage preview(120, 72, QImage::Format_RGB32);
        preview.fill(Qt::red);
        QVERIFY(preview.save(home->filePath("private.png")));
        QVERIFY(QFile::link(home->filePath("private.png"), dir + "/preview.png"));
        const auto config = home->filePath(".local/share/Steam/steamapps/libraryfolders.vdf");
        QVERIFY(write(config, "\"libraryfolders\"\n{\n\"1\"\n{\n\t\"path\" \"" + root.toUtf8() + "\"\n}\n}\n"));
        SteamWallpapers library;
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QCOMPARE(library.items().size(), 1);
        QVERIFY(library.items().first().toMap().value("thumb").toUrl().isEmpty());
    }

    void rememberAndResetLibrary() {
        const auto root = QUrl::fromLocalFile(home->filePath("Mounted SteamLibrary"));
        const auto dir = root.toLocalFile() + "/steamapps/workshop/content/431960/2435678901";
        QVERIFY(video(dir + "/movie.mp4"));
        QVERIFY(project(dir, "movie.mp4"));
        {
            SteamWallpapers library;
            library.choose(root);
            QTRY_VERIFY(!library.busy());
            QCOMPARE(library.items().size(), 1);
        }
        SteamWallpapers reopened;
        QCOMPARE(reopened.folder(), root);
        reopened.refresh();
        QTRY_VERIFY(!reopened.busy());
        QCOMPARE(reopened.items().size(), 1);
        reopened.reset();
        QTRY_VERIFY(!reopened.busy());
        QVERIFY(reopened.items().isEmpty());
        QVERIFY(SteamWallpapers().folder().isEmpty());
    }

    void rejectUnsafeAndUnsupported() {
        const auto outside = home->filePath("outside.mp4");
        QVERIFY(video(outside));
        QVERIFY(project(workshop + "/100", QDir(workshop + "/100").relativeFilePath(outside)));
        QVERIFY(project(workshop + "/101", outside));
        QVERIFY(project(workshop + "/102", "link.mp4"));
        QVERIFY(QFile::link(outside, workshop + "/102/link.mp4"));
        QVERIFY(project(workshop + "/103", "invalid.mp4"));
        QVERIFY(write(workshop + "/103/invalid.mp4", "<html>bad</html>"));
        int id = 104;
        for (const auto type : {"scene", "web", "application"}) {
            const auto dir = workshop + "/" + QString::number(id++);
            QVERIFY(video(dir + "/preview.mp4"));
            QVERIFY(project(dir, "preview.mp4", type));
            QVERIFY(SteamWallpapers::forVideo(QUrl::fromLocalFile(dir + "/preview.mp4")).isEmpty());
        }
        SteamWallpapers library;
        library.refresh();
        QTRY_VERIFY(!library.busy());
        QVERIFY(library.items().isEmpty());
        QVERIFY(!library.message().isEmpty());
    }
};

QTEST_GUILESS_MAIN(SteamWallpapersTest)
#include "SteamWallpapersTest.moc"
