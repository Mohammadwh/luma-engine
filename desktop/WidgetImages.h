#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

// Image selection never writes a file. Only an explicit Convert in Settings
// creates an output. Neither the desktop nor a profile import triggers it.
class WidgetImages final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList formats READ formats CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  public:
    explicit WidgetImages(QObject *parent = nullptr) : QObject(parent) {}
    QStringList formats() const;
    bool busy() const { return working; }
    Q_INVOKABLE QVariantMap info(const QString &path) const;
    Q_INVOKABLE QVariantMap selectImage(const QUrl &file) const;
    Q_INVOKABLE void convert(const QString &path, int variant, const QUrl &folder);

  signals:
    void busyChanged();
    void finished(const QString &source, const QString &output, const QString &error);

  private:
    bool working = false;
};
