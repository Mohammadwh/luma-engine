#pragma once
#include "Appearance.h"
#include <QMap>

// Settings and Luma Wallpaper share ordered collections. Only the desktop
// shell owns a slideshow timer, and only still images participate in it.
class WallpaperLibrary final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList builtins READ builtins CONSTANT)
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(int selected READ selected NOTIFY changed)
    Q_PROPERTY(QVariantList pictures READ pictures NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY statusChanged)
public:
    WallpaperLibrary(Appearance *store, QString assets, bool shell);
    QVariantList builtins() const { return bundled; }
    QStringList names() const { return albums.keys(); }
    int selected() const { return names().indexOf(title); }
    QVariantList pictures() const { return entries(title); }
    QString message() const { return status; }
    // Adding bookmarks from another app must not change the active slideshow.
    QVariantList entries(const QString &album) const;
    bool makeAlbum(const QString &name);
    bool storeIn(const QString &album, const QUrl &file, bool remove = false);
    Q_INVOKABLE bool select(int index);
    Q_INVOKABLE bool create(const QString &name, bool rename);
    Q_INVOKABLE bool erase();
    Q_INVOKABLE bool add(const QList<QUrl> &paths);
    Q_INVOKABLE bool edit(int index,int offset); // 0 removes the reference
    Q_INVOKABLE bool choose(const QUrl &picture);
    Q_INVOKABLE bool advance();
    Q_INVOKABLE bool advanceOn(const QString &output);
    Q_INVOKABLE bool playback(bool play);
signals:
    void changed();
    void statusChanged();
private:
    friend class WallpaperLibraryTest;
    void reload();
    void schedule();
    bool write(const QMap<QString,QStringList> &next,const QString &selected);
    bool report(const QString &text);
    QString resolve(const QString &path) const;
    QString key(const QString &path) const;
    bool valid(const QString &path) const;
    bool canRotate() const;
    Appearance *appearance;
    QString root, config, title, status;
    QMap<QString,QStringList> albums;
    QByteArray revision;
    QVariantList bundled;
    QTimer rotation, refresh;
    QFileSystemWatcher watcher;
    bool isShell;
};
