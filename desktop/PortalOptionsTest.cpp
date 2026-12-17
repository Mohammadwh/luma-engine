#include "PortalOptions.h"
#include <QCoreApplication>
#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Chooser;

class PortalOptionsTest : public QObject {
    Q_OBJECT
    const QString app = QStringLiteral("org.telegram.desktop");
    const QDir downloads{QDir::home().filePath("Downloads")};
    const QString telegram = QDir::home().filePath(".var/app/org.telegram.desktop/data/TelegramDesktop");
    const QString sample = QStringLiteral("فایل #25%?.png");

    static QByteArray bytes(const QString &path) { return QFile::encodeName(path) + '\0'; }
    QUrl url(const QString &name = {}) const {
        return QUrl::fromLocalFile(name.isEmpty() ? downloads.path() : downloads.filePath(name));
    }

  private slots:
    void initTestCase() {
        registerTypes();
        QVERIFY(QDir().mkpath(downloads.path()));
        QVERIFY(QDir().mkpath(downloads.filePath("Pictures")));
        QVERIFY(QDir().mkpath(telegram + "/tdata/nested"));
        for (const auto &name : {sample, QStringLiteral("Copy.txt")}) {
            QFile file(downloads.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(file.write("sample"), 6);
        }
        QVERIFY(QFile::link(downloads.filePath("Copy.txt"), downloads.filePath("link.txt")));
        QVERIFY(QFile::link(downloads.filePath("absent"), downloads.filePath("dangling")));
    }

    void telegramStartsInDownloads() {
        for (const QString &folder : {telegram, telegram + "/tdata", telegram + "/tdata/nested"}) {
            Options open;
            QVERIFY(open.parse(Mode::Open, app, "Choose Files", {{"current_folder", bytes(folder)}}));
            QCOMPARE(open.ui.value("currentFolder").toUrl(), url());
        }
        Options preferred;
        QVERIFY(preferred.parse(Mode::Open, app, {},
                                {{"current_folder", bytes(downloads.filePath("Pictures"))}}));
        QCOMPARE(preferred.ui.value("currentFolder").toUrl(), url("Pictures"));
        QVERIFY(!preferred.result({}, 0, {}, false));
        QVERIFY(!preferred.result({url(sample), url("Copy.txt")}, 0, {}, false));
        QVERIFY(!preferred.result({url()}, 0, {}, false));
        QVERIFY(!preferred.result({url("missing")}, 0, {}, false));
    }

    void filtersAndChoices() {
        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<QList<Filter>>())),
                 QByteArray("a(sa(us))"));
        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<QList<Choice>>())),
                 QByteArray("a(ssa(ss)s)"));
        const QList<Filter> filters{{"Files", {{0, "*"}}},
                                    {"Files", {{0, "*.png"}, {1, "image/jpeg"}}}};
        const QList<Choice> choices{{"compress", "_Compress", {}, "true"},
                                    {"target", "S_ize", {{"small", "Small"}, {"large", "Large"}}, "large"}};
        Options open;
        QVERIFY(open.parse(Mode::Open, app, "Choose Files",
                           {{"multiple", true}, {"accept_label", "_Open __now"},
                            {"filters", QVariant::fromValue(filters)},
                            {"current_filter", QVariant::fromValue(filters.last())},
                            {"choices", QVariant::fromValue(choices)}}));
        QCOMPARE(open.ui.value("acceptLabel").toString(), QStringLiteral("Open _now"));
        QCOMPARE(open.ui.value("filterIndex").toInt(), 1);
        const auto selected = open.ui.value("filters").toList().last().toMap();
        QCOMPARE(selected.value("globs").toStringList(), QStringList{"*.png"});
        QCOMPARE(selected.value("mimes").toStringList(), QStringList{"image/jpeg"});
        const auto reply = open.result({url(sample), url("Copy.txt")}, 1, {{"target", "small"}}, true);
        QVERIFY(reply);
        QVERIFY(!reply->value("writable").toBool());
        QVERIFY(reply->value("current_filter").value<Filter>() == filters.last());
        const QList<Pair> answers{{"compress", "true"}, {"target", "small"}};
        QVERIFY(reply->value("choices").value<QList<Pair>>() == answers);
        const auto uris = reply->value("uris").toStringList();
        QCOMPARE(uris.size(), 2);
        QVERIFY(uris.first().contains("%2325%25%3F.png"));
        QCOMPARE(QUrl::fromEncoded(uris.first().toLatin1()), url(sample));
        QCOMPARE(QUrl::fromEncoded(uris.last().toLatin1()), url("Copy.txt"));
        QVERIFY(!open.result({url(sample)}, 2, {}, false));
        QVERIFY(!open.result({url(sample)}, 0, {{"compress", "maybe"}}, false));
        QVERIFY(!open.result({url(sample)}, 0, {{"target", "missing"}}, false));
        Options invalid;
        QVERIFY(!invalid.parse(Mode::Open, app, {},
                               {{"choices", QVariant::fromValue(QList<Choice>{choices[0], choices[0]})}}));
    }

    void foldersAndInvalidUrls() {
        Options folders;
        QVERIFY(folders.parse(Mode::Open, app, {}, {{"directory", true}, {"multiple", true}}));
        QVERIFY(folders.result({url(), url("Pictures")}, 0, {}, false));
        QVERIFY(!folders.result({url("Copy.txt")}, 0, {}, false));
        for (const auto mode : {Mode::Open, Mode::Save}) {
            Options options;
            QVERIFY(options.parse(mode, app, {}, {}));
            for (const auto &bad : {QUrl("https://example.invalid/f"), QUrl("file://server/data"),
                                    QUrl::fromLocalFile("relative.txt"), url("Pictures/../Copy.txt"),
                                    QUrl(url("Copy.txt").toString() + "?query"),
                                    QUrl(url("Copy.txt").toString() + "#fragment")})
                QVERIFY2(!options.result({bad}, 0, {}, false), qPrintable(bad.toString()));
        }
    }

    void save() {
        Options save;
        QVERIFY(save.parse(Mode::Save, app, {}, {{"current_file", bytes(downloads.filePath(sample))}}));
        QCOMPARE(save.ui.value("currentFolder").toUrl(), url());
        QCOMPARE(save.ui.value("currentName").toString(), sample);
        QVERIFY(!save.result({url("link.txt")}, 0, {}, false));
        QVERIFY(!save.result({url("dangling")}, 0, {}, false));
        QVERIFY(!save.result({url("Pictures")}, 0, {}, false));
        const auto reply = save.result({url("new.txt")}, 0, {}, false);
        QVERIFY(reply);
        QCOMPARE(reply->value("uris").toStringList(), QStringList{url("new.txt").toString()});
        QVERIFY(!QFile::exists(downloads.filePath("new.txt")));
        Options suspicious;
        QVERIFY(suspicious.parse(Mode::Save, app, {}, {{"current_name", "../invalid"}}));
        QVERIFY(suspicious.ui.value("currentName").toString().isEmpty());
    }

    void saveMany() {
        Options save;
        const QList<QByteArray> files{bytes("Copy.txt"), bytes("Copy.txt"), bytes("link.txt"),
                                      bytes("dangling"), bytes(sample)};
        QVERIFY(save.parse(Mode::SaveMany, app, {}, {{"files", QVariant::fromValue(files)}}));
        QVERIFY(save.folders);
        QVERIFY(!save.multiple);
        QVERIFY(!save.result({url("Copy.txt")}, 0, {}, false));
        const auto reply = save.result({url()}, 0, {}, false);
        QVERIFY(reply);
        QStringList names;
        for (const auto &uri : reply->value("uris").toStringList()) {
            const QFileInfo file(QUrl::fromEncoded(uri.toLatin1()).toLocalFile());
            QCOMPARE(file.absolutePath(), downloads.path());
            QVERIFY(!file.exists() && !file.isSymLink());
            names.append(file.fileName());
        }
        QCOMPARE(names, QStringList({"Copy (1).txt", "Copy (2).txt", "link (1).txt", "dangling (1)",
                                     QStringLiteral("فایل #25%? (1).png")}));
        QCOMPARE(QFileInfo(downloads.filePath("Copy.txt")).size(), 6);
        for (const auto &bad : QList<QByteArray>{"", ".", "..", "/outside", "../outside", "a/b",
                                                QByteArray("bad\0name", 8)}) {
            Options invalid;
            QVERIFY(!invalid.parse(Mode::SaveMany, app, {},
                                   {{"files", QVariant::fromValue(QList<QByteArray>{bad})}}));
        }
    }
};

int main(int argc, char **argv) {
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    const auto path = QFile::encodeName(home.path());
    qputenv("HOME", path);
    qputenv("XDG_CONFIG_HOME", path + "/config");
    qputenv("XDG_CONFIG_DIRS", path + "/config");
    qputenv("XDG_DATA_HOME", path + "/data");
    qputenv("XDG_CACHE_HOME", path + "/cache");
    qputenv("XDG_RUNTIME_DIR", path);
    QCoreApplication app(argc, argv);
    PortalOptionsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "PortalOptionsTest.moc"
