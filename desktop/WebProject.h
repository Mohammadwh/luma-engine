#pragma once

#include "SteamProject.h"
#include <QSet>

// Only paths inside one local web wallpaper are exposed to its renderer.
// No JavaScript or HTML is evaluated during discovery.
class WebProject {
    static constexpr qint64 MiB = 1024 * 1024;

    static bool validRoot(const QString &root) {
        if (!QDir::isAbsolutePath(root) || root == "/" || root.contains(QChar::Null)
            || root == QDir::homePath() || root == QFileInfo(QDir::homePath()).canonicalFilePath())
            return false;
        return QFileInfo(root).canonicalFilePath() == root;
    }

    static QVariantMap row(const QString &root, const QString &path, const QJsonObject &project = {}) {
        auto name = project["title"].toString().simplified().left(160);
        if (name.isEmpty()) name = QFileInfo(path).completeBaseName();
        static const QRegularExpression numeric(QStringLiteral(R"(\A[1-9][0-9]{0,19}\z)"));
        auto id = project.isEmpty() ? QString() : QFileInfo(root).fileName();
        if (!numeric.match(id).hasMatch()) id = project["workshopid"].toVariant().toString();
        if (!numeric.match(id).hasMatch()) id.clear();
        const auto workshop = id.isEmpty() ? QUrl()
            : QUrl("https://steamcommunity.com/sharedfiles/filedetails/?id=" + id);
        return {{"url", QUrl::fromLocalFile(path)}, {"root", root}, {"name", name},
                {"live", true}, {"web", true}, {"source", "web"},
                {"thumb", SteamProject::poster(asset(root, project["preview"].toString()))},
                {"author", project["author"].toString().simplified().left(96)},
                {"steamId", id}, {"workshop", workshop}};
    }

public:
    static bool isHtml(const QString &path) {
        return path.endsWith(".html", Qt::CaseInsensitive) || path.endsWith(".htm", Qt::CaseInsensitive);
    }

    // Accept decoded relative paths only. SteamProject::fileIn checks each
    // path component for symlinks and the final file for canonical containment.
    static QString asset(const QString &root, const QString &relative) {
        static const QSet<QString> extensions{
            "html", "htm", "css", "js", "mjs", "json", "wasm", "glsl", "vert", "frag", "gltf", "glb",
            "png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "ico", "avif", "woff", "woff2", "ttf", "otf",
            "mp3", "ogg", "wav", "flac", "opus", "m4a", "mp4", "webm", "ogv"
        };
        if (relative.isEmpty() || relative.size() > 4096 || relative.startsWith('.')
            || relative.contains("/.") || relative.contains("\\.") || relative.contains('?')
            || relative.contains('#') || !extensions.contains(QFileInfo(relative).suffix().toLower())
            || !validRoot(root))
            return {};
        const auto path = SteamProject::fileIn(root, relative);
        if (path.isEmpty() || QFileInfo(path).size() > (isHtml(path) ? 16 : 128) * MiB) return {};
        return path;
    }

    static QVariantMap fromProject(const QString &root) {
        QFile file(asset(root, "project.json"));
        if (file.fileName().isEmpty() || file.size() > MiB || !file.open(QIODevice::ReadOnly)) return {};
        const auto data = file.read(MiB + 1);
        if (data.size() > MiB) return {};
        const auto project = QJsonDocument::fromJson(data).object();
        if (project["type"].toString().compare("web", Qt::CaseInsensitive)) return {};
        const auto path = asset(root, project["file"].toString());
        if (!isHtml(path)) return {};
        return row(root, path, project);
    }

    static QVariantMap fromFile(const QUrl &url) {
        if (!url.isValid() || !SteamProject::local(url)) return {};
        const auto path = url.toLocalFile();
        const QFileInfo info(path);
        if (info.canonicalFilePath() != path) return {};
        if (info.fileName() == "project.json") return fromProject(info.absolutePath());
        if (!isHtml(path) || asset(info.absolutePath(), info.fileName()) != path) return {};

        // A project's declared entry point is authoritative. Never promote
        // a scene's help page or an executable project's HTML to a wallpaper.
        auto dir = info.absoluteDir();
        for (int depth = 0; depth < 6 && validRoot(dir.path()); ++depth) {
            const QFileInfo manifest(dir.filePath("project.json"));
            if (manifest.exists() || manifest.isSymLink()) {
                const auto project = fromProject(dir.path());
                return project.value("url").toUrl() == url ? project : QVariantMap{};
            }
            if (!dir.cdUp()) break;
        }
        return row(info.absolutePath(), path);
    }
};
