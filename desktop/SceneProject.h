#pragma once

#include "SteamProject.h"

// Inspect only small metadata here. Archive indexing and image decoding run
// when the user previews a scene, never while a gallery is being enumerated.
namespace SceneProject {
inline bool supported(const QString &path) {
    return path.endsWith(".pkg", Qt::CaseInsensitive) ||
           path.endsWith("/scene.json", Qt::CaseInsensitive);
}

inline QVariantMap item(const QUrl &url) {
    if (!url.isValid() || !SteamProject::local(url)) return {};
    const QFileInfo file(url.toLocalFile());
    const auto dir = file.absolutePath();
    if (dir == "/" || file.canonicalFilePath() != url.toLocalFile()) return {};
    const bool manifest = file.fileName() == "project.json";
    QString path = file.absoluteFilePath(), title, author;
    QUrl thumb;
    QString id;
    const auto metadata = SteamProject::fileIn(dir, "project.json");
    if (manifest && metadata.isEmpty()) return {};
    if (!metadata.isEmpty()) {
        QFile json(metadata);
        if (json.size() > 1024*1024 || !json.open(QFile::ReadOnly)) return {};
        const auto doc = QJsonDocument::fromJson(json.read(1024*1024)).object();
        if (doc["type"].toString().compare("scene",Qt::CaseInsensitive) != 0) return {};
        auto entry = doc["file"].toString("scene.json");
        if (entry.startsWith("./")) entry.remove(0,2);
        auto declared = SteamProject::fileIn(dir, entry);
        // Workshop manifests usually name the unpacked entry point even
        // when Steam delivers just scene.pkg alongside project.json.
        if (declared.isEmpty() && entry.compare("scene.json", Qt::CaseInsensitive) == 0)
            declared = SteamProject::fileIn(dir, "scene.pkg");
        if (manifest) path = declared;
        else if (declared != path && file.fileName() != "scene.pkg") return {};
        title = doc["title"].toString().simplified().left(160);
        author = doc["author"].toString().simplified().left(96);
        thumb = SteamProject::poster(SteamProject::fileIn(dir,doc["preview"].toString()));
        static const QRegularExpression digits(QStringLiteral(R"(\A[1-9][0-9]{0,19}\z)"));
        id = QFileInfo(dir).fileName();
        if (!digits.match(id).hasMatch()) id = doc["workshopid"].toVariant().toString();
        if (!digits.match(id).hasMatch()) id.clear();
    }
    const QFileInfo target(path);
    if (!supported(path) || !target.isFile() || target.isSymLink() || !target.isReadable() ||
        target.size() <= 0 || target.canonicalFilePath() != path) return {};
    if (title.isEmpty()) title = target.completeBaseName() == "scene" ?
        QFileInfo(dir).fileName() : target.completeBaseName();
    const auto link = id.isEmpty() ? QUrl() : QUrl("https://steamcommunity.com/sharedfiles/filedetails/?id=" + id);
    return {{"url",QUrl::fromLocalFile(path)}, {"live",true}, {"scene",true}, {"source","scene"},
            {"name",title}, {"author",author}, {"steamId",id}, {"workshop",link}, {"thumb",thumb}};
}
}
