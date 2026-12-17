// GIO's headers precede the Qt signals macro.
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>

#include "OpenWith.h"

#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

namespace {
bool localFile(const QString &path) {
    const QFileInfo file(path);
    return !path.contains(QChar::Null) && file.isAbsolute() && file.isFile() && file.isReadable();
}

bool eligible(GAppInfo *app) {
    if (!G_IS_DESKTOP_APP_INFO(app) || !g_app_info_should_show(app) ||
        !(g_app_info_supports_files(app) || g_app_info_supports_uris(app)))
        return false;
    const QString id = QString::fromUtf8(g_app_info_get_id(app));
    if (id.isEmpty() || id.contains('/') || id == "luma-files.desktop")
        return false;
    const QString command = QString::fromUtf8(g_app_info_get_commandline(app));
    return !(command.contains("luma-desktop") && command.contains("--files"));
}

QString iconUrl(GIcon *icon) {
    if (!icon)
        return {};
    if (G_IS_FILE_ICON(icon)) {
        g_autofree char *path = g_file_get_path(g_file_icon_get_file(G_FILE_ICON(icon)));
        if (path && QFileInfo(QFile::decodeName(path)).isFile())
            return QUrl::fromLocalFile(QFile::decodeName(path)).toString();
    } else if (G_IS_THEMED_ICON(icon)) {
        const auto names = g_themed_icon_get_names(G_THEMED_ICON(icon));
        for (int i = 0; names && names[i] && i < 2; ++i) {
            const auto name = QString::fromUtf8(names[i]);
            if (name.contains('/'))
                continue;
            for (const auto *pattern : {"icons/hicolor/scalable/apps/%1.svg",
                                        "icons/hicolor/64x64/apps/%1.png",
                                        "icons/hicolor/48x48/apps/%1.png",
                                        "icons/hicolor/128x128/apps/%1.png",
                                        "pixmaps/%1.svg", "pixmaps/%1.png"}) {
                const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                         QString::fromLatin1(pattern).arg(name));
                if (!path.isEmpty())
                    return QUrl::fromLocalFile(path).toString();
            }
        }
    }
    return {};
}
} // namespace

QVariantList OpenWith::applications(const QString &path) { return choices(path, false); }
QVariantList OpenWith::allApplications(const QString &path) { return choices(path, true); }

QVariantList OpenWith::choices(const QString &path, bool includeOthers) {
    selectedPath = path;
    offered.clear();
    QVariantList rows;
    if (!localFile(path))
        return rows;
    g_autoptr(GFile) file = g_file_new_for_path(QFile::encodeName(path).constData());
    g_autoptr(GFileInfo) info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE,
                                                 G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
    const auto *mime = info ? g_file_info_get_content_type(info) : nullptr;
    auto add = [&](GAppInfo *app, bool preferred) {
        if (!app || !eligible(app))
            return;
        const auto id = QString::fromUtf8(g_app_info_get_id(app));
        const auto name = QString::fromUtf8(g_app_info_get_display_name(app)).simplified();
        if (name.isEmpty() || offered.contains(id))
            return;
        offered.insert(id);
        rows.append(QVariantMap{{"id", id}, {"name", name}, {"preferred", preferred},
                                {"icon", iconUrl(g_app_info_get_icon(app))}});
    };
    auto appendList = [&](GList *list) {
        for (auto *item = list; item; item = item->next)
            add(G_APP_INFO(item->data), false);
        g_list_free_full(list, g_object_unref);
    };

    // Preserve the user's MIME association order, including fallback types.
    if (mime) {
        g_autoptr(GAppInfo) preferred = g_app_info_get_default_for_type(mime, false);
        add(preferred, true);
        appendList(g_app_info_get_all_for_type(mime));
    }
    if (includeOthers) {
        const auto first = rows.size();
        appendList(g_app_info_get_all());
        std::sort(rows.begin() + first, rows.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().localeAwareCompare(
                       b.toMap().value("name").toString()) < 0;
        });
    }
    return rows;
}

bool OpenWith::launch(const QString &path, const QString &id) const {
    if (path != selectedPath || !offered.contains(id) || !localFile(path))
        return false;
    g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new(id.toUtf8().constData());
    if (!app || !eligible(G_APP_INFO(app)))
        return false;

    // Reuse the exported Flatpak Exec with the live Wayland environment.
    // Keep expansion of field codes and filenames entirely inside GIO.
    const bool flatpak = g_desktop_app_info_has_key(app, "X-Flatpak");
    g_autoptr(GDesktopAppInfo) direct = nullptr;
    if (flatpak && g_desktop_app_info_get_boolean(app, "DBusActivatable")) {
        const auto *desktopPath = g_desktop_app_info_get_filename(app);
        g_autoptr(GKeyFile) key = g_key_file_new();
        if (desktopPath && g_key_file_load_from_file(key, desktopPath, G_KEY_FILE_NONE, nullptr) &&
            g_key_file_has_key(key, "Desktop Entry", "Exec", nullptr)) {
            g_key_file_set_boolean(key, "Desktop Entry", "DBusActivatable", false);
            direct = g_desktop_app_info_new_from_keyfile(key);
        }
    }

    g_autoptr(GAppLaunchContext) context = g_app_launch_context_new();
    for (const auto *var : {"QT_WAYLAND_SHELL_INTEGRATION", "LUMA_CONTROL", "LUMA_NATIVE_SESSION",
                            "LUMA_SETTINGS_PAGE", "LUMA_PRIVATE_PREVIEW", "LUMA_GTK_THEME", "LUMA_TERMINAL"})
        g_app_launch_context_unsetenv(context, var);
    if (flatpak) {
        for (const auto *var : {"GTK_THEME", "FONTCONFIG_FILE", "QT_QPA_PLATFORM"})
            g_app_launch_context_unsetenv(context, var);
    } else if (!qEnvironmentVariableIsEmpty("DISPLAY") && qgetenv("QT_QPA_PLATFORM") == "wayland") {
        g_app_launch_context_setenv(context, "QT_QPA_PLATFORM", "wayland;xcb");
    }
    g_autoptr(GFile) file = g_file_new_for_path(QFile::encodeName(path).constData());
    GList files{file, nullptr, nullptr};
    return g_app_info_launch(G_APP_INFO(direct ? direct : app), &files, context, nullptr);
}
