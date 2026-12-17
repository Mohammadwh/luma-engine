#pragma once
#include <QObject>
#include <QVariantMap>

// Coordinates are logical pixels, independent of the compositor or display scale.
class Layout final : public QObject {
    Q_OBJECT
  public:
    using QObject::QObject;
    Q_INVOKABLE QVariantMap plan(const QVariantMap &values, int width, int height) const;
};
