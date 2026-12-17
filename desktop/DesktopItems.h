#pragma once
#include <QFutureWatcher>
#include <QTimer>
#include <QVariantList>

class DesktopItems final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
  public:
    explicit DesktopItems(QObject *parent = nullptr);
    QVariantList entries() const { return items; }
    void setEnabled(bool enabled);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void open(const QString &name, bool reveal);
    Q_INVOKABLE bool copy(const QStringList &names, bool pathsOnly);

  signals:
    void changed();

  private:
    struct Listing {
        QString directory;
        QVariantList items;
    };
    static Listing scan();
    bool contains(const QString &name) const;
    QTimer timer;
    QFutureWatcher<Listing> job;
    QString directory;
    QVariantList items;
    bool enabled = false;
    bool scanning = false;
    quint64 generation = 0;
    quint64 started = 0;
};
