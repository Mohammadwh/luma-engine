#pragma once

#include <QHash>
#include <QVariantList>

class AppCatalog {
  public:
    AppCatalog();
    QVariantList apps() const { return entries; }
    bool launch(const QString &id) const;
    bool available(const QString &id) const;
    QString windowIcon(const QString &appId);
    QString taskForWindow(const QString &appId) const;
    QStringList notificationTargets(const QString &entry,const QString &name) const;
    QString taskForLauncher(const QString &id) const;
    QVariantMap taskInfo(const QString &id) const { return taskItems.value(id); }
    int battery() const;

  private:
    QVariantList entries;
    QHash<QString, QString> desktopIds;
    QHash<QString, QString> programs;
    QHash<QString, QString> folders;
    QHash<QString, QVariantMap> taskItems;
    QHash<QString, QString> windowTasks, launcherTasks, fallbackIcons;
    void indexTasks(const QHash<QString, QString> &executables, const QHash<QString, QString> &classes);
    bool privatePreview = false;
};
