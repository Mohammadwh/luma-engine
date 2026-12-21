#include "QuickPower.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

class QuickPowerTest : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QByteArray oldPath = qgetenv("PATH");
    const QByteArray preview = qgetenv("LUMA_PRIVATE_PREVIEW");
    QString root;

    void file(const QString &path, const QByteArray &data, bool executable = false) {
        QFile out(root + path);
        QVERIFY(QDir().mkpath(QFileInfo(out).absolutePath()));
        QVERIFY(out.open(QIODevice::WriteOnly));
        QCOMPARE(out.write(data), data.size());
        if (executable)
            QVERIFY(out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    }

    QByteArray log() {
        QFile input(root + "/calls");
        return input.open(QIODevice::ReadOnly) ? input.readAll() : QByteArray();
    }

    void monitor() {
        file("/drm/card0-HDMI-A-2/enabled", "enabled\n");
        file("/drm/card0-HDMI-A-2/status", "connected\n");
        file("/drm/card0-HDMI-A-2/edid", "Monitor A");
    }

  private slots:
    void init() {
        QVERIFY(temp.isValid());
        root = temp.filePath(QTest::currentTestFunction());
        QVERIFY(QDir().mkpath(root));
        QVERIFY(qputenv("PATH", root.toUtf8()));
        QVERIFY(qputenv("LUMA_PRIVATE_PREVIEW", "0"));
        file("/ddcutil", R"(#!/bin/sh
echo "$@" >> "$LUMA_TEST_ROOT/calls"
echo "VCP 10 C 30 200"
)", true);
        QVERIFY(qputenv("LUMA_TEST_ROOT", root.toUtf8()));
    }
    void cleanup() {
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        qputenv("PATH", oldPath);
        qputenv("LUMA_PRIVATE_PREVIEW", preview);
        qunsetenv("LUMA_TEST_ROOT");
    }
    void powerAndBattery() {
        file("/power_supply/BAT0/type", "Battery\n");
        file("/power_supply/BAT0/capacity", "73\n");
        file("/power_supply/BAT0/status", "Charging\n");
        file("/power_supply/mouse/type", "Battery\n");
        file("/power_supply/mouse/scope", "Device\n");
        file("/power_supply/mouse/capacity", "2\n");
        file("/powerprofilesctl", R"(#!/bin/sh
echo "$@" >> "$LUMA_TEST_ROOT/calls"
if [ "$1" = "set" ]; then
    echo "$2" > "$LUMA_TEST_ROOT/mode"
else
    mode=performance
    if [ -f "$LUMA_TEST_ROOT/mode" ]; then read mode < "$LUMA_TEST_ROOT/mode"; fi
    for id in performance balanced power-saver; do
        mark=" "
        if [ "$mode" = "$id" ]; then mark="*"; fi
        echo "$mark $id:"
        echo "    CpuDriver: example"
    done
    echo "  unsupported:"
fi
)", true);
        QuickPower power;
        power.m_root = root;
        power.refresh();
        QTRY_COMPARE(power.battery(), 73);
        QVERIFY(power.charging());
        QCOMPARE(power.profile(), "performance");
        QCOMPARE(power.profiles(), (QStringList{"performance", "balanced", "power-saver"}));
        power.setProfile("unsupported");
        QVERIFY(!power.busy());
        power.setProfile("power-saver");
        QVERIFY(power.busy());
        QTRY_VERIFY(!power.busy() && !power.m_refreshing);
        QCOMPARE(power.profile(), "power-saver");
        QCOMPARE(log(), "list\nset power-saver\nlist\n");
    }
    void backlightTakesPriority() {
        monitor();
        file("/backlight/test/brightness", "40");
        file("/brightnessctl", R"(#!/bin/sh
echo "$@" >> "$LUMA_TEST_ROOT/calls"
echo "test,backlight,20,40%,50"
)", true);
        QuickPower power;
        power.m_root = root;
        power.refresh();
        QTRY_COMPARE(power.brightness(), 40);
        power.setBrightness(-5);
        QTRY_VERIFY(!power.busy());
        QCOMPARE(power.brightness(), 1);
        QCOMPARE(log(), "-c backlight -m info\n-c backlight set 1%\n");
    }
    void externalIsOnDemandAndScaled() {
        monitor();
        QuickPower power;
        power.m_root = root;
        power.setBrightness(90);
        power.refresh();
        QTRY_VERIFY(!power.m_refreshing);
        QVERIFY(log().isEmpty());
        power.refreshDisplay();
        QVERIFY(power.readingDisplay());
        QTRY_COMPARE(power.brightness(), 15);
        power.refreshDisplay();
        QVERIFY(!power.readingDisplay());
        power.setBrightness(75);
        QTRY_VERIFY(!power.busy());
        QCOMPARE(power.brightness(), 75);
        QCOMPARE(log(), "--display 1 getvcp 10 --terse\n--display 1 setvcp 10 150\n");
        file("/drm/card0-HDMI-A-2/edid", "Monitor B");
        QSignalSpy error(&power, &QuickPower::notice);
        power.setBrightness(99);
        QTRY_COMPARE(error.count(), 1);
        QCOMPARE(power.brightness(), -1);
        QCOMPARE(log().count("setvcp"), 1);
    }
    void dragCoalescesAndCanReturnToStart() {
        monitor();
        QuickPower power;
        power.m_root = root;
        power.refreshDisplay();
        QTRY_COMPARE(power.brightness(), 15);
        power.setBrightness(70);
        QVERIFY(power.busy());
        power.setBrightness(90);
        power.setBrightness(40);
        power.setBrightness(15);
        QTRY_VERIFY(!power.busy());
        QCOMPARE(power.brightness(), 15);
        QCOMPARE(log(), "--display 1 getvcp 10 --terse\n--display 1 setvcp 10 140\n--display 1 setvcp 10 30\n");
    }
    void invalidMonitorReading() {
        monitor();
        QVERIFY(QDir().mkpath(root + "/i2c-10"));
        QVERIFY(QFile::link(root + "/i2c-10", root + "/drm/card0-HDMI-A-2/ddc"));
        file("/ddcutil", R"(#!/bin/sh
echo "$@" >> "$LUMA_TEST_ROOT/calls"
echo "VCP 10 C 110 100"
)", true);
        QuickPower power;
        power.m_root = root;
        power.refreshDisplay();
        QTRY_VERIFY(!power.readingDisplay());
        QCOMPARE(power.brightness(), -1);
        power.setBrightness(50);
        QVERIFY(!power.busy());
        QCOMPARE(log(), "--bus 10 getvcp 10 --terse\n");
    }
    void independentDisplays() {
        monitor();
        file("/backlight/test/brightness", "40");
        file("/brightnessctl", R"(#!/bin/sh
echo "$@" >> "$LUMA_TEST_ROOT/calls"
echo "test,backlight,20,40%,50"
)", true);
        for (const auto &port : {QString("DP-1"), QString("eDP-1")}) {
            file("/drm/card0-" + port + "/enabled", "enabled");
            file("/drm/card0-" + port + "/status", "connected");
            file("/drm/card0-" + port + "/edid", port.toUtf8());
        }
        QVERIFY(QDir().mkpath(root + "/i2c-7"));
        QVERIFY(QFile::link(root + "/i2c-7", root + "/drm/card0-HDMI-A-2/ddc"));
        QuickPower power;
        power.m_root = root;
        auto *panel = power.forOutput("eDP-1");
        auto *hdmi = power.forOutput("HDMI-A-2");
        auto *dp = power.forOutput("DP-1");
        QVERIFY(panel && hdmi && dp);
        QCOMPARE(hdmi, power.forOutput("card0-HDMI-A-2"));
        QVERIFY(!power.forOutput("../fake"));
        dp->refreshDisplay();
        QTRY_VERIFY(!dp->readingDisplay());
        QCOMPARE(dp->brightness(), -1);
        QVERIFY(log().isEmpty()); // no DDC route; never fall back to the wrong output
        QVERIFY(QDir().mkpath(root + "/drm/card0-DP-1/i2c-8"));
        panel->refreshDisplay();
        hdmi->refreshDisplay();
        dp->refreshDisplay();
        QTRY_COMPARE(panel->brightness(), 40);
        QTRY_COMPARE(hdmi->brightness(), 15);
        QTRY_COMPARE(dp->brightness(), 15);
        hdmi->setBrightness(48);
        hdmi->setBrightness(80);
        dp->setBrightness(25);
        panel->setBrightness(45);
        QTRY_VERIFY(!hdmi->busy() && !dp->busy() && !panel->busy());
        QCOMPARE(hdmi->brightness(), 80);
        QCOMPARE(dp->brightness(), 25);
        QCOMPARE(panel->brightness(), 45);
        QVERIFY(log().contains("--bus 7 setvcp 10 160"));
        QVERIFY(log().contains("--bus 8 setvcp 10 50"));
        QVERIFY(log().contains("-c backlight set 45%"));
        QVERIFY(!log().contains("--display 1"));
        file("/drm/card0-DP-1/status", "disconnected");
        const auto writes = log().count("setvcp");
        dp->setBrightness(85);
        QTRY_VERIFY(!dp->busy());
        QCOMPARE(log().count("setvcp"), writes);
        QCOMPARE(dp->brightness(), -1);
    }
    void routeByUniqueEdidOnly() {
        monitor();
        file("/drm/card0-DP-2/enabled", "enabled");
        file("/drm/card0-DP-2/status", "connected");
        const auto id = QByteArray(128, 'x');
        file("/drm/card0-DP-2/edid", id);
        file("/drm/card0-HDMI-A-2/edid", id);
        QuickPower power;
        power.m_root = root;
        auto *dp = power.forOutput("DP-2");
        QVERIFY(dp);
        dp->refreshDisplay();
        QTRY_VERIFY(!dp->readingDisplay());
        QCOMPARE(dp->brightness(), -1);
        QVERIFY(log().isEmpty());
        file("/drm/card0-HDMI-A-2/edid", QByteArray(128, 'y'));
        dp->refreshDisplay();
        QTRY_COMPARE(dp->brightness(), 15);
        dp->setBrightness(75);
        QTRY_VERIFY(!dp->busy());
        QVERIFY(log().contains("--edid " + id.toHex() + " setvcp 10 150"));
        file("/drm/card0-HDMI-A-2/edid", id);
        dp->setBrightness(85);
        QTRY_VERIFY(!dp->busy());
        QCOMPARE(dp->brightness(), -1);
        QCOMPARE(log().count("setvcp"), 1);
    }
    void previewIsInert() {
        monitor();
        qputenv("LUMA_PRIVATE_PREVIEW", "1");
        QuickPower power;
        power.m_root = root;
        QSignalSpy spy(&power, &QuickPower::changed);
        power.refresh();
        power.refreshDisplay();
        power.setBrightness(25);
        power.setProfile("power-saver");
        QCOMPARE(spy.count(), 0);
        QVERIFY(!power.m_refreshing && !power.readingDisplay() && !power.busy());
        QVERIFY(log().isEmpty());
    }
};

QTEST_GUILESS_MAIN(QuickPowerTest)
#include "QuickPowerTest.moc"
