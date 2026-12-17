#include "QuickAudio.h"
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class QuickAudioTest final : public QObject {
    Q_OBJECT
  private slots:
    void mixer() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Only our simulated tools are visible. Never read or change host audio.
        const auto oldPath = qgetenv("PATH");
        const auto oldPreview = qgetenv("LUMA_PRIVATE_PREVIEW");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", oldPath);
            if (oldPreview.isNull())
                qunsetenv("LUMA_PRIVATE_PREVIEW");
            else
                qputenv("LUMA_PRIVATE_PREVIEW", oldPreview);
        });
        QVERIFY(qputenv("PATH", QFile::encodeName(dir.path())));
        const QByteArray fixture = R"SH(#!/bin/sh
cd "$PATH" || exit 1
echo "$*" >> calls
case "$*" in
    "-f json list sinks")
        echo '[{"name":"alsa_output.speaker","description":"Speakers"},
               {"name":"bluez_output.1","description":"Headset"},
               {"name":"--invalid","description":"Invalid"},
               {"name":"alsa_output.hdmi","description":"TV"}]' ;;
    "get-default-sink")
        if test -e switched; then echo bluez_output.1; else echo alsa_output.speaker; fi ;;
    "-f json list sink-inputs")
        if test -e gone; then echo '[]'; exit 0; fi
        echo '[{"index":42,"properties":{"application.name":"Music","media.name":"Never show"},
                "volume":{"left":{"value":16384},"right":{"value":32768}},"mute":false},
               {"index":-1,"volume":{"mono":{"value":196608}},"mute":true}]' ;;
    "get-volume @DEFAULT_AUDIO_SOURCE@")
        if test -e fallback; then exit 1; fi
        if test -e silent; then echo "Volume: 0.20 [MUTED]"; else echo "Volume: 0.20"; fi ;;
    "-f json list sources")
        echo '[{"name":"alsa_input.mic","description":"Built-in","volume":{"mono":{"value":32768}}},
               {"name":"alsa_input.line","description":"Line input","volume":{"mono":{"value":8192}}},
               {"name":"alsa_output.speaker.monitor"},
               {"name":"capture.monitoring","properties":{"device.class":"monitor"}}]' ;;
    "set-source-volume alsa_input.mic 100%") : > gain ;;
    "set-default-source alsa_input.line") : > line ;;
    "get-default-source")
        if test -e line && ! test -e monitor; then echo alsa_input.line; exit 0; fi
        if test -e monitor; then echo alsa_output.speaker.monitor; else echo alsa_input.mic; fi ;;
    "get-source-mute @DEFAULT_SOURCE@")
        if test -e pulse_silent; then echo "Mute: yes"; else echo "Mute: no"; fi ;;
    "set-source-mute @DEFAULT_SOURCE@ toggle") : > pulse_silent ;;
    "set-mute @DEFAULT_AUDIO_SOURCE@ toggle") : > silent ;;
    "set-default-sink bluez_output.1") : > switched ;;
    "set-sink-input-volume 42 100%") : > volume ;;
    "set-sink-input-mute 42 toggle") : > gone; exit 1 ;;
    *) exit 2 ;;
esac
)SH";
        for (auto name : {"wpctl", "pactl"}) {
            QFile tool(dir.filePath(name));
            QVERIFY(tool.open(QIODevice::WriteOnly));
            QCOMPARE(tool.write(fixture), fixture.size());
            QVERIFY(tool.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        }
        QVERIFY(qputenv("LUMA_PRIVATE_PREVIEW", "1"));
        QuickAudio preview;
        preview.refresh();
        preview.toggleMic();
        QVERIFY(!QFile::exists(dir.filePath("calls")));
        QVERIFY(qunsetenv("LUMA_PRIVATE_PREVIEW"));
        QuickAudio audio;
        QSignalSpy notice(&audio, &QuickAudio::notice);
        QSignalSpy selected(&audio, &QuickAudio::outputSelected);
        audio.refresh();
        QTRY_COMPARE(audio.outputName(), "Speakers");
        QCOMPARE(audio.outputs().size(), 3);
        QVERIFY(audio.outputs().at(0).toMap().value("active").toBool());
        QCOMPARE(audio.outputs().at(1).toMap().value("icon").toString(), "bluetooth");
        QCOMPARE(audio.outputs().at(2).toMap().value("icon").toString(), "monitor");
        QCOMPARE(audio.streams().size(), 1);
        const auto stream = audio.streams().first().toMap();
        QCOMPARE(stream.value("name").toString(), "Music");
        QCOMPARE(stream.value("id").toString(), "42");
        QCOMPARE(stream.value("volume").toInt(), 50);
        QVERIFY(audio.micAvailable());
        QVERIFY(!audio.micMuted());
        QCOMPARE(audio.inputs().size(), 2);
        QCOMPARE(audio.inputVolume(), 50);
        audio.selectInput("--invalid");
        audio.selectInput("alsa_output.speaker.monitor");
        audio.selectOutput("--invalid");
        audio.setStreamVolume("42; echo", 25);
        audio.toggleStreamMute("43");
        QVERIFY(!audio.busy());
        // An earlier, in-flight snapshot must not undo an output switch.
        audio.refresh();
        audio.selectOutput("bluez_output.1");
        QVERIFY(audio.busy());
        QTRY_COMPARE(audio.outputName(), "Headset");
        QCOMPARE(selected.size(), 1);
        QVERIFY(!audio.busy());
        audio.toggleMic();
        QTRY_VERIFY(audio.micMuted());
        QVERIFY(QFile(dir.filePath("fallback")).open(QIODevice::WriteOnly));
        audio.refresh();
        QTRY_VERIFY(!audio.micMuted());
        QVERIFY(audio.micAvailable());
        audio.toggleMic();
        QTRY_VERIFY(audio.micMuted());
        QVERIFY(QFile::exists(dir.filePath("pulse_silent")));
        audio.setInputVolume(250);
        QTRY_VERIFY(!audio.busy());
        QVERIFY(QFile::exists(dir.filePath("gain")));
        audio.selectInput("alsa_input.line");
        QTRY_COMPARE(audio.inputVolume(), 13);
        QVERIFY(audio.inputs().at(1).toMap().value("active").toBool());
        QVERIFY(QFile(dir.filePath("monitor")).open(QIODevice::WriteOnly));
        audio.refresh();
        QTRY_VERIFY(!audio.micAvailable());
        QCOMPARE(audio.inputVolume(), -1);
        audio.setInputVolume(12);
        QVERIFY(!audio.micMuted());
        audio.toggleMic();
        QVERIFY(!audio.busy());
        audio.setStreamVolume("42", 110);
        QTRY_VERIFY(!audio.busy());
        QVERIFY(QFile::exists(dir.filePath("volume")));
        QVERIFY(notice.isEmpty());
        audio.toggleStreamMute("42");
        QTRY_VERIFY(audio.streams().isEmpty());
        QCOMPARE(notice.size(), 1);
        QVERIFY(!audio.busy());
    }
};
QTEST_GUILESS_MAIN(QuickAudioTest)
#include "QuickAudioTest.moc"
