#pragma once
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

namespace AppDefaults {
inline QString path() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma-mimeapps.list";
}

inline bool active() {
    return qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") != 1 &&
           qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(':').value(0).compare("Luma",Qt::CaseInsensitive) == 0;
}

// Luma's own image viewer otherwise intercepts images before they reach XDG.
// Ask GIO to resolve user overrides, avoiding shell expansion or direct execution
// of command lines found in the user's configuration.
inline bool open(const QFileInfo &file) {
    if (!active() || file.isSymLink() || (!file.isDir() && file.isExecutable()) ||
        file.suffix().compare("desktop",Qt::CaseInsensitive) == 0 ||
        !QFileInfo("/usr/bin/gio").isExecutable()) return false;
    QFile config(path());
    if (!config.open(QIODevice::ReadOnly) || config.size() > 1024*1024) return false;
    const auto type = file.isDir() ? QByteArrayLiteral("inode/directory") :
        QMimeDatabase().mimeTypeForFile(file,QMimeDatabase::MatchExtension).name().toUtf8();
    bool defaults = false;
    while (!config.atEnd()) {
        const auto line = config.readLine().trimmed();
        if (line.startsWith('[')) defaults = line == "[Default Applications]";
        if (!defaults || !line.startsWith(type+'=')) continue;
        const auto id = line.mid(type.size()+1).split(';').first();
        if (id.isEmpty() || id=="luma-files.desktop" || id=="luma-photos.desktop") return false;
        auto env = QProcessEnvironment::systemEnvironment();
        for (const auto *key : {"QT_WAYLAND_SHELL_INTEGRATION","LUMA_CONTROL","LUMA_NATIVE_SESSION",
                                "LUMA_SETTINGS_PAGE","FONTCONFIG_FILE","GTK_THEME","QT_QPA_PLATFORM"})
            env.remove(key);
        QProcess child;
        child.setProcessEnvironment(env);
        child.setProgram("/usr/bin/gio");
        child.setArguments({"open",QUrl::fromLocalFile(file.absoluteFilePath()).toString(QUrl::FullyEncoded)});
        return child.startDetached();
    }
    return false;
}
}
