// Include GIO before Qt's signals macro.
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>
#include "SettingsApps.h"

#include "AppDefaults.h"
#include <QSaveFile>
#include <QRegularExpression>
#include <QDir>
#include <QSet>
#include <algorithm>
#include <utility>

namespace {
struct Association {
    const char *type;
    const char *name;
    const char *symbol;
    const char *suffixes = "";
};

// Keep distinct protocols and file formats independent. Changing a viewer
// for one type must not silently change all its other associations.
constexpr Association common[] = {
    {"browser", "Web browser", "globe"},
    {"inode/directory", "Folders", "folder"},
    {"x-scheme-handler/https", "Secure links (HTTPS)", "globe"},
    {"x-scheme-handler/http", "Web links (HTTP)", "globe"},
    {"x-scheme-handler/mailto", "Email links", "arrow-right"},
    {"application/pdf", "PDF documents", "file", "pdf"},
    {"text/plain", "Plain text", "file", "txt log text"},
    {"text/html", "HTML documents", "globe", "html htm"},
    {"image/jpeg", "JPEG images", "image", "jpg jpeg jpe jfif"},
    {"image/png", "PNG images", "image", "png"},
    {"image/webp", "WebP images", "image", "webp"},
    {"audio/mpeg", "MP3 audio", "headphones", "mp3"},
    {"video/mp4", "MP4 video", "monitor", "mp4 m4v"},
    {"application/zip", "ZIP archives", "folder", "zip"},
    {"text/markdown", "Markdown documents", "file", "md markdown"},
    {"video/x-matroska", "Matroska video", "monitor", "mkv"},
    {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "Word documents", "file", "docx"},
};

bool uriType(const char *type) { return g_str_has_prefix(type, "x-scheme-handler/"); }

bool eligible(GAppInfo *app, const char *type) {
    const char *id = g_app_info_get_id(app);
    return G_IS_DESKTOP_APP_INFO(app) && id && *id && !g_strrstr(id, "/") &&
           !g_strrstr(id, ";") &&
           (g_app_info_should_show(app) || g_str_equal(id,"luma-files.desktop") ||
            g_str_equal(id,"luma-photos.desktop")) &&
           (g_app_info_supports_uris(app) || (!uriType(type) && g_app_info_supports_files(app)));
}

QString nameOf(GAppInfo *app) {
    return QString::fromUtf8(g_app_info_get_display_name(app)).simplified();
}

QString idOf(GAppInfo *app) { return QString::fromUtf8(g_app_info_get_id(app)); }
} // namespace

void SettingsApps::refresh() {
    if (liveApps) {
        liveApps->refresh();
        return;
    }
    liveApps = new LiveAppCatalog(this);
    connect(liveApps, &LiveAppCatalog::changed, this, &SettingsApps::publishApps);
    publishApps();
}

void SettingsApps::publishApps() {
    const auto &catalog = liveApps->current;
    entries.clear();
    const auto apps = catalog.apps();
    for (const auto &app : apps) {
        const QString id = app.toMap().value("id").toString();
        if (id.startsWith("place:") || !catalog.available(id)) continue;
        auto row = app.toMap();
        const auto target = job.identify(catalog.desktopFile(id));
        row.insert("canUninstall", target.reason.isEmpty());
        row.insert("uninstallReason", target.reason);
        entries.append(row);
    }
    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
        return a.toMap().value("name").toString().localeAwareCompare(
                   b.toMap().value("name").toString()) < 0;
    });
    supported.clear();
    labels.clear();
    types.clear();
    emit changed();
}

void SettingsApps::prepareUninstall(const QString &id) {
    if (!liveApps || job.state() != "idle") return;
    for (const auto &item : std::as_const(entries)) {
        const auto row = item.toMap();
        if (row.value("id") != id) continue;
        job.prepare(id, row.value("name").toString(), liveApps->current.desktopFile(id));
        return;
    }
    job.prepare(id, {}, {});
}

bool SettingsApps::launch(const QString &id) const {
    return liveApps && !id.startsWith("place:") && liveApps->current.available(id) && liveApps->current.launch(id);
}

namespace {
const QString http = QStringLiteral("x-scheme-handler/http");
const QString https = QStringLiteral("x-scheme-handler/https");
const auto section = "Default Applications";

QStringList members(const QString &type) {
    return type == "browser" ? QStringList{http,https} : QStringList{type};
}

bool load(GKeyFile *key) {
    const auto path = AppDefaults::path();
    const QFileInfo file(path);
    if (file.isSymLink()) return false;
    return !file.exists() || (file.isFile() && file.size() <= 1024*1024 &&
           g_key_file_load_from_file(key,QFile::encodeName(path).constData(),
              GKeyFileFlags(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS),nullptr));
}

QString overrideId(GKeyFile *key,const QString &type) {
    g_auto(GStrv) ids = g_key_file_get_string_list(key,section,type.toUtf8().constData(),nullptr,nullptr);
    return ids && ids[0] ? QString::fromUtf8(ids[0]) : QString();
}

bool declares(GAppInfo *app, const char *type) {
    const auto *list = g_app_info_get_supported_types(app);
    return list && g_strv_contains(list,type);
}

QString iconFor(const QString &type) {
    if (type.startsWith("image/")) return "image";
    if (type.startsWith("video/")) return "monitor";
    if (type.startsWith("audio/")) return "music";
    return type.startsWith("x-scheme-handler/") ? "globe" : "file";
}
}

bool SettingsApps::editable() const { return AppDefaults::active(); }

// The search index contains only installed desktop files. Build it on demand
// and resolve full labels and current preferences for visible rows only.
void SettingsApps::indexHandlers() {
    for (const auto &item : common) types << item.type;
    if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) return;
    static const QRegularExpression valid(QStringLiteral("^[a-zA-Z0-9+._-]+/[a-zA-Z0-9+._-]+$"));
    auto index = [&](GAppInfo *app) {
        if (!app) return;
        const auto id = idOf(app);
        if (labels.contains(id)) return;
        const auto *mime = g_app_info_get_supported_types(app);
        if (!mime || nameOf(app).isEmpty()) return;
        for (int i=0; mime[i]; ++i) {
            const auto type = QString::fromUtf8(mime[i]);
            if (type.size()>256 || !valid.match(type).hasMatch() || !eligible(app,mime[i])) continue;
            if (!supported[type].contains(id)) supported[type] << id;
            labels.insert(id,nameOf(app));
        }
    };
    GList *all = g_app_info_get_all();
    for (auto *row=all; row; row=row->next) index(G_APP_INFO(row->data));
    g_list_free_full(all,g_object_unref);
    // Luma's own handlers are NoDisplay desktop entries.
    for (auto id : {"luma-files.desktop","luma-photos.desktop"}) {
        g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new(id);
        if (app) index(G_APP_INFO(app));
    }
    for (const auto &id : supported.value(http))
        if (supported.value(https).contains(id)) supported["browser"] << id;
    auto rest = supported.keys();
    std::sort(rest.begin(), rest.end());
    for (const auto &type : std::as_const(rest))
        if (!types.contains(type)) types << type;
}

QVariantMap SettingsApps::findDefaults(const QString &input,int limit) {
    if (types.isEmpty()) indexHandlers();
    auto query = input.trimmed().toLower().left(160);
    if (query.startsWith("*.")) query.remove(0,1);
    if (query.endsWith(':')) query.chop(1);
    QMimeDatabase db;
    QSet<QString> extensions;
    // Some distributions build Qt with no embedded MIME database. Keep
    // common types searchable in isolated sessions without shared-mime-info.
    const auto suffixQuery = query.startsWith('.') ? query.mid(1) : query;
    if (!query.isEmpty() && !query.contains('/')) {
        const auto suffix = query.startsWith('.') ? query : "."+query;
        for (const auto &mime : db.mimeTypesForFileName("sample"+suffix))
            if (!mime.isDefault()) extensions.insert(mime.name());
    }
    g_autoptr(GKeyFile) preferences = g_key_file_new();
    const bool loaded = editable() && load(preferences);
    int total = 0;
    QVariantList rows;
    auto collect = [&](const QString &type,const QString &title,const QString &glyph,const QStringList &aliases) {
        const auto ids = supported.value(type);
        QStringList names;
        for (const auto &id : ids) names << labels.value(id);
        if (!query.isEmpty() && !aliases.contains(suffixQuery) && !extensions.contains(type) &&
            !type.contains(query,Qt::CaseInsensitive) &&
            !title.contains(query,Qt::CaseInsensitive) && !names.join(' ').contains(query,Qt::CaseInsensitive) &&
            !ids.join(' ').contains(query,Qt::CaseInsensitive)) return;
        if (++total > std::clamp(limit,1,512)) return;
        QString name = title, detail = type;
        if (type == "browser") detail = "HTTP and HTTPS links";
        else if (type.startsWith("x-scheme-handler/")) {
            detail = type.section('/',1).toUpper() + "  ·  " + type;
            if (name.isEmpty()) name = type.section('/',1).toUpper() + " links";
        } else {
            const auto mime = db.mimeTypeForName(type);
            const auto suffixes = (mime.suffixes().isEmpty() ? aliases : mime.suffixes()).mid(0,4);
            if (!suffixes.isEmpty()) detail = "." + suffixes.join("  .") + "  ·  " + type;
            if (name.isEmpty()) name = mime.comment().isEmpty() ? type : mime.comment();
        }
        const auto original = names;
        for (int i=0; i<ids.size(); ++i)
            if (original.count(names[i]) > 1) names[i] += " (" + ids[i] + ")";
        QString current, currentId;
        if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") != 1) {
            const auto keys = members(type);
            for (const auto &key : keys) {
                const auto raw = key.toUtf8();
                g_autoptr(GAppInfo) app = g_app_info_get_default_for_type(raw.constData(),uriType(raw.constData()));
                // GIO receives its filesystem watcher events asynchronously.
                const auto local = loaded ? overrideId(preferences,key) : QString();
                const bool explicitChoice = supported.value(key).contains(local);
                const auto id = explicitChoice ? local : app ? idOf(app) : QString();
                if (key != keys.first() && currentId != id) {
                    current = "Different browsers";
                    currentId.clear();
                    break;
                }
                currentId = id;
                current = explicitChoice ? labels.value(local) : app ? nameOf(app) : QString();
            }
        }
        rows << QVariantMap{{"type",type},{"name",name},{"detail",detail},{"symbol",glyph},
            {"ids",ids},{"names",names},{"current",current},{"selected",int(ids.indexOf(currentId))}};
    };
    for (const auto &type : std::as_const(types)) {
        const auto found = std::find_if(std::begin(common),std::end(common),
                                        [&](const auto &entry){ return type == entry.type; });
        if (found != std::end(common))
            collect(type,found->name,found->symbol,QString::fromLatin1(found->suffixes).split(' ',Qt::SkipEmptyParts));
        else collect(type,{},iconFor(type),{});
    }
    return {{"total",total},{"rows",rows}};
}

QString SettingsApps::setDefault(const QString &type,const QString &desktopId) {
    if (!editable()) return "Change defaults in a Luma desktop session.";
    if (!supported.value(type).contains(desktopId)) return "Choose an installed handler for this type.";
    const auto id = desktopId.toUtf8();
    g_autoptr(GDesktopAppInfo) chosen = g_desktop_app_info_new(id.constData());
    const auto keys = members(type);
    for (const auto &key : keys) {
        const auto mime = key.toUtf8();
        if (!chosen || !eligible(G_APP_INFO(chosen),mime.constData()) ||
            !declares(G_APP_INFO(chosen),mime.constData()))
            return "This app is no longer available for this type. Refresh the list.";
    }
    // A single atomic write covers both web protocols and preserves all other
    // desktop defaults. GIO's generic setter cannot override luma-mimeapps.list.
    g_autoptr(GKeyFile) key = g_key_file_new();
    if (!load(key)) return "Could not read the Luma defaults file. No changes were made.";
    const char *ids[] = {id.constData()};
    for (const auto &mime : keys)
        g_key_file_set_string_list(key,section,mime.toUtf8().constData(),ids,1);
    gsize length = 0;
    g_autofree char *data = g_key_file_to_data(key,&length,nullptr);
    const auto path = AppDefaults::path();
    QSaveFile out(path);
    if (!data || length > 1024*1024 || !QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly) || out.write(data,qint64(length)) != qint64(length) || !out.commit())
        return "Could not save your Luma app preferences.";
    g_autoptr(GKeyFile) saved = g_key_file_new();
    if (!load(saved)) return "Could not verify the saved app settings.";
    for (const auto &mime : keys)
        if (overrideId(saved,mime) != desktopId) return "The selected app could not be verified.";
    emit changed();
    return {};
}
