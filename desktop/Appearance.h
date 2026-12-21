#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QObject>
#include <QQuickImageProvider>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

// One store per desktop process. Watch the directory too, because an atomic
// replacement invalidates a watcher on the old file.
class Appearance final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap options READ options NOTIFY changed)
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QVariantList categories READ categories CONSTANT)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(QString exportDirectory READ exportDirectory CONSTANT)
    Q_PROPERTY(QString lastExport READ lastExport NOTIFY exported)
    Q_PROPERTY(QVariantMap outputWallpaperUrls READ outputWallpaperUrls NOTIFY changed)
    Q_PROPERTY(QUrl wallpaperUrl READ wallpaperUrl NOTIFY changed)
    Q_PROPERTY(QUrl startLogoUrl READ startLogoUrl NOTIFY changed)
    Q_PROPERTY(QString customIconName READ customIconName NOTIFY changed)
    Q_PROPERTY(int customIconCount READ customIconCount NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool transferBusy READ transferBusy NOTIFY transferChanged)

  public:
    explicit Appearance(QObject *parent = nullptr);
    static QString installedMedia(const QString &path, const QString &assets = {});
    QVariantMap options() const { return current; }
    QVariantMap defaults() const { return standard; }
    QVariantList categories() const;
    QStringList profiles() const { return names; }
    bool canUndo() const { return !history.isEmpty(); }
    QString exportDirectory() const;
    QString lastExport() const { return exportedPath; }
    QUrl wallpaperUrl() const { return QUrl::fromLocalFile(current.value("wallpaper").toString()); }
    QUrl startLogoUrl() const { return logoImage; }
    Q_INVOKABLE bool setStartLogo(const QUrl &image);
    QString customIconName() const { return iconName; }
    int customIconCount() const { return iconCount; }
    Q_INVOKABLE bool importIconPack(const QUrl &folder);
    QString error() const { return message; }
    Q_INVOKABLE bool apply(const QVariantMap &changes);
    Q_INVOKABLE bool setAppCaptions(const QString &app, bool remove);
    Q_INVOKABLE QVariantList cursorThemes() const;
    QVariantMap outputWallpaperUrls() const;
    Q_INVOKABLE bool setOutputWallpaper(const QString &output, const QUrl &image);
    Q_INVOKABLE bool setWallpaper(const QUrl &image);
    Q_INVOKABLE bool reset();
    Q_INVOKABLE bool resetKeys(const QStringList &keys);
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool saveProfile(const QString &name, bool replace = false);
    Q_INVOKABLE bool loadProfile(const QString &name);
    Q_INVOKABLE bool removeProfile(const QString &name);
    bool transferBusy() const { return transferring; }
    Q_INVOKABLE void transferProfile(const QString &name, const QUrl &url);
    Q_INVOKABLE bool exportProfile(const QString &name);
    Q_INVOKABLE bool importProfile(const QUrl &file);

  signals:
    void changed();
    void errorChanged();
    void profilesChanged();
    void historyChanged();
    void exported();
    void transferChanged();
    void appCaptionsDone(QString message);
    void transferDone(QString message);

  private:
    friend class WallpaperLibrary;
    bool rotateWallpaper(const QUrl &picture, bool automatic);
    void reload();
    void update(const QVariantMap &next);
    enum class Edit { Apply, Reset, Undo, Rotate, Output };
    bool commit(const QVariantMap &changes, Edit edit = Edit::Apply);
    bool changeProfile(const QString &name, bool replace, bool remove);
    void listProfiles(const QVariantMap &entries);
    bool report(const QString &error);
    const QString directory;
    const QString path;
    const QString profilesPath;
    const QVariantMap standard;
    QVariantMap current;
    QStringList names;
    QString exportedPath;
    bool captionsBusy = false;
    bool transferring = false;
    QUrl logoImage;
    QString iconName;
    int iconCount = 0;
    struct Change {
        QVariantMap before, after;
        bool matches(const QVariantMap &values) const;
    };
    QList<Change> history;
    QElapsedTimer lastEdit;
    QString message;
    QFileSystemWatcher watcher;
    QTimer debounce;
};

// Generates an immutable nine-slice material. Regular Qt Quick images work
// on both the software scene graph and the native graphics backend.
class GlassProvider final : public QQuickImageProvider {
  public:
    GlassProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
