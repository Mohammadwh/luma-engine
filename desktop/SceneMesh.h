#pragma once

#include <QJsonArray>
#include <QString>

class SceneArchive;

class SceneMesh {
public:
    // Static, indexed triangles in right-handed model space. Buffer strings
    // contain little-endian float32 attributes or uint32 indices in base64.
    // Resolve material paths only through the same project's SceneArchive.
    static QJsonArray load(const SceneArchive &archive, const QString &path,
                           QString *error = nullptr, qint64 maxBytes = 32 * 1024 * 1024, int skin = 0);
};
