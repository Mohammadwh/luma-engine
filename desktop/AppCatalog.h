#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QVariantList>

class AppCatalog {
  public:
    AppCatalog();
    QVariantList apps() const { return entries; }
    bool launch(const QString &id) const;
    bool available(const QString &id) const;
    QString desktopFile(const QString &id) const {
        return id.startsWith("app:") ? desktopFiles.value(desktopIds.value(id)) : QString();
    }
    QString windowIcon(const QString &appId);
    QString taskForWindow(const QString &appId) const;
    QStringList notificationTargets(const QString &entry,const QString &name) const;
    QString taskForLauncher(const QString &id) const;
    QVariantMap taskInfo(const QString &id) const { return taskItems.value(id); }
    int battery() const;

  private:
    friend class LiveAppCatalog;
    QVariantList entries;
    QHash<QString, QString> desktopIds, desktopFiles;
    QSet<QString> watched;
    QHash<QString, QString> programs;
    QHash<QString, QString> folders;
    QHash<QString, QVariantMap> taskItems;
    QHash<QString, QString> windowTasks, launcherTasks, fallbackIcons;
    void indexTasks(const QHash<QString, QString> &executables, const QHash<QString, QString> &classes);
    bool privatePreview = false;
};

// Only the shell and the opened Apps page need a live index. The current
// snapshot stays readable while a package transaction is being indexed.
class LiveAppCatalog final : public QObject {
    Q_OBJECT
  public:
    explicit LiveAppCatalog(QObject *parent = nullptr);
    AppCatalog current;
    void refresh();
  signals:
    void changed();
  private:
    void watchPaths();
    QFileSystemWatcher watcher;
    QTimer debounce;
    bool scanning = false, pending = false;
};
