#pragma once
#include "WallpaperLibrary.h"
#include "SteamWallpapers.h"
#include <QProcess>
#include <QJsonObject>
#include <QThreadPool>

// Owns one user-selected preview. The shell and Settings never run this service.
class WallpaperHub final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList interactive READ interactive CONSTANT)
    Q_PROPERTY(QVariantList items READ items NOTIFY catalogChanged)
    Q_PROPERTY(SteamWallpapers *steam READ steamLibrary CONSTANT)
    Q_PROPERTY(bool more READ more NOTIFY catalogChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    Q_PROPERTY(QUrl media READ media NOTIFY changed)
    Q_PROPERTY(bool saved READ saved NOTIFY changed)
    Q_PROPERTY(QStringList albums READ albums NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QStringList collections READ collections NOTIFY collectionsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY collectionsChanged)
public:
    WallpaperHub(Appearance *store, WallpaperLibrary *library, QObject *parent = nullptr);
    ~WallpaperHub() override;
    SteamWallpapers *steamLibrary() { return &steam; }
    QVariantList interactive() const;
    QVariantList items() const { return cards; }
    bool more() const { return hasMore; }
    QVariantMap current() const { return selection; }
    QUrl media() const { return preview; }
    bool saved() const { return memberships.contains("Saved"); }
    QStringList albums() const { return memberships; }
    QStringList collections() const { return library->names(); }
    Q_INVOKABLE bool bookmarked(const QUrl &url) const;
    int revision() const { return version; }
    bool busy() const { return job || copying; }
    QString message() const { return status; }
    QString error() const { return problem; }
    Q_INVOKABLE void search(const QString &term, bool next);
    Q_INVOKABLE void openLive(int index);
    Q_INVOKABLE void openInteractive(const QUrl &file);
    Q_INVOKABLE void downloadWorkshop(const QString &id);
    Q_INVOKABLE void download();
    Q_INVOKABLE void openSteam(const QUrl &file);
    Q_INVOKABLE void openFile(const QUrl &file);
    Q_INVOKABLE void openEntry(const QString &name, int index);
    Q_INVOKABLE QVariantList entries(const QString &name) const;
    Q_INVOKABLE void closePreview();
    Q_INVOKABLE void save();
    Q_INVOKABLE void apply();
    Q_INVOKABLE bool create(const QString &name, bool include);
    Q_INVOKABLE bool toggle(const QString &name);
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void collectionsChanged();
    void catalogChanged();
    void downloaded();
    void savedNow();
    void applied();
private:
    friend class WallpaperHubTest;
    enum class Action { Catalog, Preview, Save, Apply, Workshop, Download };
    void request(Action action, const QStringList &args);
    void finished(Action action, const QJsonObject &reply);
    void ensureLocal(Action action);
    void keep(const QString &path, Action action);
    void commit(Action action);
    void select(const QVariantMap &row, bool fromAlbum);
    void refreshAlbums();
    void syncSelection();
    bool localAvailable() const;
    void update(const QString &note = {}, const QString &failure = {});
    bool fail(const QString &text);
    Appearance *appearance;
    WallpaperLibrary *library;
    SteamWallpapers steam;
    QString helper;
    QProcess *job = nullptr;
    QThreadPool worker;
    QTimer timeout;
    QVariantList cards;
    QVariantMap selection;
    QString workshopId;
    QString query, status, problem, downloadNote;
    QStringList memberships, savedUrls;
    QHash<QString, QStringList> membershipIndex;
    QUrl preview, permanent;
    bool hasMore = false, copying = false;
    int page = 0, version = 0;
    quint64 generation = 0;
};
