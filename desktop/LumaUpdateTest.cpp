#include "LumaUpdate.h"
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class LumaUpdateTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    QString helper;
    QByteArray calls() const {
        QFile file(temp.filePath("calls"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    void mark(const QString &file) {
        QFile path(temp.filePath(file));
        QVERIFY(path.open(QIODevice::WriteOnly));
    }

  private slots:
    void initTestCase() {
        QVERIFY(temp.isValid());
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(temp.path()));
        helper = temp.filePath("update fixture");
        QFile script(helper);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write(
            "#!/usr/bin/bash\n"
            "set -eu\n"
            "cd \"${0%/*}\"\n"
            "echo \"$*\" >> calls\n"
            "case \"$1\" in\n"
            "status)\n"
            "    if [[ -f invalid ]]; then echo '{}'; exit 0; fi\n"
            "    if [[ -f paused ]]; then pause=true; else pause=false; fi\n"
            "    echo '{\"autoInstall\":true,\"autoLuma\":false,\"autoPackages\":true,\"day\":7,\"hour\":21,\"minute\":15,\"paused\":'\"$pause\"',\"pausedUntil\":\"tomorrow\",\"nextRun\":\"Sunday\",\"lastRun\":\"success\",\"message\":\"loaded\"}'\n"
            "    ;;\n"
            "check)\n"
            "    if [[ -f offline ]]; then echo '{\"message\":\"No network\"}'; exit 1; fi\n"
            "    echo '{\"tag\":\"v1.2.3\",\"available\":true,\"message\":\"New version\"}'\n"
            "    ;;\n"
            "packages)\n"
            "    if [[ -f locked ]]; then echo '{\"message\":\"Locked\"}'; exit 1; fi\n"
            "    echo '{\"count\":302,\"packages\":[\"foo 1 → 2\",\"bar 3 → 4\"],\"message\":\"302 packages\"}'\n"
            "    ;;\n"
            "health) echo '{\"message\":\"Healthy\"}' ;;\n"
            "*) exit 10 ;;\n"
            "esac\n");
        script.close();
        QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner | QFileDevice::WriteOwner));
    }
    void init() {
        for (auto name : {"invalid", "offline", "locked", "paused", "calls"}) QFile::remove(temp.filePath(name));
        QSettings("Luma", "Update").clear();
    }
    void manualChecksAreIndependent() {
        LumaUpdate u(nullptr);
        u.helper = helper;
        u.run("check");
        u.run("health");
        QCOMPARE(u.operation(), QString("check"));
        QTRY_VERIFY(!u.busy());
        QCOMPARE(calls(), QByteArray("check\npackages\n"));
        QCOMPARE(u.latest(), QString("v1.2.3"));
        QVERIFY(u.available());
        QVERIFY(u.packagesChecked());
        QCOMPARE(u.packageCount(), 302);
        QCOMPARE(u.packages(), QStringList({"foo 1 → 2", "bar 3 → 4"}));
        mark("locked");
        u.run("check-packages");
        QTRY_VERIFY(!u.busy());
        QVERIFY(u.available());
        QVERIFY(!u.packagesChecked());
        QVERIFY(u.packages().isEmpty());
        QCOMPARE(u.packageMessage(), QString("Locked"));
        mark("offline");
        QFile::remove(temp.filePath("locked"));
        u.run("check");
        QTRY_VERIFY(!u.busy());
        QVERIFY(!u.available());
        QVERIFY(u.latest().isEmpty());
        QCOMPARE(u.lumaMessage(), QString("No network"));
        QVERIFY(u.packagesChecked());
        u.run("health");
        QTRY_VERIFY(!u.busy());
        QCOMPARE(u.status(), QString("Healthy"));
    }
    void desktopOnlyUpdate() {
        LumaUpdate u(nullptr);
        u.helper = helper;
        u.run("check-luma");
        u.run("update-all");
        QTRY_VERIFY(!u.busy());
        QCOMPARE(calls(),QByteArray("check\n"));
        QVERIFY(!u.packagesChecked() && u.available());
        QCOMPARE(u.latest(),QString("v1.2.3"));
        u.run("update-all");
        QVERIFY(!u.busy() && u.notice().isEmpty());
        u.action = "install";
        u.complete("install", 126, {});
        QVERIFY(!u.sessionSwitched() && !u.available() && u.latest().isEmpty());
        QVERIFY(u.lumaMessage().contains("cancelled"));
        u.run("install");
        QVERIFY(!u.busy());
        u.run("check-luma");
        QTRY_VERIFY(!u.busy());
        u.action = "install";
        u.complete("install", 1, {{"message","The release changed."}});
        QCOMPARE(u.lumaMessage(),QString("The release changed."));
        QVERIFY(!u.available() && u.latest().isEmpty());
        u.action = "check-luma";
        u.complete("check", 0, {{"tag","main"},{"available",true},{"message","invalid tag"}});
        QVERIFY(!u.available() && u.latest().isEmpty());
        u.run("check-luma");
        QTRY_VERIFY(!u.busy());
        u.action = "install";
        u.complete("install", 0, {{"message","v1.2.3 installed."}});
        QVERIFY(u.sessionSwitched() && !u.available());
        QVERIFY(!u.canRollback());
        u.run("check-luma");
        u.run("check");
        u.run("install");
        QVERIFY(!u.busy());
        QCOMPARE(u.lumaMessage(),QString("v1.2.3 installed."));
        QCOMPARE(calls(),QByteArray("check\ncheck\ncheck\n"));
    }
    void automaticChecksRespectPause() {
        LumaUpdate shell(nullptr), settings(nullptr);
        shell.helper = helper;
        QSignalSpy ready(&shell, &LumaUpdate::updateReady);
        shell.dailyCheck();
        QVERIFY(!shell.busy());
        settings.setAutomatic(true);
        mark("paused");
        shell.dailyCheck();
        QTRY_VERIFY(!shell.busy());
        QVERIFY(shell.paused());
        QVERIFY(shell.scheduleReady());
        QVERIFY(shell.autoInstall() && shell.autoPackages() && !shell.autoLuma());
        QCOMPARE(shell.day(), 7);
        QCOMPARE(shell.hour(), 21);
        QCOMPARE(shell.minute(), 15);
        QCOMPARE(shell.pausedUntil(), QString("tomorrow"));
        QCOMPARE(shell.nextRun(), QString("Sunday"));
        QCOMPARE(shell.lastRun(), QString("success"));
        QCOMPARE(calls(), QByteArray("status\n"));
        QVERIFY(ready.isEmpty());
        QFile::remove(temp.filePath("paused"));
        shell.dailyCheck();
        QTRY_VERIFY(!shell.busy());
        QCOMPARE(calls(), QByteArray("status\nstatus\ncheck\npackages\n"));
        QCOMPARE(ready.size(), 1);
        const auto summary = ready.first().first().toString();
        QVERIFY(summary.contains("1.2.3") && summary.contains("302"));
        mark("invalid");
        shell.dailyCheck();
        QTRY_VERIFY(!shell.busy());
        QVERIFY(!shell.scheduleReady());
        QVERIFY(calls().endsWith("packages\nstatus\n"));
        QCOMPARE(ready.size(), 1);
    }
    void guardedActions() {
        LumaUpdate u(nullptr);
        u.helper = helper;
        u.run("install");
        u.run("upgrade-all");
        u.run("schedule");
        u.pause(6);
        QVERIFY(!u.busy());
        QVERIFY(calls().isEmpty());
        u.run("status");
        QTRY_VERIFY(!u.busy());
        QVERIFY(u.scheduleReady());
        u.saveSchedule(true, true, true, 0, 24, 0);
        QVERIFY(u.notice().contains("valid local time"));
        u.saveSchedule(true, true, true, 0, 2, 30);
        QVERIFY(u.notice().contains("installed Luma"));
        u.pause(1);
        u.run("upgrade");
        QVERIFY(!u.busy());
        QCOMPARE(calls(), QByteArray("status\n"));
        u.helper = temp.filePath("missing");
        u.run("check");
        QTRY_VERIFY(!u.busy());
        QVERIFY(!u.lumaMessage().isEmpty() && !u.packageMessage().isEmpty());
    }
};
QTEST_GUILESS_MAIN(LumaUpdateTest)
#include "LumaUpdateTest.moc"
