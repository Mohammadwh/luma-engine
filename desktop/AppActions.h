#pragma once
#include "PickerDirectory.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QProcess>
#include <QPromise>
#include <QThreadPool>
#include <QUrl>

// Clipboard writes are always initiated by a user action in a Luma window.
class AppActions final : public QObject {
    Q_OBJECT
    Q_PROPERTY(PickerDirectory *pickerDirectory READ pickerDirectory CONSTANT)
    PickerDirectory picker;

  public:
    PickerDirectory *pickerDirectory() { return &picker; }
    explicit AppActions(QObject *parent = nullptr) : QObject(parent) {
        connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] { ++revision; });
    }

    // Keep native paths separate from URLs. In a Linux file name, '#' and
    // '?' are literal characters and '%' is not necessarily an escape.
    Q_INVOKABLE QString pickerPath(const QUrl &url) const {
        return local(url) ? QDir::cleanPath(url.toLocalFile()) : QString();
    }

    Q_INVOKABLE QUrl pickerFolder(const QString &path, const QUrl &base) const {
        if (path.isEmpty() || path.contains(QChar::Null))
            return {};
        QString folder = path;
        if (path == "~" || path.startsWith("~/"))
            folder.replace(0, 1, QDir::homePath());
        else if (path.startsWith("file://"))
            folder = pickerPath(QUrl(path));
        if (folder.isEmpty() || (QDir::isRelativePath(folder) && !local(base)))
            return {};
        const QFileInfo info(QDir(base.toLocalFile()), QDir::cleanPath(folder));
        if (!info.isDir() || !info.isReadable() || !info.isExecutable())
            return {};
        return QUrl::fromLocalFile(info.absoluteFilePath());
    }

    Q_INVOKABLE bool pickerReadable(const QUrl &url) const {
        const QFileInfo file(pickerPath(url));
        return file.isFile() && file.isReadable();
    }

    Q_INVOKABLE void copyText(const QString &value) {
        ++revision;
        QGuiApplication::clipboard()->setText(value);
    }

    Q_INVOKABLE void copyPath(const QUrl &url) {
        if (local(url))
            copyText(url.toLocalFile());
    }

    Q_INVOKABLE bool showInFiles(const QUrl &url) {
        const QFileInfo info(url.toLocalFile());
        if (!local(url) || !info.exists())
            return false;
        return launchDesktop({info.isDir() ? "--files" : "--show-items", info.absoluteFilePath()});
    }

    Q_INVOKABLE bool openWallpapers() {
        return launchDesktop({"--wallpaper"});
    }

    Q_INVOKABLE void copyImage(const QUrl &url) {
        if (pending || !local(url) || !QFileInfo(url.toLocalFile()).isFile()) {
            emit imageCopied(false);
            return;
        }
        pending = true;
        auto *watcher = new QFutureWatcher<QImage>(this);
        // Do not overwrite a newer copy if the user switched apps or copied
        // something else while decoding the full-resolution photo.
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, ticket = revision] {
            const auto image = watcher->result();
            watcher->deleteLater();
            pending = false;
            if (ticket != revision || !QGuiApplication::focusWindow())
                return;
            if (!image.isNull())
                QGuiApplication::clipboard()->setImage(image);
            emit imageCopied(!image.isNull());
        });
        QPromise<QImage> result;
        result.start();
        watcher->setFuture(result.future());
        QThreadPool::globalInstance()->start([path = url.toLocalFile(), promise = std::move(result)]() mutable {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const auto size = reader.size();
            const bool oversized = size.isValid() && qint64(size.width()) * size.height() > 32 * 1024 * 1024;
            promise.addResult(oversized ? QImage{} : reader.read());
            promise.finish();
        });
    }

  signals:
    void imageCopied(bool success);

  private:
    static bool launchDesktop(const QStringList &args) {
        QProcess app;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("QT_WAYLAND_SHELL_INTEGRATION");
        app.setProcessEnvironment(env);
        app.setProgram(QCoreApplication::applicationDirPath() + "/luma-desktop");
        app.setArguments(args);
        return app.startDetached();
    }

    static bool local(const QUrl &url) {
        return url.isLocalFile() && url.host().isEmpty() && QFileInfo(url.toLocalFile()).isAbsolute();
    }

    bool pending = false;
    quint64 revision = 0;
};
