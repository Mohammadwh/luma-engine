#pragma once
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class QProcess;

class StoreBridge final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
  public:
    explicit StoreBridge(QObject *parent = nullptr);
    bool busy() const { return worker != nullptr; }
    QString message() const { return note; }
    QVariantList items() const { return catalog; }
    Q_INVOKABLE void browse(const QString &category, bool forceRefresh = false);
    Q_INVOKABLE void install(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void source(const QString &id);
    Q_INVOKABLE QString previewUrl(const QString &id) const;
    Q_INVOKABLE void requestPreview(const QString &id, bool priority = false);
    Q_INVOKABLE void cancelPreview(const QString &id);
    Q_INVOKABLE void cancelPreviews();
    Q_INVOKABLE bool hasMotion(const QString &id) const;
    Q_INVOKABLE void requestMotion(const QString &id);
    Q_INVOKABLE void cancelMotion();
  signals:
    void changed();
    void ready(QVariantMap spec);
    void previewReady(const QString &id, const QString &url, const QString &error);
    void motionReady(const QString &id, const QString &url, const QString &error);
  private:
    friend class StoreBridgeTest;
    explicit StoreBridge(const QString &helper, QObject *parent);
    static QUrl sourceUrl(const QString &category, const QString &id);
    QUrl itemSourceUrl(const QString &id) const;
    QVariantMap item(const QString &id) const;
    void start(const QStringList &args);
    void stop(const QString &reason);
    void drain();
    void finish(bool success);
    void report(const QString &message);
    QProcess *helperProcess();
    void startPreviews();
    void startPreviewJob(const QString &id, bool motion);
    void finishPreview(const QString &id, QProcess *process, bool motion, bool success);
    const QString script;
    QProcess *worker = nullptr;
    QTimer deadline;
    QByteArray output;
    QString category, request, note, stopped;
    QVariantList catalog;
    QHash<QString, qsizetype> index;
    QHash<QString, QString> previewFiles, previewErrors;
    QHash<QString, QProcess *> running;
    QStringList waiting;
    QString priorityId;
    QSet<QString> detectedMotion;
    QProcess *motionWorker = nullptr;
    QString motionId;
};
