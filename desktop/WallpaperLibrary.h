#pragma once
#include "Appearance.h"
#include <QProcess>
#include <QMap>

// Only the shell owns a slideshow timer. Settings manages local, ordered
// collections and starts explicit online requests in an isolated helper.
class WallpaperLibrary final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList builtins READ builtins CONSTANT)
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(int selected READ selected NOTIFY changed)
    Q_PROPERTY(QVariantList pictures READ pictures NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(bool more READ more NOTIFY statusChanged)
    Q_PROPERTY(QVariantList online READ online NOTIFY statusChanged)
public:
    WallpaperLibrary(Appearance *store, QString assets, bool shell);
    ~WallpaperLibrary() override;
    QVariantList builtins() const { return bundled; }
    QStringList names() const { return albums.keys(); }
    int selected() const { return names().indexOf(title); }
    QVariantList pictures() const;
    QString message() const { return status; }
    bool busy() const { return job != nullptr; }
    bool more() const { return hasMore; }
    QVariantList online() const { return results; }
    Q_INVOKABLE bool select(int index);
    Q_INVOKABLE bool create(const QString &name, bool rename);
    Q_INVOKABLE bool erase();
    Q_INVOKABLE bool add(const QList<QUrl> &paths);
    Q_INVOKABLE bool edit(int index,int offset); // 0 removes the reference
    Q_INVOKABLE bool choose(const QUrl &picture);
    Q_INVOKABLE bool advance();
    Q_INVOKABLE bool advanceOn(const QString &output);
    Q_INVOKABLE bool playback(bool play);
    Q_INVOKABLE void search(const QString &term, bool next);
    Q_INVOKABLE void download(int index, bool apply, const QString &output = {});
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void statusChanged();
private:
    friend class WallpaperLibraryTest;
    void reload();
    void schedule();
    void request(const QStringList &args, bool apply, const QString &output = {});
    bool write(const QMap<QString,QStringList> &next,const QString &selected);
    bool report(const QString &text);
    QString resolve(const QString &path) const;
    QString key(const QString &path) const;
    bool valid(const QString &path) const;
    bool canRotate() const;
    Appearance *appearance;
    QString root, config, title, status, lastQuery;
    QMap<QString,QStringList> albums;
    QByteArray revision;
    QVariantList bundled, results;
    QTimer rotation, refresh, deadline;
    QFileSystemWatcher watcher;
    QProcess *job = nullptr;
    int page = 0;
    bool isShell, hasMore = false;
};
