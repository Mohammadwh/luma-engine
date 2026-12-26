#pragma once

#include <QObject>
#include <QStringList>
#include <functional>

// One immutable launcher selection per confirmation. The UI never supplies a
// package name, path, command line or installation scope.
class AppRemoval final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString appId READ appId NOTIFY changed)
    Q_PROPERTY(QString appName READ appName NOTIFY changed)
    Q_PROPERTY(QString packageName READ packageName NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
  public:
    explicit AppRemoval(QObject *parent = nullptr) : QObject(parent) {}
    QString state() const { return phase; }
    QString appId() const { return selected; }
    QString appName() const { return title; }
    QString packageName() const { return package; }
    QString source() const { return provider; }
    QString message() const { return status; }
    int progress() const { return percent; }
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void dismiss();
  signals:
    void changed();
    void rescan();

  private:
    friend class SettingsApps;
    friend class SettingsAppsTest;
    struct Tools {
        QString pacman = "/usr/bin/pacman", pkexec = "/usr/bin/pkexec", flatpak = "/usr/bin/flatpak";
        QString applications = "/usr/share/applications";
        QString systemFlatpak = "/var/lib/flatpak";
    } tools;
    struct Target {
        QString source, scope, ref, reason;
    };
    Target identify(const QString &path) const;
    void prepare(const QString &id, const QString &name, const QString &path);
    void resolve(bool approved);
    void removePackage();
    void verify();
    void update(QString next, QString detail, int value = -1);
    void fail(const QString &detail);
    using Done = std::function<void(int, const QString &)>;
    void run(const QString &program, const QStringList &args, Done done, bool transaction = false);
    QString phase = "idle", selected, title, launcher, package, provider, scope, status;
    int percent = -1;
};
