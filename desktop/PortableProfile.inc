// Included in Appearance.cpp to share the same allowlist and validation as
// normal profile edits. This private backup format never unpacks paths from
// the archive, runs scripts or imports online permissions and account files.
#include "FetchArt.h"
#include "SteamProject.h"
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QPromise>
#include <QSettings>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QThreadPool>

namespace {
constexpr qint64 mediaLimit = 512LL * 1024 * 1024;
constexpr qint64 manifestLimit = 6LL * 1024 * 1024;
constexpr auto signature = "LumaProfile/1\n";
const QStringList videos{"mp4", "m4v", "mov", "webm", "mkv"};
const QStringList pictures{"png", "jpg", "jpeg", "webp", "gif", "bmp", "avif"};

struct TransferResult {
    QString output;
    QString error;
};

bool validMedia(const QString &path, bool video) {
    const auto ext = QFileInfo(path).suffix().toLower();
    if (video && videos.contains(ext))
        return playableBackground(path);
    if (!pictures.contains(ext))
        return false;
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    if (reader.format() != (ext == "jpg" ? "jpeg" : ext.toLatin1()))
        return false;
    const auto dims = reader.size();
    return dims.width() > 0 && dims.height() > 0 && qint64(dims.width()) * dims.height() <= 64000000;
}

// An archive must never activate executable web content on another device.
bool externalWallpaper(const QString &path) {
    return SceneProject::supported(path) || WebProject::isHtml(path) || SteamProject::linkedVideo(path);
}

struct Media {
    QStringList paths;
    QVariantList files;
    qint64 bytes = 0;
    bool restoring = false;

    bool map(QString &key, bool video = false) {
        if (key.isEmpty())
            return true;
        if (restoring) {
            bool ok = false;
            const auto index = key.toInt(&ok);
            if (!ok || index < 0 || index >= paths.size() || QString::number(index) != key)
                return false;
            key = paths.at(index);
            return video || pictures.contains(QFileInfo(key).suffix());
        }
        const QFileInfo info(key);
        if (!video && !pictures.contains(info.suffix().toLower()))
            return false;
        int index = paths.indexOf(key);
        if (index < 0) {
            if (!info.isAbsolute() || !info.isFile() || info.isSymLink() || !info.isReadable() ||
                info.size() <= 0 || info.size() > mediaLimit - bytes || paths.size() >= 512 ||
                !validMedia(key, video))
                return false;
            bytes += info.size();
            index = paths.size();
            paths << key;
            files << QVariantMap{{"ext", info.suffix().toLower()}, {"size", info.size()}};
        }
        key = QString::number(index);
        return true;
    }

    bool visit(QVariantMap &opts) {
        // Custom icons live in the local data directory. Neither send a
        // reference to that directory nor activate a local ID from a backup.
        opts.remove("customIconPack");
        opts.remove("wallpaperAudio");
        if (opts.value("iconPack").toInt() == 2) opts["iconPack"] = 0;
        QString background = opts.value("wallpaper").toString();
        // Workshop subscriptions stay on the machine that owns them.
        if (!restoring && externalWallpaper(background)) background.clear();
        if (!map(background, true))
            return false;
        opts["wallpaper"] = background;
        for (const auto *name : {"barStartPicture", "loginPicture"}) {
            auto value = opts.value(name).toString();
            if (value.isEmpty())
                continue;
            if (!restoring) {
                value = QUrl(value).toLocalFile();
                if (value.isEmpty())
                    return false;
            }
            if (!map(value))
                return false;
            if (restoring) {
                const auto url = QUrl::fromLocalFile(value);
                if (QLatin1String(name) == "barStartPicture" && logoThumbnail(url).isEmpty())
                    return false;
                value = url.toString();
            }
            opts[name] = value;
        }
        auto screens = opts.value("outputWallpapers").toMap();
        if (!restoring)
            screens.removeIf([](auto it) { return externalWallpaper(it.value().toString()); });
        for (auto it = screens.begin(); it != screens.end(); ++it) {
            QString value = it.value().toString();
            if (!map(value, true))
                return false;
            it.value() = value;
        }
        if (opts.contains("outputWallpapers"))
            opts["outputWallpapers"] = screens;
        QVariantList widgets;
        for (const auto &v : opts.value("desktopWidgets").toList()) {
            auto entry = v.toMap();
            if (entry.contains("picture")) {
                auto path = entry["picture"].toString();
                if (!map(path))
                    return false;
                entry["picture"] = path;
            }
            widgets << entry;
        }
        opts["desktopWidgets"] = widgets;
        return true;
    }

    bool transform(QVariantMap &data) {
        auto active = data["current"].toMap();
        if (active.isEmpty() || !visit(active))
            return false;
        data["current"] = restoring ? normalized(active) : active;
        auto profiles = data["profiles"].toMap();
        if (profiles.size() > 256)
            return false;
        for (auto it = profiles.begin(); it != profiles.end(); ++it) {
            auto profile = it.value().toMap();
            if (!validName(it.key()) || profile.isEmpty() || !visit(profile))
                return false;
            it.value() = restoring ? normalized(profile) : profile;
        }
        data["profiles"] = profiles;
        auto collection = data["library"].toMap();
        auto groups = collection["collections"].toMap();
        if (groups.size() > 48)
            return false;
        static const QRegularExpression builtin("^builtin/[0-4]$");
        for (auto it = groups.begin(); it != groups.end(); ++it) {
            auto group = it.value().toStringList();
            if (!restoring) group.removeIf(externalWallpaper);
            if (it.key().isEmpty() || it.key().size() > 56 || group.size() > 256)
                return false;
            for (QString &entry : group)
                if (!builtin.match(entry).hasMatch()) {
                    if (!restoring)
                        entry = Appearance::installedMedia(entry);
                    if (!map(entry, true))
                        return false;
                }
            it.value() = group;
        }
        data["library"] =
            QVariantMap{{"collections", groups}, {"selected", collection["selected"].toString()}};
        auto terminal = data.value("terminal").toMap();
        if (terminal.contains("builtin")) {
            const auto name = terminal.value("builtin").toString();
            const auto tint = terminal.value("tint").toString();
            if (!FetchArt::valid(name,tint)) return false;
            data["terminal"] = QVariantMap{{"builtin",name},{"small",terminal.value("small").toBool()},
                                           {"tint",tint}};
        } else if (!terminal.isEmpty()) {
            QString path = terminal["image"].toString();
            if (path.isEmpty() || !map(path))
                return false;
            data["terminal"] = QVariantMap{{"image", path},
                                           {"width", qBound(12, terminal["width"].toInt(), 48)},
                                           {"height", qBound(2, terminal["height"].toInt(), 36)}};
        }
        return true;
    }
};

// Keep credential files, default handlers, history, device-specific display
// modes, sharing permissions and clipboard capture choices on the target.
QVariantMap userPreferences(const QString &base) {
    QVariantMap result;
    const QMap<QString, QStringList> allowed{
        {"files.ini", {"viewMode", "sortColumn", "descending", "showHidden"}},
        {"notifications.ini", {"dnd"}},
        {"session.ini", {"monogram", "name"}},
        {"taskbar.ini", {"pins", "splitApps"}}};
    for (auto it = allowed.begin(); it != allowed.end(); ++it) {
        const auto path = base + "/" + it.key();
        if (QFileInfo(path).isSymLink() || !QFileInfo(path).isFile() ||
            QFileInfo(path).size() > maxSettings)
            continue;
        QSettings file(path, QSettings::IniFormat);
        QVariantMap values;
        for (const auto &key : it.value()) {
            if (!file.contains(key))
                continue;
            const QVariant value = file.value(key);
            if (key == "pins" || key == "splitApps")
                values[key] = value.toStringList();
            else if (key == "name")
                values[key] = value.toString().simplified().left(100);
            else if (key == "viewMode" || key == "sortColumn")
                values[key] = value.toInt();
            else
                values[key] = value.toBool();
        }
        if (!values.isEmpty())
            result[it.key()] = values;
    }
    QFile layouts(base + "/layouts");
    if (!QFileInfo(layouts).isSymLink() && QFileInfo(layouts).isFile() && layouts.size() < 128 &&
        layouts.open(QIODevice::ReadOnly))
        result["layouts"] = QString::fromLatin1(layouts.read(128)).trimmed();
    return result;
}

QString terminalConfig(const QString &dir) {
    return QFileInfo(dir).absolutePath() + "/fastfetch/config.jsonc";
}

bool stream(QFile &source, QFile &destination, qint64 bytes, QCryptographicHash &digest) {
    while (bytes > 0) {
        const auto block = source.read(qMin<qint64>(bytes, 1024 * 1024));
        if (block.isEmpty() || destination.write(block) != block.size())
            return false;
        digest.addData(block);
        bytes -= block.size();
    }
    return true;
}

TransferResult pack(const QString &dir, const QString &destination, const QString &name) {
    QVariantMap active, profiles, library;
    if (!readMap(dir + "/appearance.json", active) ||
        !readMap(dir + "/appearance-profiles.json", profiles, maxProfiles) ||
        !readMap(dir + "/wallpaper-collections.json", library, maxProfiles))
        return {{}, "Check your appearance, saved profiles and wallpaper collections."};
    for (auto it = profiles.begin(); it != profiles.end(); ++it)
        it.value() = normalized(it.value().toMap());
    QVariantMap data{{"current", normalized(active)},
                     {"profiles", profiles},
                     {"library", library},
                     {"prefs", userPreferences(dir)}};
    QVariantMap terminal;
    if (readMap(terminalConfig(dir), terminal, 16384)) {
        const auto logo = terminal["logo"].toMap();
        const auto path = logo["source"].toString();
        const auto art = FetchArt::options(logo);
        if (!art.isEmpty())
            data["terminal"] = art;
        else if (logo["type"] == "kitty-direct" &&
            (QFileInfo(path).fileName().startsWith("luma-") ||
             QFileInfo(path).absolutePath().startsWith(dir + "/profile-media-")) &&
            QFileInfo(path).isFile())
            data["terminal"] =
                QVariantMap{{"image", path}, {"width", logo["width"]}, {"height", logo["height"]}};
    }
    Media media;
    if (!media.transform(data))
        return {{}, "Check for missing or unsupported media. The limit is 512 files and 512 MiB."};
    data["assets"] = media.files;
    const auto header = QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact) + "\n";
    const auto error = TransferResult{
        {}, "Cannot save a private transfer file. Check free space and folder permissions."};
    if (header.size() > manifestLimit || QFileInfo(destination).isSymLink() ||
        !QDir().mkpath(destination))
        return error;
    QTemporaryFile out(destination + "/.transfer-XXXXXX");
    if (!out.open() || !out.setPermissions(privateFile) ||
        out.write(signature) != qint64(QByteArrayView(signature).size()) ||
        out.write(header) != header.size())
        return error;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    digest.addData(header);
    for (int i = 0; i < media.paths.size(); ++i) {
        QFile file(media.paths[i]);
        const auto n = media.files[i].toMap().value("size").toLongLong();
        if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() != n ||
            !stream(file, out, n, digest))
            return error;
    }
    if (out.write(digest.result()) != 32 || !out.flush())
        return error;
    out.close();
    for (int i = 0; i < 1000; ++i) {
        const auto path =
            destination + "/" + name + (i ? QString(" (%1)").arg(i + 1) : QString()) + ".luma-profile";
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink())
            continue;
        if (!out.rename(path))
            return error;
        out.setAutoRemove(false);
        return {path, {}};
    }
    return error;
}

// Prepare all small configuration files before committing any of them. The
// target filenames are constants, never supplied by the imported document.
struct Batch {
    QMap<QString, QByteArray> before, after;

    bool add(const QString &name, const QByteArray &bytes) {
        QFile f(name);
        const auto info = QFileInfo(name);
        if (info.isSymLink() || bytes.size() > maxProfiles)
            return false;
        if (info.exists()) {
            if (!info.isFile() || info.size() > maxProfiles || !f.open(QIODevice::ReadOnly))
                return false;
            before[name] = f.read(maxProfiles + 1);
            if (f.error() != QFile::NoError || before[name].size() != info.size())
                return false;
        }
        after[name] = bytes;
        return true;
    }

    bool addMap(const QString &path, const QVariantMap &map, qint64 limit = maxProfiles) {
        const auto bytes = QJsonDocument::fromVariant(map).toJson(QJsonDocument::Compact);
        return bytes.size() <= limit && add(path, bytes);
    }

    bool addPreferences(const QString &dir, const QVariantMap &prefs) {
        const auto layouts = prefs.value("layouts").toString();
        if (!layouts.isEmpty()) {
            static const QRegularExpression codes(
                R"(\A[a-zA-Z0-9_-]{1,20}(,[a-zA-Z0-9_-]{1,20}){0,3}\z)");
            if (!codes.match(layouts).hasMatch() || !add(dir + "/layouts", layouts.toLatin1() + "\n"))
                return false;
        }
        for (auto file : {"session.ini", "files.ini", "notifications.ini", "taskbar.ini"}) {
            const auto values = prefs.value(file).toMap();
            if (values.isEmpty())
                continue;
            const QString path = dir + "/" + file;
            QTemporaryFile next(dir + "/.prefs-XXXXXX");
            if (!next.open() || !add(path, {}))
                return false;
            const auto old = before.value(path);
            if (next.write(old) != old.size())
                return false;
            next.close();
            {
                QSettings dest(next.fileName(), QSettings::IniFormat);
                const auto write = [&](const QString &key, const QVariant &v) {
                    if (values.contains(key))
                        dest.setValue(key, v);
                };
                if (QLatin1String(file) == "files.ini") {
                    write("viewMode", qBound(0, values.value("viewMode").toInt(), 8));
                    write("sortColumn", qBound(0, values.value("sortColumn").toInt(), 3));
                    for (auto key : {"descending", "showHidden"})
                        write(key, values.value(key).toBool());
                } else if (QLatin1String(file) == "session.ini") {
                    const auto name = values.value("name").toString().simplified().left(100);
                    write("name", name);
                    write("monogram", values.value("monogram").toBool());
                } else if (QLatin1String(file) == "notifications.ini") {
                    write("dnd", values.value("dnd").toBool());
                } else {
                    for (auto key : {"pins", "splitApps"}) {
                        const auto ids = values.value(key).toStringList();
                        static const QRegularExpression id(R"(\A[A-Za-z0-9_.+:@-]{1,256}\z)");
                        if (ids.size() > 256)
                            return false;
                        for (const auto &entry : ids)
                            if (!id.match(entry).hasMatch())
                                return false;
                        write(key, ids);
                    }
                }
                dest.sync();
                if (dest.status() != QSettings::NoError)
                    return false;
            }
            QFile result(next.fileName());
            if (!result.open(QIODevice::ReadOnly) || result.size() > maxSettings)
                return false;
            after[path] = result.read(maxSettings + 1);
            if (result.error() != QFile::NoError)
                return false;
        }
        return true;
    }

    bool commit() const {
        auto save = [](const QString &path, const QByteArray &bytes) {
            QSaveFile f(path);
            return !QFileInfo(path).isSymLink() && f.open(QIODevice::WriteOnly) &&
                   f.setPermissions(privateFile) && f.write(bytes) == bytes.size() && f.commit();
        };
        QStringList changed;
        for (auto it = after.begin(); it != after.end(); ++it) {
            if (!save(it.key(), it.value())) {
                for (const auto &name : changed) {
                    if (before.contains(name))
                        save(name, before.value(name));
                    else
                        QFile::remove(name);
                }
                return false;
            }
            changed << it.key();
        }
        return true;
    }
};

TransferResult unpack(const QString &dir, const QString &source) {
    const TransferResult invalid{{}, "Invalid or damaged Luma profile. No settings were imported."};
    const TransferResult busy{
        {}, "Cannot update local settings. Close conflicting editors and check available space."};
    const auto info = QFileInfo(source);
    QFile archive(source);
    if (!info.isAbsolute() || info.isSymLink() || !info.isFile() ||
        info.size() > mediaLimit + manifestLimit + 128 || !archive.open(QIODevice::ReadOnly) ||
        archive.readLine(32) != signature)
        return invalid;
    const auto header = archive.readLine(manifestLimit + 1);
    if (!header.endsWith('\n'))
        return invalid;
    auto data = QJsonDocument::fromJson(header).object().toVariantMap();
    auto files = data.value("assets").toList();
    if (files.size() > 512)
        return invalid;
    QTemporaryDir folder(dir + "/profile-media-XXXXXX");
    if (!folder.isValid())
        return busy;
    Media media;
    media.restoring = true;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    digest.addData(header);
    for (const auto &file : files) {
        const auto spec = file.toMap();
        const auto ext = spec.value("ext").toString();
        const auto n = spec.value("size").toLongLong();
        if (n < 1 || n > mediaLimit - media.bytes || (!videos.contains(ext) && !pictures.contains(ext)))
            return invalid;
        media.bytes += n;
        const auto path = folder.filePath(QString::number(media.paths.size()) + "." + ext);
        QFile saved(path);
        if (!saved.open(QIODevice::WriteOnly | QIODevice::NewOnly, privateFile) ||
            !stream(archive, saved, n, digest) || !saved.flush())
            return invalid;
        media.paths << path;
    }
    if (archive.read(33) != digest.result() || !archive.atEnd())
        return invalid;
    for (const auto &path : media.paths)
        if (!validMedia(path, true))
            return invalid;
    if (!media.transform(data))
        return invalid;

    QLockFile prefsLock(dir + "/appearance.json.lock"),
        collectionLock(dir + "/wallpaper-collections.json.lock");
    if (!prefsLock.tryLock(150) || !collectionLock.tryLock(150))
        return busy;
    Batch batch;
    QVariantMap profiles, active;
    if (!readMap(dir + "/appearance-profiles.json", profiles, maxProfiles) ||
        !readMap(dir + "/appearance.json", active))
        return busy;
    active.insert(data.value("current").toMap());
    auto incoming = data.value("profiles").toMap();
    for (auto it = incoming.begin(); it != incoming.end(); ++it) {
        QString name = it.key();
        int n = 1;
        while (profiles.keys().contains(name, Qt::CaseInsensitive)) {
            name = it.key().left(48).trimmed() + "-" + QString::number(++n);
            if (n > 1000 || !validName(name))
                return busy;
        }
        profiles[name] = it.value();
    }
    if (!batch.addMap(dir + "/appearance.json", active, maxSettings) ||
        !batch.addMap(dir + "/appearance-profiles.json", profiles) ||
        !batch.addPreferences(dir, data.value("prefs").toMap()))
        return busy;

    auto library = data.value("library").toMap();
    if (!library.value("collections").toMap().isEmpty() &&
        !batch.addMap(dir + "/wallpaper-collections.json", library))
        return busy;
    const auto terminal = data.value("terminal").toMap();
    const auto fast = terminalConfig(dir);
    QLockFile terminalLock(fast + ".luma-lock");
    QString warning;
    if (!terminal.isEmpty()) {
        QVariantMap config;
        if (!QDir().mkpath(QFileInfo(fast).absolutePath()) || !terminalLock.tryLock(150))
            return busy;
        if (readMap(fast, config, 16384)) {
            if (!QFileInfo::exists(fast + ".luma-logo") &&
                !batch.addMap(fast + ".luma-logo",
                              {{"present", config.contains("logo")}, {"logo", config.value("logo")}}))
                return busy;
            if (terminal.contains("builtin"))
                config["logo"] = FetchArt::logo(terminal["builtin"].toString(),
                                                terminal["small"].toBool(),terminal["tint"].toString());
            else config["logo"] = QVariantMap{{"type", "kitty-direct"},
                                         {"source", terminal["image"]},
                                         {"width", terminal["width"]},
                                         {"height", terminal["height"]}};
            if (!batch.addMap(fast, config, 16384))
                return busy;
        } else
            warning = "The custom Fastfetch file was left unchanged.";
    }
    if (!batch.commit())
        return busy;
    if (!media.paths.isEmpty())
        folder.setAutoRemove(false);
    return {warning, {}};
}
} // namespace

void Appearance::transferProfile(const QString &name, const QUrl &url) {
    if (transferring)
        return;
    const bool restore = !url.isEmpty();
    const auto label = profileName(name);
    if ((!restore && !validName(label)) ||
        (restore &&
         (!url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment()))) {
        report("Choose a local profile backup or a valid export name.");
        return;
    }
    transferring = true;
    emit transferChanged();
    report({});
    // Large video files are streamed on a worker. The job owns its paths
    // and never accesses the QML engine or a destroyed settings window.
    auto *watch = new QFutureWatcher<TransferResult>(this);
    connect(watch, &QFutureWatcher<TransferResult>::finished, this, [this, watch, restore] {
        const auto result = watch->result();
        watch->deleteLater();
        transferring = false;
        emit transferChanged();
        if (!result.error.isEmpty()) {
            report(result.error);
            emit transferDone(result.error);
            return;
        }
        if (restore) {
            reload();
            emit transferDone("Imported. Sign out and back in to refresh all apps. " + result.output);
        } else {
            exportedPath = result.output;
            emit exported();
            emit transferDone("Private backup ready. Keep the file in a safe place.");
        }
    });
    QPromise<TransferResult> job;
    watch->setFuture(job.future());
    QThreadPool::globalInstance()->start([job = std::move(job), restore, base = directory,
                                          destination = exportDirectory(), label, url]() mutable {
        job.start();
        job.addResult(restore ? unpack(base, url.toLocalFile()) : pack(base, destination, label));
        job.finish();
    });
}
