#include "ShellControl.h"
#include "Desk.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr auto object = "/org/luma/Shell";
constexpr auto interface = "org.luma.Shell1";
QString service() {
    // Scope requests to this Wayland display on the caller's user bus.
    const auto display = qgetenv("WAYLAND_DISPLAY");
    return "org.luma.Shell.d" + QString::fromLatin1(display.toHex());
}
QDBusMessage call(const QString &method) {
    auto message = QDBusMessage::createMethodCall(service(), object, interface, method);
    message.setAutoStartService(false);
    return message;
}
bool sameFile(const QString &left, const QString &right) {
    struct stat a{}, b{};
    return ::stat(QFile::encodeName(left).constData(), &a) == 0 &&
           ::stat(QFile::encodeName(right).constData(), &b) == 0 &&
           a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
QString compositor() { return QString("/proc/%1/exe").arg(::getppid()); }
QString installed() { return QCoreApplication::applicationDirPath(); }
bool session() {
    return !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
           !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW");
}
}

ShellHost::ShellHost(Desk &owner, QObject *parent) : QObject(parent), desk(owner) {
    connect(&desk, &Desk::shellRestartRequested, this, [this] {
        desk.shellRestartResult(Restart());
    });
    connect(&desk, &Desk::shellUpdateRequested, this, [this] {
        // A busy shell will be offered the update again by its supervisor.
        if (desk.popup().isEmpty() && !desk.gameModeActive()) Restart();
    });
    if (!session() || qEnvironmentVariableIsEmpty("LUMA_CONTROL")) return;
    // The previous compositor can recover an updated binary in the same
    // bin directory, but only the new supervisor tracks directory renames.
    if (qgetenv("LUMA_SHELL_API") != "1") {
        auto *watch = new QFileSystemWatcher(this);
        auto *delay = new QTimer(this);
        delay->setInterval(5000);
        const auto bin = installed();
        watch->addPath(bin);
        connect(watch, &QFileSystemWatcher::directoryChanged, delay, [delay] { delay->start(); });
        connect(delay, &QTimer::timeout, this, [this,bin,delay] {
            if (QFileInfo(QFileInfo(compositor()).symLinkTarget()).absolutePath() != bin ||
                sameFile("/proc/self/exe", bin + "/luma-desktop")) {
                delay->stop();
                return;
            }
            if (desk.popup().isEmpty() && !desk.gameModeActive() && Restart().isEmpty())
                delay->stop();
        });
    }
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(object, this, QDBusConnection::ExportScriptableSlots) ||
        !bus.registerService(service()))
        qWarning() << "Shell controls unavailable on the session bus";
}

QString ShellHost::Status() const {
    QString text = "Running shell " + QCoreApplication::applicationVersion() + ".";
    if (!sameFile("/proc/self/exe", installed() + "/luma-desktop"))
        text += " A newer shell is pending.";
    if (!sameFile(compositor(), installed() + "/luma-compositor"))
        text += desk.canReloadCompositor()
            ? " Compositor update pending. Close all apps, then choose Start → Power → Restart compositor."
            : " Sign out and back in once to load the installed compositor and enable future restarts.";
    return text;
}

QString ShellHost::Restart() {
    if (restarting) return "Restarting…";
    if (desk.workspaceProfiles() && desk.workspaceProfiles()->property("busy").toBool())
        return "Wait for the workspace operation to finish.";
    if (desk.recordingState() || desk.powerBusy() || !desk.voiceState().isEmpty())
        return "Finish recording, dictation or the power action first.";
    const auto path = installed() + "/luma-desktop";
    if (!QFileInfo(path).isExecutable() || !QFileInfo(installed() + "/../share/luma/desktop/Background.qml").isFile())
        return "The installed shell is incomplete. Finish the update first.";
    // The compositor supervising us owns the Wayland display and applications.
    // Send the D-Bus reply before destroying this process's Qt event loop.
    restarting = true;
    QTimer::singleShot(150, this, [] { QCoreApplication::exit(75); });
    return {};
}

int ShellHost::requestFromTerminal() {
    if (!session()) { qWarning() << "Open a terminal in the Luma session."; return 1; }
    const QDBusReply<QString> reply = QDBusConnection::sessionBus().call(call("Restart"), QDBus::Block, 2500);
    if (!reply.isValid() || !reply.value().isEmpty()) {
        qWarning().noquote() << (reply.isValid() ? reply.value() : "The Luma shell is unavailable.");
        return 1;
    }
    qInfo() << "Shell restart requested.";
    return 0;
}

ShellControl::ShellControl(QObject *parent) : QObject(parent) {
    if (!session()) return;
    auto *watcher = new QDBusServiceWatcher(service(), QDBusConnection::sessionBus(),
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &next) {
        available = false;
        if (next.isEmpty()) {
            message = "Waiting for the desktop shell…";
            emit changed();
        } else {
            waiting = false;
            refresh();
        }
    });
    refresh();
}

void ShellControl::refresh() {
    if (querying || waiting || !session()) return;
    querying = true;
    auto *job = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call("Status"), 2000),this);
    connect(job,&QDBusPendingCallWatcher::finished,this,[this](auto *done) {
        const QDBusPendingReply<QString> result = *done;
        done->deleteLater();
        querying = false;
        if (waiting) return;
        available = !result.isError();
        message = available ? result.value() : "Shell service unavailable. Sign in again after the first upgrade.";
        emit changed();
    });
}

void ShellControl::restart() {
    if (!ready()) return;
    waiting = true;
    message = "Restarting desktop shell…";
    emit changed();
    auto *job = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call("Restart"), 2500),this);
    connect(job,&QDBusPendingCallWatcher::finished,this,[this](auto *done) {
        const QDBusPendingReply<QString> result = *done;
        done->deleteLater();
        if (result.isError() || !result.value().isEmpty()) {
            message = result.isError() ? "Could not reach the shell. Try again." : result.value();
            waiting = false;
            emit changed();
        }
    });
    QTimer::singleShot(10000,this,[this] {
        if (waiting) { waiting = false; refresh(); }
    });
}
