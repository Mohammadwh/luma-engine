#pragma once

#include "WebProject.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QSettings>
#include <QStandardPaths>

// Applying a page is a local, explicit trust decision. Neither importing a
// profile nor listing Steam subscriptions grants consent to run JavaScript.
namespace WebAccess {
inline QString base() {
#ifdef LUMA_QML_DIR
    return QStringLiteral(LUMA_QML_DIR "/interactive/");
#else
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../share/luma/desktop/interactive") + "/";
#endif
}

inline bool bundled(const QString &path) {
    return path == base()+"tidal-glass/index.html" || path == base()+"ember-dunes/index.html";
}

inline QString config() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma/interactive.ini";
}

inline QByteArray digest(const QByteArray &data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

inline bool approved(const QUrl &url, bool grant = false) {
    const auto path = url.toLocalFile();
    if (!WebProject::isHtml(path) || WebProject::fromFile(url).isEmpty()) return false;
    if (bundled(path)) return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto hash = digest(file.read(16 * 1024 * 1024 + 1));
    const auto key = "approved/" + QString::fromLatin1(digest(url.toEncoded()));
    QSettings state(config(), QSettings::IniFormat);
    if (grant) {
        state.setValue(key, hash);
        state.sync();
    }
    return state.status() == QSettings::NoError && state.value(key).toByteArray() == hash;
}

inline QVariantMap item(const QUrl &url) {
    auto row = WebProject::fromFile(url);
    if (!row.isEmpty() && bundled(url.toLocalFile())) {
        row["name"] = url.toLocalFile().contains("/tidal-glass/") ? "Tidal Glass" : "Ember Dunes";
        row["author"] = "Luma";
        row["thumb"] = url.resolved(QUrl("preview.webp"));
    }
    return row;
}

inline QVariantList builtins() {
    QVariantList items;
    for (const auto &id : {"tidal-glass", "ember-dunes"}) {
        const auto row = item(QUrl::fromLocalFile(base()+id+"/index.html"));
        if (!row.isEmpty()) items << row;
    }
    return items;
}
}
