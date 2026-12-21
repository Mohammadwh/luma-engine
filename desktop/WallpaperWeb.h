#pragma once
#include <QVariantMap>
#include <QQuickWebEngineProfile>
#include <QWebEngineUrlSchemeHandler>
#include "SceneSurface.h"

// Separate profiles keep an offline wallpaper and the public Workshop browser
// isolated. Chromium is initialized lazily when a view actually needs it.
class WallpaperWeb final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickWebEngineProfile *local READ local CONSTANT)
    Q_PROPERTY(QQuickWebEngineProfile *workshop READ workshop CONSTANT)
public:
    static void initialize();
    QQuickWebEngineProfile *local();
    QQuickWebEngineProfile *workshop();
    Q_INVOKABLE QUrl openScene(SceneSurface *surface);
    Q_INVOKABLE QUrl open(const QUrl &file, bool preview);
    Q_INVOKABLE QVariantMap defaults(const QUrl &document) const;
    Q_INVOKABLE void close(const QUrl &document);
private:
    class Handler;
    Handler *handler = nullptr;
    QQuickWebEngineProfile *offline = nullptr, *online = nullptr;
};
