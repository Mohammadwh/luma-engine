#pragma once
#include <QFutureWatcher>
#include <QObject>
#include <QVariantMap>

class Windows final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool undoAvailable READ undoAvailable NOTIFY changed)
  public:
    explicit Windows(QObject *parent = nullptr);
    QVariantList items() const { return result.items; }
    QString error() const { return result.error; }
    QString notice() const { return result.notice; }
    bool busy() const { return working; }
    bool undoAvailable() const { return !result.undo.isEmpty(); }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void run(const QString &key, const QString &action, int gap);
    Q_INVOKABLE void undo();
  signals:
    void changed();

  private:
    struct Result {
        QVariantList items;
        QVariantMap undo;
        QString error, notice;
    };
    enum class Operation { List, Apply, Restore };
    static Result execute(Operation operation, const QString &key, const QString &action, int gap,
                          const QVariantMap &previous);
    void start(Operation operation, const QString &key = {}, const QString &action = {}, int gap = 0);
    Result result;
    QFutureWatcher<Result> job;
    bool working = false;
};
