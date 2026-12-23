#pragma once
#include <QObject>
#include <QVariantMap>
#include <QPoint>
#include <QTimer>
#include "AppCatalog.h"
#include "WorkspaceProfiles.h"
#include <memory>
#include <QTemporaryDir>
class QProcess;

class Tray;

class Desk : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QObject *workspaceProfiles READ workspaceProfiles CONSTANT)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString powerChoice READ powerChoice NOTIFY popupChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
    Q_PROPERTY(QStringList splitApps READ splitApps NOTIFY tasksChanged)
    Q_PROPERTY(QString selectedGroup READ selectedGroup NOTIFY popupChanged)
    Q_PROPERTY(quint32 selectedWindow READ selectedWindow NOTIFY popupChanged)
    Q_PROPERTY(int taskCenter READ taskCenter NOTIFY popupChanged)
    Q_PROPERTY(QString contextTarget READ contextTarget NOTIFY popupChanged)
    Q_PROPERTY(bool windowMaximized READ windowMaximized NOTIFY popupChanged)
    Q_PROPERTY(QPoint contextPoint READ contextPoint NOTIFY popupChanged)
    Q_PROPERTY(int battery READ battery NOTIFY batteryChanged)
    Q_PROPERTY(int recordingState READ recordingState NOTIFY recordingChanged)
    Q_PROPERTY(quint32 recordingSeconds READ recordingSeconds NOTIFY recordingChanged)
    Q_PROPERTY(bool gameModeActive READ gameModeActive NOTIFY gameModeChanged)
    Q_PROPERTY(QStringList fullscreenOutputs READ fullscreenOutputs NOTIFY fullscreenOutputsChanged)
    Q_PROPERTY(QStringList inputLayouts READ inputLayouts NOTIFY layoutChanged)
    Q_PROPERTY(int layoutIndex READ layoutIndex NOTIFY layoutChanged)
    Q_PROPERTY(QString popup READ popup NOTIFY popupChanged)
    Q_PROPERTY(bool runMode READ runMode NOTIFY popupChanged)
    Q_PROPERTY(bool powerBusy READ powerBusy NOTIFY powerChanged)
    Q_PROPERTY(bool canSuspend READ canSuspend NOTIFY powerCapabilitiesChanged)
    Q_PROPERTY(bool canHibernate READ canHibernate NOTIFY powerCapabilitiesChanged)
    Q_PROPERTY(bool canReloadCompositor READ canReloadCompositor CONSTANT)
    Q_PROPERTY(QString powerError READ powerError NOTIFY powerChanged)
    Q_PROPERTY(int visibleApps READ visibleApps NOTIFY workspaceChanged)
    Q_PROPERTY(int workspace READ workspace NOTIFY workspaceChanged)
    Q_PROPERTY(int workspaceCount READ workspaceCount NOTIFY workspaceChanged)
    Q_PROPERTY(QString speechMode READ voiceState NOTIFY speechChanged)
    Q_PROPERTY(QString speechNotice READ voiceNotice NOTIFY speechChanged)
    Q_PROPERTY(bool speechReady READ speechReady NOTIFY speechChanged)
  public:
    explicit Desk(bool shell);
    QObject *workspaceProfiles() const { return profiles; }
    ~Desk() override;
    bool gameModeActive() const { return playing; }
    QStringList fullscreenOutputs() const { return fullscreen; }
    bool barCovered(const QString &screen) const { return covered.contains("*") || covered.contains(screen); }
    void setInputPreferences(const QVariantMap &options);
    void setSessionTray(Tray *tray) { sessionTray = tray; }
    Q_INVOKABLE void refreshApps();
    QVariantList apps() const { return catalog ? catalog->apps() : QVariantList{}; }
    QString userName() const;
    QString powerChoice() const { return choice; }
    QVariantList tasks() const { return groups; }
    QStringList splitApps() const { return separate; }
    QString selectedGroup() const { return selected; }
    quint32 selectedWindow() const { return selectedKey; }
    int taskCenter() const { return center; }
    QString contextTarget() const { return target; }
    bool windowMaximized() const { return maximized; }
    Q_INVOKABLE void windowAction(const QString &id);
    QPoint contextPoint() const { return anchor; }
    Q_INVOKABLE void contextMenu(const QString &area, const QPoint &point);
    Q_INVOKABLE void openSettings(const QString &page);
    Q_INVOKABLE void copyDateTime();
    Q_INVOKABLE void pasteHistory();
    void replaceSelection(quint32 token);
    Q_INVOKABLE void openPower(const QString &action);
    Q_INVOKABLE void taskPreview(const QString &app, int x, quint32 key = 0);
    Q_INVOKABLE void previewHover(const QString &app, bool inside, bool panel);
    Q_INVOKABLE void taskMenu(const QString &app, int x, quint32 key = 0);
    Q_INVOKABLE void taskAction(quint32 key, bool close);
    Q_INVOKABLE bool taskPinned(const QString &id) const;
    Q_INVOKABLE void toggleTaskPin(const QString &id);
    Q_INVOKABLE void toggleTaskSplit(const QString &app);
    Q_INVOKABLE void moveTaskPin(const QString &from, const QString &to);
    Q_INVOKABLE void closeTasks(const QString &id);
    Q_INVOKABLE void overview();
    Q_INVOKABLE void newWindow(const QString &id);
    Q_INVOKABLE void showDesktop();
    int battery() const { return charge; }
    int recordingState() const { return recordState; }
    quint32 recordingSeconds() const { return recordSeconds; }
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void openCapture() { if (recordState == 0) sendMessage("open-capture"); }
    void activateApplication(const QString &entry, const QString &name, bool hasAction);
    void saveCapture(quint64 stamp);
    int visibleApps() const { return visible; }
    int workspaceCount() const { return deskCount; }
    QString voiceState() const { return speechMode; }
    QString voiceNotice() const { return speechNotice; }
    bool speechReady() const;
    Q_INVOKABLE void speechAction(const QString &action, const QString &language);
    Q_INVOKABLE void insertText(const QString &text);
    int workspace() const { return number; }
    QString popup() const { return panel; }
    bool powerBusy() const { return powerPending; }
    bool canSuspend() const { return suspendAvailable; }
    bool canHibernate() const { return hibernateAvailable; }
    bool canReloadCompositor() const { return catalog && qgetenv("LUMA_RELOAD_SUPPORTED") == "1"; }
    void shellRestartResult(const QString &error) { setPowerState(error.isEmpty(), error); }
    Q_INVOKABLE void lockSession();
    QString powerError() const { return powerMessage; }
    Q_INVOKABLE bool available(const QString &id) const { return catalog && catalog->available(id); }
    Q_INVOKABLE void launch(const QString &id);
    bool runMode() const { return commandMode; }
    Q_INVOKABLE void runProgram(const QString &line);
    Q_INVOKABLE void toggle(const QString &which);
    Q_INVOKABLE void powerAction(const QString &action);
    int layoutIndex() const { return group; }
    QStringList inputLayouts() const { return layouts; }
    Q_INVOKABLE QVariantMap layoutCatalog() const;
    Q_INVOKABLE bool saveLayouts(const QStringList &codes);
    Q_INVOKABLE void switchLayout();
    Q_INVOKABLE void switchWorkspace(int n);

  signals:
    void fullscreenOutputsChanged();
    void gameModeChanged();
    void barCoverageChanged();
    void appsChanged();
    void shellUpdateRequested();
    void shellRestartRequested();
    void tasksChanged();
    void workspaceChanged();
    void speechChanged();
    void transcriptReady(const QString &text);
    void batteryChanged();
    void recordingChanged();
    void layoutChanged();
    void popupChanged();
    void powerChanged();
    void powerCapabilitiesChanged();
    void launchNotice(const QString &message);
    void fixLayoutRequested(quint32 token);
    void captureResult(const QByteArray &packet);

  private:
    int deskCount = 4;
    void cancelSpeech();
    QProcess *speechJob = nullptr;
    std::unique_ptr<QTemporaryDir> speechFiles;
    QString speechMode, speechNotice;
    bool sendMessage(const QByteArray &text);
    void setPowerState(bool busy, const QString &error = {});
    void runSystemPower(const QString &action);
    quint32 noticeTicket = 0;
    QStringList pendingTargets;
    void activateTrayItem();
    Tray *sessionTray = nullptr;
    LiveAppCatalog *liveApps = nullptr;
    AppCatalog *catalog = nullptr;
    WorkspaceProfiles *profiles = nullptr;
    QTimer poll, power, previewLeave, reloadTimeout;
    bool overPin = false, overPreview = false;
    int recordState = 0; // 0 idle, 1 recording, 2 saving
    quint32 recordSeconds = 0;
    QStringList layouts{"us", "ir"};
    QByteArray requestedLayouts, pendingLayouts;
    int channel = -1, number = 1, charge = -1, visible = 0, group = 0;
    QByteArray cursorPacket, pendingCursor;
    QByteArray address, inputPacket, pendingInput, currentEffects, pendingEffects;
    bool playing = false;
    QStringList fullscreen;
    QStringList covered;
    void sendInputPreferences();
    QString panel, choice, selected, target;
    bool commandMode = false;
    QPoint anchor;
    quint32 menuWindow = 0;
    bool maximized = false;
    int center = 0;
    quint32 selectedKey = 0;
    bool hasTask(const QString &app, quint32 key, bool preview) const;
    QVariantList groups;
    QStringList pinned, separate;
    void savePins(const QStringList &next);
    QByteArray taskPacket;
    void readTasks(const QByteArray &packet);
    bool powerPending = false;
    bool suspendAvailable = false, hibernateAvailable = false;
    QString pendingSleep;
    QString powerMessage;
};
