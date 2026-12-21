#pragma once

#include "IconNames.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

// Profiles contain a local content ID. In particular, an imported profile
// must never be able to make an image provider open an arbitrary path.
namespace CustomIconPack {
inline bool validId(const QString &id) {
    static const QRegularExpression slug(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    return id.size() == 64 && slug.match(id).hasMatch();
}

inline QString root() {
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir::isAbsolutePath(data) ? QDir(data).filePath("luma/icon-packs") : QString();
}

inline QString directory(const QString &id) {
    if (!validId(id)) return {};
    const auto base = root();
    if (base.isEmpty() || QFileInfo(base).isSymLink()) return {};
    const QFileInfo dir(base + "/" + id);
    return dir.isDir() && !dir.isSymLink() ? dir.filePath() : QString();
}

inline QString iconPath(const QString &id, const QString &name) {
    if (!lumaIconNames().contains(name)) return {};
    const auto dir = directory(id);
    if (dir.isEmpty()) return {};
    const QFileInfo file(dir + "/" + name + ".png");
    return file.isFile() && !file.isSymLink() && file.size() > 0 && file.size() <= 1024 * 1024
        ? file.filePath() : QString();
}
} // namespace CustomIconPack
