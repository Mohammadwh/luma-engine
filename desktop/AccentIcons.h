#pragma once

#include <QCache>
#include <QDir>
#include <QIcon>
#include <QMutex>
#include <QQuickImageProvider>
#include <QVariantMap>

class AccentIcons final : public QQuickImageProvider {
  public:
    explicit AccentIcons(const QDir &icons);
    QVariantMap sources() const { return aliases; }
    QIcon windowIcon(const QString &name, const QString &accent);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

  private:
    QHash<QString, QByteArray> originals;
    QVariantMap aliases;
    QMutex mutex;
    QCache<QString, QImage> cache{4 * 1024 * 1024};
};
