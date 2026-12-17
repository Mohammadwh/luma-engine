#include "CaptureHistory.h"
#include <QClipboard>
#include <QDateTime>
#include <QDirIterator>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QProcess>
#include <QPromise>
#include <QThreadPool>
#include <algorithm>
#include <utility>

namespace {
QVariantList scan(const QString &path) {
    // Stay in Luma's capture folder. Never load pixels, recurse, follow
    // individual symlinks or keep the entire directory in memory.
    QDirIterator files(path,{"*.png"},QDir::Files | QDir::Readable | QDir::NoSymLinks);
    QList<QFileInfo> latest;
    while (files.hasNext()) {
        const auto info = files.nextFileInfo();
        if (info.size() <= 0 || !info.isFile()) continue;
        auto at = std::lower_bound(latest.begin(),latest.end(),info,
            [](const QFileInfo &a,const QFileInfo &b){
                if (a.lastModified()!=b.lastModified()) return a.lastModified()>b.lastModified();
                return a.fileName()>b.fileName();
            });
        latest.insert(at,info);
        if (latest.size()>6) latest.removeLast();
    }
    QVariantList result;
    for (const auto &info : std::as_const(latest)) {
        result << QVariantMap{{"name",info.fileName()},
                              {"time",info.lastModified().toString("dd MMM  HH:mm")}};
    }
    return result;
}
}

CaptureHistory::CaptureHistory(QObject *parent)
    : QObject(parent), folder(QDir::homePath()+"/Pictures/Screenshots") {
    debounce.setSingleShot(true);
    connect(&watcher,&QFileSystemWatcher::directoryChanged,this,[this]{ debounce.start(260); });
    connect(&debounce,&QTimer::timeout,this,&CaptureHistory::refresh);
}

void CaptureHistory::watch(bool active) {
    const int before=users;
    users=active ? users+1 : qMax(0,users-1);
    if (!before && users) refresh();
    if (before && !users) {
        debounce.stop();
        if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
        again=false;
        if (!recent.isEmpty()) {
            recent.clear();
            emit changed();
        }
    }
}

void CaptureHistory::refresh() {
    if (!users) return;
    if (running) { again=true; return; }
    // Before the first capture the target directory may not exist yet.
    QDir target(folder);
    while (!target.exists() && !target.isRoot())
        target.setPath(QFileInfo(target.path()).absolutePath());
    if (!watcher.directories().contains(target.path())) {
        if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
        if (!watcher.addPath(target.path())) debounce.start(10000);
    }
    running=true;
    auto *job=new QFutureWatcher<QVariantList>(this);
    connect(job,&QFutureWatcher<QVariantList>::finished,this,[this,job] {
        running=false;
        job->deleteLater();
        if (!users) return;
        const auto results=job->result();
        if (recent!=results) {
            recent=results;
            emit changed();
        }
        if (std::exchange(again,false)) refresh();
    });
    QPromise<QVariantList> promise;
    promise.start();
    job->setFuture(promise.future());
    QThreadPool::globalInstance()->start([path=folder,promise=std::move(promise)]() mutable {
        promise.addResult(scan(path));
        promise.finish();
    });
}

bool CaptureHistory::act(const QString &name, const QString &action) {
    if (!users || name.isEmpty() || name.contains('/') || name.contains(QChar::Null)) return false;
    const auto listed=std::any_of(recent.cbegin(),recent.cend(),[&](const QVariant &entry) {
        return entry.toMap().value("name").toString()==name;
    });
    if (!listed) return false;
    const QFileInfo file(QDir(folder),name);
    if (!file.isFile() || !file.isReadable() || file.isSymLink()) return false;
    if (action=="copy") {
        QGuiApplication::clipboard()->setText(file.absoluteFilePath());
        return true;
    }
    if (action!="open" && action!="reveal") return false;
    return QProcess::startDetached(QCoreApplication::applicationFilePath(),
        {action=="open" ? "--photos" : "--show-items",file.absoluteFilePath()},QDir::homePath());
}
