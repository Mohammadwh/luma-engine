#include "AppCatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {
constexpr const char *privateKeys[] = {
    "LUMA_CONTROL", "LUMA_NATIVE_SESSION", "QT_WAYLAND_SHELL_INTEGRATION",
    "GTK_THEME", "FONTCONFIG_FILE", "QT_QPA_PLATFORM"
};

// The synthetic desktop entry starts this executable a second time. Record
// only the expected test arguments and the names of any leaked variables.
int probe(const QStringList &arguments) {
    QSaveFile out(qEnvironmentVariable("LUMA_TEST_RESULT"));
    if (!out.open(QIODevice::WriteOnly))
        return 1;
    out.write(arguments.mid(2).join('|').toUtf8() + '\n');
    out.write(qgetenv("WAYLAND_DISPLAY") + '\n');
    for (const auto *key : privateKeys)
        if (qEnvironmentVariableIsSet(key))
            out.write(QByteArray(key) + '\n');
    return out.commit() ? 0 : 1;
}
} // namespace

class AppCatalogTest : public QObject {
    Q_OBJECT

  private slots:
    void flatpakWithDesktopSuffix() {
        QDir home(QDir::homePath());
        QVERIFY(home.mkpath("data/applications"));
        QVERIFY(QFile::link(QCoreApplication::applicationFilePath(), home.filePath("luma-probe")));
        const QByteArray entry =
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Test Flatpak\n"
            "X-Flatpak=org.example.desktop\n"
            "DBusActivatable=true\n"
            "Exec=luma-probe --probe \"two words\" %c %U\n";
        QFile file(home.filePath("data/applications/org.example.desktop.desktop"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(entry), entry.size());
        file.close();

        // The installed XDG launcher must not create a second pinnable task.
        QFile wallpaper(home.filePath("data/applications/luma-wallpaper.desktop"));
        QVERIFY(wallpaper.open(QIODevice::WriteOnly));
        QVERIFY(wallpaper.write("[Desktop Entry]\nType=Application\nName=Luma Wallpaper\n"
                                "Exec=luma-probe --wallpaper\nStartupWMClass=luma-wallpaper\n") > 0);
        wallpaper.close();

        QVERIFY(home.mkpath("Music"));
        const AppCatalog catalog;
        bool hasMusic = false;
        int wallpaperEntries = 0;
        for (const auto &entry : catalog.apps()) {
            const auto item = entry.toMap();
            if (item["name"] == "Luma Wallpaper") {
                QCOMPARE(item["id"].toString(), QStringLiteral("wallpaper"));
                ++wallpaperEntries;
            }
            if (item["id"] == "place:music") {
                QCOMPARE(item["symbol"].toString(), QString("music"));
                hasMusic = true;
            }
        }
        QVERIFY(hasMusic);
        QCOMPARE(wallpaperEntries, 1);
        QCOMPARE(catalog.taskForLauncher("wallpaper"), QStringLiteral("wallpaper"));
        QCOMPARE(catalog.taskForWindow("luma-wallpaper"), QStringLiteral("wallpaper"));
        QCOMPARE(catalog.taskForWindow("luma-wallpaper.desktop"), QStringLiteral("wallpaper"));
        QCOMPARE(catalog.taskInfo("wallpaper").value("launch").toString(), QStringLiteral("wallpaper"));
        QVERIFY(!catalog.available("app:luma-wallpaper.desktop"));
        const QString id = QStringLiteral("app:org.example.desktop.desktop");
        QVERIFY(catalog.available(id));
        QCOMPARE(catalog.taskForLauncher(id), id);
        QCOMPARE(catalog.taskForWindow("org.example.desktop"), id);
        QCOMPARE(catalog.taskForWindow("org.example.desktop.desktop"), id);
        QCOMPARE(catalog.taskInfo(id).value("label").toString(), QStringLiteral("Test Flatpak"));
        QVERIFY(catalog.notificationTargets("org.example.desktop",{}).contains("org.example.desktop"));
        QVERIFY(catalog.notificationTargets({},"Test Flatpak").contains("org.example.desktop"));
        QVERIFY(catalog.notificationTargets({},"Telegram Desktop").contains("org.telegram.desktop"));
        QVERIFY(catalog.notificationTargets("luma-settings.desktop",{}).contains("luma-settings"));
        QVERIFY(catalog.notificationTargets("org.mozilla.firefox.desktop",{}).contains("firefox"));
        QVERIFY(catalog.notificationTargets("/tmp/invalid",{}).isEmpty());
        QVERIFY(!catalog.launch("app:org.example.desktop"));
        QVERIFY(catalog.launch(id));
        QFile result(qEnvironmentVariable("LUMA_TEST_RESULT"));
        QTRY_VERIFY_WITH_TIMEOUT(result.exists(), 4000);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), QByteArray("two words|Test Flatpak\nwayland-catalog-test\n"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), entry);
    }

    void liveInstallEditRenameAndRemoval() {
        QDir home(QDir::homePath());
        QVERIFY(home.mkpath("data/applications"));
        LiveAppCatalog live;
        QSignalSpy notices(&live, &LiveAppCatalog::changed);
        const auto write = [](const QString &file, const QByteArray &name, const QByteArray &extra = {}) {
            QFile f(file);
            const auto body = "[Desktop Entry]\nType=Application\nExec=/bin/true\nName=" + name + "\n" + extra;
            return f.open(QIODevice::WriteOnly) && f.write(body) == body.size();
        };
        // No system data root exists when the monitor starts.
        const auto filename = home.filePath("system/applications/org.test.Live.desktop");
        const auto user = home.filePath("data/applications/org.test.Live.desktop");
        const auto id = QStringLiteral("app:org.test.Live.desktop");
        QVERIFY(!live.current.available(id));
        QVERIFY(home.mkpath("system/applications"));
        QVERIFY(write(filename, "New app", "StartupWMClass=MyLiveWindow\n"));
        QTRY_VERIFY_WITH_TIMEOUT(live.current.available(id), 3000);
        QCOMPARE(live.current.taskForWindow("MyLiveWindow"), id);
        notices.clear();
        // Keep the inode, change the name and remove the WM class.
        for (int i=0; i<10; ++i) QVERIFY(write(filename, "Changed " + QByteArray::number(i)));
        QTRY_COMPARE_WITH_TIMEOUT(live.current.taskInfo(id).value("label").toString(), QString("Changed 9"), 3000);
        QCOMPARE(notices.count(), 1);
        QVERIFY(live.current.taskForWindow("MyLiveWindow").isEmpty());
        QVERIFY(write(user, "Override", "Hidden=true\n"));
        QTRY_VERIFY_WITH_TIMEOUT(!live.current.available(id), 3000);
        QVERIFY(QFile::remove(user));
        QTRY_VERIFY_WITH_TIMEOUT(live.current.available(id), 3000);
        const auto nested = home.filePath("system/applications/tools/renamed.desktop");
        QVERIFY(home.mkpath("system/applications/tools"));
        QVERIFY(QFile::rename(filename, nested));
        const auto renamed = QStringLiteral("app:tools-renamed.desktop");
        QTRY_VERIFY_WITH_TIMEOUT(live.current.available(renamed), 3000);
        QVERIFY(!live.current.available(id));
        QVERIFY(live.current.taskInfo(id).isEmpty());
        QVERIFY(!live.current.launch(id));
        QSaveFile replacement(nested);
        QVERIFY(replacement.open(QIODevice::WriteOnly));
        QVERIFY(replacement.write("[Desktop Entry]\nName=Replaced\nType=Application\nExec=/bin/true\n")>0);
        QVERIFY(replacement.commit());
        QTRY_COMPARE_WITH_TIMEOUT(live.current.taskInfo(renamed).value("label").toString(), QString("Replaced"), 3000);
        QVERIFY(write(nested, "Invisible", "NoDisplay=true\n"));
        QTRY_VERIFY_WITH_TIMEOUT(!live.current.available(renamed), 3000);
        QVERIFY(write(nested, "Back"));
        QTRY_VERIFY_WITH_TIMEOUT(live.current.available(renamed), 3000);
        QVERIFY(QFile::remove(nested));
        QTRY_VERIFY_WITH_TIMEOUT(!live.current.available(renamed), 3000);
        notices.clear();
        live.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!notices.isEmpty(), 3000);
    }

};

int main(int argc, char **argv) {
    if (argc >= 2 && QByteArray(argv[1]) == "--probe") {
        QCoreApplication child(argc, argv);
        return probe(child.arguments());
    }
    QTemporaryDir sandbox;
    if (!sandbox.isValid())
        return 1;
    const QByteArray base = QFile::encodeName(sandbox.path());
    // Isolate GIO before its first query, including any activation fallback.
    qputenv("HOME", base);
    qputenv("PATH", base);
    qputenv("XDG_RUNTIME_DIR", base);
    qputenv("XDG_DATA_HOME", base + "/data");
    qputenv("XDG_DATA_DIRS", base + "/system");
    qputenv("XDG_CONFIG_HOME", base + "/config");
    qputenv("XDG_CONFIG_DIRS", base + "/etc");
    qputenv("XDG_CACHE_HOME", base + "/cache");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + base + "/absent");
    qputenv("LUMA_TEST_RESULT", base + "/result");
    qputenv("WAYLAND_DISPLAY", "wayland-catalog-test");
    qunsetenv("LUMA_PRIVATE_PREVIEW");
    qunsetenv("LUMA_TERMINAL");
    for (const auto *key : privateKeys)
        qputenv(key, "test-only");
    QCoreApplication app(argc, argv);
    AppCatalogTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "AppCatalogTest.moc"
