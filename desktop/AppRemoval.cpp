#include "AppRemoval.h"
#include "AppDefaults.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

namespace {
bool protectedPackage(const QString &name) {
    // Luma is installed outside pacman. Its runtime dependencies need extra
    // protection even when pacman reports no reverse dependencies.
    static const QSet<QString> core{"base",
                                    "filesystem",
                                    "pacman",
                                    "flatpak",
                                    "systemd",
                                    "bash",
                                    "glibc",
                                    "coreutils",
                                    "linux",
                                    "linux-firmware",
                                    "networkmanager",
                                    "sudo",
                                    "polkit",
                                    "sddm",
                                    "dbus",
                                    "qt6-base",
                                    "qt6-declarative",
                                    "qt6-webengine",
                                    "pipewire",
                                    "wireplumber",
                                    "xorg-xwayland",
                                    "xdg-desktop-portal",
                                    "xdg-desktop-portal-gtk",
                                    "quickshell",
                                    "pinentry",
                                    "gcr",
                                    "luma",
                                    "luma-engine",
                                    "kitty",
                                    "weston",
                                    "plasma-workspace",
                                    "gnome-shell"};
    return core.contains(name) || name.startsWith("luma-") || name.startsWith("linux-");
}
} // namespace

AppRemoval::Target AppRemoval::identify(const QString &path) const {
    auto unsupported = [](const QString &why) { return Target{{}, {}, {}, why}; };
    if (!AppDefaults::active())
        return unsupported("Sign in to Luma to uninstall applications.");
    if (path.isEmpty())
        return unsupported("This is a built-in Luma feature.");
    const QFileInfo entry(path);
    if (!entry.isFile() || !path.endsWith(".desktop") || QDir::cleanPath(path) != path)
        return unsupported("This launcher changed. Refresh the list.");
    if (path.startsWith(tools.applications + "/") && !entry.isSymLink() &&
        entry.canonicalFilePath() == path) {
        if (!QFileInfo(tools.pacman).isExecutable() || !QFileInfo(tools.pkexec).isExecutable())
            return unsupported("Uninstall requires pacman and an authorization agent.");
        return {"Arch Linux · pacman", {}, {}, {}};
    }

    // Only accept real Flatpak exports. Never trust a launcher-supplied Exec,
    // X-Flatpak key, display name or a guessed package name.
    const auto userRoot =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/flatpak";
    for (const auto &root : {userRoot, tools.systemFlatpak}) {
        if (!path.startsWith(root + "/exports/share/applications/"))
            continue;
        const auto origin = QFileInfo(root + "/app").canonicalFilePath();
        const auto file = entry.canonicalFilePath();
        if (origin.isEmpty() || !file.startsWith(origin + "/"))
            break;
        const auto parts = file.mid(origin.size() + 1).split('/');
        static const QRegularExpression safe(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,254}\z)");
        if (parts.size() != 8 || parts[4] != "export" || parts[5] != "share" ||
            parts[6] != "applications" || parts[7] != entry.fileName() ||
            !safe.match(parts[0]).hasMatch() || !safe.match(parts[1]).hasMatch() ||
            !safe.match(parts[2]).hasMatch())
            break;
        if (!QFileInfo(tools.flatpak).isExecutable())
            return unsupported("Flatpak is unavailable.");
        const bool user = root == userRoot;
        return {user ? "Flatpak · current user" : "Flatpak · system",
                user ? "--user" : "--system",
                "app/" + parts.mid(0, 3).join('/'),
                {}};
    }
    return unsupported("Use this app’s original installer. No managed package was identified.");
}

void AppRemoval::update(QString next, QString detail, int value) {
    phase = std::move(next);
    status = std::move(detail);
    percent = value;
    emit changed();
}

void AppRemoval::dismiss() {
    if (phase == "checking" || phase == "removing")
        return;
    selected.clear();
    title.clear();
    launcher.clear();
    package.clear();
    provider.clear();
    scope.clear();
    update("idle", {});
}

void AppRemoval::fail(const QString &detail) {
    update("error", detail);
    emit rescan();
}

void AppRemoval::prepare(const QString &id, const QString &name, const QString &path) {
    if (phase != "idle")
        return;
    selected = id;
    title = name;
    launcher = path;
    const auto target = identify(launcher);
    if (!target.reason.isEmpty())
        return fail(target.reason);
    provider = target.source;
    scope = target.scope;
    package = target.ref;
    update("checking", "Checking the package and its dependencies…");
    resolve(false);
}

void AppRemoval::confirm() {
    if (phase != "confirm")
        return;
    update("removing", "Rechecking the selected package…", 0);
    resolve(true);
}

void AppRemoval::resolve(bool approved) {
    const auto target = identify(launcher);
    if (!target.reason.isEmpty() || target.source != provider || target.scope != scope ||
        (!scope.isEmpty() && target.ref != package))
        return fail("The selected application changed. Refresh the list before trying again.");

    const auto ready = [this, approved](int code, const QString &output) {
        if (code != 0 || output != package) {
            if (scope.isEmpty() && output.contains("depend", Qt::CaseInsensitive))
                return fail("Another package depends on this application. No packages were removed.");
            return fail("Could not verify a single removable package. Refresh the list and try again.");
        }
        if (approved)
            return removePackage();
        update("confirm", "Uninstall this package?");
    };
    if (!scope.isEmpty())
        return run(tools.flatpak, {"info", scope, "--show-ref", package}, ready);

    run(tools.pacman, {"-Qqo", "--", launcher}, [this, approved, ready](int code, const QString &owner) {
        static const QRegularExpression valid(R"(\A[a-z0-9_+@][a-z0-9_+.@-]{0,254}\z)");
        if (code != 0 || !valid.match(owner).hasMatch())
            return fail("Pacman does not own this launcher. Use the original installer.");
        if (protectedPackage(owner))
            return fail(
                "This package provides a system or desktop component and cannot be removed here.");
        if (approved && owner != package)
            return fail("The launcher is now owned by a different package. Please check again.");
        package = owner;
        run(tools.pacman, {"-R", "--print", "--print-format", "%n", "--", package}, ready);
    });
}

void AppRemoval::removePackage() {
    // The dry run must resolve to exactly the confirmed target. No cascading,
    // forced dependency removal, runtime cleanup or user-data deletion.
    update("removing",
           scope == "--user" ? "Removing the application…"
                             : "Waiting for authorization and removing the application…",
           25);
    auto finished = [this](int code, const QString &output) {
        if (code == 0)
            return verify();
        if (code == 126 || code == 127 || output.contains("not authorized", Qt::CaseInsensitive) ||
            output.contains("cancelled", Qt::CaseInsensitive))
            return fail("Authorization was cancelled or denied.");
        if (output.contains("lock", Qt::CaseInsensitive))
            return fail("The package manager is busy. Wait for other installations to finish.");
        if (output.contains("depend", Qt::CaseInsensitive))
            return fail("Another package requires this application. Check the dependencies.");
        fail("The package manager could not remove this app. Close the app and try again.");
    };
    if (!scope.isEmpty())
        return run(
            tools.flatpak,
            {"uninstall", scope, "--app", "--noninteractive", "--assumeyes", "--no-related", package},
            finished, true);
    run(tools.pkexec, {"--disable-internal-agent", tools.pacman, "-R", "--noconfirm", "--", package},
        finished, true);
}

void AppRemoval::verify() {
    update("removing", "Verifying removal…", 90);
    auto finished = [this](int code, const QString &) {
        if (code != 1 || QFileInfo::exists(launcher))
            return fail("Could not verify removal. The list has been refreshed. Check the package "
                        "before retrying.");
        update("success", title + " was uninstalled.", 100);
        emit rescan();
    };
    if (scope.isEmpty())
        return run(tools.pacman, {"-Qq", "--", package}, finished);
    run(tools.flatpak, {"info", scope, "--show-ref", package}, finished);
}

// Queries have a deadline. An authorized transaction must run to completion,
// including slow package hooks, even when the operator changes settings pages.
void AppRemoval::run(const QString &program, const QStringList &args, Done done, bool transaction) {
    auto *process = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    env.remove("LUMA_CONTROL");
    env.remove("LUMA_PREVIEW_FD");
    process->setProcessEnvironment(env);
    process->setStandardInputFile(QProcess::nullDevice());
    auto drain = [this, process, transaction] {
        auto output = process->property("out").toByteArray();
        auto errors = process->property("err").toByteArray();
        const auto chunk = process->readAllStandardOutput();
        output = (output + chunk).right(16384);
        errors = (errors + process->readAllStandardError()).right(8192);
        process->setProperty("out", output);
        process->setProperty("err", errors);
        if (!transaction || phase != "removing")
            return;
        // Milestones come from the tool's output. No clock-based progress.
        if (percent < 80 && output.contains("post-transaction hooks"))
            update("removing", "Finishing package hooks…", 80);
        else if (percent < 50 && (output.contains("removing ") || output.contains("Uninstalling")))
            update("removing", "Removing application files…", 50);
    };
    connect(process, &QProcess::readyReadStandardOutput, this, drain);
    connect(process, &QProcess::readyReadStandardError, this, drain);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            fail("Could not start the package manager. Check that it is installed.");
        }
    });
    connect(
        process, &QProcess::finished, this,
        [this, process, drain, done](int code, QProcess::ExitStatus exit) {
            drain();
            process->deleteLater();
            if (exit != QProcess::NormalExit)
                return fail("The package manager stopped before the operation could be verified.");
            done(
                code,
                QString::fromUtf8(process->property(code == 0 ? "out" : "err").toByteArray()).trimmed());
        });
    if (!transaction)
        QTimer::singleShot(15000, process, [process] {
            if (process->state() != QProcess::NotRunning)
                process->kill();
        });
    process->start(program, args);
}
