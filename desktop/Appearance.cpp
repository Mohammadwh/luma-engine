#include "Appearance.h"
#include "WebAccess.h"
#include "SceneProject.h"
#include "CustomIconPack.h"
#include "GlassTexture.h"
#include "PersonalizationOptions.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QProcess>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// External preferences require an explicit click. Imported styles, a theme
// reset or a change to the Luma button style never alter another app.
bool Appearance::setAppCaptions(const QString &app, bool remove) {
    if (captionsBusy || !QStringList{"firefox", "gtk3", "gtk4", "code", "oss", "codium"}.contains(app))
        return false;
    const QStringList styles{"windows", "compact", "lights"};
    QStringList args{"--app", app, "--style", styles.value(current.value("captionStyle").toInt(), "windows")};
    if (remove) args << "--remove";
    auto *process = new QProcess(this);
    captionsBusy = true;
    auto done = [this, process](bool ok) {
        captionsBusy = false;
        const auto output = ok ? process->readAllStandardOutput() : process->readAllStandardError();
        auto note = QString::fromUtf8(output).trimmed();
        if (note.isEmpty()) note = tr("Unable to run the installed Luma title bar helper.");
        process->deleteLater();
        emit appCaptionsDone(note.left(420));
    };
    connect(process, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && !code);
    });
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) done(false);
    });
    process->start(QCoreApplication::applicationDirPath() + "/luma-firefox-theme", args);
    return true;
}

// Rebase only media shipped under a versioned Luma installation. Absolute
// paths to user pictures, URLs, and missing files without a match are preserved.
QString Appearance::installedMedia(const QString &path, const QString &assets) {
    if (!path.startsWith("/usr/local/lib/luma-")) return path;
    static const QRegularExpression pattern(QStringLiteral(
        R"(\A/usr/local/lib/luma-[0-9]+(?:\.[0-9]+){2}/share/luma/desktop/(interactive/moonlit-pines/scene\.pkg|interactive/prism-tide/scene\.json|interactive/(?:tidal-glass|ember-dunes)/index\.html|wallpaper\.png|backgrounds/win-(?:bloom-(?:light|dark)|captured-[1-4])\.jpg|(?:backgrounds|logos|motion)/[A-Za-z0-9_-]+\.(?:webp|png|mp4))\z)"));
    const auto match = pattern.match(path);
    if (!match.hasMatch()) return path;
    const auto base = assets.isEmpty() ? QCoreApplication::applicationDirPath()+"/../share/luma/desktop" : assets;
    auto relative = match.captured(1);
    // Migrate only the six retired bundled clips. User videos and Luma's
    // own Blue Bloom always retain their original format.
    static const QRegularExpression still(QStringLiteral(
        R"(\Amotion/(win-(?:bloom-(?:light|dark)|captured-[1-4]))\.mp4\z)"));
    const auto legacy = still.match(relative);
    if (legacy.hasMatch())
        relative = "backgrounds/" + legacy.captured(1) + ".jpg";
    const QFileInfo file(QDir::cleanPath(base + "/" + relative));
    return file.isFile() && file.isReadable() ? file.absoluteFilePath() : path;
}

namespace {
static bool playableBackground(const QString &path) {
    if (SceneProject::supported(path)) return !SceneProject::item(QUrl::fromLocalFile(path)).isEmpty();
    if (WebProject::isHtml(path)) return WebAccess::approved(QUrl::fromLocalFile(path));
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (!QStringList{"mp4","m4v","mov","webm","mkv"}.contains(suffix))
        return QImageReader(path).canRead();
    QProcess probe;
    probe.start("/usr/bin/ffprobe",{"-v","error","-protocol_whitelist","file",
        "-format_whitelist","mov,matroska,webm","-select_streams","V:0",
        "-show_entries","stream=width,height","-of","csv=p=0",path});
    if (!probe.waitForFinished(2500) || probe.exitCode()!=0) return false;
    const auto dims = probe.readAllStandardOutput().trimmed().split(',');
    return dims.size() >= 2 && dims[0].toInt()>0 && dims[1].toInt()>0;
}

// Keep only a local path in private preferences. The UI receives a small
// re-encoded raster, never a URL supplied by a downloaded theme.
QUrl logoThumbnail(const QUrl &url) {
    const QString path = url.toLocalFile();
    if (!url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() ||
        url.hasFragment() || path.contains(QChar::Null) || url.toString().size() >= 4096)
        return {};
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.isSymLink() || !info.isFile() ||
        info.size() <= 0 || info.size() > 8 * 1024 * 1024)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto format = QImageReader::imageFormat(&file);
    if (format != "png" && format != "jpeg" && format != "webp") return {};
    QImageReader reader(&file, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 4096 || size.height() > 4096) return {};
    if (size.width() > 192 || size.height() > 192)
        reader.setScaledSize(size.scaled(192,192,Qt::KeepAspectRatio).expandedTo(QSize(1,1)));
    const auto image = reader.read();
    QBuffer png;
    if (image.isNull() || !png.open(QIODevice::WriteOnly) || !image.save(&png,"PNG")) return {};
    return QUrl::fromEncoded("data:image/png;base64," + png.data().toBase64());
}

// Older presets also wrote the Start icon. Recognize their palette and
// layout signatures once, preserving independently selected icons.
bool presetLogo(const QVariantMap &values) {
    if (values.contains("barLogoVersion")) return false;
    const auto color = values.value("barColor").toString().toLower();
    switch (values.value("barStart").toInt()) {
    case 1: return color == "#142635" || color == "#1f4358";
    case 2: return color == "#004eac";
    case 3: return values.value("barFinder").toBool() || color == "#26233a" ||
                   color == "#232629" || color == "#15171b" || color == "#304058" ||
                   (values.value("barFinish").toInt() == 3 && values.value("barRadius").toInt() == 31 &&
                    values.value("barMargin").toInt() == 9);
    default: return false;
    }
}

bool outputId(const QString &name) {
    static const QRegularExpression safe(R"(^[A-Za-z0-9_-][A-Za-z0-9_.-]{0,79}$)");
    return safe.match(name).hasMatch() && name != "__proto__" && name != "constructor";
}

// Keep a slot for each control, even when a device is absent or its icon is
// hidden. Older profiles may omit controls that were introduced later.
QStringList trayOrder(const QVariant &value) {
    QStringList remaining{"tray", "layout", "network", "sound", "battery", "clock", "notifications"};
    QStringList order;
    for (const auto &entry : value.toList()) {
        const auto id = entry.toString();
        if (remaining.removeOne(id))
            order.append(id);
        if (remaining.isEmpty()) break;
    }
    order.append(remaining);
    return order;
}

// Imported profiles are merged onto live settings. Restore pre-Windows 11
// taskbar defaults before merging, without touching unrelated partial themes.
void migrateTaskbar(QVariantMap &out, const QVariantMap &in) {
    if (!in.isEmpty() && !in.contains("barAppearance")) {
        out.insert("barAppearance", 0);
        if (!in.contains("barSearch")) out.insert("barSearch", 0);
    }
}

QVariantMap normalized(const QVariantMap &in) {
    const auto flag = [&](const char *key, bool fallback) {
        const auto v = in.value(key);
        return v.metaType().id() == QMetaType::Bool ? v.toBool() : fallback;
    };
    const auto number = [&](const char *key, int value, int low, int high) {
        bool ok;
        int n = in.value(key).toInt(&ok);
        return ok ? std::clamp(n, low, high) : value;
    };
    const QColor accent(in.value("accent").toString());
    const auto file = Appearance::installedMedia(in.value("wallpaper").toString());
    const QFileInfo image(file);
    const bool custom = !file.isEmpty() && image.isAbsolute() && !file.contains(QChar::Null)
                        && image.isFile() && image.isReadable();
    QVariantMap out{{"accent", accent.isValid() ? accent.name() : QStringLiteral("#2aabee")},
            {"palette", number("palette", 0, 0, 9)},
            {"opacity", number("opacity", 98, 82, 100)},
            {"radius", number("radius", 9, 0, 18)},
            {"dim", number("dim", 0, 0, 70)},
            {"wallpaper", custom ? file : QString()},
            {"material", flag("material", true)},
            {"animations", flag("animations", true)},
            {"taskbarLeft", flag("taskbarLeft", false)},
            {"showSearch", flag("showSearch", true)}};
    QVariantMap pictures;
    const auto overrides = in.value("outputWallpapers").toMap();
    for (auto it = overrides.cbegin(); it != overrides.cend() && pictures.size() < 32; ++it) {
        const auto path = Appearance::installedMedia(it.value().toString());
        if (!outputId(it.key()) || path.size() > 4096 || path.contains(QChar::Null)) continue;
        const QFileInfo entry(path);
        if (!path.isEmpty() && entry.isAbsolute() && entry.isFile() && entry.isReadable())
            pictures.insert(it.key(), path);
    }
    out["outputWallpapers"] = pictures;
    // Quick Settings has a dedicated tile editor. Persist the order alongside
    // the other appearance options so profile switches restore it too.
    static const QStringList allowed{"wifi", "bluetooth", "airplane", "saver", "focus",
                                      "access", "mic", "sound", "display", "game"};
    const auto order = in.value("quickTiles").toString();
    auto keys = order.left(100).split(',');
    const bool unique = keys.removeDuplicates() == 0;
    const bool valid = unique && order.size() <= 100 && keys.size() <= allowed.size() &&
        std::all_of(keys.cbegin(), keys.cend(), [](const auto &key) { return allowed.contains(key); });
    out.insert("quickTiles", valid ? order : allowed.mid(0, 6).join(','));
    out.insert("barTrayOrder", trayOrder(in.value("barTrayOrder")));
    out["rotationEnabled"] = flag("rotationEnabled",false);
    out["rotationPeriod"] = number("rotationPeriod",2,0,7);
    extendOptions(out, in);
    // Previous installations used the theme surface and search box. Only new
    // configurations and explicit resets should adopt the Windows 11 layout.
    migrateTaskbar(out, in);
    const auto pack = in.value("customIconPack").toString();
    out["customIconPack"] = CustomIconPack::validId(pack) ? pack : QString();
    for (const auto *key : {"loginPicture", "barStartPicture"}) {
        const auto source = QUrl(out.value(key).toString()).toLocalFile();
        const auto resolved = Appearance::installedMedia(source);
        if (resolved != source) out[key] = QUrl::fromLocalFile(resolved).toString();
    }
    auto widgets = out.value("desktopWidgets").toList();
    for (auto &entry : widgets) {
        auto item = entry.toMap();
        if (!item.contains("picture")) continue;
        item["picture"] = Appearance::installedMedia(item.value("picture").toString());
        entry = item;
    }
    out["desktopWidgets"] = widgets;
    if (presetLogo(in)) out.insert("barStart",0);
    out.insert("barLogoVersion",1);
    // Upgrade the former default once. Keep manual dimensions and imported profiles.
    if (!in.contains("barSizingVersion") && in.value("barHeight").toInt() == 64 &&
        in.value("barIconSize",31).toInt() == 31 && in.value("barShape").toInt() == 0 &&
        in.value("barMargin").toInt() == 0 && in.value("barSpacing",21).toInt() == 21) {
        out.insert("barHeight",48);
        out.insert("barIconSize",24);
    }
    out.insert("barSizingVersion",1);
    // Preserve pre-0.8 profiles while making the four-way edge authoritative.
    if (!in.contains("barEdge") && flag("barTop", false))
        out.insert("barEdge", 1);
    out.insert("barTop", out.value("barEdge").toInt() == 1);
    return out;
}

constexpr qint64 maxSettings = 256 * 1024;
constexpr qint64 maxProfiles = 2 * 1024 * 1024;
constexpr auto privateFile = QFile::ReadOwner | QFile::WriteOwner;

bool readMap(const QString &path, QVariantMap &contents, qint64 limit = maxSettings) {
    QFileInfo info(path);
    if (info.isSymLink())
        return false;
    if (!info.exists())
        return true;
    QFile file(path);
    if (!info.isFile() || info.size() > limit || !file.open(QIODevice::ReadOnly))
        return false;
    const auto bytes = file.read(limit + 1);
    if (file.error() != QFile::NoError || bytes.size() > limit)
        return false;
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject())
        return false;
    contents = document.object().toVariantMap();
    return true;
}

bool writeMap(const QString &path, const QVariantMap &contents, qint64 limit = maxSettings) {
    const auto data = QJsonDocument::fromVariant(contents).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    return data.size() <= limit && !QFileInfo(path).isSymLink() && file.open(QIODevice::WriteOnly)
        && file.setPermissions(privateFile) && file.write(data) == data.size() && file.commit();
}

bool validName(const QString &name) {
    static const QRegularExpression pattern(
        QStringLiteral(R"(\A[\p{L}\p{N}_-][\p{L}\p{M}\p{N}\x{200C} _.\-]{0,59}\z)"));
    return !name.endsWith('.') && name.toUtf8().size() <= 200 && pattern.match(name).hasMatch();
}

QString profileName(const QString &input) {
    return input.trimmed().normalized(QString::NormalizationForm_C);
}

// Restrict untrusted vectors to static geometry and local gradients. This
// keeps image, stylesheet, script, animation and recursive use elements out
// of the SVG reader, even though only the decoded bitmap is ever installed.
bool staticIconSvg(const QByteArray &bytes) {
    static const QSet<QString> shapes{
        "svg", "g", "defs", "title", "desc", "path", "rect", "circle", "ellipse", "line",
        "polygon", "polyline", "linearGradient", "radialGradient", "stop", "clipPath"};
    static const QRegularExpression localPaint(QStringLiteral(R"(\Aurl\(#[a-zA-Z0-9_.:-]+\)\z)"));
    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(128);
    int depth = 0, elements = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::ProcessingInstruction
            || token == QXmlStreamReader::EntityReference)
            return false;
        if (xml.isEndElement()) --depth;
        if (!xml.isStartElement()) continue;
        const auto element = xml.qualifiedName().toString();
        if ((elements == 0) != (element == "svg") || !shapes.contains(element) ||
            ++depth > 24 || ++elements > 1024) return false;
        for (const auto &a : xml.attributes()) {
            const auto name = a.name().toString().toLower();
            const auto value = a.value().trimmed().toString();
            if (name == "href" || name == "src" || name == "base" || name.startsWith("on") ||
                value.contains('@') || value.contains('\\') ||
                (value.contains("url", Qt::CaseInsensitive) && !localPaint.match(value).hasMatch()))
                return false;
        }
    }
    return elements > 0 && !xml.hasError();
}

QByteArray iconPng(int folder, const QString &name, const QByteArray &format, qint64 &remaining) {
    // Pin the selected directory and refuse FIFOs and links, including
    // replacements made after the directory picker returned.
    const auto leaf = name.toUtf8() + "." + format;
    const int fd = ::openat(folder, leaf.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return {};
    const auto closeFile = qScopeGuard([fd] { ::close(fd); });
    const bool vector = format == "svg";
    const qint64 limit = vector ? 128 * 1024 : 2 * 1024 * 1024;
    struct stat fileInfo{};
    if (::fstat(fd, &fileInfo) || !S_ISREG(fileInfo.st_mode) || fileInfo.st_size <= 0 ||
        fileInfo.st_size > limit || fileInfo.st_size > remaining) return {};
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly)) return {};
    auto data = file.read(fileInfo.st_size + 1);
    if (data.size() != fileInfo.st_size || file.error() != QFile::NoError) return {};
    remaining -= data.size();
    if (vector && !staticIconSvg(data)) return {};
    QBuffer source(&data);
    if (!source.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&source, format);
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 2048 || size.height() > 2048) return {};
    if (vector || size.width() > 256 || size.height() > 256)
        reader.setScaledSize(size.scaled(256, 256, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    const auto sourceImage = reader.read();
    if (sourceImage.isNull() || sourceImage.width() > 256 || sourceImage.height() > 256) return {};

    // Repaint into a fresh image to discard metadata and extra frames.
    QImage raster(sourceImage.size(), QImage::Format_ARGB32_Premultiplied);
    raster.fill(Qt::transparent);
    QPainter(&raster).drawImage(0, 0, sourceImage);
    // Empty or unsupported artwork must not hide a control.
    const auto pixels = reinterpret_cast<const QRgb *>(raster.constBits());
    if (!pixels || std::none_of(pixels, pixels + raster.sizeInBytes() / sizeof(QRgb),
                               [](QRgb pixel) { return qAlpha(pixel) != 0; }))
        return {};
    QBuffer png;
    if (!png.open(QIODevice::WriteOnly) || !raster.save(&png, "PNG")) return {};
    return png.data();
}
} // namespace

Appearance::Appearance(QObject *parent)
    : QObject(parent),
      directory(QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
                    .filePath("luma")),
      path(directory + "/appearance.json"), profilesPath(directory + "/appearance-profiles.json"),
      standard(normalized({})), current(standard) {
    QDir().mkpath(directory);
    debounce.setInterval(35);
    debounce.setSingleShot(true);
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] { debounce.start(); });
    connect(&watcher, &QFileSystemWatcher::fileChanged, this, [this] { debounce.start(); });
    connect(&debounce, &QTimer::timeout, this, &Appearance::reload);
    reload();
}

QVariantList Appearance::categories() const { return preferenceGroups(); }

void Appearance::reload() {
    if (!watcher.directories().contains(directory))
        watcher.addPath(directory);
    for (const auto &name : {path, profilesPath})
        if (QFileInfo::exists(name) && !watcher.files().contains(name))
            watcher.addPath(name);
    QVariantMap profiles;
    if (readMap(profilesPath, profiles, maxProfiles))
        listProfiles(profiles);
    else
        report("Could not read saved profiles.");
    QVariantMap raw;
    if (!readMap(path, raw)) {
        report("The appearance file is invalid. Reset to restore defaults.");
        return;
    }
    const auto next = normalized(raw);
    if (canUndo() && !history.constLast().matches(next)) {
        history.clear();
        emit historyChanged();
    }
    update(next);
}

void Appearance::update(const QVariantMap &next) {
    if (current == next)
        return;
    if (next.value("barStartPicture") != current.value("barStartPicture"))
        logoImage = logoThumbnail(QUrl(next.value("barStartPicture").toString()));
    if (next.value("customIconPack") != current.value("customIconPack")) {
        iconName.clear();
        iconCount = 0;
        const auto id = next.value("customIconPack").toString();
        const auto dir = CustomIconPack::directory(id);
        QVariantMap metadata;
        if (!dir.isEmpty() && readMap(dir + "/manifest.json", metadata, 16384)) {
            for (const auto &name : lumaIconNames())
                if (!CustomIconPack::iconPath(id, name).isEmpty()) ++iconCount;
            if (iconCount)
                iconName = metadata.value("name").toString().simplified().left(80);
        }
    }
    current = next;
    emit changed();
}

bool Appearance::report(const QString &error) {
    if (message != error) {
        message = error;
        emit errorChanged();
    }
    return error.isEmpty();
}

bool Appearance::Change::matches(const QVariantMap &values) const {
    for (auto it = after.cbegin(); it != after.cend(); ++it)
        if (values.value(it.key()) != it.value())
            return false;
    return true;
}

bool Appearance::commit(const QVariantMap &changes, Edit edit) {
    // Files, Photos and Settings can all update appearance before their file
    // watchers run. Merge on disk under a lock and preserve unrecognized keys.
    QLockFile lock(path + ".lock");
    if (!QDir().mkpath(directory) || !lock.tryLock(150))
        return report("The appearance settings are busy. Please try again.");
    QVariantMap raw;
    if (!readMap(path, raw) && edit != Edit::Reset)
        return report("Cannot read the appearance settings. Reset to restore defaults.");
    const auto previous = normalized(raw);
    if (edit == Edit::Undo && (!canUndo() || !history.constLast().matches(previous))) {
        lock.unlock();
        reload();
        return report("These settings changed in another window.");
    }
    // A manual picture or color selection made while a timer was pending wins.
    if (edit == Edit::Rotate && (!previous["rotationEnabled"].toBool() ||
        previous["wallpaperMode"].toInt()!=0 || previous["wallpaper"]!=current["wallpaper"])) {
        lock.unlock();
        reload();
        return false;
    }
    auto values = previous;
    if (edit == Edit::Output) {
        // Merge a single connector under the same lock as the rest of the
        // settings. Another open window may just have changed a different one.
        auto overrides = previous.value("outputWallpapers").toMap();
        const auto name = changes.value("output").toString();
        const auto path = changes.value("path").toString();
        if (path.isEmpty()) overrides.remove(name);
        else overrides.insert(name, path);
        if (overrides.size() > 32) return report("Too many individual display backgrounds.");
        values.insert("outputWallpapers", overrides);
    } else {
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            if (standard.contains(it.key()))
                values.insert(it.key(), it.value());
    }
    if (changes.contains("wallpaperMode") && changes["wallpaperMode"].toInt()!=0)
        values["rotationEnabled"]=false;
    if (changes.contains("barTop") && !changes.contains("barEdge"))
        values.insert("barEdge", changes.value("barTop").toBool() ? 1 : 0);
    const auto next = normalized(values);
    raw.insert(next);
    if (!writeMap(path, raw))
        return report("Could not save your appearance. Check your configuration folder.");
    lock.unlock();

    const bool wasUndoable = canUndo();
    if (edit == Edit::Undo) {
        history.removeLast();
        lastEdit.invalidate();
    } else if (previous != next && edit != Edit::Rotate) {
        Change delta;
        for (auto it = next.cbegin(); it != next.cend(); ++it) {
            if (previous.value(it.key()) == it.value())
                continue;
            delta.before.insert(it.key(), previous.value(it.key()));
            delta.after.insert(it.key(), it.value());
        }
        // Treat a burst of slider changes as one undoable gesture.
        const bool slider = edit == Edit::Apply && changes.size() == 1 && !changes.contains("iconPack") && delta.after.size() == 1
            && delta.after.cbegin().value().metaType().id() == QMetaType::Int;
        if (slider && lastEdit.isValid() && lastEdit.elapsed() < 500 && canUndo()
            && history.constLast().after == delta.before) {
            history.last().after = delta.after;
            if (history.constLast().before == delta.after)
                history.removeLast();
        } else {
            if (history.size() >= 32)
                history.removeFirst();
            history.append(delta);
        }
        if (slider)
            lastEdit.start();
        else
            lastEdit.invalidate();
    }
    if (wasUndoable != canUndo())
        emit historyChanged();
    update(next);
    return report({});
}

bool Appearance::apply(const QVariantMap &changes) {
    auto filtered = changes;
    filtered.remove("wallpaper");
    filtered.remove("outputWallpapers");
    filtered.remove("barStartPicture");
    filtered.remove("customIconPack");
    return commit(filtered);
}

bool Appearance::undo() {
    if (!canUndo())
        return false;
    return commit(history.constLast().before, Edit::Undo);
}

bool Appearance::resetKeys(const QStringList &keys) {
    QVariantMap changes;
    for (const auto &key : keys)
        if (standard.contains(key))
            changes.insert(key, standard.value(key));
    return commit(changes);
}

bool Appearance::setStartLogo(const QUrl &image) {
    if (image.isEmpty()) return resetKeys({"barStart","barStartPicture"});
    if (logoThumbnail(image).isEmpty())
        return report("Choose a local PNG, JPEG or WebP up to 8 MB and 4096 × 4096 pixels.");
    return commit({{"barStartPicture",image.toString()}, {"barStart",4}});
}

bool Appearance::importIconPack(const QUrl &folder) {
    const auto local = folder.toLocalFile();
    const QFileInfo info(QDir::cleanPath(local));
    if (!folder.isLocalFile() || !folder.authority().isEmpty() || folder.hasQuery() || folder.hasFragment()
        || local.contains(QChar::Null) || local.size() > 4096 || !info.isAbsolute() || !info.isDir()
        || info.isSymLink())
        return report("Choose a local icon folder, without symbolic links.");
    const int fd = ::open(QFile::encodeName(info.filePath()).constData(),
                          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return report("Could not open the selected icon folder.");
    const auto closeFolder = qScopeGuard([fd] { ::close(fd); });
    const auto base = CustomIconPack::root();
    if (base.isEmpty() || QFileInfo(base).isSymLink() || !QDir().mkpath(base))
        return report("Cannot create the local icon library.");
    QTemporaryDir staging(base + "/.import-XXXXXX");
    if (!staging.isValid()) return report("Could not prepare a private icon folder.");
    auto label = info.fileName().simplified().left(80);
    if (label.isEmpty()) label = "Custom icons";
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(label.toUtf8());
    qint64 remaining = 24 * 1024 * 1024;
    int count = 0;
    for (const auto &name : lumaIconNames()) {
        auto png = iconPng(fd, name, "png", remaining);
        if (png.isEmpty()) png = iconPng(fd, name, "svg", remaining);
        if (png.isEmpty()) continue;
        QFile file(staging.filePath(name + ".png"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, privateFile)
            || file.write(png) != png.size() || !file.flush())
            return report("Could not save the imported icons. Check available space.");
        hash.addData(QByteArray(1, '\0') + name.toUtf8());
        hash.addData(QCryptographicHash::hash(png, QCryptographicHash::Sha256));
        ++count;
    }
    if (!count)
        return report("No supported icons found. Choose a folder with named PNG or static SVG files such as folder.png or search.svg.");
    if (!writeMap(staging.filePath("manifest.json"), {{"name", label}, {"count", count}}))
        return report("Could not save the icon pack details.");

    // Publish only a complete pack. Old IDs stay available for Undo, saved
    // profiles, and processes which have not received the new settings yet.
    const auto id = QString::fromLatin1(hash.result().toHex());
    const auto destination = base + "/" + id;
    if (QDir().rename(staging.path(), destination))
        staging.setAutoRemove(false);
    else if (CustomIconPack::directory(id).isEmpty())
        return report("Could not install this icon pack.");
    return commit({{"iconPack", 2}, {"customIconPack", id}});
}

QVariantList Appearance::cursorThemes() const { return CursorThemes::list(); }

QVariantMap Appearance::outputWallpaperUrls() const {
    auto urls = current.value("outputWallpapers").toMap();
    for (auto &value : urls) value = QUrl::fromLocalFile(value.toString());
    return urls;
}

bool Appearance::setOutputWallpaper(const QString &output, const QUrl &image) {
    if (output.isEmpty()) return setWallpaper(image);
    if (!outputId(output)) return report("Choose a connected display.");
    const QString name = image.toLocalFile();
    if (!image.isEmpty() && (!image.isLocalFile() || !image.authority().isEmpty() || image.hasQuery() ||
        image.hasFragment() || name.size() > 4096 || name.contains(QChar::Null) ||
        !QFileInfo(name).isAbsolute() || !QFileInfo(name).isFile() || !playableBackground(name)))
        return report("Choose a local picture, GIF, MP4, MOV, MKV or WebM video.");
    return commit({{"output", output}, {"path", name}}, Edit::Output);
}

bool Appearance::setWallpaper(const QUrl &image) {
    const QString name = image.toLocalFile();
    if (!image.isEmpty() && (!image.isLocalFile() || !image.host().isEmpty() ||
        !QFileInfo(name).isAbsolute() || !QFileInfo(name).isFile() || !playableBackground(name)))
        return report("Choose a local picture, GIF, MP4, MOV, MKV or WebM video.");
    return commit({{"wallpaper", name}, {"wallpaperMode", 0}, {"rotationEnabled",false}});
}

bool Appearance::rotateWallpaper(const QUrl &picture, bool automatic) {
    return commit({{"wallpaper",picture.toLocalFile()},{"wallpaperMode",0}},automatic ? Edit::Rotate : Edit::Apply);
}

bool Appearance::reset() { return commit(standard, Edit::Reset); }

void Appearance::listProfiles(const QVariantMap &entries) {
    QStringList result;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it)
        if (validName(it.key()) && !it.value().toMap().isEmpty())
            result.append(it.key());
    result.sort(Qt::CaseInsensitive);
    if (names != result) {
        names = result;
        emit profilesChanged();
    }
}

bool Appearance::changeProfile(const QString &input, bool replace, bool remove) {
    const auto name = profileName(input);
    if (!validName(name))
        return report("Choose a name with up to 60 letters, numbers, spaces, dots, dashes or underscores.");
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(150))
        return report("The appearance settings are busy. Please try again.");
    QVariantMap entries;
    if (!readMap(profilesPath, entries, maxProfiles))
        return report("Could not read saved profiles.");
    if (remove) {
        if (!entries.remove(name))
            return report("This profile no longer exists.");
    } else {
        if (entries.keys().contains(name, Qt::CaseInsensitive) && !(replace && entries.contains(name)))
            return report("This profile already exists. Choose another name or replace it.");
        if (replace && !entries.contains(name))
            return report("This profile no longer exists.");
        QVariantMap raw;
        if (!readMap(path, raw))
            return report("Could not read the current settings.");
        auto values = entries.value(name).toMap();
        values.insert(normalized(raw));
        entries.insert(name, values);
    }
    if (!writeMap(profilesPath, entries, maxProfiles))
        return report("Cannot save profiles. Check available space or remove an unused profile.");
    lock.unlock();
    listProfiles(entries);
    return report({});
}

bool Appearance::saveProfile(const QString &name, bool replace) {
    return changeProfile(name, replace, false);
}

bool Appearance::removeProfile(const QString &name) {
    return changeProfile(name, false, true);
}

bool Appearance::loadProfile(const QString &input) {
    const auto name = profileName(input);
    QVariantMap entries;
    if (!validName(name) || !readMap(profilesPath, entries, maxProfiles))
        return report("Could not read the saved profile.");
    auto settings = entries.value(name).toMap();
    if (presetLogo(settings)) settings.insert("barStart",0);
    if (settings.isEmpty())
        return report("This profile no longer exists.");
    const auto wallpaper = installedMedia(settings.value("wallpaper").toString());
    if (!wallpaper.isEmpty() && (!QFileInfo(wallpaper).isAbsolute() || !QFileInfo(wallpaper).isFile()
        || !playableBackground(wallpaper)))
        return report("This profile's background image is no longer available.");
    migrateTaskbar(settings, settings);
    return commit(settings);
}

QString Appearance::exportDirectory() const {
    auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty())
        documents = QDir::home().filePath("Documents");
    return QDir(documents).filePath("Luma Themes");
}

bool Appearance::exportProfile(const QString &input) {
    const auto name = profileName(input);
    if (!validName(name))
        return report("Choose a valid name for the exported theme.");
    QVariantMap raw;
    if (!readMap(path, raw))
        return report("Could not read the current settings.");
    // Local profiles remember the wallpaper. Portable files cannot disclose
    // personal paths or request a file on someone else's machine.
    auto options = normalized(raw);
    options["desktopWidgets"] = LumaWidgets::portable(options.value("desktopWidgets").toList());
    options.remove("wallpaper");
    options.remove("wallpaperAudio");
    options.remove("outputWallpapers");
    options.remove("rotationEnabled");
    options.remove("loginPicture");
    options.remove("barStartPicture");
    options.remove("customIconPack");
    if (options.value("iconPack").toInt() == 2) options.insert("iconPack", 0);
    if (options.value("barStart").toInt() == 4) options.insert("barStart",0);
    const QJsonObject document{{"format", "luma-appearance"}, {"version", 1}, {"name", name},
                               {"options", QJsonObject::fromVariantMap(options)}};
    const auto data = QJsonDocument(document).toJson(QJsonDocument::Indented);
    const QDir destination(exportDirectory());
    const auto parent = QFileInfo(destination.path()).absolutePath();
    if (data.size() > maxSettings || !QDir().mkpath(parent)
        || (!destination.exists() && !QDir().mkdir(destination.path(), privateFile | QFile::ExeOwner))
        || QFileInfo(destination.path()).isSymLink())
        return report("Cannot create the Luma Themes folder in Documents.");
    for (int i = 1; i <= 1000; ++i) {
        const auto suffix = i == 1 ? QString() : QStringLiteral(" (%1)").arg(i);
        QFile file(destination.filePath(name + suffix + ".luma.json"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, privateFile)) {
            if (file.exists() || QFileInfo(file).isSymLink())
                continue;
            break;
        }
        if (file.write(data) != data.size() || !file.flush()) {
            file.remove();
            break;
        }
        file.close();
        exportedPath = file.fileName();
        emit exported();
        return report({});
    }
    return report("Cannot write the theme. Check available space or choose a different name.");
}

bool Appearance::importProfile(const QUrl &file) {
    QVariantMap document;
    const auto local = file.toLocalFile();
    if (!file.isLocalFile() || !file.host().isEmpty() || !QFileInfo(local).isAbsolute()
        || !readMap(local, document) || document.value("format") != "luma-appearance"
        || QJsonValue::fromVariant(document.value("version")) != QJsonValue(1))
        return report("Choose a valid Luma theme file on this computer.");
    auto options = document.value("options").toMap();
    if (options.isEmpty() || options.contains("wallpaperAudio") || options.contains("rotationEnabled") || options.contains("wallpaper") || options.contains("outputWallpapers") || options.contains("loginPicture")
        || options.contains("barStartPicture") || options.value("barStart").toInt() == 4
        || options.contains("customIconPack") || options.value("iconPack").toInt() == 2)
        return report("The theme has no settings or references a local image.");
    for (const auto &entry : options.value("desktopWidgets").toList()) {
        if (entry.toMap().contains("picture") || entry.toMap().contains("city"))
            return report("A shared widget cannot reference a local picture.");
    }
    auto portable = options;
    portable.insert("barSizingVersion",1);
    portable.insert("barLogoVersion",1);
    const auto clean = normalized(portable);
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        if (!clean.contains(it.key())
            || QJsonValue::fromVariant(it.value()) != QJsonValue::fromVariant(clean.value(it.key())))
            return report("The theme contains an unsupported setting or value.");
    }
    if (presetLogo(options)) options.insert("barStart",0);
    if (options.contains("barShape") || options.contains("barHeight"))
        migrateTaskbar(options, options);
    return commit(options);
}

#include "PortableProfile.inc"

GlassProvider::GlassProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage GlassProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const auto parts = id.split('/');
    if (parts.first() == "frost")
        return LumaGlass::frost(parts, size);
    if (parts.size() != 3)
        return {};
    const QColor base("#" + parts.at(0)), tint("#" + parts.at(1));
    if (!base.isValid() || !tint.isValid())
        return {};
    constexpr int w = 1152, h = 768;
    const int radius = std::clamp(parts.at(2).toInt(), 0, 18);
    QImage texture(w, h, QImage::Format_ARGB32_Premultiplied);
    if (texture.isNull())
        return {};
    if (size)
        *size = texture.size();

    // Keep the falloff in floating point through to the final quantization.
    // The same random offset for all channels avoids coloured speckles.
    uint32_t state = 0xc3a5c85du;
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(texture.scanLine(y));
        const float v = float(y) / h;
        const float dy = radius - std::min(y, h - y - 1) - .5f;
        for (int x = 0; x < w; ++x) {
            const float u = float(x) / w;
            const float glow = (1.f - u) * (1.f - u) * (.95f - .62f * v);
            const float rim = (u * u) * (v * v);
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            const float noise = float(state >> 8) / 16777216.f;
            const float light = glow * 7.f + 2.5f * rim + 1.7f * (1.f - v) + (noise - .5f) * 2.1f;
            const float amount = .046f * glow + .02f * rim;
            const auto channel = [&](int start, int accent) {
                return std::clamp(int(start + light + amount * (accent - start) + .5f), 0, 255);
            };
            const int r = channel(base.red(), tint.red()), g = channel(base.green(), tint.green()),
                      b = channel(base.blue(), tint.blue());
            const float dx = radius - std::min(x, w - x - 1) - .5f;
            if (dx > 0 && dy > 0) {
                const auto coverage = std::clamp(radius + .5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
                line[x] = qPremultiply(qRgba(r, g, b, int(255 * coverage + .5f)));
            } else {
                line[x] = qRgb(r, g, b);
            }
        }
    }
    return texture;
}
