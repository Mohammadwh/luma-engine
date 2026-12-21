#pragma once

#include <QJsonObject>

class SceneArchive;

namespace SceneGpu {
// Empty with no error delegates to the native 2D renderer. Returned data is
// self-contained: no project filenames, scripts or external URLs are exposed.
QJsonObject load(const SceneArchive &archive, const QJsonObject &document,
                 int *skipped, QString *error);
}
