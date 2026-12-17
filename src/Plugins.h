#pragma once
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

// Manifest-only widgets. Neither executable paths nor arbitrary QML are accepted.
class Plugins final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString directory READ directory CONSTANT)
  public:
    explicit Plugins(const QString &directory, QObject *parent = nullptr);

    QVariantList items() const { return m_items; }
    QString error() const { return m_error; }
    QString directory() const { return m_directory; }

    Q_INVOKABLE bool setEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void reload();
    Q_INVOKABLE QString render(const QString &id, const QVariantMap &runtime,
                               const QVariantMap &values) const;
    Q_INVOKABLE QVariantList renderEnabled(const QVariantMap &runtime, const QVariantMap &values) const;

  signals:
    void changed();

  private:
    void publish(const QVariantList &items, const QString &error);
    const QString m_directory;
    const QString m_statePath;
    QVariantList m_items;
    QString m_error;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
};
