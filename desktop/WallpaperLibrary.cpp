#include "WallpaperLibrary.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <utility>

namespace {
constexpr int limit = 2*1024*1024;
const QList<int> minutes{1,5,10,15,30,60,360,1440};
bool inFolder(const QString &path,const QString &dir) {
    const auto base=QDir(dir).canonicalPath();
    const auto actual=QFileInfo(path).canonicalFilePath();
    return !base.isEmpty() && !actual.isEmpty() && QFileInfo(actual).absolutePath()==base;
}
bool validName(const QString &name) {
    return !name.isEmpty() && name.size() <= 56 && !name.contains(QChar::Null) && name.simplified() == name;
}
QByteArray readData(const QString &path) {
    if (!QFileInfo::exists(path)) return {};
    QFile f(path);
    if (!QFileInfo(path).isFile() || QFileInfo(path).isSymLink() || !f.open(QIODevice::ReadOnly)) return "invalid";
    auto bytes = f.read(limit+1);
    return bytes.size() > limit || bytes.isEmpty() ? QByteArray("invalid") : bytes;
}
}
WallpaperLibrary::WallpaperLibrary(Appearance *store, QString assets, bool shell)
    : QObject(store), appearance(store), root(QDir(assets).absolutePath()),
      config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)+"/luma/wallpaper-collections.json"),
      isShell(shell) {
    const QStringList paths{"wallpaper.png","backgrounds/arch.webp","backgrounds/bloom.webp",
                            "backgrounds/atlas.webp","backgrounds/tide.webp"};
    const QStringList labels{"Eclipse","Arch at midnight","Ultraviolet bloom","Amber dunes","Jade passage"};
    for (int i=0;i<paths.size();++i)
        bundled << QVariantMap{{"name",labels[i]},{"url",QUrl::fromLocalFile(root+"/"+paths[i])}};
    refresh.setSingleShot(true);
    refresh.setInterval(75);
    connect(&refresh,&QTimer::timeout,this,&WallpaperLibrary::reload);
    connect(&watcher,&QFileSystemWatcher::directoryChanged,this,[this]{refresh.start();});
    watcher.addPath(QFileInfo(config).absolutePath());
    connect(store,&Appearance::changed,this,&WallpaperLibrary::schedule);
    connect(&rotation,&QTimer::timeout,this,&WallpaperLibrary::advance);
    deadline.setSingleShot(true);
    connect(&deadline,&QTimer::timeout,this,[this]{cancel();report("Request timed out. Try another search.");});
    reload();
}
WallpaperLibrary::~WallpaperLibrary() {
    if (job) { job->disconnect(this); job->kill(); job->waitForFinished(300); }
}
bool WallpaperLibrary::report(const QString &text) {
    status=text;
    emit statusChanged();
    return text.isEmpty();
}
QString WallpaperLibrary::key(const QString &path) const {
    // Packaged paths follow Luma across versioned installation directories.
    for (int i=0;i<bundled.size();++i)
        if (bundled[i].toMap()["url"].toUrl().toLocalFile()==path) return "builtin/"+QString::number(i);
    return path;
}
QString WallpaperLibrary::resolve(const QString &path) const {
    if (path.startsWith("builtin/")) {
        bool ok=false;
        int n=path.mid(8).toInt(&ok);
        return ok ? bundled.value(n).toMap()["url"].toUrl().toLocalFile() : QString();
    }
    return path.startsWith('/') && path.size()<4096 && !path.contains(QChar::Null) ? Appearance::installedMedia(path, root) : QString();
}
bool WallpaperLibrary::valid(const QString &path) const {
    const QFileInfo f(path);
    if (!f.isAbsolute() || !f.isFile() || !f.isReadable() || f.size()>80*1024*1024) return false;
    QImageReader reader(path);
    const auto size = reader.size();
    return reader.canRead() && !size.isEmpty() && qint64(size.width())*size.height()<=64000000;
}
QVariantList WallpaperLibrary::pictures() const {
    QVariantList list;
    for (const auto &entry : albums.value(title)) {
        const auto path=resolve(entry);
        const auto name=entry.startsWith("builtin/") ? bundled.value(entry.mid(8).toInt()).toMap()["name"].toString() : QFileInfo(path).fileName();
        list << QVariantMap{{"name",name},{"url",QUrl::fromLocalFile(path)},{"missing",!QFileInfo(path).isFile()}};
    }
    return list;
}
void WallpaperLibrary::reload() {
    const auto bytes=readData(config);
    if (bytes==revision && !albums.isEmpty()) return;
    revision=bytes;
    QMap<QString,QStringList> next;
    const auto obj=QJsonDocument::fromJson(bytes).object();
    const auto groups=obj["collections"].toObject();
    for (auto it=groups.begin();it!=groups.end() && next.size()<48;++it) {
        if (!validName(it.key())) continue;
        QStringList entries;
        for (const auto &value : it.value().toArray()) {
            const auto path=value.toString();
            if (!resolve(path).isEmpty() && !entries.contains(path)) entries<<path;
            if (entries.size()>=256) break;
        }
        next[it.key()]=entries;
    }
    if (next.isEmpty()) {
        auto &defaults=next["Luma"];
        for (int i=0;i<bundled.size();++i) defaults<<"builtin/"+QString::number(i);
        if (!bytes.isEmpty()) report("Cannot read the collections file. Check your Luma configuration.");
    }
    albums=next;
    title=obj["selected"].toString();
    if (!albums.contains(title)) title=albums.firstKey();
    schedule();
    emit changed();
}
bool WallpaperLibrary::write(const QMap<QString,QStringList> &next,const QString &selected) {
    if (isShell || !next.contains(selected) || next.size()>48) return report("You can keep up to 48 collections.");
    QLockFile lock(config+".lock");
    if (!lock.tryLock(150)) return report("Collections are busy. Try again.");
    if (readData(config)!=revision) { reload(); return report("Collections changed in another window. Try again."); }
    if (!revision.isEmpty() && QJsonDocument::fromJson(revision).object()["collections"].toObject().isEmpty())
        return report("Could not read the previous collections. The file was preserved.");
    QJsonObject rows;
    for (auto it=next.begin();it!=next.end();++it) rows[it.key()]=QJsonArray::fromStringList(it.value());
    const auto bytes=QJsonDocument(QJsonObject{{"selected",selected},{"collections",rows}}).toJson();
    QSaveFile out(config);
    if (bytes.size()>limit || QFileInfo(config).isSymLink() || !out.open(QIODevice::WriteOnly) ||
        !out.setPermissions(QFile::ReadOwner|QFile::WriteOwner) || out.write(bytes)!=bytes.size() || !out.commit())
        return report("Could not save your collection.");
    lock.unlock();
    reload();
    if (appearance->options()["rotationEnabled"].toBool() && !canRotate()) {
        if (playback(false)) report("Slideshow paused. Add at least two readable pictures.");
        return true;
    }
    return report({});
}
bool WallpaperLibrary::select(int index) {
    if (index<0 || index>=albums.size()) return false;
    return write(albums,names().at(index));
}
bool WallpaperLibrary::create(const QString &name,bool rename) {
    const auto id=name.simplified();
    if (!validName(id) || albums.contains(id)) return report("Choose a unique collection name.");
    auto next=albums;
    const auto entries=rename ? next.take(title) : QStringList{};
    next.insert(id,entries);
    return write(next,id);
}
bool WallpaperLibrary::erase() {
    if (albums.size()<=1) return report("Keep at least one collection.");
    auto next=albums;
    next.remove(title);
    return write(next,next.firstKey());
}
bool WallpaperLibrary::add(const QList<QUrl> &paths) {
    auto next=albums;
    auto &list=next[title];
    int skipped=0,added=0;
    for (const auto &url : paths) {
        const auto path=url.toLocalFile();
        if (list.size()>=256 || !url.isLocalFile() || !url.host().isEmpty() || !valid(path) || list.contains(key(path))) {
            ++skipped; continue;
        }
        list<<key(path); ++added;
    }
    if (added && !write(next,title)) return false;
    report(skipped ? QString("Added %1. Skipped %2 duplicate, missing or unsupported pictures. Limit 256.").arg(added).arg(skipped)
                   : QString("Added %1 to %2.").arg(added).arg(title));
    return added>0;
}
bool WallpaperLibrary::edit(int index,int offset) {
    auto next=albums;
    auto &list=next[title];
    if (index<0 || index>=list.size() || offset < -1 || offset > 1 || index+offset<0 || index+offset>=list.size()) return false;
    if (offset) list.move(index,index+offset); else list.removeAt(index);
    return write(next,title);
}
bool WallpaperLibrary::choose(const QUrl &picture) {
    if (!valid(picture.toLocalFile())) return report("Picture unavailable. Choose a readable image.");
    if (!appearance->setWallpaper(picture)) return report(appearance->error());
    return report({});
}
bool WallpaperLibrary::canRotate() const {
    int count=0;
    for (const auto &path : albums.value(title))
        if (valid(resolve(path)) && ++count>=2) return true;
    return false;
}
bool WallpaperLibrary::playback(bool play) {
    if (play && !canRotate()) return report("Add at least two readable pictures first.");
    QVariantMap patch{{"rotationEnabled",play}};
    if (play) patch["wallpaperMode"]=0;
    if (!appearance->apply(patch)) return report(appearance->error());
    if (play && !albums.value(title).contains(key(appearance->options()["wallpaper"].toString()))) return advance();
    return report({});
}
bool WallpaperLibrary::advance() { return advanceOn({}); }
bool WallpaperLibrary::advanceOn(const QString &output) {
    const auto options=appearance->options();
    const auto current=key(options["outputWallpapers"].toMap().value(output,options["wallpaper"]).toString());
    const auto list=albums.value(title);
    int index=list.indexOf(current);
    for (int i=0;i<list.size();++i) {
        index=(index+1)%list.size();
        if (current==list.at(index)) continue;
        const auto path=resolve(list.at(index));
        if (valid(path)) {
            const auto url = QUrl::fromLocalFile(path);
            return output.isEmpty() ? appearance->rotateWallpaper(url,isShell)
                                    : appearance->setOutputWallpaper(output,url);
        }
    }
    if (isShell && options["rotationEnabled"].toBool()) playback(false);
    return report("No other readable picture is available in this collection.");
}
void WallpaperLibrary::schedule() {
    if (!isShell) return;
    const auto opts=appearance->options();
    if (!opts["rotationEnabled"].toBool() || opts["wallpaperMode"].toInt()!=0 || albums.value(title).size()<2) {
        rotation.stop(); return;
    }
    const int ms=minutes.value(opts["rotationPeriod"].toInt(),10)*60000;
    if (!rotation.isActive() || ms!=rotation.interval()) rotation.start(ms);
}
void WallpaperLibrary::search(const QString &term,bool next) {
    if (busy() || isShell) return;
    const QString query=term.simplified();
    if (query.isEmpty() || query.size()>96) {report("Enter up to 96 characters.");return;}
    if (!next || query!=lastQuery) {results.clear();lastQuery=query;page=0;hasMore=false;}
    request({"search",query,QString::number(page+1)},false);
}
void WallpaperLibrary::download(int index,bool apply,const QString &output) {
    if (busy() || isShell || index<0 || index>=results.size()) return;
    request({"download",results.at(index).toMap().value("url").toString()},apply,output);
}
void WallpaperLibrary::cancel() {
    if (!job) return;
    auto *old=std::exchange(job,nullptr);
    deadline.stop();
    old->disconnect(this);
    connect(old,&QProcess::finished,old,&QObject::deleteLater);
    old->kill();
    report("Canceled.");
}
void WallpaperLibrary::request(const QStringList &args,bool apply,const QString &output) {
    const bool find=args.first()=="search";
    auto *p=job=new QProcess(this);
    const auto target=title;
    connect(p,&QProcess::errorOccurred,this,[this,p](QProcess::ProcessError e){
        if (job==p && e==QProcess::FailedToStart) {
            deadline.stop(); job=nullptr; p->deleteLater(); report("Cannot start the wallpaper helper.");
        }
    });
    connect(p,&QProcess::finished,this,[this,p,find,apply,target,output](int code,QProcess::ExitStatus exit){
        if (job!=p) return;
        p->deleteLater(); job=nullptr; deadline.stop();
        const auto reply=QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        auto info=reply["message"].toString().left(280);
        if (exit!=QProcess::NormalExit || code || reply.isEmpty()) {
            report(info.isEmpty() ? "Could not reach the gallery. Check your connection." : info); return;
        }
        if (find) {
            const auto cache=QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)+"/luma/wallpapers/";
            for (const auto &value : reply["items"].toArray()) {
                const auto row=value.toObject();
                const QUrl thumb(row["thumb"].toString());
                if (thumb.isLocalFile() && inFolder(thumb.toLocalFile(),cache))
                    results<<row.toVariantMap();
            }
            ++page;
            hasMore=reply["more"].toBool() && page<30;
            report(info.isEmpty() && results.isEmpty() ? "No pictures found. Try a different search." : info);
        } else {
            const auto path=reply["path"].toString();
            const auto folder=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/luma/wallpapers/";
            if (!inFolder(path,folder) || !valid(path)) {
                report("Could not verify the downloaded picture."); return;
            }
            const auto image=QUrl::fromLocalFile(path);
            if (apply && !output.isEmpty()) {
                const bool ok = appearance->setOutputWallpaper(output, image);
                report(ok ? QString() : appearance->error());
            } else if (apply) choose(image);
            else if (target==title) add({image});
            else report("The collection changed. Your download is in the Luma wallpapers folder.");
        }
    });
    deadline.start(75000);
    p->start(QCoreApplication::applicationDirPath()+"/luma-backgrounds",args);
    report(find ? "Finding pictures…" : "Downloading picture…");
}
