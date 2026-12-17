#include "Runtime.h"

#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "HyprIPC.h"
#include <QSet>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <limits>

namespace {
QVariantMap preview(const QString &reason) {
    return {
        {"backend", "Preview"}, {"connected", false}, {"workspace", 0},  {"workspaces", QVariantList{}},
        {"windows", 0},         {"monitors", 0},      {"status", reason}};
}

// Retain only numeric aggregate data. Never request the client list or log replies.
QVariantMap summarize(const QJsonArray &monitors, const QJsonArray &workspaces) {
    const auto invalid = [] { return preview(QStringLiteral("Incomplete workspace data")); };
    int active = 0;
    for (const auto &screen : monitors) {
        const auto obj = screen.toObject();
        if (obj.value("focused").toBool())
            active = obj.value("activeWorkspace").toObject().value("id").toInt();
    }
    if (monitors.isEmpty() || !active)
        return invalid();

    QSet<int> seen;
    int count = 0;
    for (const auto &entry : workspaces) {
        const auto ws = entry.toObject();
        const int id = ws.value("id").toInt();
        const int windows = ws.value("windows").toInt(-1);
        if (!id || seen.contains(id) || windows < 0 || windows > std::numeric_limits<int>::max() - count)
            return invalid();
        seen.insert(id);
        count += windows;
    }
    if (!seen.contains(active))
        return invalid(); // Workspace switch between the two read calls.
    auto ids = seen.values();
    std::sort(ids.begin(), ids.end());
    QVariantList list;
    for (int id : ids)
        if (id > 0)
            list.append(id);
    return {{"backend", "Hyprland"},
            {"connected", true},
            {"workspace", active > 0 ? active : 0},
            {"workspaces", list},
            {"windows", count},
            {"monitors", monitors.size()},
            {"status", active > 0 ? "Connected" : "Named workspace"}};
}
} // namespace

QVariantMap Runtime::snapshot() {
    const auto dir = HyprIPC::socketDirectory();
    if (dir.isEmpty())
        return preview(QStringLiteral("No Hyprland session"));
    const QDeadlineTimer deadline(1200);
    const auto monitors = HyprIPC::query(dir, "j/monitors", deadline);
    if (monitors.isArray()) {
        const auto workspaces = HyprIPC::query(dir, "j/workspaces", deadline);
        if (workspaces.isArray())
            return summarize(monitors.array(), workspaces.array());
    }
    return preview(QStringLiteral("Hyprland unavailable"));
}

Runtime::Runtime(QObject *parent) : QObject(parent), state(preview("Connecting")) {
    debounce.setSingleShot(true);
    debounce.setInterval(110);
    connect(&debounce, &QTimer::timeout, this, &Runtime::refresh);
    connect(&debounce, &QTimer::timeout, this, &Runtime::windowsChanged);
    reconnect.setSingleShot(true);
    reconnect.setInterval(5000);
    connect(&reconnect, &QTimer::timeout, this, &Runtime::connectEvents);
    connect(&events, &QLocalSocket::readyRead, this, &Runtime::consumeEvents);
    connect(&events, &QLocalSocket::connected, this, [this] {
        reconnect.stop();
        debounce.start(); // Also reconcile updates missed while disconnected.
    });
    connect(&events, &QLocalSocket::disconnected, this, [this] {
        reconnect.start();
        debounce.start();
    });
    connect(&events, &QLocalSocket::errorOccurred, this, [this] {
        if (!reconnect.isActive())
            reconnect.start();
    });
    connect(&job, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        const auto next = job.result();
        busy = false;
        if (next != state) {
            state = next;
            emit changed();
        }
        if (pending) {
            pending = false;
            debounce.start();
        }
    });
    connectEvents();
    refresh();
}

void Runtime::refresh() {
    if (busy) {
        pending = true;
        return;
    }
    busy = true;
    job.setFuture(QtConcurrent::run(&Runtime::snapshot));
}

void Runtime::connectEvents() {
    const auto dir = HyprIPC::socketDirectory();
    if (dir.isEmpty() || events.state() != QLocalSocket::UnconnectedState)
        return;
    eventName.clear();
    skipPayload = false;
    events.connectToServer(dir + "/.socket2.sock", QIODevice::ReadOnly);
}

void Runtime::consumeEvents() {
    static const QSet<QByteArray> relevant{"workspace",        "workspacev2",
                                           "focusedmon",       "focusedmonv2",
                                           "monitoradded",     "monitoraddedv2",
                                           "monitorremoved",   "monitorremovedv2",
                                           "createworkspace",  "createworkspacev2",
                                           "destroyworkspace", "destroyworkspacev2",
                                           "moveworkspace",    "moveworkspacev2",
                                           "openwindow",       "closewindow",
                                           "movewindow",       "movewindowv2",
                                           "configreloaded",   "changefloatingmode",
                                           "fullscreen",       "pin"};
    // Stream records may be split across reads. Ignore all event payloads.
    const auto bytes = events.readAll();
    for (const char c : bytes) {
        if (c == '\n') {
            if (skipPayload && relevant.contains(eventName) && !debounce.isActive())
                debounce.start();
            eventName.clear();
            skipPayload = false;
        } else if (c == '>') {
            skipPayload = true;
        } else if (!skipPayload && eventName.size() < 40) {
            eventName += c;
        }
    }
}
