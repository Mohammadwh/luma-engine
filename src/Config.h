#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

class Config final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString path READ path CONSTANT)
  public:
    explicit Config(const QString &path, QObject *parent = nullptr);

    QVariantMap values() const { return m_values; }
    QString error() const { return m_error; }
    QString path() const { return m_path; }
    static bool validate(const QString &path, QString *why = nullptr);

    Q_INVOKABLE bool apply(const QVariantMap &patch);
    Q_INVOKABLE bool reload();
    Q_INVOKABLE bool reset();

  signals:
    void changed();

  private:
    void rewatch();
    bool publish(const QVariantMap &values, const QString &error);
    bool update(const QVariantMap &patch, bool reset);
    bool accept(const QVariantMap &values, const QByteArray &source);

    const QString m_path;
    QVariantMap m_values;
    QString m_error;
    QByteArray m_seen;
    QFileSystemWatcher m_watch;
    QTimer m_timer;
};
