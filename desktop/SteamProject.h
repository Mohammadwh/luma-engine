#pragma once

#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QVariantMap>

// The gallery, saved items and portable profile exporter share the same
// definition of a local Wallpaper Engine project.
class SteamProject {
    static constexpr int maxDepth = 6;
    static constexpr int maxJson = 1024 * 1024;
public:
    // Revalidate a saved reference independently of the current folder choice.
    static QVariantMap forVideo(const QUrl &url) {
        if (!local(url)) return {};
        QDir parent = QFileInfo(url.toLocalFile()).absoluteDir();
        for (int level = 0; level < maxDepth; ++level) {
            if (QFileInfo::exists(parent.filePath("project.json"))) {
                const auto row = readProject(parent.absolutePath());
                if (row.value("url").toUrl() == url) return row;
            }
            if (!parent.cdUp()) break;
        }
        return {};
    }

    static bool workshopPath(const QString &path) {
        return path.contains("/workshop/content/431960/", Qt::CaseInsensitive);
    }

    static bool linkedVideo(const QString &path) {
        return (path.endsWith(".mp4", Qt::CaseInsensitive) || path.endsWith(".webm", Qt::CaseInsensitive))
            && (workshopPath(path) || !forVideo(QUrl::fromLocalFile(path)).isEmpty());
    }

    static bool local(const QUrl &url) {
        return url.isLocalFile() && url.authority().isEmpty() && !url.hasQuery() &&
               !url.hasFragment() && !url.path().contains(QChar::Null) && QDir::isAbsolutePath(url.toLocalFile());
    }

    // Project strings are untrusted. Check every path component, including
    // intermediate symlinks, before reading or exposing a local URL to QML.
    static QString fileIn(const QString &root, QString relative) {
        const auto parts = relative.replace('\\', '/').split('/');
        if (parts.size() > maxDepth || relative.contains(':') || relative.contains(QChar::Null)) return {};
        QString path = root;
        for (const auto &part : parts) {
            if (part.isEmpty() || part == "." || part == "..") return {};
            path += "/" + part;
            if (QFileInfo(path).isSymLink()) return {};
        }
        const QFileInfo file(path);
        if (!file.isFile() || !file.isReadable() || file.size() <= 0 || file.canonicalFilePath() != path)
            return {};
        return path;
    }

    static QUrl poster(const QString &path) {
        const QFileInfo file(path);
        if (path.isEmpty() || file.size() > 16 * 1024 * 1024) return {};
        auto format = file.suffix().toLower().toLatin1();
        if (format == "jpg") format = "jpeg";
        if (format != "jpeg" && format != "png" && format != "webp" && format != "gif") return {};
        QImageReader reader(path, format);
        reader.setAutoDetectImageFormat(false);
        if (!reader.canRead()) return {};
        const auto size = reader.size();
        if (size.isEmpty() || qint64(size.width()) * size.height() > 16000000) return {};
        return QUrl::fromLocalFile(path);
    }

    static QVariantMap readProject(const QString &root) {
        QFile metadata(fileIn(root, "project.json"));
        if (metadata.fileName().isEmpty() || !metadata.open(QIODevice::ReadOnly)) return {};
        const auto data = metadata.read(maxJson + 1);
        if (data.size() > maxJson) return {};
        const auto project = QJsonDocument::fromJson(data).object();
        if (project["type"].toString().compare("video", Qt::CaseInsensitive)) return {};
        const auto path = fileIn(root, project["file"].toString());
        const auto extension = QFileInfo(path).suffix().toLower();
        if (extension != "mp4" && extension != "webm") return {};
        QFile video(path);
        if (!video.open(QIODevice::ReadOnly)) return {};
        const auto header = video.read(12);
        if (extension == "mp4" ? header.mid(4, 4) != "ftyp" : !header.startsWith(QByteArray::fromHex("1a45dfa3")))
            return {};

        auto title = project["title"].toString().simplified().left(160);
        if (title.isEmpty()) title = QFileInfo(path).completeBaseName();
        static const QRegularExpression numeric(QStringLiteral(R"(\A[1-9][0-9]{0,19}\z)"));
        auto id = QFileInfo(root).fileName();
        if (!numeric.match(id).hasMatch()) id = project["workshopid"].toString();
        if (!numeric.match(id).hasMatch()) id.clear();
        const auto link = id.isEmpty() ? QUrl() : QUrl("https://steamcommunity.com/sharedfiles/filedetails/?id=" + id);
        return {{"name", title}, {"url", QUrl::fromLocalFile(path)}, {"live", true},
                {"thumb", poster(fileIn(root, project["preview"].toString()))},
                {"source", "steam"}, {"steamId", id}, {"workshop", link},
                {"author", project["author"].toString().simplified().left(96)}};
    }
};
