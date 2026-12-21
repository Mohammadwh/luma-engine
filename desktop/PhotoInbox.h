#pragma once

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemWatcher>
#include <QImageReader>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtEndian>

// HDQWalls stays in the user's browser. Only finished local files enter the
// preview, and neither a download nor a preview changes the desktop.
class PhotoInbox final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool watching READ watching NOTIFY changed)
public:
    explicit PhotoInbox(QObject *parent = nullptr)
        : QObject(parent), folder(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)) {
        scan.setSingleShot(true);
        expiry.setSingleShot(true);
        connect(&scan, &QTimer::timeout, this, &PhotoInbox::refresh);
        connect(&expiry, &QTimer::timeout, this, &PhotoInbox::stop);
        connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
            if (watching()) scan.start(200);
        });
        refresh();
    }

    QVariantList items() const { return recent; }
    bool watching() const { return monitoring; }

    static bool validPhoto(const QString &path) {
        const QFileInfo info(path);
        if (!info.isAbsolute() || path.contains(QChar::Null) || info.isSymLink() ||
            !info.isFile() || !info.isReadable() || info.size() <= 0 || info.size() > 80LL*1024*1024)
            return false;
        auto format = info.suffix().toLower().toLatin1();
        if (format == "jpg") format = "jpeg";
        if (format != "jpeg" && format != "png" && format != "webp" && format != "bmp" && format != "avif")
            return false;
        QFile input(path);
        if (!input.open(QIODevice::ReadOnly)) return false;
        // A browser can write directly to the final filename. A readable
        // header alone doesn't tell us a large transfer finished.
        if (format == "jpeg" || format == "png") {
            const auto end = QByteArray::fromHex(format == "jpeg" ? "ffd9" : "49454e44ae426082");
            if (!input.seek(info.size() - end.size()) || input.read(end.size()) != end) return false;
        } else if (format == "webp" || format == "bmp") {
            const auto bytes = input.read(12);
            if (bytes.size() != 12) return false;
            const bool webp = format == "webp";
            const qint64 declared = qFromLittleEndian<quint32>(bytes.constData() + (webp ? 4 : 2));
            if (declared + (webp ? 8 : 0) > info.size()) return false;
        }
        if (!input.seek(0)) return false;
        QImageReader reader(&input, format);
        reader.setAutoDetectImageFormat(false);
        if (!reader.canRead()) return false;
        const auto size = reader.size();
        return !size.isEmpty() && qint64(size.width()) * size.height() <= 64000000;
    }

    Q_INVOKABLE bool browse(const QString &category) {
        static const QStringList allowed{"nature", "abstract", "games", "cars", "anime",
                                         "photography", "animals", "digital-universe"};
        QUrl url("https://hdqwalls.com/");
        if (category == "popular") url.setPath("/popular-wallpapers");
        else if (allowed.contains(category)) url.setPath("/category/" + category + "-wallpapers");
        else if (category != "latest") return false;
        const auto before = files();
        if (!QDesktopServices::openUrl(url)) return false;
        beginWatch(before);
        return true;
    }

    Q_INVOKABLE void stop() {
        if (!monitoring) return;
        monitoring = false;
        expiry.stop();
        scan.stop();
        if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
        baseline.clear();
        candidate.clear();
        emit changed();
    }

    Q_INVOKABLE void refresh() {
        const auto list = files();
        QVariantList next;
        QFileInfo newest;
        for (const auto &photo : list) {
            const auto path = photo.absoluteFilePath();
            const bool fresh = watching() && !baseline.contains(path);
            if (next.size() == 24 && !fresh) continue;
            if (!validPhoto(path)) continue;
            if (fresh && newest.filePath().isEmpty()) newest = photo;
            if (next.size() < 24) {
                const auto url = QUrl::fromLocalFile(path);
                next << QVariantMap{{"name", photo.completeBaseName()}, {"url", url},
                                    {"thumb", url}, {"live", false}};
            }
            if (next.size() == 24 && (!watching() || !newest.filePath().isEmpty())) break;
        }
        if (next != recent) {
            recent = next;
            emit changed();
        }
        if (!watching()) return;
        if (watcher.directories().isEmpty() && available()) watcher.addPath(folder);
        if (newest.filePath().isEmpty()) {
            candidate.clear();
            // Some browsers create a zero-length destination and then only
            // write to that file. The directory won't send a second event.
            bool pending = watcher.directories().isEmpty();
            for (const auto &photo : list)
                if (!baseline.contains(photo.absoluteFilePath())) { pending = true; break; }
            if (pending) scan.start(2000);
            return;
        }
        const auto path = newest.absoluteFilePath();
        if (candidate != path || bytes != newest.size() || modified != newest.lastModified()) {
            candidate = path;
            bytes = newest.size();
            modified = newest.lastModified();
            stable.start();
        } else if (stable.elapsed() >= 900) {
            stop();
            emit arrived(QUrl::fromLocalFile(path));
            return;
        }
        scan.start(1000);
    }

signals:
    void changed();
    void arrived(const QUrl &file);

private:
    friend class PhotoInboxTest;
    bool available() const {
        const QFileInfo dir(folder);
        return dir.isAbsolute() && dir.isDir() && !dir.isSymLink() &&
               !dir.isRoot() && dir.absoluteFilePath() != QDir::homePath();
    }
    QFileInfoList files() const {
        if (!available()) return {};
        return QDir(folder).entryInfoList({"*.jpg", "*.jpeg", "*.png", "*.webp", "*.bmp", "*.avif"},
                                         QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Time);
    }
    void beginWatch(const QFileInfoList &before) {
        baseline.clear();
        for (const auto &photo : before) baseline.insert(photo.absoluteFilePath());
        candidate.clear();
        monitoring = true;
        if (watcher.directories().isEmpty() && available()) watcher.addPath(folder);
        expiry.start(10 * 60 * 1000);
        scan.start(100);
        emit changed();
    }

    const QString folder;
    QVariantList recent;
    QFileSystemWatcher watcher;
    QTimer scan, expiry;
    bool monitoring = false;
    QSet<QString> baseline;
    QString candidate;
    QDateTime modified;
    qint64 bytes = 0;
    QElapsedTimer stable;
};
