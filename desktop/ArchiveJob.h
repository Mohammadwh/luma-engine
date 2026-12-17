#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <atomic>
#include <memory>

// One transaction per Files window. Workers receive copies of absolute paths,
// never row numbers, widgets, the user's clipboard or a pointer into a model.
class ArchiveJob final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode NOTIFY changed)
    Q_PROPERTY(QString label READ label NOTIFY changed)
    Q_PROPERTY(QString destination READ destination NOTIFY changed)
    Q_PROPERTY(QUrl parentFolder READ parentFolder NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool cancelling READ cancelling NOTIFY changed)
    Q_PROPERTY(bool cancelled READ cancelled NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool passwordRequired READ passwordRequired NOTIFY changed)
  public:
    explicit ArchiveJob(QObject *parent = nullptr) : QObject(parent) {}
    ~ArchiveJob() override;
    QString mode() const { return action; }
    QString label() const { return caption; }
    QString destination() const { return proposed; }
    QUrl parentFolder() const;
    bool busy() const { return bool(state); }
    bool cancelling() const { return state && state->cancel.load(); }
    bool cancelled() const { return stopped; }
    double progress() const { return fraction; }
    QString error() const { return message; }
    bool passwordRequired() const { return locked; }

    static QString stem(const QString &name);
    bool prepare(const QString &mode, const QStringList &sources);
    Q_INVOKABLE QString destinationIn(const QUrl &folder) const;
    Q_INVOKABLE void start(QString target, const QString &password, bool show);
    Q_INVOKABLE void cancel();

  signals:
    void changed();
    void progressChanged();
    void finished();
    void published(const QStringList &paths, const QString &openDirectory);

  private:
    struct State {
        std::atomic<bool> cancel{false};
        std::atomic<int> percent{-1};
    };
    std::shared_ptr<State> state;
    QStringList inputs;
    QString action, caption, proposed, message;
    bool locked = false, stopped = false;
    double fraction = -1;
};
