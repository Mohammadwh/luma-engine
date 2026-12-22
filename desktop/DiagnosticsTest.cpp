#include "Diagnostics.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

class DiagnosticsTest : public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    QString statePath, history;
    void write(const QByteArray &bytes) {
        QFile file(history);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
    }

  private slots:
    void initTestCase() {
        QVERIFY(sandbox.isValid());
        statePath = sandbox.filePath("private-name");
        QVERIFY(QDir().mkpath(statePath + "/luma"));
        history = statePath + "/luma/crashes.log";
        qputenv("XDG_STATE_HOME", QFile::encodeName(statePath));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(statePath));
        qputenv("LUMA_CONTROL", "private-service-token");
        QCoreApplication::setApplicationVersion("0.14.1");
    }
    void init() { QFile::remove(history); }
    void emptyAndClear() {
        Diagnostics d;
        d.refresh();
        QVERIFY(!d.checks().empty());
        QVERIFY(d.issues() > 0);
        QVERIFY(d.incidents().empty());
        QVERIFY(d.warning().isEmpty());
        QVERIFY(!QFileInfo::exists(history));
        write("1797813245 shell signal 11 1\n1797813246 compositor panic 0 0\n");
        d.refresh();
        QCOMPARE(d.incidents().size(), 2);
        QCOMPARE(d.incidents().first().toMap()["service"].toString(), "compositor");
        QCOMPARE(d.incidents().last().toMap()["code"].toInt(), 11);
        d.clearHistory();
        QVERIFY(!QFileInfo::exists(history));
        QVERIFY(d.incidents().empty());
        d.refresh();
        QVERIFY(d.warning().isEmpty());
    }
    void filteredExport() {
        write("1797813245 auth spawn 2 4294967295\n1797813246 cast exit 3 2\n1797813247 xwayland signal "
              "6 0\n"
              "1797813248 /home/private-name spawn 1 1\n1797813249 cast exit 3 2 PRIVATE\n"
              "1797813250 auth PRIVATE 1 1\n1797813251 auth exit 256 1\n1797813252 auth panic 0 "
              "4294967296\n");
        Diagnostics d;
        d.refresh();
        QCOMPARE(d.incidents().size(), 3);
        QVERIFY(!d.warning().isEmpty());
        write("1797813253 compositor panic 0 0\n");
        const auto reportNames = [this] { return QDir(statePath).entryList({"*.json"}, QDir::Files); };
        d.exportReport(QUrl("https://example.invalid/"));
        d.exportReport(QUrl("file://remote.invalid/tmp"));
        QVERIFY(reportNames().empty());
        d.exportReport(QUrl::fromLocalFile(statePath));
        QCOMPARE(reportNames().size(), 1);
        QFile report(QDir(statePath).filePath(reportNames().first()));
        QVERIFY(report.open(QIODevice::ReadOnly));
        struct stat st{};
        QCOMPARE(::fstat(report.handle(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0600);
        const auto data = report.readAll();
        QVERIFY(!data.contains("private-"));
        QVERIFY(!data.contains("PRIVATE"));
        QVERIFY(!data.contains("/home/"));
        QVERIFY(!data.contains("1797813253"));
        const auto obj = QJsonDocument::fromJson(data).object();
        QCOMPARE(obj["format"].toString(), "luma-diagnostics-1");
        QCOMPARE(obj["luma"].toString(), "0.14.1");
        QCOMPARE(obj["checks"].toArray().size(), d.checks().size());
        QCOMPARE(obj["incidents"].toArray().size(), 3);
        QCOMPARE(obj["incidents"].toArray().last().toObject()["restarts"].toInteger(), 4294967295LL);
        d.clearHistory();
        QVERIFY(report.exists());
    }
    void boundedHistory() {
        Diagnostics d;
        QByteArray rows;
        for (int i = 0; i < 100; ++i)
            rows += "1797813245 shell signal 11 " + QByteArray::number(i) + '\n';
        write(rows);
        d.refresh();
        QCOMPARE(d.incidents().size(), 64);
        QCOMPARE(d.incidents().first().toMap()["restarts"].toInt(), 99);
        QCOMPARE(d.incidents().last().toMap()["restarts"].toInt(), 36);
        write(QByteArray(8193, 'x'));
        d.refresh();
        QVERIFY(!d.warning().isEmpty());
        QVERIFY(d.incidents().empty());
    }
    void clearDuringAppend() {
        write("1797813245 shell signal 11 1\n");
        Diagnostics d;
        const int guard =
            ::open(QFile::encodeName(statePath + "/luma").constData(), O_RDONLY | O_DIRECTORY);
        QVERIFY(guard >= 0);
        QCOMPARE(::flock(guard, LOCK_EX | LOCK_NB), 0);
        d.clearHistory();
        ::close(guard);
        QCOMPARE(d.incidents().size(), 1);
        d.clearHistory();
        QVERIFY(d.incidents().empty());
    }
    void skipSpecialFiles() {
        Diagnostics d;
        const auto target = sandbox.filePath("preserved");
        QFile file(target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("1797813245 auth exit 1 1\n");
        file.close();
        QVERIFY(QFile::link(target, history));
        d.refresh();
        QVERIFY(!d.warning().isEmpty());
        QVERIFY(d.incidents().empty());
        d.clearHistory();
        QVERIFY(QFileInfo(history).isSymLink());
        QVERIFY(QFileInfo(target).isFile());
        QVERIFY(QFile::remove(history));
        QCOMPARE(::mkfifo(QFile::encodeName(history).constData(), 0600), 0);
        d.refresh();
        QVERIFY(!d.warning().isEmpty());
        d.clearHistory();
        QVERIFY(QFileInfo::exists(history));
    }
};
QTEST_GUILESS_MAIN(DiagnosticsTest)
#include "DiagnosticsTest.moc"
