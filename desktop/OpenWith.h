#pragma once

#include <QObject>
#include <QSet>
#include <QVariantList>

class OpenWith final : public QObject {
    Q_OBJECT

  public:
    explicit OpenWith(QObject *parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE QVariantList applications(const QString &path);
    Q_INVOKABLE QVariantList allApplications(const QString &path);
    Q_INVOKABLE bool launch(const QString &path, const QString &id) const;

  private:
    QVariantList choices(const QString &path, bool includeOthers);
    QString selectedPath;
    QSet<QString> offered;
};
