#include "WallpaperAudio.h"
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <numbers>

class WallpaperAudioTest final : public QObject {
    Q_OBJECT
    QTemporaryDir sandbox;
    const QByteArray path = qgetenv("PATH");
    const QByteArray privacy = qgetenv("LUMA_PRIVATE_PREVIEW");

    bool save(const QString &name, const QByteArray &data) {
        QFile file(sandbox.filePath(name));
        return file.open(QFile::WriteOnly) && file.write(data) == data.size() &&
               file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    QByteArray read(const QString &name) {
        QFile file(sandbox.filePath(name));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray{};
    }
    static bool silent(const QVariantList &levels) {
        return levels.size() == 128 &&
               std::all_of(levels.begin(), levels.end(), [](const auto &v) { return v.toDouble() == 0; });
    }

private slots:
    void initTestCase() {
        QVERIFY(sandbox.isValid());
        // A private PATH prevents tests from observing real speakers or inputs.
        QVERIFY(qputenv("PATH", QFile::encodeName(sandbox.path())));
        QVERIFY(qunsetenv("LUMA_PRIVATE_PREVIEW"));
        QVERIFY(save("pactl", "#!/bin/sh\n"
                "test \"$1\" = subscribe || exit 1\n"
                "cd \"$PATH\" || exit 1\n"
                "while ! test -e switch; do /bin/sleep .05; done\n"
                "echo \"Event 'change' on server #4294967295\"\n"
                "exec /bin/sleep 15\n"));
        QByteArray data(2048 * 4, '\0');
        for (int i = 0; i < 2048; ++i) {
            // Exact FFT bins 4 and 400: 93.75 Hz left, 9375 Hz right.
            const auto phase = 2 * std::numbers::pi * i / 2048;
            qToLittleEndian<qint16>(qRound(24000 * std::sin(4 * phase)), data.data() + 4 * i);
            qToLittleEndian<qint16>(qRound(12000 * std::sin(400 * phase)), data.data() + 4 * i + 2);
        }
        QVERIFY(save("header", data.left(3)));
        QVERIFY(save("rest", data.mid(3)));
    }
    void cleanupTestCase() {
        qputenv("PATH", path);
        if (privacy.isNull()) qunsetenv("LUMA_PRIVATE_PREVIEW");
        else qputenv("LUMA_PRIVATE_PREVIEW", privacy);
    }
    void privatePreview() {
        QVERIFY(qputenv("LUMA_PRIVATE_PREVIEW", "1"));
        const auto restore = qScopeGuard([] { qunsetenv("LUMA_PRIVATE_PREVIEW"); });
        WallpaperAudio source;
        source.setActive(true);
        QVERIFY(!source.available());
        QVERIFY(source.error().contains("private"));
        QVERIFY(silent(source.spectrum()));
    }
    void noRecorder() {
        WallpaperAudio source;
        source.setActive(true);
        source.setActive(false);
        source.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!source.error().isEmpty(), 3000);
        QVERIFY(!source.available());
        QVERIFY(silent(source.spectrum()));
        source.setActive(false);
        QVERIFY(source.error().isEmpty());
    }
    void stereoAndSharing() {
        QVERIFY(save("parec", "#!/bin/sh\n"
                "cd \"$PATH\" || exit 1\n"
                "echo \"$*\" >> calls\n"
                "/bin/cat header\n"
                "/bin/sleep .07\n"
                "/bin/cat rest\n"
                "exec /bin/sleep 15\n"));
        WallpaperAudio first;
        QVERIFY(!first.active());
        QVERIFY(!first.available());
        QVERIFY(silent(first.spectrum()));
        QSignalSpy changed(&first, &WallpaperAudio::spectrumChanged);
        first.setActive(true);
        {
            WallpaperAudio second;
            second.setActive(true);
            first.setActive(true);
            QTRY_VERIFY_WITH_TIMEOUT(second.available(), 3000);
            QCOMPARE(first.spectrum(), second.spectrum());
            QVERIFY(first.error().isEmpty());
            const auto calls = read("calls");
            QCOMPARE(calls.count('\n'), 1);
            QVERIFY(calls.contains("--device=@DEFAULT_MONITOR@"));
            QVERIFY(calls.contains("--channels=2"));
            QVERIFY(!calls.contains("DEFAULT_SOURCE"));
            const auto levels = first.spectrum();
            QCOMPARE(levels.size(), 128);
            QVERIFY(levels.at(0).toDouble() > .25);
            QVERIFY(levels.at(64 + 25).toDouble() > .125);
            QVERIFY(levels.at(25).toDouble() == 0.);
            QVERIFY(levels.at(64).toDouble() == 0.);
            for (const auto &v : levels) QVERIFY(v.toDouble() >= 0. && v.toDouble() <= 1.);
            first.setActive(false);
            QVERIFY(!first.available());
            QVERIFY(silent(first.spectrum()));
            QVERIFY(second.available());
            const auto last = changed.size();
            QTRY_VERIFY_WITH_TIMEOUT(silent(second.spectrum()), 3000);
            QCOMPARE(changed.size(), last);
            QVERIFY(save("switch", {}));
            QTRY_COMPARE_WITH_TIMEOUT(read("calls").count('\n'), 2, 3000);
            QTRY_VERIFY_WITH_TIMEOUT(!silent(second.spectrum()), 3000);
        }
        QVERIFY(QFile::remove(sandbox.filePath("switch")));
    }
    void failedAndRecovered() {
        QVERIFY(save("parec", "#!/bin/sh\nexit 1\n"));
        WallpaperAudio source;
        source.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(!source.error().isEmpty(), 3000);
        QVERIFY(!source.available());
        QVERIFY(silent(source.spectrum()));
        QVERIFY(save("parec", "#!/bin/sh\n"
                "cd \"$PATH\" || exit 1\n"
                "/bin/cat header rest\n"
                "exec /bin/sleep 15\n"));
        QTRY_VERIFY_WITH_TIMEOUT(source.available(), 5000);
        QVERIFY(source.error().isEmpty());
        source.setActive(false);
        source.setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(source.available(), 3000);
        source.setActive(false);
        QVERIFY(silent(source.spectrum()));
    }
};
QTEST_GUILESS_MAIN(WallpaperAudioTest)
#include "WallpaperAudioTest.moc"
