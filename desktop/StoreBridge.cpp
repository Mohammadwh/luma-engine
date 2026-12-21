#include "StoreBridge.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QUrlQuery>
#include <utility>

namespace {
constexpr qsizetype maxOutput = 42 * 1024 * 1024;
constexpr qsizetype maxPreviewOutput = 16 * 1024;
constexpr qsizetype maxWaiting = 64;
constexpr int previewSlots = 3;
const QStringList catalogs{"all","community","legacy","online"};
const QStringList providers{"ryoku","login","omarchy"};

bool validId(const QString &id) {
    static const QRegularExpression allowed(QStringLiteral("\\A[A-Za-z0-9_][A-Za-z0-9._-]{0,159}\\z"));
    return !id.contains("..") && allowed.match(id).hasMatch();
}

QString color(const QString &input) {
    static const QRegularExpression hex(QStringLiteral("\\A#[0-9a-fA-F]{6}\\z"));
    return hex.match(input).hasMatch() ? input : QString();
}

QString picture(const QString &path) {
    if (path.isEmpty()) return {};
    const QUrl url(path,QUrl::StrictMode);
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
        || !url.toLocalFile().startsWith('/') || url.hasFragment() || url.hasQuery()) return {};
    return url.toString(QUrl::FullyEncoded);
}

// Only helper-generated local files are displayed. A login wallpaper is
// permitted as a poster but must never be used as an animation.
enum class PreviewType { Poster, Motion };
QString previewFile(const QString &path, const QString &category, const QString &id,
                    bool installed, PreviewType type = PreviewType::Poster) {
    const QString url = picture(path);
    if (url.isEmpty()) return {};
    const QFileInfo file(QUrl(url).toLocalFile());
    static const QRegularExpression posterName(QStringLiteral("\\A[0-9a-f]{64}\\.jpg\\z"));
    static const QRegularExpression motionName(QStringLiteral("\\A[0-9a-f]{64}\\.gif\\z"));
    const bool motion = type == PreviewType::Motion;
    auto root = qEnvironmentVariable("XDG_CACHE_HOME");
    if (root.isEmpty()) root = QDir::homePath() + "/.cache";
    QString relative = "/luma/store/previews/" + category + "/" + file.fileName();
    if (!motion && installed && category == "login" && file.fileName() == "background.jpg") {
        root = qEnvironmentVariable("XDG_DATA_HOME");
        if (root.isEmpty()) root = QDir::homePath() + "/.local/share";
        relative = "/luma/store/login/" + id + "/background.jpg";
    } else if (!(motion ? motionName : posterName).match(file.fileName()).hasMatch()) {
        return {};
    }
    if (file.filePath() != QDir::cleanPath(root + relative) || file.isSymLink() || !file.isFile() ||
        file.size() <= 0 || file.size() > (motion ? 16 : 12) * 1024 * 1024)
        return {};
    if (motion) {
        if (file.canonicalFilePath() != QDir::cleanPath(QDir(root).canonicalPath() + relative)) return {};
        QFile gif(file.filePath());
        if (!gif.open(QIODevice::ReadOnly)) return {};
        const auto header = gif.read(6);
        if (header != "GIF89a" && header != "GIF87a") return {};
    }
    return url;
}

QVariantMap specFor(const QJsonObject &spec, const QString &kind);

QVariantList entries(const QJsonArray &items, const QString &category) {
    static const QStringList faces{"clock","spectrum","system","media","calendar","analog"};
    static const QStringList ryokuFaces{"image","battery","screen","controls"};
    QSet<QString> seen;
    QVariantList result;
    for (const auto &value : items) {
        const auto row = value.toObject();
        // The UI uses a stable catalog key. Only the original validated pair
        // ever crosses back into the helper, cache or external links.
        const auto rawId = row.value("id").toString();
        const bool grouped = catalogs.contains(category);
        const auto provider = grouped ? row.value("provider").toString() : category;
        const bool local = provider == "luma";
        if (!validId(rawId) || (category == "all" ? !local : !providers.contains(provider))) continue;
        if (category == "community" && provider != "omarchy") continue;
        if (category == "legacy" && provider == "omarchy") continue;
        const auto id = grouped ? provider + ":" + rawId : rawId;
        if (seen.contains(id)) continue;
        seen.insert(id);
        QString kind = row.value("kind").toString();
        const bool native = faces.contains(kind) || (provider == "ryoku" && ryokuFaces.contains(kind));
        const bool login = provider == "login" || (local && kind == "login");
        if (login ? kind != "login" : !native) kind.clear();
        QStringList tags;
        for (const auto &value : row.value("tags").toArray()) {
            const auto tag = value.toString().simplified().left(50);
            if (!tag.isEmpty() && !tags.contains(tag,Qt::CaseInsensitive)) tags << tag;
            if (tags.size() == 24) break;
        }
        const auto installed = row.value("installed").toBool();
        const auto preview = previewFile(row.value("preview").toString(),provider,rawId,installed);
        const auto widget = !local && login ? QVariantMap{} : specFor(row.value("widget").toObject(),kind);
        result << QVariantMap{{"id",id},{"rawId",rawId},{"provider",provider},{"kind",kind},
            {"section",row.value("section").toString("Other").left(64)},
            {"name",row.value("name").toString(rawId).left(160)},
            {"summary",row.value("summary").toString().left(600)},
            {"tags",tags},{"widget",widget},
            {"desktopWidget",!login && (row.value("desktopWidget").toBool() || !kind.isEmpty())},
            {"description",row.value("description").toString().left(1300)},
            {"author",row.value("author").toString().left(160)},
            {"accent",color(row.value("accent").toString())},
            {"hasPreview",!preview.isEmpty() || row.value("hasPreview").toBool()},
            {"motion",row.value("motion").toBool()},
            {"preview",preview},{"installed",installed},
            {"source",local ? QStringLiteral("Luma") : provider == "omarchy" ? QStringLiteral("Omarchy") : QStringLiteral("Ryostore")},
            {"version",row.value("version").toString().left(80)}};
    }
    return result;
}

// Accept only the settings keys used by the built-in renderer.
QVariantMap specFor(const QJsonObject &spec, const QString &kind) {
    if (kind.isEmpty() || spec.value("kind").toString() != kind) return {};
    if (kind == "login") {
        const auto original = spec.value("loginPicture").toString();
        const auto local = picture(original);
        if (!original.isEmpty() && local.isEmpty()) return {};
        return {{"kind",kind},{"loginPicture",local},{"loginFollow",false},
                {"loginAccent",color(spec.value("loginAccent").toString())},
                {"loginSurface",color(spec.value("loginSurface").toString())},
                {"loginStyle",spec.value("loginStyle").toInt()},
                {"loginLayout",spec.value("loginLayout").toInt()},
                {"loginDim",spec.value("loginDim").toInt(26)}};
    }
    QVariantMap result{{"kind",kind},{"color",color(spec.value("color").toString())},
                       {"scale",qBound(65,spec.value("scale").toInt(100),170)},
                       {"style",qBound(0,spec.value("style").toInt(),2)}};
    if (spec.value("design").toString() == "nothing") result.insert("design","nothing");
    if (kind == "spectrum" && spec.value("design").toString() == "mirrored")
        result.insert("design","mirrored");
    return result;
}
}

StoreBridge::StoreBridge(QObject *parent)
    : StoreBridge(QCoreApplication::applicationDirPath()+"/luma-store",parent) {}

StoreBridge::StoreBridge(const QString &helper, QObject *parent) : QObject(parent), script(helper) {
    deadline.setSingleShot(true);
    connect(&deadline,&QTimer::timeout,this,[this] { stop("Store request timed out. Try again."); });
}

void StoreBridge::report(const QString &message) {
    note = message;
    emit changed();
}

QVariantMap StoreBridge::item(const QString &id) const {
    const auto position = index.value(id,-1);
    return position < 0 ? QVariantMap{} : catalog.at(position).toMap();
}

QUrl StoreBridge::sourceUrl(const QString &category, const QString &id) {
    if (!providers.contains(category) || !validId(id)) return {};
    if (category == "omarchy") {
        QUrl page("https://plugins.omarchy.org/plugin.html");
        QUrlQuery query;
        query.addQueryItem("id",id);
        page.setQuery(query);
        return page;
    }
    return QUrl(QStringLiteral("https://github.com/Ryoku-dev/ryostore/tree/old/") +
                (category == "login" ? "lockscreens/" : "plugins/") + id);
}

QUrl StoreBridge::itemSourceUrl(const QString &id) const {
    const auto row = item(id);
    return sourceUrl(row.value("provider").toString(),row.value("rawId").toString());
}

void StoreBridge::source(const QString &id) {
    const auto url = itemSourceUrl(id);
    if (!url.isEmpty() && !QDesktopServices::openUrl(url)) report("Could not open the catalog page.");
}

void StoreBridge::browse(const QString &key, bool forceRefresh) {
    if (busy()) return;
    if (!catalogs.contains(key) && !providers.contains(key)) return report("Unknown catalog.");
    cancelPreviews();
    if (category != key) {
        catalog.clear();
        index.clear();
        previewFiles.clear();
        previewErrors.clear();
        detectedMotion.clear();
    }
    category = key;
    request.clear();
    start({"browse",category,forceRefresh ? "refresh" : "cached"});
}

void StoreBridge::install(const QString &id) {
    if (busy()) return;
    const auto row = item(id);
    if (row.value("kind").toString().isEmpty())
        return report("This item has no compatible Luma design.");
    request = id;
    start({"install",row.value("provider").toString(),row.value("rawId").toString()});
}

QString StoreBridge::previewUrl(const QString &id) const {
    const auto url = previewFiles.value(id);
    // The helper may evict older stills during a long browsing session.
    if (url.isEmpty()) return {};
    const auto row = item(id);
    return previewFile(url,row.value("provider").toString(),row.value("rawId").toString(),true);
}

void StoreBridge::requestPreview(const QString &id, bool priority) {
    if ((busy() && request.isEmpty()) || running.contains(id)) return;
    if (!item(id).value("hasPreview").toBool()) return;
    const auto cached = previewUrl(id);
    if (!cached.isEmpty()) return emit previewReady(id,cached,{});
    if (!priority && previewErrors.contains(id))
        return emit previewReady(id,{},previewErrors.value(id));

    // Selecting an item bypasses pending thumbnails, even after fast scrolling.
    if (priority) {
        waiting.removeOne(id);
        priorityId = id;
        waiting.prepend(id);
    } else if (!waiting.contains(id)) {
        waiting.append(id);
    }
    if (waiting.size() > maxWaiting) {
        const auto dropped = waiting.takeAt(priorityId.isEmpty() ? 0 : 1);
        emit previewReady(dropped,{},"Select to load the preview.");
    }
    startPreviews();
}

void StoreBridge::cancelPreview(const QString &id) {
    // A recycled tile should not cancel work requested by an open detail view.
    if (id != priorityId) waiting.removeOne(id);
}

void StoreBridge::cancelPreviews() {
    cancelMotion();
    priorityId.clear();
    waiting.clear();
    // Invalidate before killing. A late completion can have the same id as
    // the new catalog's first request, but never the same process.
    const auto old = std::exchange(running,{});
    for (auto *process : old) process->kill();
}

void StoreBridge::startPreviews() {
    // One extra slot is reserved for the selected item. Thumbnail activity
    // never changes busy(), the catalog model, or the installation worker.
    while (!waiting.isEmpty() && running.size() < previewSlots + int(!priorityId.isEmpty())) {
        const auto id = waiting.takeFirst();
        if (id == priorityId) priorityId.clear();
        startPreviewJob(id,false);
    }
}

bool StoreBridge::hasMotion(const QString &id) const {
    return detectedMotion.contains(id) || item(id).value("motion").toBool();
}

void StoreBridge::requestMotion(const QString &id) {
    if (!hasMotion(id) || (motionWorker && motionId == id)) return;
    cancelMotion();
    startPreviewJob(id,true);
}

void StoreBridge::cancelMotion() {
    motionId.clear();
    if (auto *process = std::exchange(motionWorker,nullptr)) process->kill();
}

// Only the expanded preview requests animated frames. Give it an independent
// worker so opening a design never blocks the thumbnail queue or installation.
void StoreBridge::startPreviewJob(const QString &id, bool motion) {
    auto *process = helperProcess();
    if (motion) {
        motionWorker = process;
        motionId = id;
    } else {
        running.insert(id,process);
    }
    connect(process,&QProcess::started,this,[this,id,process,motion] {
        if ((motion ? motionWorker : running.value(id)) != process) process->kill();
    });
    connect(process,&QProcess::readyReadStandardOutput,this,[process] {
        if (process->bytesAvailable() > maxPreviewOutput) process->kill();
    });
    connect(process,&QProcess::errorOccurred,this,[this,id,process,motion](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finishPreview(id,process,motion,false);
    });
    connect(process,&QProcess::finished,this,[this,id,process,motion](int code,QProcess::ExitStatus status) {
        finishPreview(id,process,motion,code == 0 && status == QProcess::NormalExit);
    });
    QTimer::singleShot(motion ? 60000 : 35000,process,[process] { process->kill(); });
    const auto row = item(id);
    process->start("/usr/bin/python3",{"-I",script,motion ? "motion" : "preview",
                                       row.value("provider").toString(),row.value("rawId").toString()});
}

void StoreBridge::finishPreview(const QString &id, QProcess *process, bool motion, bool success) {
    process->disconnect(this);
    process->deleteLater();
    if ((motion ? motionWorker : running.value(id)) != process) return;
    const auto reply = process->bytesAvailable() <= maxPreviewOutput
        ? QJsonDocument::fromJson(process->readAllStandardOutput()).object() : QJsonObject{};
    const auto row = item(id);
    const auto rawId = row.value("rawId").toString();
    const auto provider = row.value("provider").toString();
    const bool valid = success && reply.value("ok").toBool() && !rawId.isEmpty()
                       && reply.value("id").toString() == rawId;
    QString url, error;
    if (motion) {
        motionWorker = nullptr;
        motionId.clear();
        const auto path = reply.value("motion");
        if (valid && path.isString()) {
            if (path.toString().isEmpty()) return emit motionReady(id,{},{});
            url = previewFile(path.toString(),provider,rawId,false,PreviewType::Motion);
        }
        if (url.isEmpty()) {
            error = reply.value("error").toString().simplified().left(240);
            if (error.isEmpty()) error = "Animation unavailable. Try again.";
        }
        return emit motionReady(id,url,error);
    }
    running.remove(id);
    if (valid) url = previewFile(reply.value("preview").toString(),provider,rawId,false);
    if (url.isEmpty()) {
        error = reply.value("error").toString().simplified().left(240);
        if (error.isEmpty()) error = "Preview unavailable. Select to retry.";
        previewErrors.insert(id,error);
    } else {
        previewErrors.remove(id);
        previewFiles.insert(id,url);
        if (reply.value("motion").toBool()) detectedMotion.insert(id);
    }
    startPreviews();
    emit previewReady(id,url,error);
}

QProcess *StoreBridge::helperProcess() {
    auto *process = new QProcess(this);
    process->setStandardInputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("LUMA_CONTROL");
    env.remove("LUMA_PREVIEW_FD");
    process->setProcessEnvironment(env);
    return process;
}

void StoreBridge::start(const QStringList &args) {
    if (!QFileInfo(script).isFile() || !QFileInfo("/usr/bin/python3").isExecutable())
        return report("The store helper or Python 3 is missing.");
    stopped.clear();
    output.clear();
    worker = helperProcess();
    connect(worker,&QProcess::readyReadStandardOutput,this,&StoreBridge::drain);
    connect(worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    connect(worker,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    connect(worker,&QProcess::started,this,[this] {
        if (!stopped.isEmpty()) worker->kill();
    });
    deadline.start(110000);
    worker->start("/usr/bin/python3",QStringList{"-I",script}+args);
    if (busy()) report(request.isEmpty() ? "Loading catalog…" : "Preparing design…");
}

void StoreBridge::cancel() { stop("Canceled."); }

void StoreBridge::stop(const QString &reason) {
    if (!worker || !stopped.isEmpty()) return;
    stopped = reason;
    worker->kill();
}

void StoreBridge::drain() {
    const auto chunk = worker->readAllStandardOutput();
    if (!stopped.isEmpty()) return;
    if (chunk.size() > maxOutput - output.size()) return stop("The catalog response is too large.");
    output.append(chunk);
}

void StoreBridge::finish(bool success) {
    drain();
    worker->disconnect(this);
    deadline.stop();
    worker->deleteLater();
    worker = nullptr;
    const auto data = std::exchange(output,QByteArray());
    if (!stopped.isEmpty()) return report(stopped);
    const auto result = QJsonDocument::fromJson(data).object();
    const auto message = result.value("message").toString().left(500);
    if (!success || result.isEmpty()) return report(message.isEmpty() ? "The store request failed." : message);
    if (request.isEmpty()) {
        if (!result.value("items").isArray()) return report("Invalid catalog response.");
        catalog = entries(result.value("items").toArray(),category);
        index.clear();
        previewFiles.clear();
        previewErrors.clear();
        detectedMotion.clear();
        for (qsizetype i = 0; i < catalog.size(); ++i) {
            const auto row = catalog.at(i).toMap();
            const auto id = row.value("id").toString();
            index.insert(id,i);
            const auto url = row.value("preview").toString();
            if (!url.isEmpty()) previewFiles.insert(id,url);
        }
        report(message);
        return;
    }
    const auto spec = specFor(result.value("spec").toObject(),item(request).value("kind").toString());
    if (spec.isEmpty()) return report("Unexpected design format. No settings were applied.");
    auto fields = item(request);
    fields.insert("installed",true);
    catalog[index.value(request)] = fields;
    report(message);
    emit ready(spec);
}
