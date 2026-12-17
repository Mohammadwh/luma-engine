#include "FileManagerService.h"

#include <QCoreApplication>
#include <QDBusError>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <utility>
#include <QProcess>
#include <QUrl>

namespace {
constexpr auto service = "org.freedesktop.FileManager1";
constexpr auto path = "/org/freedesktop/FileManager1";

QString localPath(const QString &target, bool urlsOnly) {
    if (target.isEmpty())
        return {};
    QString decoded;
    const QUrl url(target, QUrl::StrictMode);
    if (!urlsOnly && (QDir::isAbsolutePath(target) || url.scheme().isEmpty())) {
        // Literal paths may contain percent signs, '#' or '?'.
        decoded = QFileInfo(target).absoluteFilePath();
    } else {
        if (!url.isValid() || !url.isLocalFile() || url.hasQuery() || url.hasFragment() ||
            (!url.authority().isEmpty() && url.authority() != "localhost"))
            return {};
        decoded = url.path(QUrl::FullyDecoded);
    }
    if (!QDir::isAbsolutePath(decoded) || decoded.contains(QChar::Null))
        return {};
    return QDir::cleanPath(decoded);
}
} // namespace

FileManagerService::FileManagerService(QDBusConnection connection, Launcher launch)
    : bus(std::move(connection)), launcher(std::move(launch)) {}

bool FileManagerService::publish() {
    if (registered)
        return true;
    if (!bus.isConnected() || !bus.registerObject(path, this, QDBusConnection::ExportAllSlots))
        return false;
    // registerService neither queues nor replaces another desktop's owner.
    registered = bus.registerService(service);
    if (!registered)
        bus.unregisterObject(path);
    return registered;
}

FileManagerService::~FileManagerService() {
    if (registered) {
        bus.unregisterService(service);
        bus.unregisterObject(path);
    }
}

QList<QStringList> FileManagerService::requests(const QString &mode, const QStringList &targets,
                                                bool urlsOnly) {
    if (targets.size() > 256 || (mode != "--files" && mode != "--show-items" &&
                                mode != "--show-properties"))
        return {};
    QList<QStringList> groups;
    QHash<QString, int> folders;
    QSet<QString> seen;
    for (const QString &target : targets) {
        const auto local = localPath(target, urlsOnly);
        if (local.isEmpty())
            return {};
        if (seen.contains(local))
            continue;
        seen.insert(local);
        const QFileInfo item(local);
        if (mode == "--files" && (urlsOnly || item.isDir())) {
            groups.append(QStringList{"--files", local});
        } else if (mode == "--show-properties") {
            groups.append(QStringList{"--show-properties", local});
        } else {
            const QString parent = item.absolutePath();
            if (!folders.contains(parent)) {
                folders.insert(parent, groups.size());
                groups.append(QStringList{"--show-items"});
            }
            groups[folders.value(parent)].append(local);
        }
        if (groups.size() > 12)
            return {};
    }
    return groups;
}

bool FileManagerService::launchWindow(const QStringList &arguments) {
    return QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments, QDir::homePath());
}

void FileManagerService::open(const QString &mode, const QStringList &uris) {
    const auto groups = requests(mode, uris, true);
    if (groups.isEmpty()) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, "Expected a list of local file URIs");
        return;
    }
    for (const auto &arguments : groups) {
        if (!launcher(arguments)) {
            if (calledFromDBus())
                sendErrorReply(QDBusError::Failed, "Could not launch Luma Files");
            return;
        }
    }
}

void FileManagerService::ShowFolders(const QStringList &uris, const QString &) {
    open("--files", uris);
}

void FileManagerService::ShowItems(const QStringList &uris, const QString &) {
    open("--show-items", uris);
}

void FileManagerService::ShowItemProperties(const QStringList &uris, const QString &) {
    open("--show-properties", uris);
}
