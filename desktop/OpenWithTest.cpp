#include "OpenWith.h"

#include <QCoreApplication>
#include <QDir>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTest>

namespace {
constexpr const char *privateKeys[] = {"LUMA_CONTROL", "LUMA_NATIVE_SESSION", "LUMA_SETTINGS_PAGE",
                                       "QT_WAYLAND_SHELL_INTEGRATION", "LUMA_TERMINAL",
                                       "LUMA_GTK_THEME", "LUMA_PRIVATE_PREVIEW"};

bool save(const QString &name, const QByteArray &data) {
    QSaveFile file(name);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

int probe(const QStringList &args) {
    if (args.size() != 4)
        return 1;
    QByteArray report = args[2].toUtf8() + '\n' + args[3].toUtf8() + '\n' + qgetenv("WAYLAND_DISPLAY");
    for (const auto *name : privateKeys)
        if (qEnvironmentVariableIsSet(name))
            report += QByteArray("\n") + name;
    if (args[2] == "flatpak")
        for (const auto *name : {"GTK_THEME", "FONTCONFIG_FILE", "QT_QPA_PLATFORM"})
            if (qEnvironmentVariableIsSet(name))
                report += QByteArray("\n") + name;
    return save(qEnvironmentVariable("OW_TEST_OUTPUT"), report) ? 0 : 1;
}
} // namespace

class OpenWithTest : public QObject {
    Q_OBJECT

  private slots:
    void choicesAndLaunch() {
        QDir home(QDir::homePath());
        QVERIFY(home.mkpath("data/applications"));
        QVERIFY(home.mkpath("config"));
        QVERIFY(QFile::link(QCoreApplication::applicationFilePath(), home.filePath("ow-probe")));
        const auto add = [&](const QString &id, const QByteArray &exec, const QByteArray &extra = {}) {
            return save(home.filePath("data/applications/" + id + ".desktop"),
                        "[Desktop Entry]\nType=Application\nName=" + id.toUtf8() +
                        "\nExec=ow-probe --probe " + exec + "\n" + extra);
        };
        QVERIFY(add("org.example.Flatpak", "flatpak %F",
                    "MimeType=text/plain;\nX-Flatpak=org.example.Flatpak\nDBusActivatable=true\n"));
        QVERIFY(add("Alternative", "alternative %f", "MimeType=text/plain;\n"));
        QVERIFY(add("Other", "other %U"));
        QVERIFY(add("Hidden", "hidden %u", "NoDisplay=true\n"));
        QVERIFY(add("luma-files", "recursive %F"));
        QVERIFY(add("NoFiles", "unsupported"));
        const QByteArray handlers = "Alternative.desktop;org.example.Flatpak.desktop;Hidden.desktop;"
                                    "luma-files.desktop;NoFiles.desktop;";
        QVERIFY(save(home.filePath("data/applications/mimeinfo.cache"),
                     "[MIME Cache]\ntext/plain=" + handlers + "\n"));
        const QByteArray prefs = "[Default Applications]\ntext/plain=org.example.Flatpak.desktop;\n"
                                 "[Added Associations]\ntext/plain=" + handlers + "\n";
        const auto config = home.filePath("config/mimeapps.list");
        QVERIFY(save(config, prefs));
        const auto path = home.filePath("مثال 'and' $HOME ; #1.txt");
        QVERIFY(save(path, "sample document\n"));

        OpenWith picker;
        QVERIFY(picker.applications(home.path()).isEmpty());
        QVERIFY(picker.allApplications("https://example.invalid/a.txt").isEmpty());
        const QString first = QStringLiteral("org.example.Flatpak.desktop");
        QVERIFY(!picker.launch(path, first));
        const auto preferred = picker.applications(path);
        QCOMPARE(preferred.size(), 2);
        QCOMPARE(preferred[0].toMap().value("id").toString(), first);
        QVERIFY(preferred[0].toMap().value("preferred").toBool());
        QCOMPARE(preferred[1].toMap().value("id").toString(), QStringLiteral("Alternative.desktop"));
        QVERIFY(!preferred[1].toMap().value("preferred").toBool());
        QVERIFY(!picker.launch(path, "Other.desktop"));
        QVERIFY(!picker.launch(config, first));
        const auto all = picker.allApplications(path);
        QCOMPARE(all.size(), 3);
        QCOMPARE(all.mid(0, 2), preferred);
        QCOMPARE(all.last().toMap().value("name").toString(), QStringLiteral("Other"));
        QVERIFY(all.last().toMap().contains("icon"));
        QVERIFY(!picker.launch(path, "Hidden.desktop"));
        QVERIFY(!picker.launch(path, "../Alternative.desktop"));
        QVERIFY(!picker.launch(path, "luma-files.desktop"));
        QVERIFY(!picker.launch(path, "ow-probe --probe shell %f"));

        QFile out(qEnvironmentVariable("OW_TEST_OUTPUT"));
        for (const auto &id : {first, QStringLiteral("Alternative.desktop")}) {
            QVERIFY(picker.launch(path, id));
            QTRY_VERIFY_WITH_TIMEOUT(out.exists(), 4000);
            QVERIFY(out.open(QIODevice::ReadOnly));
            const QByteArray expected = (id == first ? "flatpak\n" : "alternative\n") + path.toUtf8() +
                                        "\nwayland-openwith-test";
            QCOMPARE(out.readAll(), expected);
            out.close();
            QVERIFY(out.remove());
        }
        QFile unchanged(config);
        QVERIFY(unchanged.open(QIODevice::ReadOnly));
        QCOMPARE(unchanged.readAll(), prefs);
        QVERIFY(QFile::remove(path));
        QVERIFY(!picker.launch(path, first));
    }
};

int main(int argc, char **argv) {
    if (argc > 1 && QByteArray(argv[1]) == "--probe") {
        QCoreApplication child(argc, argv);
        return probe(child.arguments());
    }
    QTemporaryDir sandbox;
    if (!sandbox.isValid())
        return 1;
    const auto root = QFile::encodeName(sandbox.path());
    qputenv("HOME", root);
    qputenv("PATH", root);
    qputenv("XDG_RUNTIME_DIR", root);
    qputenv("XDG_DATA_HOME", root + "/data");
    qputenv("XDG_DATA_DIRS", root + "/system");
    qputenv("XDG_CONFIG_HOME", root + "/config");
    qputenv("XDG_CONFIG_DIRS", root + "/etc");
    qputenv("XDG_CACHE_HOME", root + "/cache");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + root + "/absent");
    qputenv("OW_TEST_OUTPUT", root + "/report");
    qputenv("WAYLAND_DISPLAY", "wayland-openwith-test");
    for (const auto *key : privateKeys)
        qputenv(key, "test-only");
    for (const auto *key : {"GTK_THEME", "FONTCONFIG_FILE", "QT_QPA_PLATFORM"})
        qputenv(key, "test-only");
    QCoreApplication app(argc, argv);
    OpenWithTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "OpenWithTest.moc"
