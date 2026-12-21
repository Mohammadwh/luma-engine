#include <algorithm>
#include <utility>
#include "WallpaperHub.h"
#include "WebAccess.h"
#include "SceneArchive.h"
#include "PhotoInbox.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>

namespace {
constexpr qint64 MiB = 1024 * 1024;
const QString savedAlbum = QStringLiteral("Saved");
const QRegularExpression livelyPage(QStringLiteral(R"(\Ahttps://livelywallpaper\.app/live-wallpapers/[a-z0-9-]{1,128}/\z)"));

const QRegularExpression workshopPage(QStringLiteral(R"(\Ahttps://steamcommunity\.com/sharedfiles/filedetails/\?id=[1-9][0-9]{0,19}\z)"));

QString libraryRoot() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/luma/wallpapers/library/";
}

// Retain the source page when a cached download becomes a saved item. Only
// accept the same site and the same URL digest when loading it again.
QString originalPage(const QString &path) {
    const QFileInfo file(path);
    if (!path.startsWith(libraryRoot()) || (!path.endsWith(".mp4") && !path.endsWith(".webm") && !path.endsWith(".pkg") && !path.endsWith(".html"))) return {};
    QFile data(path + ".source");
    const QFileInfo meta(data);
    if (!meta.isFile() || meta.isSymLink() || meta.size() > 256 || !data.open(QIODevice::ReadOnly)) return {};
    const auto page = QString::fromUtf8(data.read(257));
    if (!livelyPage.match(page).hasMatch() && !workshopPage.match(page).hasMatch()) return {};
    const auto digest = QCryptographicHash::hash(page.toUtf8(), QCryptographicHash::Sha256).toHex();
    return file.absolutePath() == libraryRoot() + QString::fromLatin1(digest) ? page : QString{};
}

bool isMovie(const QString &path) {
    return path.endsWith(".mp4", Qt::CaseInsensitive) || path.endsWith(".webm", Qt::CaseInsensitive);
}

bool cacheFile(const QString &file, const QString &suffix, qint64 max) {
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/luma/wallpapers";
    const QFileInfo info(file);
    return info.isAbsolute() && !file.contains(QChar::Null) && !info.isSymLink() && info.isFile() &&
        info.isReadable() && info.size() > 0 && info.size() <= max && info.suffix() == suffix &&
        !QFileInfo(base).isSymLink() && info.canonicalPath() == QFileInfo(base).canonicalFilePath();
}

// Keep original quality after cache eviction or removal from Downloads. Reopening
// the same item resolves to the same file, including after the application exits.
QString destination(const QVariantMap &row) {
    const auto source = row.value("url").toUrl();
    const bool live = row.value("live").toBool();
    const QFileInfo file(source.toLocalFile());
    QByteArray key = source.toEncoded();
    if (!live)
        key += ':' + QByteArray::number(file.size()) + ':' + QByteArray::number(file.lastModified().toMSecsSinceEpoch());
    const auto digest = QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex();
    auto name = row.value("name").toString().simplified().left(56);
    static const QRegularExpression unsafe(QStringLiteral(R"([^\p{L}\p{N} _-])"));
    name.replace(unsafe, "_");
    if (name.isEmpty()) name = "Wallpaper";
    return libraryRoot() + QString::fromLatin1(digest) + "/" + name
        + (row.value("scene").toBool() ? ".pkg" : row.value("web").toBool() ? ".html" : live ? (row.value("webm").toBool() ? ".webm" : ".mp4") : "." + file.suffix().toLower());
}

bool usable(const QString &path) {
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.isSymLink() || !info.isFile() || !info.isReadable() ||
        info.size() <= 0 || info.size() > 160 * MiB) return false;
    if (path.endsWith(".pkg")) return SceneArchive().open(path);
    if (WebProject::isHtml(path)) return !WebProject::fromFile(QUrl::fromLocalFile(path)).isEmpty();
    if (!isMovie(path)) return QImageReader(path).canRead();
    QFile movie(path);
    return movie.open(QIODevice::ReadOnly) && (path.endsWith(".webm",Qt::CaseInsensitive)
        ? movie.read(4) == QByteArray::fromHex("1a45dfa3") : movie.read(12).mid(4,4) == "ftyp");
}

bool copyMedia(const QString &source, const QString &target, qint64 limit) {
    const QFileInfo original(source);
    if (!original.isFile() || original.isSymLink() || original.size() <= 0 || original.size() > limit) return false;
    const auto directory = QFileInfo(target).absolutePath();
    for (auto dir = directory; ; dir = QFileInfo(dir).absolutePath()) {
        if (QFileInfo(dir).isSymLink()) return false;
        if (QFileInfo(dir).fileName() == "wallpapers") break;
        if (QFileInfo(dir).absolutePath() == dir) return false;
    }
    if (!QDir().mkpath(directory)) return false;
    QFile input(source);
    QTemporaryFile temp(directory + "/.part-XXXXXX");
    if (!input.open(QIODevice::ReadOnly) || !temp.open()) return false;
    QByteArray chunk(256 * 1024, Qt::Uninitialized);
    qint64 copied = 0;
    while (copied < original.size()) {
        const auto n = input.read(chunk.data(), chunk.size());
        if (n <= 0 || copied+n > original.size() || temp.write(chunk.constData(), n) != n) return false;
        copied += n;
    }
    if (!input.atEnd() || !temp.flush()) return false;
    if (!temp.rename(target)) return usable(target);
    temp.setAutoRemove(false);
    return true;
}
}

WallpaperHub::WallpaperHub(Appearance *store, WallpaperLibrary *library, QObject *parent)
    : QObject(parent), appearance(store), library(library), steam(this),
      helper(QCoreApplication::applicationDirPath() + "/luma-backgrounds") {
    worker.setMaxThreadCount(1);
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this] {
        cancel();
        fail("The request timed out. Check your connection and retry.");
    });
    connect(library, &WallpaperLibrary::changed, this, &WallpaperHub::refreshAlbums);
    refreshAlbums();
}

WallpaperHub::~WallpaperHub() {
    if (job) { job->disconnect(this); job->kill(); job->waitForFinished(500); }
    worker.waitForDone();
}

void WallpaperHub::update(const QString &note, const QString &failure) {
    status = note;
    problem = failure;
    emit changed();
}

bool WallpaperHub::fail(const QString &text) {
    update({}, text);
    return false;
}

void WallpaperHub::refreshAlbums() {
    membershipIndex.clear();
    for (const auto &album : library->names())
        for (const auto &row : library->entries(album))
            membershipIndex[row.toMap().value("url").toUrl().toString()] << album;
    syncSelection();
    ++version;
    emit collectionsChanged();
    emit changed();
}

void WallpaperHub::syncSelection() {
    memberships = membershipIndex.value(permanent.toString());
    savedUrls.clear();
    for (const auto &card : cards) {
        const auto row = card.toMap();
        const auto file = QUrl::fromLocalFile(destination(row));
        if (membershipIndex.value(file.toString()).contains(savedAlbum))
            savedUrls << row.value("url").toString();
    }
}

bool WallpaperHub::bookmarked(const QUrl &url) const {
    return url.isLocalFile() ? membershipIndex.value(url.toString()).contains(savedAlbum)
                             : savedUrls.contains(url.toString());
}

QVariantList WallpaperHub::entries(const QString &name) const {
    auto list = library->entries(name);
    for (auto &entry : list) {
        const auto row = entry.toMap();
        if (!row.value("live").toBool() || row.value("web").toBool() || row.value("scene").toBool() || row.value("missing").toBool()) continue;
        const auto project = SteamProject::forVideo(row.value("url").toUrl());
        if (!project.isEmpty()) entry = project;
    }
    if (name == savedAlbum) std::reverse(list.begin(), list.end());
    return list;
}

void WallpaperHub::search(const QString &term, bool next) {
    if (!selection.isEmpty() || (next && (!hasMore || busy()))) return;
    if (busy()) cancel();
    if (!next) {
        query = term.simplified().left(120);
        cards.clear();
        page = 0;
        hasMore = false;
        emit catalogChanged();
    }
    request(Action::Catalog, {"live", query, QString::number(page + 1)});
}

void WallpaperHub::cancel() {
    ++generation;
    copying = false;
    timeout.stop();
    if (auto *old = std::exchange(job, nullptr)) {
        old->disconnect(this);
        connect(old, &QProcess::finished, old, &QObject::deleteLater);
        old->kill();
        if (old->state() == QProcess::NotRunning) old->deleteLater();
    }
    update();
}

void WallpaperHub::request(Action action, const QStringList &args) {
    auto *p = job = new QProcess(this);
    connect(p, &QProcess::errorOccurred, this, [this,p](QProcess::ProcessError e) {
        if (job != p || e != QProcess::FailedToStart) return;
        timeout.stop();
        job = nullptr;
        p->deleteLater();
        fail("Cannot start the wallpaper helper. Check the Luma installation.");
    });
    connect(p, &QProcess::finished, this, [this,p,action](int code, QProcess::ExitStatus exit) {
        if (p != job) return;
        timeout.stop();
        job = nullptr;
        p->deleteLater();
        const auto reply = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        if (exit != QProcess::NormalExit || code || reply.isEmpty()) {
            const auto error = reply["message"].toString().left(240);
            fail(error.isEmpty() ? "The gallery did not respond. Check your connection and try again." : error);
            return;
        }
        finished(action, reply);
    });
    timeout.start(action == Action::Catalog ? 70000 : 155000);
    p->start(helper, args);
    update(action == Action::Catalog ? "Loading live wallpapers…" :
           action == Action::Workshop ? "Checking Steam for the original file…" :
           action == Action::Preview ? "Loading preview…" : "Downloading full video…");
}

void WallpaperHub::finished(Action action, const QJsonObject &reply) {
    const auto note = reply["message"].toString().left(240);
    if (action == Action::Catalog) {
        int count = 0;
        for (const auto &value : reply["items"].toArray()) {
            auto row = value.toObject().toVariantMap();
            const auto thumb = row.value("thumb").toUrl();
            if (!livelyPage.match(row.value("url").toString()).hasMatch() || !thumb.isLocalFile() ||
                !thumb.authority().isEmpty() || !cacheFile(thumb.toLocalFile(),"jpg",MiB) ||
                row.value("name").toString().isEmpty()) continue;
            row["live"] = true;
            row["lively"] = row.value("url");
            cards << row;
            if (++count >= 36) break;
        }
        ++page;
        hasMore = reply["more"].toBool() && page < 100;
        syncSelection();
        emit catalogChanged();
        emit collectionsChanged();
        update(!count && note.isEmpty() ? "No live wallpapers found." : note);
        return;
    }
    const QString path = reply["path"].toString();
    if (action == Action::Workshop) {
        const auto name = reply["name"].toString().simplified().left(140);
        const auto suffix = QFileInfo(path).suffix();
        const bool scene = suffix == "pkg", web = suffix == "html";
        if (reply["id"].toString() != workshopId || name.isEmpty() || (!scene && !web && !isMovie(path))
            || !cacheFile(path, suffix, 160*MiB) || !usable(path)) {
            fail("Could not verify the original Workshop file.");
            return;
        }
        const auto link = "https://steamcommunity.com/sharedfiles/filedetails/?id=" + workshopId;
        selection = {{"url",link}, {"workshop",link}, {"live",true}, {"name",name}, {"webm",suffix=="webm"},
                     {"scene",scene}, {"web",web}, {"trusted",false}};
        permanent = QUrl::fromLocalFile(destination(selection));
        if (!web && !scene) preview = QUrl::fromLocalFile(path);
        if (web) selection["root"] = QFileInfo(permanent.toLocalFile()).absolutePath();
        syncSelection();
        if (usable(permanent.toLocalFile())) commit(Action::Download);
        else keep(path, Action::Download);
        return;
    }
    if (!cacheFile(path, "mp4", 160*MiB) || !usable(path)) {
        fail("The downloaded video could not be verified.");
        return;
    }
    if (action == Action::Preview) {
        preview = QUrl::fromLocalFile(path);
        update(note);
    } else {
        downloadNote = note;
        keep(path, action);
    }
}

void WallpaperHub::select(const QVariantMap &row, bool fromAlbum) {
    closePreview();
    selection = row;
    permanent = fromAlbum ? row.value("url").toUrl() : QUrl::fromLocalFile(destination(row));
    syncSelection();
    if (fromAlbum || usable(permanent.toLocalFile())) preview = permanent;
    else if (!row.value("live").toBool()) preview = row.value("url").toUrl();
    else {
        request(Action::Preview, {"preview", row.value("url").toString()});
        return;
    }
    update();
}

void WallpaperHub::openLive(int index) {
    if (index >= 0 && index < cards.size()) select(cards.at(index).toMap(), false);
}

QVariantList WallpaperHub::interactive() const {
    auto items = WebAccess::builtins();
    for (const auto *folder : {"moonlit-pines", "prism-tide"}) {
        auto scene = SceneProject::item(QUrl::fromLocalFile(WebAccess::base()+folder+"/project.json"));
        if (scene.isEmpty()) continue;
        if (QLatin1String(folder) == "prism-tide") scene["badge"] = "3D  ·  Audio";
        items << scene;
    }
    return items;
}

void WallpaperHub::openInteractive(const QUrl &file) {
    closePreview();
    const auto path = file.toLocalFile();
    if (SceneProject::supported(path) || path.endsWith("/project.json")) {
        const auto scene = SceneProject::item(file);
        if (!scene.isEmpty()) {
            auto row = scene;
            const auto link = originalPage(row["url"].toUrl().toLocalFile());
            if (workshopPage.match(link).hasMatch()) row["workshop"] = link;
            select(row, true);
            return;
        }
    }
    auto row = WebAccess::item(file);
    if (row.isEmpty()) {
        fail("Choose an HTML file in a dedicated folder, project.json, scene.json or a PKG.");
        return;
    }
    const auto link = originalPage(row["url"].toUrl().toLocalFile());
    if (workshopPage.match(link).hasMatch()) row["workshop"] = link;
    row["trusted"] = WebAccess::approved(row.value("url").toUrl());
    select(row, true);
}

void WallpaperHub::downloadWorkshop(const QString &id) {
    if (busy() || !selection.isEmpty()) return;
    static const QRegularExpression number(QStringLiteral(R"(\A[1-9][0-9]{0,19}\z)"));
    if (!number.match(id).hasMatch()) {
        fail("Choose a valid Workshop item ID.");
        return;
    }
    workshopId = id;
    request(Action::Workshop, {"workshop", id});
}

void WallpaperHub::openSteam(const QUrl &file) {
    if (SceneProject::supported(file.toLocalFile()) || WebProject::isHtml(file.toLocalFile())) {
        openInteractive(file);
        return;
    }
    const auto project = SteamProject::forVideo(file);
    if (project.isEmpty()) {
        closePreview();
        fail("The Steam video is missing or its project changed. Refresh your library.");
        return;
    }
    // Steam owns this file. Saving keeps a reference, even for large videos.
    select(project, true);
}

void WallpaperHub::openFile(const QUrl &file) {
    if (!selection.isEmpty() || busy()) closePreview();
    const auto path = file.toLocalFile();
    if (!file.isLocalFile() || !file.authority().isEmpty() || file.hasQuery() || file.hasFragment() ||
        !PhotoInbox::validPhoto(path)) {
        fail("Choose a complete, local JPG, PNG, WebP, BMP or AVIF picture.");
        return;
    }
    select({{"name",QFileInfo(path).completeBaseName()}, {"url",file}, {"live",false}, {"thumb",file}}, false);
}

void WallpaperHub::openEntry(const QString &name, int index) {
    if (!selection.isEmpty() || busy()) closePreview();
    auto row = entries(name).value(index).toMap();
    const auto url = row.value("url").toUrl();
    if (SceneProject::supported(url.toLocalFile()) || WebProject::isHtml(url.toLocalFile())) {
        openInteractive(url);
        return;
    }
    if (row.value("source") == "steam" || (isMovie(url.toLocalFile()) && SteamProject::workshopPath(url.toLocalFile()))) {
        openSteam(url);
        return;
    }
    if (row.isEmpty() || !usable(row.value("url").toUrl().toLocalFile())) {
        fail("This wallpaper is missing or unreadable.");
        return;
    }
    if (row.value("live").toBool()) {
        const auto page = originalPage(url.toLocalFile());
        if (workshopPage.match(page).hasMatch()) row["workshop"] = page;
        else row["lively"] = page;
    }
    select(row, true);
}

void WallpaperHub::closePreview() {
    selection.clear();
    permanent.clear();
    preview.clear();
    memberships.clear();
    downloadNote.clear();
    cancel();
}

void WallpaperHub::download() { ensureLocal(Action::Download); }
void WallpaperHub::save() { ensureLocal(Action::Save); }
void WallpaperHub::apply() { ensureLocal(Action::Apply); }

bool WallpaperHub::localAvailable() const {
    if (selection.value("scene").toBool()) return !SceneProject::item(permanent).isEmpty();
    if (selection.value("web").toBool()) return !WebProject::fromFile(permanent).isEmpty();
    if (selection.value("source") == "steam")
        return !SteamProject::forVideo(permanent).isEmpty();
    return usable(permanent.toLocalFile());
}

void WallpaperHub::ensureLocal(Action action) {
    if (selection.isEmpty() || busy()) return;
    if (localAvailable()) {
        commit(action);
        return;
    }
    const auto source = selection.value("url").toUrl();
    if (workshopPage.match(source.toString()).hasMatch() && usable(preview.toLocalFile()))
        keep(preview.toLocalFile(), action);
    else if (selection.value("live").toBool() && livelyPage.match(source.toString()).hasMatch())
        request(action, {"download", source.toString()});
    else if (!selection.value("live").toBool() && PhotoInbox::validPhoto(source.toLocalFile()))
        keep(source.toLocalFile(), action);
    else fail("The original is no longer available.");
}

void WallpaperHub::keep(const QString &path, Action action) {
    const auto poster = selection.value("thumb").toUrl().toLocalFile();
    const auto target = permanent.toLocalFile();
    const auto ticket = ++generation;
    copying = true;
    update("Saving wallpaper…");
    worker.start([this,path,target,poster,action,ticket] {
        const bool live = isMovie(target) || SceneProject::supported(target);
        const bool ok = copyMedia(path, target, (live ? 160 : 80)*MiB) && usable(target);
        if (ok && live && cacheFile(poster, "jpg", MiB)) copyMedia(poster, target + ".jpg", MiB);
        QMetaObject::invokeMethod(this, [this,ok,action,ticket] {
            if (ticket != generation) return;
            copying = false;
            if (ok) commit(action);
            else fail("Could not keep a local copy. Check available space and permissions.");
        }, Qt::QueuedConnection);
    });
}

void WallpaperHub::commit(Action action) {
    const auto page = selection.value("url").toString();
    if (livelyPage.match(page).hasMatch() || workshopPage.match(page).hasMatch()) {
        QSaveFile source(permanent.toLocalFile() + ".source");
        const auto bytes = page.toUtf8();
        if (source.open(QIODevice::WriteOnly) && source.write(bytes) == bytes.size())
            source.commit();
    }
    if (!selection.value("live").toBool()) {
        preview = permanent;
        selection["thumb"] = permanent;
    }
    if (action == Action::Apply) {
        if (selection.value("web").toBool() && !WebAccess::approved(permanent, true)) {
            fail("Could not enable this local Web wallpaper.");
            return;
        }
        if (!appearance->setWallpaper(permanent)) { fail(appearance->error()); return; }
        update(downloadNote);
        emit applied();
    } else {
        if ((!library->names().contains(savedAlbum) && !library->makeAlbum(savedAlbum)) ||
            !library->storeIn(savedAlbum, permanent)) {
            fail(library->message());
            return;
        }
        update(downloadNote);
        if (action == Action::Download) {
            preview = permanent;
            emit changed();
            emit downloaded();
        } else emit savedNow();
    }
}

bool WallpaperHub::create(const QString &name, bool include) {
    const auto clean = name.simplified();
    if (clean.compare(savedAlbum, Qt::CaseInsensitive) == 0)
        return fail("Saved is the default collection. Choose another name.");
    if (include && (busy() || !localAvailable())) return fail("Save this wallpaper first.");
    if (!library->makeAlbum(clean) || (include && !library->storeIn(clean, permanent)))
        return fail(library->message());
    update();
    return true;
}

bool WallpaperHub::toggle(const QString &name) {
    if (busy() || selection.isEmpty()) return false;
    if (!memberships.contains(name) && !localAvailable()) return fail("The original is no longer available.");
    if (!library->storeIn(name, permanent, memberships.contains(name))) return fail(library->message());
    update();
    return true;
}
