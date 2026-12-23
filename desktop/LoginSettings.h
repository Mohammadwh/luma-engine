#pragma once
#include <QObject>
#include <QVariantMap>

class LoginSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool owner READ owner NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit LoginSettings(QObject *parent = nullptr);
    void refreshSpotlight() const;
    bool available() const;
    bool active() const;
    bool owner() const;
    bool busy() const { return working; }
    QString message() const { return feedback; }
    Q_INVOKABLE void apply(const QVariantMap &settings);
    Q_INVOKABLE void sync(const QVariantMap &settings);
    Q_INVOKABLE void restore();

signals:
    void changed();

private:
    friend class LoginSettingsTest;
    static QByteArray encoded(const QVariantMap &settings, bool custom);
    static QByteArray photo(const QString &url);
    static bool writeFile(const QString &file, const QByteArray &bytes);
    void runHelper(bool enable, const QByteArray &image = {});
    void save(const QByteArray &image);
    void done(const QString &result);
    QVariantMap pending;
    QByteArray sent;
    QString feedback;
    bool working = false;
};
