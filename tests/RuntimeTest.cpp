#include "Runtime.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalServer>
#include <QPointer>
#include <QTemporaryDir>
#include <QThread>

#define CHECK(condition)                                                                                \
    do {                                                                                                \
        if (!(condition)) {                                                                             \
            qCritical("FAIL line %d: %s", __LINE__, #condition);                                        \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

template <typename Test> bool until(Test test, int maxMs = 2200) {
    QElapsedTimer clock;
    clock.start();
    while (!test() && clock.elapsed() < maxMs) {
        QCoreApplication::processEvents();
        QThread::msleep(3);
    }
    return test();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp("/tmp/luma-test-XXXXXX");
    CHECK(tmp.isValid());
    qputenv("XDG_RUNTIME_DIR", tmp.path().toUtf8());
    qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    CHECK(Runtime::snapshot().value("backend") == "Preview");
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "../escape");
    CHECK(!Runtime::snapshot().value("connected").toBool());
    qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
    const auto dir = tmp.path() + "/hypr/test/";
    CHECK(QDir().mkpath(dir));

    QLocalServer commands, events;
    CHECK(commands.listen(dir + ".socket.sock"));
    CHECK(events.listen(dir + ".socket2.sock"));
    QPointer<QLocalSocket> stream;
    QObject::connect(&events, &QLocalServer::newConnection,
                     [&] { stream = events.nextPendingConnection(); });
    bool allowed = true, corrupt = false;
    int requests = 0, workspace = 2;
    QObject::connect(&commands, &QLocalServer::newConnection, [&] {
        auto *client = commands.nextPendingConnection();
        QObject::connect(client, &QLocalSocket::readyRead, client, [&, client] {
            const QByteArray cmd = client->readAll();
            ++requests;
            if (cmd == "j/monitors") {
                client->write(
                    QByteArray(
                        R"([{"focused":false,"activeWorkspace":{"id":4}},{"focused":true,"activeWorkspace":{"id":)") +
                    QByteArray::number(workspace) + "}}]");
            } else if (cmd == "j/workspaces") {
                client->write(
                    corrupt
                        ? "oops"
                        : R"([{"id":4,"windows":3},{"id":-99,"windows":1},{"id":2,"windows":2,"lastwindowtitle":"SECRET"}])");
            } else {
                allowed = false;
            }
            client->disconnectFromServer();
        });
    });

    Runtime runtime;
    CHECK(until([&] { return runtime.data()["connected"].toBool() && stream; }));
    CHECK(runtime.data()["workspace"].toInt() == 2);
    CHECK(runtime.data()["monitors"].toInt() == 2);
    CHECK(runtime.data()["windows"].toInt() == 6);
    CHECK(runtime.data()["workspaces"].toList() == QVariantList({2, 4}));
    CHECK(!QJsonDocument::fromVariant(runtime.data()).toJson().contains("SECRET"));
    until([] { return false; }, 250);
    const int initial = requests;
    workspace = 4;
    stream->write("windowtitle>>SECRET\nwork");
    until([] { return false; }, 180);
    CHECK(requests == initial);
    stream->write("spacev2>>4,4\nworkspace>>4\nfocusedmon>>name,4\n");
    CHECK(until([&] { return runtime.data()["workspace"].toInt() == 4; }));
    CHECK(requests == initial + 2);
    corrupt = true;
    runtime.refresh();
    CHECK(until([&] { return !runtime.data()["connected"].toBool(); }));
    CHECK(runtime.data()["backend"] == "Preview");
    corrupt = false;
    runtime.refresh();
    CHECK(until([&] { return runtime.data()["connected"].toBool(); }));
    CHECK(allowed);
    return 0;
}
