#pragma once

#include <QByteArray>
#include <QImage>

class SceneTexture {
public:
    // Decode the visible region of the first image's top mip. Never load paths
    // or execute shaders referenced by the containing project.
    static QImage decode(const QByteArray &bytes);
};
