#pragma once
#include <QDBusConnection>
#include <QObject>
#include <QVariantList>
#include <functional>

// Passwords are entered directly into the system password utility.
class Accounts final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList others READ others NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString serviceError READ serviceError NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool preview READ preview CONSTANT)
    Q_PROPERTY(bool canChange READ canChange CONSTANT)
    Q_PROPERTY(bool canCreate READ canCreate NOTIFY changed)

  public:
    explicit Accounts(QObject *parent = nullptr);
    QVariantList others() const { return people; }
    QString notice() const { return feedback; }
    QString serviceError() const { return failure; }
    bool busy() const { return working; }
    bool preview() const { return readOnly; }
    bool canChange() const { return !readOnly && bool(launch); }
    bool canCreate() const { return canChange() && adminTool && available && !working; }
    Q_INVOKABLE QString validate(const QString &name, const QString &displayName) const;
    Q_INVOKABLE void create(const QString &name, const QString &displayName);
    Q_INVOKABLE void changePassword();
    Q_INVOKABLE void setupPassword(const QString &name);
  public slots:
    void refresh();

  signals:
    void changed();
    void created();

  private:
    friend class AccountsTest;
    using Launcher = std::function<bool(const QStringList &)>;
    Accounts(const QDBusConnection &bus, Launcher handler, bool admin, bool preview, QObject *parent);
    void notify(const QString &message);
    void runPassword(const QString &name);
    QDBusConnection bus;
    Launcher launch;
    QVariantList people;
    QString feedback, failure;
    int generation = 0;
    bool working = false;
    bool available = false;
    const bool adminTool;
    const bool readOnly;
};
