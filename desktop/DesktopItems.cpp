#include "AppDefaults.h"
#include "DesktopItems.h"
#include <QClipboard>
#include <QDirIterator>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QPromise>
#include <QSet>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <algorithm>

namespace {
QString desktopRoot() {
    const auto path = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    if (path.isEmpty() || !QDir::isAbsolutePath(path)) return {};
    const QFileInfo dir(path);
    const auto root = dir.canonicalFilePath();
    // XDG_DESKTOP_DIR="$HOME" is the standard way to disable the desktop.
    if (!dir.isDir() || root.isEmpty() || root == "/" || root == QDir::home().canonicalPath())
        return {};
    return root;
}

QString iconFor(const QFileInfo &file) {
    if (file.isDir()) return "folder";
    const auto ext = file.suffix().toLower();
    static const QSet<QString> pictures{"png","jpg","jpeg","webp","bmp","gif","svg"};
    static const QSet<QString> archives{"zip","7z","rar","tar","gz","xz","bz2"};
    static const QSet<QString> audio{"mp3","ogg","flac","wav","m4a"};
    if (pictures.contains(ext)) return "photos";
    if (archives.contains(ext)) return "archive";
    if (audio.contains(ext)) return "music";
    return {};
}
} // namespace

DesktopItems::DesktopItems(QObject *parent) : QObject(parent) {
    timer.setInterval(5000);
    timer.setTimerType(Qt::VeryCoarseTimer);
    connect(&timer, &QTimer::timeout, this, &DesktopItems::refresh);
    connect(&job, &QFutureWatcher<Listing>::finished, this, [this] {
        scanning = false;
        if (!enabled) return;
        if (started != generation) {
            refresh();
            return;
        }
        const auto list = job.result();
        if (directory != list.directory || items != list.items) {
            directory = list.directory;
            items = list.items;
            emit changed();
        }
    });
}

void DesktopItems::setEnabled(bool on) {
    if (enabled == on) return;
    enabled = on;
    ++generation;
    if (on) {
        timer.start();
        refresh();
    } else {
        timer.stop();
        directory.clear();
        items.clear();
        emit changed();
    }
}

DesktopItems::Listing DesktopItems::scan() {
    Listing result;
    result.directory = desktopRoot();
    if (result.directory.isEmpty()) return result;
    QDirIterator files(result.directory, QDir::AllEntries | QDir::NoDotAndDotDot);
    QFileInfoList entries;
    // Keep a desktop accidentally set to a huge directory manageable.
    while (entries.size() < 512 && files.hasNext()) {
        const auto file = files.nextFileInfo();
        if (file.isDir() || file.isFile()) entries << file;
    }
    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
        if (a.isDir() != b.isDir()) return a.isDir();
        return a.fileName().localeAwareCompare(b.fileName()) < 0;
    });
    for (const auto &file : entries)
        result.items << QVariantMap{{"name", file.fileName()}, {"icon", iconFor(file)},
                                   {"directory", file.isDir()}};
    return result;
}

void DesktopItems::refresh() {
    if (!enabled || scanning) return;
    scanning = true;
    started = generation;
    QPromise<Listing> work;
    work.start();
    job.setFuture(work.future());
    QThreadPool::globalInstance()->start([work = std::move(work)]() mutable {
        work.addResult(scan());
        work.finish();
    });
}

bool DesktopItems::contains(const QString &name) const {
    if (!enabled || directory.isEmpty() || name.isEmpty() || name.contains('/') || name.contains(QChar::Null))
        return false;
    return std::any_of(items.cbegin(), items.cend(), [&](const auto &item) {
        return item.toMap().value("name") == name;
    });
}

void DesktopItems::open(const QString &name, bool reveal) {
    if (!contains(name) || qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) return;
    const auto client = QCoreApplication::applicationDirPath() + "/luma-desktop";
    const auto root = directory;
    QThreadPool::globalInstance()->start([root, client, name, reveal] {
        if (desktopRoot() != root) return;
        const QFileInfo file(QDir(root), name);
        if (!file.exists()) return;
        const auto path = file.absoluteFilePath();
        QProcess app;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("QT_WAYLAND_SHELL_INTEGRATION");
        app.setProgram(client);
        app.setArguments({"--show-items", path});
        // Inspect launchers and binaries in Files. Never execute the item
        // or follow a symbolic link supplied by the desktop directory.
        if (!reveal && !file.isSymLink()) {
            if ((file.isDir() || file.isFile()) && AppDefaults::open(file)) return;
            if (file.isDir())
                app.setArguments({"--files", path});
            else if (file.isFile() && !file.isExecutable() &&
                     file.suffix().compare("desktop", Qt::CaseInsensitive) != 0) {
                if (iconFor(file) == "photos") {
                    app.setArguments({"--photos", path});
                } else if (QFileInfo("/usr/bin/gio").isExecutable()) {
                    env.remove("LUMA_CONTROL");
                    env.remove("LUMA_NATIVE_SESSION");
                    app.setProgram("/usr/bin/gio");
                    app.setArguments({"open", QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)});
                }
            }
        }
        app.setProcessEnvironment(env);
        app.startDetached();
    });
}

bool DesktopItems::copy(const QStringList &names, bool pathsOnly) {
    if (names.isEmpty() || names.size() > items.size()) return false;
    QList<QUrl> urls;
    QStringList paths;
    QByteArray files("copy");
    for (const auto &name : names) {
        if (!contains(name)) return false;
        paths << QDir(directory).filePath(name);
        urls << QUrl::fromLocalFile(paths.last());
        files += '\n' + urls.last().toEncoded();
    }
    auto *clipboard = QGuiApplication::clipboard();
    if (pathsOnly)
        clipboard->setText(paths.join('\n'));
    else {
        auto *mime = new QMimeData;
        mime->setUrls(urls);
        mime->setData("x-special/gnome-copied-files", files);
        clipboard->setMimeData(mime);
    }
    return true;
}
