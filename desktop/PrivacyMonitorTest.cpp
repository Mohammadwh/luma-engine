#include "PrivacyMonitor.h"
#include <QTest>

class PrivacyMonitorTest final : public QObject {
    Q_OBJECT
  private slots:
    void graph() {
        CaptureUse::Graph graph;
        graph.nodes[1] = {"Audio/Source","","","alsa",9,true};
        graph.nodes[2] = {"Stream/Input/Audio","Recorder","","",15,true};
        graph.nodes[3] = {"Stream/Output/Audio","Music","","",12,true};
        graph.nodes[4] = {"Audio/Sink","","","alsa",14,true};
        graph.nodes[5] = {"Stream/Input/Audio","Monitor","","",15,true,true};
        graph.links[1] = {3,4};
        graph.links[2] = {4,5};
        QVERIFY(graph.users(false).isEmpty());
        graph.links[3] = {1,2};
        graph.links[4] = {1,2};
        QCOMPARE(graph.users(false), QStringList{"Recorder"});
        graph.nodes[2].running = false;
        QVERIFY(graph.users(false).isEmpty());
        graph.nodes[2].running = true;
        graph.links.remove(3);
        graph.links.remove(4);
        QVERIFY(graph.users(false).isEmpty());
        graph.nodes[6] = {"Video/Source","","Screen","",22,true};
        graph.nodes[7] = {"Stream/Input/Video","","","",31,true};
        graph.clients[31] = "Camera app";
        graph.links[5] = {6,7};
        QVERIFY(graph.users(true).isEmpty());
        graph.nodes[6].api = "v4l2";
        graph.nodes[6].role = "Camera";
        QCOMPARE(graph.users(true), QStringList{"Camera app"});
        graph.nodes.remove(6);
        QVERIFY(graph.users(true).isEmpty());
    }
    void passiveMonitor() {
        if (!qEnvironmentVariableIsSet("LUMA_TEST_PIPEWIRE")) QSKIP("Live session not requested");
        PrivacyMonitor monitor;
        monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(monitor.connected(), 2500);
        if (qEnvironmentVariableIsSet("LUMA_TEST_CAPTURE")) {
            QTRY_VERIFY_WITH_TIMEOUT(monitor.microphones().contains("Luma synthetic input"), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(!monitor.microphones().contains("Luma synthetic input"), 6000);
        }
    }
};
QTEST_GUILESS_MAIN(PrivacyMonitorTest)
#include "PrivacyMonitorTest.moc"
