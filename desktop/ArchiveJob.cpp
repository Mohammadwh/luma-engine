#include "ArchiveJob.h"
#include "ArchiveIO.h"
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <QTimer>
#include <algorithm>

ArchiveJob::~ArchiveJob() {
    if (state)
        state->cancel = true;
}

QString ArchiveJob::stem(const QString &name) {
    // Longest extensions first. A dotfile like ".zip" cannot suggest ".".
    for (const char *suffix : {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst",
                               ".tgz", ".tbz2", ".txz", ".tzst", ".zip", ".7z",
                               ".rar", ".tar", ".cbz", ".cbr", ".jar"}) {
        const auto ext = QLatin1String(suffix);
        if (name.endsWith(ext, Qt::CaseInsensitive)) {
            auto base = name.chopped(ext.size());
            return base.trimmed().isEmpty() || base == "." || base == ".." ? QString("Extracted") : base;
        }
    }
    return {};
}

QUrl ArchiveJob::parentFolder() const {
    return inputs.isEmpty() ? QUrl() : QUrl::fromLocalFile(QFileInfo(inputs.first()).absolutePath());
}

QString ArchiveJob::destinationIn(const QUrl &folder) const {
    if (!folder.isLocalFile() || !folder.host().isEmpty() || !QFileInfo(folder.toLocalFile()).isDir())
        return proposed;
    const QDir dir(folder.toLocalFile());
    return action == "zip" ? dir.filePath(QFileInfo(proposed).fileName()) : dir.absolutePath();
}

bool ArchiveJob::prepare(const QString &mode, const QStringList &sources) {
    if (busy() || sources.isEmpty() ||
        (mode != "zip" && mode != "extract" && mode != "here" && mode != "quick"))
        return false;
    const QFileInfo first(sources.first());
    if (!first.isAbsolute())
        return false;
    const QDir origin = first.absoluteDir();
    QString base;
    if (mode == "zip") {
        base = first.isDir() ? first.fileName() : first.completeBaseName();
        if (sources.size() > 1 || base.isEmpty() || base == "." || base == "..")
            base = "Archive";
    } else {
        base = stem(first.fileName());
        if (sources.size() != 1 || !first.isFile() || first.isSymLink() || base.isEmpty())
            return false;
    }
    action = mode;
    inputs = sources;
    caption = inputs.size() > 1 ? QString("%1 items").arg(inputs.size()) : first.fileName();
    const QString suffix = mode == "zip" ? ".zip" : "";
    proposed = mode == "here" ? origin.absolutePath() : origin.filePath(base + suffix);
    for (int n = 2; mode != "here" && n < 1002; ++n) {
        QFileInfo current(proposed);
        if (!current.exists() && !current.isSymLink())
            break;
        proposed = origin.filePath(base + " (" + QString::number(n) + ")" + suffix);
    }
    message.clear();
    stopped = locked = false;
    fraction = -1;
    emit changed();
    emit progressChanged();
    return true;
}

void ArchiveJob::cancel() {
    if (state) {
        state->cancel = true;
        emit changed();
    }
}

void ArchiveJob::start(QString target, const QString &password, bool show) {
    if (busy() || inputs.isEmpty())
        return;
    const bool zip = action == "zip";
    if (target.startsWith("~/"))
        target = QDir::home().filePath(target.mid(2));
    if (zip && !target.isEmpty() && !target.contains('/'))
        target = QFileInfo(inputs.first()).absoluteDir().filePath(target);
    if (!QDir::isAbsolutePath(target) || target.contains(QChar::Null) ||
        (zip && (target.endsWith('/') || QFileInfo(target).fileName().trimmed().isEmpty()))) {
        message = zip ? "Enter a ZIP file name." : "Choose a local folder.";
        emit changed();
        return;
    }
    target = QDir::cleanPath(target);
    if (zip && !target.endsWith(".zip", Qt::CaseInsensitive))
        target += ".zip";
    const QFileInfo info(target);
    // An explicitly selected existing folder receives the extracted items.
    // The proposed new directory is always published under a unique name.
    const bool into = action == "here" || (action == "extract" && target != proposed && info.isDir());
    const QFileInfo parent(into ? target : info.absolutePath());
    if (!parent.isDir() || !parent.isWritable() || parent.isSymLink() ||
        (zip && info.isDir()) || (!zip && target != proposed && info.exists() && !info.isDir())) {
        message = "Choose a writable destination with an existing parent folder.";
        emit changed();
        return;
    }

    auto work = std::make_shared<State>();
    state = work;
    fraction = -1;
    message.clear();
    emit changed();
    emit progressChanged();
    auto *watch = new QFutureWatcher<ArchiveIO::Result>(this);
    auto *poll = new QTimer(watch);
    connect(poll, &QTimer::timeout, this, [this, work] {
        if (state != work)
            return;
        const int percent = work->percent.load();
        if (percent >= 0 && fraction != percent / 100.0) {
            fraction = percent / 100.0;
            emit progressChanged();
        }
    });
    poll->start(70);
    connect(watch, &QFutureWatcher<ArchiveIO::Result>::finished, this, [this, watch, show, into, target, zip] {
        const auto output = watch->result();
        watch->deleteLater();
        state.reset();
        stopped = output.cancelled;
        locked = output.passwordRequired;
        message = output.error;
        emit changed();
        if (!stopped && (locked || !message.isEmpty()))
            return;
        inputs.clear();
        emit finished();
        if (!stopped) {
            const QString directory = !zip && show ? (into ? target : output.paths.value(0)) : QString();
            emit published(output.paths, directory);
        }
    });
    QPromise<ArchiveIO::Result> promise;
    promise.start();
    watch->setFuture(promise.future());
    QThreadPool::globalInstance()->start([work, files = inputs, target, password, into, zip,
                                          promise = std::move(promise)]() mutable {
        auto update = [work](qint64 done, qint64 total) {
            if (total > 0)
                work->percent = int(std::clamp(double(done) / total * 100, 0., 99.));
            return !work->cancel.load();
        };
        auto result = zip ? ArchiveIO::compress(files, target, update)
                          : ArchiveIO::extract(files.first(), target, into, password, update);
        promise.addResult(std::move(result));
        promise.finish();
    });
}
