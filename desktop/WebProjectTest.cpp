#include "WebProject.h"
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

class WebProjectTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home;

    static bool write(const QString &path, const QByteArray &data) {
        QFile file(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
               && file.write(data) == data.size();
    }

private slots:
    void initTestCase() {
        QVERIFY(home.isValid());
        qputenv("HOME", home.path().toUtf8());
    }

    void nestedProject() {
        const auto root = home.filePath("431960/12345678");
        const auto page = QUrl::fromLocalFile(root + "/site/night sky.HTM");
        QVERIFY(write(page.toLocalFile(), "<canvas></canvas>"));
        QVERIFY(write(root + "/project.json",
            R"({"type":"Web","file":"site\\night sky.HTM","title":"Night sky","preview":"cover.png","author":"A"})"));
        QImage image(30, 15, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(root + "/cover.png"));
        const auto row = WebProject::fromProject(root);
        QCOMPARE(row.value("url").toUrl(), page);
        QCOMPARE(row.value("root").toString(), root);
        QCOMPARE(row.value("thumb").toUrl(), QUrl::fromLocalFile(root + "/cover.png"));
        QCOMPARE(row.value("steamId").toString(), QString("12345678"));
        QCOMPARE(row.value("author").toString(), QString("A"));
        QCOMPARE(row.value("name").toString(), QString("Night sky"));
        QVERIFY(row.value("web").toBool() && row.value("live").toBool());
        QCOMPARE(WebProject::fromFile(page), row);
        QCOMPARE(WebProject::fromFile(QUrl::fromLocalFile(root + "/project.json")), row);
    }

    void standalone() {
        const auto root = home.filePath("web");
        const auto url = QUrl::fromLocalFile(root + "/index.html");
        QVERIFY(write(url.toLocalFile(), "<html></html>"));
        QCOMPARE(WebProject::fromFile(url).value("root").toString(), root);
        QVERIFY(write(root + "/js/app.mjs", "export default 1;"));
        QCOMPARE(WebProject::asset(root, "js/app.mjs"), root + "/js/app.mjs");
        QVERIFY(write(home.filePath("page.html"), "<html></html>"));
        QVERIFY(WebProject::fromFile(QUrl::fromLocalFile(home.filePath("page.html"))).isEmpty());
        QVERIFY(WebProject::fromFile(QUrl("https://example.org/page.html")).isEmpty());
        QVERIFY(WebProject::fromFile(QUrl("file://example.org/page.html")).isEmpty());
        QVERIFY(WebProject::fromFile(QUrl(url.toString() + "?query")).isEmpty());
        QVERIFY(WebProject::fromFile(QUrl::fromLocalFile(root + "/js/../index.html")).isEmpty());
    }

    void invalidManifest() {
        const auto root = home.filePath("invalid");
        QVERIFY(write(root + "/index.html", "<html></html>"));
        for (const auto *type : {"scene", "video", "application", "other"}) {
            QVERIFY(write(root + "/project.json", QJsonDocument(QJsonObject{
                {"file", "index.html"}, {"type", type}}).toJson()));
            QVERIFY(WebProject::fromProject(root).isEmpty());
            QVERIFY(WebProject::fromFile(QUrl::fromLocalFile(root + "/index.html")).isEmpty());
        }
        QVERIFY(write(root + "/app.exe", "invalid"));
        QVERIFY(write(root + "/project.json", R"({"type":"web","file":"app.exe"})"));
        QVERIFY(WebProject::fromProject(root).isEmpty());
        QVERIFY(write(root + "/project.json", R"({"type":"web","file":"index.html","workshopid":"123&x=y"})"));
        QVERIFY(WebProject::fromProject(root).value("workshop").toUrl().isEmpty());
    }

    void unsafeAssets() {
        const auto root = home.filePath("wall");
        QVERIFY(write(root + "/.private/data.json", "{}"));
        QVERIFY(write(home.filePath("outside/data.json"), "{}"));
        QVERIFY(QFile::link(home.filePath("outside/data.json"), root + "/data.json"));
        QVERIFY(QFile::link(home.filePath("outside"), root + "/link"));
        QVERIFY(write(root + "/secrets.txt", "hidden"));
        for (const auto *path : {"../outside/data.json", "..\\outside\\data.json", ".private/data.json",
                                 "data.json", "link/data.json", "file:///etc/data.json", "secrets.txt"})
            QVERIFY2(WebProject::asset(root, path).isEmpty(), path);
        QFile large(root + "/huge.html");
        QVERIFY(large.open(QIODevice::WriteOnly));
        QVERIFY(large.resize(17 * 1024 * 1024));
        large.close();
        QVERIFY(WebProject::asset(root, "huge.html").isEmpty());
    }
};

QTEST_GUILESS_MAIN(WebProjectTest)
#include "WebProjectTest.moc"
