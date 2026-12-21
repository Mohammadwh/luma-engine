#pragma once
#include <QObject>
#include <QSettings>
#include <QHash>
#include <QElapsedTimer>
#include <QStringList>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariant>
#include <memory>

// One sampler for the whole desktop, including multiple monitors. Data sources
// are idle until a corresponding widget is actually on the desktop.
class WidgetData final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int storage MEMBER diskPercent NOTIFY systemChanged)
    Q_PROPERTY(int temperature MEMBER degrees NOTIFY systemChanged)
    Q_INVOKABLE int localMailCount() const;
    Q_PROPERTY(QString embeddedLyrics MEMBER lyrics NOTIFY mediaChanged)
    Q_PROPERTY(qint64 positionMs MEMBER position NOTIFY positionChanged)
    Q_PROPERTY(QVariantList onlineEvents MEMBER calendarRows NOTIFY calendarChanged)
    Q_PROPERTY(QString calendarStatus MEMBER calendarNotice NOTIFY calendarChanged)
    Q_PROPERTY(bool calendarEnabled READ calendarEnabled NOTIFY calendarChanged)
    Q_PROPERTY(QVariantMap water MEMBER hydration NOTIFY hydrationChanged)
    Q_PROPERTY(int cpu READ cpu NOTIFY systemChanged)
    Q_PROPERTY(int memory READ memory NOTIFY systemChanged)
    Q_PROPERTY(QVariantList waveform READ waveform NOTIFY waveChanged)
    Q_PROPERTY(QVariantList levels READ levels NOTIFY audioChanged)
    Q_PROPERTY(QString audioStatus READ audioStatus NOTIFY audioChanged)
    Q_PROPERTY(QString title READ title NOTIFY mediaChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY mediaChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY mediaChanged)

    Q_PROPERTY(QStringList mediaActions READ mediaActions NOTIFY mediaChanged)
    Q_PROPERTY(QStringList zones READ zones CONSTANT)
    Q_PROPERTY(qint64 screenSeconds READ screenSeconds NOTIFY screenChanged)
    Q_PROPERTY(QString screenStatus READ screenStatus NOTIFY screenChanged)

  public:
    explicit WidgetData(QObject *parent = nullptr);
    ~WidgetData() override;
    int cpu() const { return cpuPercent; }
    int memory() const { return memoryPercent; }
    QVariantList waveform() const { return points; }
    QVariantList levels() const { return bars; }
    QString audioStatus() const { return status; }
    QString title() const { return track; }
    QString artist() const { return performer; }
    bool playing() const { return active; }
    QStringList mediaActions() const { return actions; }
    Q_INVOKABLE int widgetRequest(const QVariantMap &request);
    Q_INVOKABLE void cancelRequest(int token);
    Q_INVOKABLE QStringList effectPresets() const;
    Q_INVOKABLE bool setCalendar(const QString &url);
    Q_INVOKABLE void refreshCalendar(bool force);
    Q_INVOKABLE void updateWater(int delta, bool remind);
    Q_INVOKABLE void waterOptions(int goal, int minutes);
    bool calendarEnabled() const { return !calendarUrl.isEmpty(); }
    Q_INVOKABLE void mediaCommand(const QString &command);
    QStringList zones() const;
    qint64 screenSeconds() const { return activeMs / 1000; }
    QString screenStatus() const { return activeLabel; }
    Q_INVOKABLE QVariantMap worldTime(const QString &zone, bool twelveHour) const;
    Q_INVOKABLE qint64 uptimeSeconds() const;
    Q_INVOKABLE bool refreshDue();
    Q_INVOKABLE void watch(const QString &kind, bool enabled);
    void setPowerSaver(bool enabled);

  signals:
    void widgetResponse(int token, QVariantMap result);
    void calendarChanged();
    void hydrationChanged();
    void positionChanged();
    void screenChanged();
    void waveChanged();
    void audioChanged();
    void systemChanged();
    void mediaChanged();
    void mediaFailed();

  private:
    friend class WidgetDataTest;
    int requestId = 0, calendarRequest = 0;
    QString calendarNotice, calendarUrl, lyrics;
    QVariantMap hydration;
    QVariantList calendarRows;
    QSettings local;
    qint64 position = 0, nextFetch = 0;
    QHash<int,QProcess*> jobs;
    void sampleSystem();
    void pollSession();
    void recordInterval(const QVariantMap &state, qint64 milliseconds);
    QElapsedTimer screenClock, lastRefresh;
    QTimer screenTimer;
    int screenUsers = 0;
    quint64 sessionPoll = 0;
    qint64 activeMs = 0;
    QString activeLabel;
    QProcess monitor;
    QTimer waveTimer;
    int waveUsers = 0;
    QVariantList points;
    QByteArray samples;
    void readWave();
    void startAudio();
    void resetAudio(const QString &message);
    void readAudio(const QByteArray &bytes);
    void pollPlayers();
    void setTrack(const QVariantMap &player, const QString &owner = {});
    QString playerOwner;
    QStringList actions;
    int systemUsers = 0, audioUsers = 0, mediaUsers = 0;
    int diskPercent = -1, degrees = -1;
    int cpuPercent = -1, memoryPercent = -1;
    quint64 previousTotal = 0, previousIdle = 0, mediaPoll = 0;
    QTimer systemTimer, mediaTimer, retry;
    std::unique_ptr<QTemporaryDir> scratch;
    QProcess visualizer;
    QVariantList bars;
    QByteArray partial;
    QString status, track, performer;
    bool active = false;
    bool saver = false, restartAudio = false;
    bool pulse = false;
};
