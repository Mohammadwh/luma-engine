#include "Desk.h"
#include "GameMode.h"
#include "CursorThemes.h"
#include <QFileSystemWatcher>
#include <QSaveFile>
#include <QFile>
#include <QFileInfo>
#include <QVariantMap>
#include <QRegularExpression>
#include "Tray.h"
#include <QSocketNotifier>
#include <QDir>
#include <QtEndian>
#include <QSettings>
#include <QStandardPaths>
#include <QGuiApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDebug>
#include <QProcess>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QCryptographicHash>
#include <cstdio>
#include <time.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#include <algorithm>
#include <utility>

namespace {
QString taskbarSettings() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma/taskbar.ini";
}
QString layoutFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma/layouts";
}
bool validLayouts(const QStringList &codes, const QVariantMap &catalog) {
    if (codes.isEmpty() || codes.size() > 4) return false;
    auto distinct = codes;
    if (distinct.removeDuplicates()) return false;
    return std::all_of(codes.cbegin(), codes.cend(), [&](const QString &code){ return catalog.contains(code); });
}
QStringList readLayouts(const QVariantMap &catalog) {
    QFile file(layoutFile());
    if (file.open(QIODevice::ReadOnly) && file.size() <= 128) {
        const auto codes = QString::fromLatin1(file.read(129)).trimmed().split(',');
        if (validLayouts(codes, catalog)) return codes;
    }
    return {"us", "ir"};
}
} // namespace

QVariantMap Desk::layoutCatalog() const {
    static const QVariantMap catalog = [] {
        QVariantMap result{{"us","English (US)"},{"ir","Persian"}};
        QFile rules("/usr/share/X11/xkb/rules/evdev.lst");
        if (!rules.exists()) rules.setFileName("/usr/share/xkeyboard-config-2/rules/evdev.lst");
        if (!rules.open(QIODevice::ReadOnly)) return result;
        const QRegularExpression entry(R"(^([a-zA-Z0-9_-]{1,20})\s+(.+)$)");
        bool active = false;
        while (!rules.atEnd()) {
            const auto line = QString::fromUtf8(rules.readLine()).trimmed();
            if (line.startsWith('!')) active = line.simplified() == "! layout";
            else if (active) {
                const auto m = entry.match(line);
                if (m.hasMatch()) result.insert(m.captured(1), m.captured(2));
            }
        }
        return result;
    }();
    return catalog;
}

bool Desk::saveLayouts(const QStringList &codes) {
    if (!validLayouts(codes, layoutCatalog()) || !QDir().mkpath(QFileInfo(layoutFile()).absolutePath())) return false;
    QSaveFile out(layoutFile());
    const auto bytes = codes.join(',').toLatin1() + '\n';
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) return false;
    layouts = codes;
    emit layoutChanged();
    return true;
}

Desk::Desk(bool shell) {
    auto server = qgetenv("LUMA_CONTROL");
    sockaddr_un remote{};
    remote.sun_family = AF_UNIX;
    if (!server.isEmpty() && server.size() < qsizetype(sizeof(remote.sun_path))) {
        channel = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        std::memcpy(remote.sun_path, server.constData(), size_t(server.size()));
        if (channel >= 0 && shell) {
            sockaddr_un local{};
            local.sun_family = AF_UNIX;
            auto name = server + "." + QByteArray::number(QCoreApplication::applicationPid());
            if (name.size() < qsizetype(sizeof(local.sun_path))) {
                std::memcpy(local.sun_path, name.constData(), size_t(name.size()));
                if (::bind(channel, reinterpret_cast<sockaddr *>(&local), sizeof(local)) == 0)
                    address = name;
            }
        }
        if (channel >= 0 &&
            ::connect(channel, reinterpret_cast<sockaddr *>(&remote), sizeof(remote)) != 0) {
            ::close(channel);
            channel = -1;
        }
    }
    if (!shell) {
        if (QCoreApplication::arguments().contains("--settings"))
            layouts = readLayouts(layoutCatalog());
        return;
    }
    reloadTimeout.setSingleShot(true);
    connect(&reloadTimeout, &QTimer::timeout, this, [this] {
        setPowerState(false, "The compositor did not respond. Please try again.");
    });
    // Query capabilities without blocking the desktop or requesting privileges.
    for (const auto &method : {QStringLiteral("CanSuspend"), QStringLiteral("CanHibernate")}) {
        const auto call = QDBusMessage::createMethodCall("org.freedesktop.login1",
            "/org/freedesktop/login1", "org.freedesktop.login1.Manager", method);
        auto *watch = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 3000), this);
        connect(watch, &QDBusPendingCallWatcher::finished, this, [this, method](auto *done) {
            const QDBusPendingReply<QString> reply = *done;
            const bool allowed = !reply.isError() && reply.value() == "yes";
            if (method == "CanSuspend") suspendAvailable = allowed;
            else hibernateAvailable = allowed;
            done->deleteLater();
            emit powerCapabilitiesChanged();
        });
    }
    previewLeave.setInterval(310);
    previewLeave.setSingleShot(true);
    connect(&previewLeave, &QTimer::timeout, this, [this] {
        if (panel == "preview" && !overPin && !overPreview)
            toggle("preview");
    });
    liveApps = new LiveAppCatalog(this);
    catalog = &liveApps->current;
    connect(liveApps, &LiveAppCatalog::changed, this, [this] {
        // Re-resolve running windows and pins even if the compositor has
        // nothing new to report. Keep saved IDs for future reinstalls.
        readTasks(taskPacket);
        emit appsChanged();
    });
    profiles = new WorkspaceProfiles(
        QFileInfo(layoutFile()).dir().filePath("workspace-profiles.json"),
        [this](const QByteArray &packet) { return sendMessage(packet); },
        [this](const QString &app) {
            // Only launch a known local application via the normal shell
            // catalog. A saved window ID cannot supply arbitrary arguments.
            const auto key = catalog->taskForWindow(app);
            return !key.isEmpty() && catalog->available(key) && catalog->launch(key);
        }, this);
    const QSettings prefs(taskbarSettings(), QSettings::IniFormat);
    pinned = prefs.value("pins", QStringList{"files", "browser", "terminal", "code", "photos", "settings"})
                 .toStringList();
    pinned.removeDuplicates();
    separate = prefs.value("splitApps").toStringList();
    separate.removeDuplicates();
    readTasks(QByteArrayLiteral("T"));
    if (channel >= 0 && !address.isEmpty()) {
        const auto folder = QFileInfo(layoutFile()).absolutePath();
        QDir().mkpath(folder);
        auto *watch = new QFileSystemWatcher(this);
        watch->addPath(folder);
        auto reload = [this] {
            const auto codes = readLayouts(layoutCatalog()).join(',').toLatin1();
            if (codes == requestedLayouts) return;
            requestedLayouts = codes;
            pendingLayouts = "Y" + codes;
            sendInputPreferences();
        };
        connect(watch, &QFileSystemWatcher::directoryChanged, this, reload);
        reload();
        auto *notifier = new QSocketNotifier(channel, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this] {
            char msg[98304]; // A 240 x 135 RGB screenshot preview fits in one datagram.
            ssize_t count;
            while ((count = ::recv(channel, msg, sizeof(msg), 0)) > 0) {
                if (QByteArrayView(msg, count) == "shell-update") {
                    emit shellUpdateRequested();
                    continue;
                }
                const QByteArrayView reply(msg, count);
                if (reloadTimeout.isActive() && (reply == "reload-windows" || reply == "reload-busy" ||
                                                 reply == "reload-unavailable")) {
                    reloadTimeout.stop();
                    if (reply == "reload-windows")
                        setPowerState(false, "Close all apps on every desktop, including minimized windows, then try again.");
                    else if (reply == "reload-busy")
                        setPowerState(false, "The compositor is busy. Finish active operations and try again.");
                    else
                        setPowerState(false, "Cannot restart the compositor. Check the installation and session.");
                    continue;
                }
                if (msg[0] == 'Y' && count > 1) {
                    const auto codes = QString::fromLatin1(msg + 1, count - 1).split(',');
                    if (validLayouts(codes, layoutCatalog())) {
                        layouts = codes;
                        emit layoutChanged();
                    }
                    continue;
                }
                if (count == 5 && static_cast<quint8>(msg[0]) == 0xb1) {
                    const auto token = qFromBigEndian<quint32>(msg + 1);
                    if (token && !powerPending && panel.isEmpty())
                        emit fixLayoutRequested(token);
                    else if (!powerPending)
                        emit launchNotice("Select text first, or copy it and use Win+V to fix its layout.");
                    continue;
                }
                if (count == 1 && msg[0] == 'y') {
                    emit launchNotice("Could not load keyboard layouts. Check xkeyboard-config.");
                    continue;
                }
                if (count == 5 && msg[0] == 'n') {
                    if (qFromBigEndian<quint32>(msg + 1) == noticeTicket && !pendingTargets.isEmpty())
                        activateTrayItem();
                    continue;
                }
                if (count == 14 && msg[0] == 'M' && !powerPending) {
                    maximized = msg[1] != 0;
                    menuWindow = qFromBigEndian<quint32>(msg + 2);
                    contextMenu("window", QPoint(qFromBigEndian<qint32>(msg + 6),
                                                 qFromBigEndian<qint32>(msg + 10)));
                    continue;
                }
                if (count >= 2 && msg[0] == 'f' && msg[1] == '\n') {
                    const auto names = QString::fromUtf8(msg + 2, count - 2).split('\n', Qt::SkipEmptyParts);
                    if (fullscreen != names) {
                        fullscreen = names;
                        emit fullscreenOutputsChanged();
                    }
                    continue;
                }
                if (msg[0] == 'H') {
                    const auto names = QString::fromUtf8(msg + 1, count - 1).split('\n', Qt::SkipEmptyParts);
                    if (covered != names) {
                        covered = names;
                        emit barCoverageChanged();
                    }
                    continue;
                }
                if (msg[0] == '~') {
                    profiles->receive(QByteArray(msg, count));
                    continue;
                }
                if (msg[0] == 'T') {
                    readTasks(QByteArray(msg, count));
                    continue;
                }
                if (count == 6 && msg[0] == 'R') {
                    const auto state = static_cast<quint8>(msg[1]);
                    const auto seconds = qFromBigEndian<quint32>(msg + 2);
                    if (state <= 3 && (state != recordState || seconds != recordSeconds)) {
                        recordState = state;
                        recordSeconds = seconds;
                        emit recordingChanged();
                    }
                    continue;
                }
                if (msg[0] && ((count == 1 && std::strchr("FDEXZ", msg[0])) ||
                               (count >= 9 && std::strchr("SCUP", msg[0])))) {
                    // The picker has finished with the frozen frame. Let the
                    // resulting toast appear even if we captured a shell menu.
                    if ((msg[0] == 'C' || msg[0] == 'S' || msg[0] == 'U') &&
                        !panel.isEmpty() && panel != "power" && !powerPending)
                        toggle(panel);
                    emit captureResult(QByteArray(msg, count));
                    continue;
                }
                if (count == 1) {
                    const auto code = static_cast<quint8>(msg[0]);
                    if ((code == '[' || code == ']') && qgetenv("LUMA_PRIVATE_PREVIEW") == "1"
                        && qgetenv("LUMA_NATIVE_SESSION") == "0") {
                        if (code == '[') {
                            toggle("workspaces");
                            profiles->save("Nested test");
                        } else {
                            if (panel == "workspaces") toggle("workspaces");
                            profiles->restore("Nested test");
                        }
                        continue;
                    }
                    if (code >= 0x80 && code <= 0x99) {
                        const int index = code & 15;
                        if (index >= groups.size()) continue;
                        const auto group = groups.at(index).toMap();
                        const auto windows = group.value("windows").toList();
                        const auto id = group.value("launch").toString();
                        if (code >= 0x90) {
                            if (!id.isEmpty()) newWindow(id);
                        } else if (!windows.isEmpty()) {
                            int next = 0;
                            for (int n=0; n<windows.size(); ++n)
                                if (windows[n].toMap().value("active").toBool()) next = (n+1)%windows.size();
                            taskAction(windows[next].toMap().value("key").toUInt(), false);
                        } else if (!id.isEmpty()) launch(id);
                    } else if (msg[0] == 'R' || msg[0] == 'L') {
                        const bool run = msg[0] == 'R';
                        if (panel == "launcher" && run != commandMode) toggle("launcher");
                        commandMode = run;
                        toggle("launcher");
                    } else if (msg[0] == '!') {
                        if (!pendingSleep.isEmpty()) {
                            const auto action = std::exchange(pendingSleep, QString());
                            runSystemPower(action);
                        }
                        if (panel == "voice" || panel == "emoji" || panel == "accessibility") toggle(panel);
                    } else if (msg[0] == 'u') toggle("accessibility");
                    else if (msg[0] == 'h') toggle("voice");
                    else if (msg[0] == 'e') toggle("emoji");
                    else if (msg[0] == 'p') openSettings("Displays");
                    else if (msg[0] == 'w') openSettings("widgets");
                    else if (msg[0] == 'k') openSettings("Bluetooth");
                    else if (msg[0] == 'j') openSettings("System");
                    else if (msg[0] == 'x') contextMenu("start", QPoint(12,12));
                    else if (msg[0] == 't') {
                        if (!QProcess::startDetached("kitty", {"--title", "Task Manager", "btop"}))
                            emit launchNotice("Could not start the task manager");
                    } else if (msg[0] == 'A')
                        toggle("quick");
                    else if (msg[0] == 'B')
                        toggle("tray");
                    else if (msg[0] == 'N')
                        toggle("notifications");
                    else if (msg[0] == 'V')
                        toggle("clipboard");
                    else if (msg[0] == 'P')
                        toggle("power");
                    continue;
                }
                if (count == 4 && msg[0] >= '1' && msg[0] <= '9' &&
                    msg[3] >= 1 && msg[3] <= 9 && deskCount != msg[3]) {
                    deskCount = msg[3];
                    emit workspaceChanged();
                }
                if ((count >= 2 && count <= 4) && msg[0] >= '1' && msg[0] <= '9' &&
                    (msg[0] - '0' != number || msg[1] != visible)) {
                    visible = msg[1];
                    if (panel == "preview" && number != msg[0] - '0')
                        toggle("preview");
                    number = msg[0] - '0';
                    emit workspaceChanged();
                }
                if ((count == 3 || count == 4) && msg[0] >= '1' && msg[0] <= '9' && msg[2] != group) {
                    group = msg[2];
                    emit layoutChanged();
                }
            }
        });
        connect(&poll, &QTimer::timeout, this, [this] {
            sendInputPreferences();
            sendMessage("status");
        });
        poll.start(220);
        sendMessage("status");
    }
    charge = catalog->battery();
    connect(&power, &QTimer::timeout, this, [this] {
        const int next = catalog->battery();
        if (next != charge) {
            charge = next;
            emit batteryChanged();
        }
    });
    power.start(60000);
}
void Desk::refreshApps() {
    if (liveApps) liveApps->refresh();
}

Desk::~Desk() {
    if (speechJob) cancelSpeech();
    if (channel >= 0)
        ::close(channel);
    if (!address.isEmpty())
        ::unlink(address.constData());
}
bool Desk::sendMessage(const QByteArray &text) {
    return channel >= 0 &&
           ::send(channel, text.constData(), size_t(text.size()), MSG_NOSIGNAL) == text.size();
}
void Desk::saveCapture(quint64 stamp) {
    QByteArray packet(9, Qt::Uninitialized);
    packet[0] = 'Q';
    qToBigEndian(stamp, packet.data() + 1);
    if (!sendMessage(packet))
        emit captureResult(QByteArrayLiteral("X"));
}
void Desk::setInputPreferences(const QVariantMap &saved) {
    const bool enabled = GameMode::active(saved, !fullscreen.isEmpty());
    if (playing != enabled) {
        playing = enabled;
        emit gameModeChanged();
    }
    auto options = GameMode::effective(saved, playing);
    // The existing compositor can frost just the bar layer. Keep this a
    // display-time choice, without changing the user's saved finish or
    // enabling the more expensive glass effect for all application windows.
    const int trayStyle = options.value("barTrayStyle", 0).toInt();
    // The full-width Windows 11 Dark rail draws its own muted surface.
    // Implicit tray glass would refract the whole layer and add a bright rim.
    // Explicit Glass and Liquid Glass choices still take priority.
    const int shape = options.value("barShape").toInt();
    const bool darkRail = shape == 0 && options.value("barAppearance").toInt() == 2;
    if (!playing && !options.value("highContrast").toBool() && shape != 4 &&
        (trayStyle == 3 || (!darkRail && trayStyle == 0 && options.value("barFinish").toInt() == 0)))
        options["barFinish"] = 3;
    const auto theme=options.value("cursorTheme").toString();
    const auto size=qBound(16,options.value("pointerSize",24).toInt(),64);
    QByteArray cursor("U");
    cursor.append(char(size));
    if (!theme.isEmpty() && !CursorThemes::file(theme).isEmpty()) cursor.append(theme.toLatin1());
    pendingCursor = cursor==cursorPacket ? QByteArray() : cursor;
    const auto bytes = QByteArray("K") + options.value("shortcutKeys").toString().toLatin1()
        + (options.value("edgeSnap", true).toBool() ? '1' : '0')
        + (options.value("focusFollowsMouse").toBool() ? '1' : '0')
        + options.value("accent", "#2aabee").toString().mid(1,6).toLatin1()
        + (options.value("smartLanguage", true).toBool() ? '1' : '0');
    pendingInput = bytes == inputPacket ? QByteArray() : bytes;
    // Effects::parse validates this protocol as one unit. Send a new packet
    // only when a compositor setting changes, and retry on a full socket.
    QByteArray effects("J");
    effects.append(char(2));
    auto append = [&](const char *key, int fallback) {
        const auto value = quint16(options.value(key, fallback).toInt());
        effects.append(char(value >> 8));
        effects.append(char(value & 255));
    };
    append("liquidGlass", 0); append("glassStrength", 65);
    append("animations", 1); append("motionSpeed", 100);
    append("windowOpen", 2); append("windowMinimize", 6);
    append("windowClose", 2); append("windowSwitch", 1);
    append("barEdge", 0); append("cursorMode", 0);
    append("cursorDuration", 110); append("cursorStrength", 65);
    append("altStyle", 0); append("altSize", 100);
    append("altBackdrop", 0); append("altMotion", 170);
    append("barHeight", 48); append("barAutoHide", 0);
    append("glassFrost", 48); append("glassRim", 68);
    append("barFinish", 0); append("radius", 9);
    pendingEffects = effects == currentEffects ? QByteArray() : effects;
    sendInputPreferences();
}
void Desk::sendInputPreferences() {
    if (!pendingCursor.isEmpty() && sendMessage(pendingCursor)) {
        const auto previous=cursorPacket.mid(2);
        cursorPacket=pendingCursor;
        pendingCursor.clear();
        const auto theme=cursorPacket.mid(2);
        if ((!theme.isEmpty() || !previous.isEmpty()) && qgetenv("LUMA_PRIVATE_PREVIEW")!="1") {
            static const auto original=qgetenv("XCURSOR_THEME");
            static const auto originalSize=qgetenv("XCURSOR_SIZE");
            const auto name=theme.isEmpty() ? original : theme;
            const auto size=theme.isEmpty() ? originalSize : QByteArray::number(int(cursorPacket.at(1)));
            if (name.isEmpty()) qunsetenv("XCURSOR_THEME"); else qputenv("XCURSOR_THEME",name);
            if (size.isEmpty()) qunsetenv("XCURSOR_SIZE"); else qputenv("XCURSOR_SIZE",size);
            // GTK and portal clients observe the desktop interface settings.
            if (QFileInfo::exists("/usr/bin/gsettings")) {
                auto set=[](QString key,QByteArray value) {
                    QStringList args{value.isEmpty() ? "reset" : "set","org.gnome.desktop.interface",key};
                    if (!value.isEmpty()) args << QString::fromUtf8(value);
                    QProcess::startDetached("/usr/bin/gsettings",args);
                };
                set("cursor-theme",name);
                set("cursor-size",size);
            }
        }
    }
    if (!pendingLayouts.isEmpty() && sendMessage(pendingLayouts)) pendingLayouts.clear();
    if (!pendingEffects.isEmpty() && sendMessage(pendingEffects)) {
        currentEffects = pendingEffects;
        pendingEffects.clear();
    }
    if (!pendingInput.isEmpty() && sendMessage(pendingInput)) {
        inputPacket = pendingInput;
        pendingInput.clear();
    }
}
void Desk::switchLayout() { sendMessage("layout"); }
void Desk::stopRecording() {
    if (recordState == 1 || recordState == 3)
        sendMessage("stop-recording");
}
void Desk::switchWorkspace(int n) {
    if (n >= 1 && n <= deskCount)
        sendMessage("d" + QByteArray::number(n));
}
void Desk::toggle(const QString &which) {
    if (powerPending || (which != "launcher" && which != "quick" && which != "power" &&
                         which != "tasks" && which != "calendar" && which != "clipboard" &&
                         which != "context" && which != "preview" && which != "tray" &&
                         which != "emoji" && which != "voice" && which != "accessibility" &&
                         which != "workspaces" && which != "notifications"))
        return;
    choice.clear();
    previewLeave.stop();
    overPin = overPreview = false;
    if (which != "tasks" && which != "preview")
        selected.clear();
    if (!powerMessage.isEmpty())
        setPowerState(false);
    if (panel == "voice") cancelSpeech();
    panel = (panel == which) ? QString() : which;
    if (panel != "launcher") commandMode = false;
    if (panel.isEmpty())
        selected.clear();
    if (panel != "context")
        menuWindow = 0;
    if (catalog && (panel == "clipboard" || panel == "voice" || panel == "emoji"))
        sendMessage("history-open");
    emit popupChanged();
}
void Desk::contextMenu(const QString &area, const QPoint &point) {
    if (powerPending || !catalog || area.isEmpty())
        return;
    target = area;
    anchor = point;
    if (panel == "context")
        emit popupChanged();
    else
        toggle("context");
}

void Desk::windowAction(const QString &id) {
    if (panel != "context" || target != "window" || !menuWindow || powerPending)
        return;
    static const QHash<QString, char> actions{{"close", 'x'}, {"minimize", 'm'}, {"maximize", 'u'},
                                               {"restore", 'd'}, {"left", 'l'}, {"right", 'r'}};
    const char action = actions.value(id);
    if (!action)
        return;
    QByteArray packet(6, Qt::Uninitialized);
    packet[0] = 'M';
    packet[1] = action;
    qToBigEndian(menuWindow, packet.data() + 2);
    toggle("context");
    sendMessage(packet);
}

void Desk::openSettings(const QString &page) {
    if (powerPending)
        return;
    // Open the requested page even when another Settings window is elsewhere.
    QProcess settings;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    env.insert("LUMA_SETTINGS_PAGE", page);
    settings.setProcessEnvironment(env);
    settings.setProgram(QCoreApplication::applicationFilePath());
    settings.setArguments({"--settings"});
    settings.setWorkingDirectory(QDir::homePath());
    if (!settings.startDetached()) {
        qWarning() << "Could not open Settings.";
        return;
    }
    if (!panel.isEmpty())
        toggle(panel);
}

void Desk::copyDateTime() {
    if (panel != "context" || target != "clock")
        return;
    QGuiApplication::clipboard()->setText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm"));
    toggle("context");
}

void Desk::replaceSelection(quint32 token) {
    if (!catalog || !token || !panel.isEmpty() || powerPending) return;
    QByteArray request("fix-layout");
    request.append(QByteArray(4, 0));
    qToBigEndian(token, request.data() + 10);
    sendMessage(request);
}

void Desk::pasteHistory() {
    if (!catalog || panel != "clipboard" || powerPending)
        return;
    toggle("clipboard");
    // Hide the keyboard-exclusive overlay before requesting paste. If another
    // panel opens immediately, leave the restored entry ready for Ctrl+V.
    QMetaObject::invokeMethod(this, [this] {
        if (panel.isEmpty())
            sendMessage("paste-history");
    }, Qt::QueuedConnection);
}

void Desk::setPowerState(bool busy, const QString &error) {
    powerPending = busy;
    powerMessage = error;
    emit powerChanged();
}
void Desk::powerAction(const QString &action) {
    // Only the shell owns a catalog and a reply address. The compositor can request
    // that the menu open, but actions come solely from its confirmation button.
    if (!catalog || panel != "power" || powerPending)
        return;
    if (channel < 0 || address.isEmpty()) {
        setPowerState(false, "Cannot reach this Luma session.");
        return;
    }
    if (action == "restart-shell") {
        emit shellRestartRequested();
        return;
    }
    if (action == "reload-compositor") {
        if (!canReloadCompositor()) {
            setPowerState(false, "Compositor restart is unavailable in this session.");
            return;
        }
        if (recordingState() || !voiceState().isEmpty() || (profiles && profiles->busy())) {
            setPowerState(false, "Finish recording, dictation or workspace changes first.");
            return;
        }
        // The compositor checks every workspace and the lock immediately before restarting.
        // On success the new compositor starts a fresh shell. Never retry automatically.
        timespec now{};
        if (::clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
            setPowerState(false, "Cannot validate the restart request.");
            return;
        }
        QByteArray packet("reload-compositor");
        const auto offset = packet.size();
        packet.resize(offset + 8);
        qToBigEndian<quint64>(quint64(now.tv_sec) * 1000 + now.tv_nsec / 1000000, packet.data() + offset);
        if (!sendMessage(packet)) {
            setPowerState(false, "Could not send the compositor restart request.");
            return;
        }
        reloadTimeout.start(5000);
        setPowerState(true);
        return;
    }
    if (action == "logout") {
        setPowerState(true);
        const auto finish = [this] {
            if (!sendMessage("logout")) {
                setPowerState(false, "Could not send the log out request.");
                return;
            }
            QTimer::singleShot(5000, this, [this] {
                setPowerState(false, "Luma did not end the session. Please try again.");
            });
        };
        if (sessionTray)
            sessionTray->prepareLogout(finish);
        else
            finish();
        return;
    }
    const bool sleeping = action == "suspend" || action == "hibernate";
    if (action != "reboot" && action != "poweroff" && !sleeping)
        return;
    if ((action == "suspend" && !suspendAvailable) ||
        (action == "hibernate" && !hibernateAvailable)) {
        setPowerState(false, "This action is not supported by the current system.");
        return;
    }
    if (qgetenv("LUMA_NATIVE_SESSION") != "1" || qgetenv("LUMA_PRIVATE_PREVIEW") == "1") {
        setPowerState(false, "System power actions are unavailable in a preview session.");
        return;
    }

    if (sleeping) {
        // Never suspend an unlocked session. The compositor acknowledges the
        // lock only after the secure lock surface is presented.
        setPowerState(true);
        pendingSleep = action;
        if (!sendMessage("lock")) {
            pendingSleep.clear();
            setPowerState(false, "Could not lock the session.");
            return;
        }
        QTimer::singleShot(15000, this, [this, action] {
            if (pendingSleep == action) {
                pendingSleep.clear();
                setPowerState(false, "Could not secure the session. Sleep was cancelled.");
            }
        });
        return;
    }
    runSystemPower(action);
}
void Desk::runSystemPower(const QString &action) {
    setPowerState(true);
    auto *process = new QProcess(this);
    process->setStandardInputFile(QProcess::nullDevice());
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            setPowerState(false, "Could not start systemctl.");
        }
    });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (status == QProcess::NormalExit && code == 0) {
            setPowerState(false);
            toggle("power");
            return;
        }
        const QString detail =
            QString::fromLocal8Bit(process->readAllStandardError()).section('\n', 0, 0).simplified();
        setPowerState(false,
                      detail.isEmpty() ? "The system did not accept the request." : detail.left(120));
    });
    QTimer::singleShot(15000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    // Respect application inhibitors even when the shell has no interactive tty.
    process->start("/usr/bin/systemctl", {"--no-ask-password", "--check-inhibitors=yes", action});
}
void Desk::activateApplication(const QString &entry, const QString &name, bool hasAction) {
    if (!catalog || powerPending) return;
    // Give native actions time to map their own window before checking
    // for a minimized window or an application hidden in the tray.
    if (hasAction) {
        pendingTargets.clear();
        const auto ticket = ++noticeTicket;
        QTimer::singleShot(400, this, [this, ticket, entry, name] {
            if (ticket == noticeTicket) activateApplication(entry,name,false);
        });
        return;
    }
    const auto targets = catalog->notificationTargets(entry, name);
    if (++noticeTicket == 0) ++noticeTicket;
    pendingTargets = targets;
    QByteArray packet(5, Qt::Uninitialized);
    packet[0] = 'N';
    qToBigEndian<quint32>(noticeTicket, packet.data()+1);
    for (const auto &target : targets) {
        const auto bytes = target.toUtf8();
        if (packet.size()+bytes.size()+1 >= 1024) break;
        if (packet.size()>5) packet.append(char(0));
        packet += bytes;
    }
    if (packet.size() == 5 || !sendMessage(packet)) {
        activateTrayItem();
    }
}

void Desk::activateTrayItem() {
    const auto targets = std::exchange(pendingTargets, QStringList{});
    if (powerPending) return;
    if (sessionTray) {
        const auto items = sessionTray->items();
        for (const auto &target : targets) {
            QString match;
            for (const auto &value : items) {
                const auto row = value.toMap();
                if (row.value("menuOnly").toBool()) continue;
                const auto title = row.value("title").toString().simplified().toCaseFolded();
                const auto id = row.value("appId").toString().simplified().toCaseFolded();
                if (title != target && id != target) continue;
                if (!match.isEmpty()) { match.clear(); break; }
                match = row.value("id").toString();
            }
            if (!match.isEmpty()) {
                const auto pos=QCursor::pos();
                sessionTray->activate(match,pos.x(),pos.y());
                return;
            }
        }
    }
    emit launchNotice("This notification has no open application or action.");
}

void Desk::runProgram(const QString &line) {
    if (powerPending || panel != "launcher" || !commandMode) return;
    auto args = QProcess::splitCommand(line.trimmed());
    if (args.isEmpty()) return;
    const auto program = args.takeFirst();
    QProcess child;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    child.setProcessEnvironment(env);
    child.setProgram(program);
    child.setArguments(args);
    child.setWorkingDirectory(QDir::homePath());
    if (child.startDetached()) toggle(panel);
    else emit launchNotice("Cannot run " + program);
}

void Desk::launch(const QString &id) {
    const bool local = id == "files" || id == "settings" || id == "photos";
    if (powerPending)
        return;
    const bool started = (local && sendMessage(id.toLatin1())) || (catalog && catalog->launch(id));
    if (!panel.isEmpty())
        toggle(panel);
    if (!started) {
        qWarning() << "The requested application is unavailable:" << id;
        emit launchNotice("Could not start this application");
    }
}

QString Desk::userName() const { return qEnvironmentVariable("USER", QDir::home().dirName()); }

void Desk::openPower(const QString &action) {
    if (powerPending || panel != "launcher" ||
        (action != "logout" && action != "reboot" && action != "poweroff" &&
         action != "restart-shell" && !(action == "reload-compositor" && canReloadCompositor()) &&
         !(action == "suspend" && suspendAvailable) && !(action == "hibernate" && hibernateAvailable)))
        return;
    choice = action;
    panel = "power";
    emit popupChanged();
}

void Desk::lockSession() {
    if (!catalog || powerPending) return;
    if (sendMessage("lock")) {
        if (!panel.isEmpty()) toggle(panel);
    } else {
        emit launchNotice("Could not lock the session");
    }
}

void Desk::showDesktop() {
    if (powerPending)
        return;
    if (!panel.isEmpty())
        toggle(panel);
    sendMessage("desktop");
}

void Desk::overview() {
    if (powerPending)
        return;
    if (!panel.isEmpty())
        toggle(panel);
    sendMessage("overview");
}

bool Desk::taskPinned(const QString &id) const {
    return catalog && pinned.contains(catalog->taskForLauncher(id));
}

void Desk::toggleTaskPin(const QString &id) {
    if (!catalog || powerPending)
        return;
    const auto key = catalog->taskForLauncher(id);
    if (key.isEmpty())
        return;
    auto next = pinned;
    if (!next.removeOne(key))
        next.append(key);
    savePins(next);
}

void Desk::moveTaskPin(const QString &from, const QString &to) {
    const auto src = pinned.indexOf(from), dst = pinned.indexOf(to);
    if (!catalog || powerPending || src < 0 || dst < 0 || src == dst)
        return;
    auto next = pinned;
    next.move(src, dst);
    savePins(next);
}

void Desk::savePins(const QStringList &next) {
    QSettings prefs(taskbarSettings(), QSettings::IniFormat);
    prefs.setValue("pins", next);
    prefs.sync();
    if (prefs.status() != QSettings::NoError) {
        qWarning() << "Could not save taskbar pins.";
        return;
    }
    if (panel == "tasks")
        toggle("tasks");
    pinned = next;
    readTasks(taskPacket);
}

void Desk::toggleTaskSplit(const QString &app) {
    if (powerPending || panel != "tasks" || app != selected || !hasTask(app, selectedKey, false))
        return;
    auto next = separate;
    if (!next.removeOne(app))
        next.append(app);
    QSettings prefs(taskbarSettings(), QSettings::IniFormat);
    prefs.setValue("splitApps", next);
    prefs.sync();
    if (prefs.status() != QSettings::NoError) {
        emit launchNotice("Could not save taskbar grouping.");
        return;
    }
    toggle("tasks");
    separate = next;
    emit tasksChanged();
}

void Desk::closeTasks(const QString &id) {
    if (powerPending || panel != "tasks" || selected != id || selectedKey)
        return;
    for (const auto &value : std::as_const(groups)) {
        const auto item = value.toMap();
        if (item.value("app") != id)
            continue;
        const auto windows = item.value("windows").toList();
        toggle("tasks");
        for (const auto &window : windows) {
            QByteArray data(5, Qt::Uninitialized);
            data[0] = 'X';
            qToBigEndian(window.toMap().value("key").toUInt(), data.data() + 1);
            sendMessage(data);
        }
        sendMessage("status");
        return;
    }
}

void Desk::newWindow(const QString &id) {
    if (!catalog || powerPending)
        return;
    const bool started = catalog->launch(id);
    if (!panel.isEmpty())
        toggle(panel);
    if (!started)
        emit launchNotice("Could not open a new window");
}

// A key of zero targets the app group. A per-window menu must never
// silently fall back to an app-wide operation when that window disappears.
bool Desk::hasTask(const QString &app, quint32 key, bool preview) const {
    for (const auto &row : groups) {
        const auto item = row.toMap();
        if (item.value("app").toString() != app)
            continue;
        const auto windows = item.value("windows").toList();
        if (!key)
            return !preview || !windows.isEmpty();
        return std::any_of(windows.cbegin(), windows.cend(), [key](const QVariant &window) {
            return window.toMap().value("key").toUInt() == key;
        });
    }
    return false;
}

void Desk::taskPreview(const QString &app, int x, quint32 key) {
    if (powerPending || app.isEmpty() || (!panel.isEmpty() && panel != "preview") || !hasTask(app, key, true))
        return;
    selected = app;
    selectedKey = key;
    center = x;
    previewLeave.stop();
    overPin = true;
    overPreview = false;
    panel = "preview";
    emit popupChanged();
}

void Desk::previewHover(const QString &app, bool inside, bool card) {
    if (panel != "preview" || app != selected)
        return;
    (card ? overPreview : overPin) = inside;
    if (overPreview || overPin)
        previewLeave.stop();
    else
        previewLeave.start();
}

void Desk::taskMenu(const QString &app, int x, quint32 key) {
    if (powerPending || app.isEmpty() || !hasTask(app, key, false))
        return;
    const bool same = panel == "tasks" && selected == app && selectedKey == key;
    selected = app;
    selectedKey = key;
    center = x;
    if (panel == "tasks" && !same)
        emit popupChanged();
    else
        toggle("tasks");
}

void Desk::taskAction(quint32 key, bool close) {
    if (powerPending || key == 0)
        return;
    QByteArray data(5, Qt::Uninitialized);
    data[0] = close ? 'X' : 'W';
    qToBigEndian(key, data.data() + 1);
    if (!panel.isEmpty() && !(panel == "preview" && close))
        toggle(panel);
    sendMessage(data);
    sendMessage("status");
}

void Desk::readTasks(const QByteArray &packet) {
    QVariantList next;
    QHash<QString, qsizetype> indices;
    auto append = [&](const QString &id, const QString &fallback, bool pin) {
        QVariantMap item = catalog->taskInfo(id);
        if (item.isEmpty()) {
            item.insert("label", fallback.isEmpty() ? QStringLiteral("Application") : fallback);
            item.insert("launch", "");
            item.insert("icon", catalog->windowIcon(fallback));
        }
        indices.insert(id, next.size());
        item.insert("app", id);
        item.insert("windows", QVariantList{});
        item.insert("pinned", pin);
        item.insert("active", false);
        next.append(item);
    };
    for (const auto &id : std::as_const(pinned))
        if (!catalog->taskInfo(id).isEmpty() && available(id))
            append(id, {}, true);
    bool telegramWindow = false;
    qsizetype i = 1;
    auto readField = [&](QString &s) {
        if (i >= packet.size())
            return false;
        int n = quint8(packet[i++]);
        if (i + n > packet.size())
            return false;
        s = QString::fromUtf8(packet.constData() + i, n).simplified();
        i += n;
        return true;
    };
    while (i < packet.size()) {
        if (packet.size() - i < 7)
            return;
        const auto key = qFromBigEndian<quint32>(packet.constData() + i);
        i += 4;
        const int flags = quint8(packet[i++]);
        QString app, title;
        if (!readField(app) || !readField(title))
            return;
        telegramWindow |= app == "org.telegram.desktop";
        QString id = catalog->taskForWindow(app);
        if (id.isEmpty())
            id = app.isEmpty() ? "window:" + QString::number(key) : "unregistered:" + app.toCaseFolded();
        if (!indices.contains(id))
            append(id, app, false);
        const auto index = indices.value(id);
        auto item = next.at(index).toMap();
        auto windows = item["windows"].toList();
        windows.append(QVariantMap{{"key", key},
                                   {"title", title.isEmpty() ? item.value("label").toString() : title},
                                   {"minimized", bool(flags & 1)},
                                   {"active", bool(flags & 2)}});
        item["windows"] = windows;
        item["active"] = item["active"].toBool() || bool(flags & 2);
        next[index] = item;
    }
    if (telegramWindow && sessionTray)
        sessionTray->noteTelegramWindow();
    taskPacket = packet;
    if (next != groups) {
        groups = next;
        emit tasksChanged();
        if ((panel == "tasks" || panel == "preview") &&
            !hasTask(selected, selectedKey, panel == "preview"))
            toggle(panel);
    }
}

// Speech stays in a private runtime directory. Only the first-use model
// download uses the network, and the user must explicitly select it.
namespace {
QString speechModel() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + "/luma/speech/ggml-tiny.bin";
}
constexpr auto modelBytes = 77691713;
constexpr auto modelDigest = "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21";
}

bool Desk::speechReady() const {
    return QFileInfo(speechModel()).size() == modelBytes;
}

void Desk::cancelSpeech() {
    if (speechJob) {
        auto *job = std::exchange(speechJob, nullptr);
        job->disconnect(this);
        job->kill();
        job->deleteLater();
    }
    speechFiles.reset();
    speechMode.clear();
    speechNotice.clear();
    emit speechChanged();
}

void Desk::speechAction(const QString &action, const QString &language) {
    if (!catalog || panel != "voice" || powerPending) return;
    if (action == "cancel") {
        cancelSpeech();
        return;
    }
    if (action == "stop") {
        if (speechJob && speechMode == "record") {
            speechMode = "stopping";
            speechJob->write("q\n");
            emit speechChanged();
        }
        return;
    }
    if (speechJob || (action != "download" && action != "record" && action != "decode")) return;
    if (language != "auto" && language != "fa" && language != "en") return;
    auto fail = [this](const QString &message) {
        speechFiles.reset();
        speechMode.clear();
        speechNotice = message;
        emit speechChanged();
    };
    const QString model = speechModel();
    QString program;
    QStringList args;
    if (action == "download") {
        const QString folder = QFileInfo(model).absolutePath();
        if (!QDir().mkpath(folder)) return fail(tr("Cannot create the speech model folder."));
        speechFiles = std::make_unique<QTemporaryDir>(folder + "/.download-XXXXXX");
        program = "/usr/bin/curl";
        args = {"--disable","--fail","--silent","--location","--proto","=https","--proto-redir","=https",
                "--max-time","900","--max-filesize",QString::number(modelBytes),
                "--output", speechFiles->filePath("download.bin"),
                "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.bin"};
    } else if (action == "record") {
        if (!speechReady()) return fail(tr("Download the speech model first."));
        if (!QFileInfo("/usr/bin/whisper-cli").isExecutable())
            return fail(tr("Install whisper-cpp to enable local dictation."));
        auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (runtime.isEmpty()) return fail(tr("Private audio storage is unavailable."));
        speechFiles = std::make_unique<QTemporaryDir>(runtime + "/luma-voice-XXXXXX");
        program = "/usr/bin/ffmpeg";
        args = {"-hide_banner","-loglevel","error","-f","pulse","-i","default",
                "-t","60","-ac","1","-ar","16000","-c:a","pcm_s16le",speechFiles->filePath("voice.wav")};
    } else {
        if (!speechFiles || !QFileInfo::exists(speechFiles->filePath("voice.wav"))) return;
        program = "/usr/bin/whisper-cli";
        args = {"-m",model,"-f",speechFiles->filePath("voice.wav"),"-t","3","-l",language,
                "-nt","-np","-otxt","-of",speechFiles->filePath("text")};
    }
    if (!speechFiles->isValid()) return fail(tr("Private storage is unavailable."));
    auto *job = new QProcess(this);
    speechJob = job;
    speechNotice.clear();
    speechMode = action;
    emit speechChanged();
    job->setStandardErrorFile(QProcess::nullDevice());
    job->setStandardOutputFile(QProcess::nullDevice());
    connect(job, &QProcess::errorOccurred, this, [this, job, fail](QProcess::ProcessError error) {
        if (job != speechJob || error != QProcess::FailedToStart) return;
        speechJob = nullptr;
        job->deleteLater();
        fail(tr("Unable to start speech tools. Install curl, ffmpeg and whisper-cpp."));
    });
    connect(job, &QProcess::finished, this, [this, job, action, language, fail, model](int code, QProcess::ExitStatus status) {
        if (job != speechJob) return;
        speechJob = nullptr;
        job->deleteLater();
        if (code || status != QProcess::NormalExit) {
            return fail(action == "download" ? tr("Download failed. Check your connection and retry.")
                      : action == "record" ? tr("Could not record. Check your microphone and audio settings.")
                      : tr("Speech recognition failed. Try again."));
        }
        if (action == "record") {
            speechAction("decode", language);
        } else if (action == "download") {
            QFile file(speechFiles->filePath("download.bin"));
            QCryptographicHash sha(QCryptographicHash::Sha256);
            if (file.size() != modelBytes || !file.open(QIODevice::ReadOnly) || !sha.addData(&file)
                || sha.result().toHex() != modelDigest)
                return fail(tr("Model verification failed. Download discarded."));
            file.close();
            if (::rename(QFile::encodeName(file.fileName()).constData(), QFile::encodeName(model).constData()))
                return fail(tr("Cannot install speech model."));
            cancelSpeech();
        } else {
            QFile result(speechFiles->filePath("text.txt"));
            if (!result.open(QIODevice::ReadOnly)) return fail(tr("No transcript available."));
            const auto text = QString::fromUtf8(result.read(32768)).trimmed();
            if (text.isEmpty()) return fail(tr("No speech detected."));
            cancelSpeech();
            emit transcriptReady(text);
        }
    });
    job->start(program, args);
}

void Desk::insertText(const QString &text) {
    if (!catalog || (panel != "emoji" && panel != "voice") || text.isEmpty() || powerPending) return;
    QGuiApplication::clipboard()->setText(text);
    toggle(panel);
    QMetaObject::invokeMethod(this, [this] {
        if (panel.isEmpty()) sendMessage("paste-history");
    }, Qt::QueuedConnection);
}
