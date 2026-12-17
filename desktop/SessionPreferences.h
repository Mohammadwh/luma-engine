#pragma once
#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantMap>

// Private preferences are deliberately separate from portable theme files.
class SessionPreferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString displayName READ displayName NOTIFY changed)
    Q_PROPERTY(bool anonymous READ anonymous NOTIFY changed)
    Q_PROPERTY(bool monogram READ monogram NOTIFY changed)
    Q_PROPERTY(bool capture READ capture NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY notice)
  public:
    explicit SessionPreferences(QObject *parent = nullptr);
    QString displayName() const { return name; }
    bool anonymous() const { return hide; }
    bool monogram() const { return initials; }
    bool capture() const { return record; }
    QString message() const { return last; }
    Q_INVOKABLE bool setName(const QString &value);
    Q_INVOKABLE bool setAnonymous(bool enabled) { return save("anonymous", enabled); }
    Q_INVOKABLE bool setMonogram(bool enabled) { return save("monogram", enabled); }
    Q_INVOKABLE bool setCapture(bool enabled) { return save("capture", enabled); }
    Q_INVOKABLE QVariantMap resources() const;
    Q_INVOKABLE void openHome();
    Q_INVOKABLE void testBanner();
    Q_INVOKABLE void clearNotice() { report({}); }
  signals:
    void changed();
    void notice();
  private:
    bool save(const QString &key, const QVariant &value);
    void report(const QString &text);
    void read();
    QString path, name, last;
    bool hide = false, initials = false, record = true;
    QFileSystemWatcher watcher;
};
