#pragma once

#include "AppCatalog.h"
#include "AppRemoval.h"
#include <QObject>
#include <QStringList>
#include <memory>

// Only constructed on demand. Opening a different settings page must not
// enumerate launchers or read the user's file associations.
class SettingsApps final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList applications READ applications NOTIFY changed)
    Q_PROPERTY(bool editable READ editable CONSTANT)
    Q_PROPERTY(AppRemoval *removal READ removal CONSTANT)

  public:
    explicit SettingsApps(QObject *parent = nullptr) : QObject(parent) {
        connect(&job, &AppRemoval::rescan, this, &SettingsApps::refresh);
    }
    AppRemoval *removal() { return &job; }
    Q_INVOKABLE void prepareUninstall(const QString &id);
    QVariantList applications() const { return entries; }
    bool editable() const;
    Q_INVOKABLE QVariantMap findDefaults(const QString &query, int limit);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool launch(const QString &id) const;
    // Empty result means the new selection was verified.
    Q_INVOKABLE QString setDefault(const QString &type, const QString &desktopId);

  signals:
    void changed();

  private:
    AppRemoval job{this};
    void indexHandlers();
    void publishApps();
    LiveAppCatalog *liveApps = nullptr;
    QVariantList entries;
    QStringList types;
    QHash<QString,QStringList> supported;
    QHash<QString,QString> labels;
};
