#include "Windows.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QThread>

#define CHECK(condition)                                                                                \
    do {                                                                                                \
        if (!(condition)) {                                                                             \
            qCritical("FAIL line %d: %s", __LINE__, #condition);                                        \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

template <typename Test> bool until(Test test) {
    QElapsedTimer clock;
    clock.start();
    while (!test() && clock.elapsed() < 4000) {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    return test();
}

struct FakeHyprland {
    QJsonObject window = QJsonDocument::fromJson(R"({
        "address":"0x55ae6a7cf040","pid":20128,"stableId":"18000002",
        "workspace":{"id":1,"type":"normal","name":"1"},"monitor":0,
        "at":[21,21],"size":[574,726],"class":"org.qt-project.qml","title":"Secret",
        "fullscreen":0,"grouped":[],"hidden":false,"floating":false,"mapped":true,"pinned":false
    })")
                             .object();
    int dispatches = 0;
    bool unexpected = false;
    bool portrait = false;
    bool ignoreFloat = false;

    QByteArray reply(const QByteArray &request) {
        if (request == "j/clients")
            return QJsonDocument(QJsonArray{window}).toJson(QJsonDocument::Compact);
        if (request == "j/monitors" && portrait)
            return R"([{"id":0,"x":-1920,"y":20,"width":1620,"height":2880,"scale":1.5,"transform":1,
                        "reserved":[20,32,10,14]}])";
        if (request == "j/monitors")
            return R"([{"id":0,"x":0,"y":0,"width":1920,"height":1080,"scale":1,"transform":0,
                        "reserved":[0,0,0,0],"focused":true,"activeWorkspace":{"id":1}}])";

        ++dispatches;
        // Accept insignificant formatting differences but check the selector and absolute geometry.
        QString cmd = QString::fromUtf8(request).remove(QRegularExpression(R"(\s)")).replace('"', '\'');
        const QString selector = "window='address:0x55ae6a7cf040'";
        if (cmd == "/dispatchhl.dsp.focus({" + selector + "})")
            return "ok";
        const QString prefix = "/dispatchhl.dsp.window.";
        if (cmd == prefix + "float({" + selector + ",action='enable'})") {
            if (!ignoreFloat)
                window["floating"] = true;
        } else if (cmd == prefix + "float({" + selector + ",action='disable'})") {
            window["floating"] = false;
        } else if (window.value("floating").toBool() &&
                   cmd == prefix + "resize({" + selector + ",x=960,y=1080,relative=false})") {
            window["size"] = QJsonArray{960, 1080};
        } else if (window.value("floating").toBool() &&
                   cmd == prefix + "move({" + selector + ",x=0,y=0,relative=false})") {
            window["at"] = QJsonArray{0, 0};
        } else if (portrait &&
                   cmd == prefix + "resize({" + selector + ",x=927,y=1010,relative=false})") {
            window["size"] = QJsonArray{927, 1010};
        } else if (portrait && cmd == prefix + "move({" + selector + ",x=-949,y=64,relative=false})") {
            window["at"] = QJsonArray{-949, 64};
        } else {
            unexpected = true;
            qWarning() << "Unexpected request" << request;
            return "error";
        }
        return "ok";
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp("/tmp/luma-windows-XXXXXX");
    CHECK(tmp.isValid());
    CHECK(qputenv("XDG_RUNTIME_DIR", tmp.path().toUtf8()));
    CHECK(qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test"));
    const auto dir = tmp.path() + "/hypr/test/";
    CHECK(QDir().mkpath(dir));
    FakeHyprland server;
    QLocalServer commands;
    CHECK(commands.listen(dir + ".socket.sock"));
    QObject::connect(&commands, &QLocalServer::newConnection, [&] {
        auto *client = commands.nextPendingConnection();
        QObject::connect(client, &QLocalSocket::readyRead, client, [&, client] {
            client->write(server.reply(client->readAll()));
            client->disconnectFromServer();
        });
        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
    });

    Windows windows;
    windows.refresh();
    const auto idle = [&] { return !windows.busy(); };
    const auto item = [&] { return windows.items().value(0).toMap(); };
    CHECK(until([&] { return idle() && windows.items().size() == 1; }));
    const auto key = item().value("key").toString();
    CHECK(!key.isEmpty());
    CHECK(!item().value("app").toString().isEmpty());
    CHECK(!item().contains("title"));
    CHECK(!QJsonDocument::fromVariant(windows.items()).toJson().contains("Secret"));
    CHECK(!item().value("blocked").toBool() && !item().value("floating").toBool());
    CHECK(!windows.undoAvailable() && windows.error().isEmpty());

    windows.run(key, "invalid", 0);
    CHECK(until(idle) && !windows.error().isEmpty());
    CHECK(server.dispatches == 0 && !windows.undoAvailable());

    windows.run(key, "left", 0);
    CHECK(until(idle) && windows.error().isEmpty());
    CHECK(!server.unexpected && windows.undoAvailable());
    CHECK(server.window.value("floating").toBool());
    CHECK(server.window.value("size").toArray() == QJsonArray({960, 1080}));
    CHECK(server.window.value("at").toArray() == QJsonArray({0, 0}));
    CHECK(item().value("floating").toBool());
    CHECK(item().value("x", -1).toInt() == 0 && item().value("y", -1).toInt() == 0);
    CHECK(item().value("w").toInt() == 960 && item().value("h").toInt() == 1080);

    windows.undo();
    CHECK(until(idle) && windows.error().isEmpty());
    CHECK(!windows.undoAvailable() && !server.window.value("floating").toBool());
    CHECK(!item().value("floating").toBool());
    const int before = server.dispatches;

    // The compositor may reuse an address between displaying the list and clicking a button.
    server.window["pid"] = 20129;
    server.window["stableId"] = "18000003";
    windows.run(key, "left", 0);
    CHECK(until(idle) && !windows.error().isEmpty());
    CHECK(server.dispatches == before && !windows.undoAvailable());

    server.window["fullscreen"] = 2;
    windows.refresh();
    CHECK(until(idle) && item().value("blocked").toBool());
    const auto blockedKey = item().value("key").toString();
    CHECK(!blockedKey.isEmpty());
    windows.run(blockedKey, "left", 0);
    CHECK(until(idle) && !windows.error().isEmpty());
    CHECK(!windows.error().contains("Secret"));
    CHECK(server.dispatches == before && !windows.undoAvailable() && !server.unexpected);
    windows.run(blockedKey, "focus", 0);
    CHECK(until(idle) && windows.error().isEmpty() && server.dispatches == before + 1);

    // Never resize a tiled client if enabling floating was silently ignored.
    server.window["fullscreen"] = 0;
    server.ignoreFloat = true;
    windows.run(blockedKey, "left", 0);
    CHECK(until(idle) && !windows.error().isEmpty() && server.dispatches == before + 2);
    CHECK(!server.unexpected);
    server.ignoreFloat = false;

    // Rotated output, fractional scale, negative origin and an asymmetric reserved area.
    server.portrait = true;
    server.window["floating"] = true;
    windows.run(blockedKey, "right", 12);
    CHECK(until(idle) && windows.error().isEmpty() && windows.undoAvailable());
    CHECK(item().value("x").toInt() == -949 && item().value("w").toInt() == 927);
    windows.undo();
    CHECK(until(idle) && !windows.undoAvailable() && windows.error().isEmpty());
    CHECK(item().value("x").toInt() == 0 && item().value("w").toInt() == 960);

    const int count = server.dispatches;
    server.window["address"] = "0x123' invalid";
    windows.refresh();
    CHECK(until(idle) && windows.items().isEmpty());
    windows.run(blockedKey, "float", 0);
    CHECK(until(idle) && !windows.error().isEmpty() && server.dispatches == count);
    CHECK(!server.unexpected);
    return 0;
}
