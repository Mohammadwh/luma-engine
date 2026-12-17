#pragma once

#include <QDebug>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QStringList>
#include <QThreadPool>

namespace Terminal {
// A configured terminal is one executable, including paths containing spaces.
// Never parse a command line or substitute a different program for a bad override.
inline QString program() {
    const auto requested = qEnvironmentVariable("LUMA_TERMINAL");
    if (!requested.isEmpty())
        return QStandardPaths::findExecutable(requested);

    for (const auto &name :
         {"luma-terminal", "kitty", "foot", "weston-terminal", "konsole", "alacritty", "ghostty", "wezterm"}) {
        const auto path = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!path.isEmpty())
            return path;
    }
    return {};
}

inline bool start(const QString &directory, const QString &path = program()) {
    if (path.isEmpty())
        return false;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("LUMA_CONTROL");
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    env.insert("PWD", directory);
    QProcess child;
    child.setProgram(path);
    // Restrict the font override to Luma's built-in Kitty shortcut. Keep
    // custom launchers, terminal settings on disk and other sessions intact.
    if (env.value("XDG_CURRENT_DESKTOP") == "Luma" && env.value("LUMA_TERMINAL").isEmpty() &&
        QFileInfo(path).fileName() == "kitty" &&
        !QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                               "fonts/Luma/CascadiaMono.ttf").isEmpty()) {
        child.setArguments({"-o", "font_family=Cascadia Mono"});
    }
    child.setWorkingDirectory(directory);
    child.setProcessEnvironment(env);
    return child.startDetached();
}

// Keep the detached process startup handshake off the shell and Files event loops.
inline bool queue(const QString &directory) {
    const auto path = program();
    if (path.isEmpty())
        return false;
    QThreadPool::globalInstance()->start([directory, path] {
        if (!start(directory, path))
            qWarning() << "Could not start the selected terminal.";
    });
    return true;
}
} // namespace Terminal
