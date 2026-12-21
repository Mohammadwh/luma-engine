#pragma once

#include <QCache>
#include <QDir>
#include <QIcon>
#include <QMutex>
#include <QQuickImageProvider>
#include <QVariantMap>

class QQmlEngine;

class AccentIcons final : public QQuickImageProvider {
  public:
    explicit AccentIcons(const QDir &icons);
    static AccentIcons *install(QQmlEngine *engine, const QDir &icons);
    QVariantMap sources() const { return aliases; }
    QIcon windowIcon(const QString &name, const QString &accent, int pack = 1,
                     const QString &custom = {});
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

  private:
    QHash<QString, QByteArray> originals;
    QHash<QString, QByteArray> fluent;
    QVariantMap aliases;
    QVariantMap lineKeys;
    QMutex mutex;
    QCache<QString, QImage> cache{4 * 1024 * 1024};
};
