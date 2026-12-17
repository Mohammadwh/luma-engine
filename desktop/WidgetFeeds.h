#pragma once
#include <QHash>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QVariantMap>
#include <functional>

// Approved endpoints live outside appearance profiles. Only visible desktop
// faces call refresh(), and all faces share one request cache.
class WidgetFeeds final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    explicit WidgetFeeds(QObject *parent = nullptr);
    int revision() const { return version; }
    Q_INVOKABLE bool allowed(const QString &kind, const QString &source);
    Q_INVOKABLE bool approve(const QString &kind, const QString &source, bool enable);
    Q_INVOKABLE void refresh(const QString &kind, const QString &source);
    Q_INVOKABLE QVariantMap snapshot(const QString &kind, const QString &source) const;
signals:
    void changed();
private:
    friend class WidgetFeedsTest;
    struct Entry {
        QVariantMap data;
        qint64 next = 0;
        quint64 job = 0;
    };
    void load(const QString &key, quint64 job, const QUrl &url,
              std::function<void(const QByteArray &)> handle);
    void finish(const QString &key, const QVariantMap &data);
    static QUrl weatherUrl(const QByteArray &geo, QString *name);
    static QVariantMap forecast(const QByteArray &data, const QString &place);
    static QStringList headlines(const QByteArray &data);
    static QString token(const QString &kind, const QString &source);
    QSettings permissions;
    QHash<QString,Entry> cache;
    QNetworkAccessManager network;
    int version = 0;
    quint64 sequence = 0;
};
