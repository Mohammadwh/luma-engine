// Include GIO first because Qt's signals macro conflicts with GLib's GDBusSignalInfo.
#include <gio/gio.h>
#include <gio/gdesktopappinfo.h>

#include "AppCatalog.h"
#include "Terminal.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QThread>
#include <memory>
#include <optional>
#include <utility>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QUrl>
#include <QRegularExpression>
#include <algorithm>

namespace {
QString localIcon(const QString &path) {
    return QFileInfo(path).isFile() ? QUrl::fromLocalFile(path).toString() : QString();
}

QString iconUrl(GIcon *icon) {
    if (!icon)
        return {};
    if (G_IS_FILE_ICON(icon)) {
        auto *path = g_file_get_path(g_file_icon_get_file(G_FILE_ICON(icon)));
        const auto url = localIcon(QString::fromUtf8(path));
        g_free(path);
        return url;
    }
    if (!G_IS_THEMED_ICON(icon))
        return {};

    const auto names = g_themed_icon_get_names(G_THEMED_ICON(icon));
    // A missing theme icon is fine. The launcher supplies its own neutral fallback.
    for (int i = 0; names && names[i] && i < 2; ++i) {
        const auto name = QString::fromUtf8(names[i]);
        if (name.contains('/'))
            continue;
        for (const auto *pattern :
             {"icons/hicolor/scalable/apps/%1.svg", "icons/hicolor/64x64/apps/%1.png",
              "icons/hicolor/48x48/apps/%1.png", "icons/hicolor/128x128/apps/%1.png",
              "icons/hicolor/256x256/apps/%1.png", "pixmaps/%1.png", "pixmaps/%1.svg"}) {
            const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                     QString::fromLatin1(pattern).arg(name));
            if (!path.isEmpty())
                return localIcon(path);
        }
    }
    return {};
}

QString client() { return QCoreApplication::applicationDirPath() + "/luma-desktop"; }

bool isBuiltin(const QString &id) {
    return id == "files" || id == "settings" || id == "photos" || id == "wallpaper";
}

bool run(const QString &program, const QStringList &args) {
    QProcess child;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    if (program != client()) {
        env.remove("LUMA_CONTROL");
        env.remove("LUMA_NATIVE_SESSION");
        if (env.value("QT_QPA_PLATFORM") == "wayland" && !env.value("DISPLAY").isEmpty())
            env.insert("QT_QPA_PLATFORM", "wayland;xcb");
    }
    child.setProcessEnvironment(env);
    child.setProgram(program);
    child.setArguments(args);
    child.setWorkingDirectory(QDir::homePath());
    return child.startDetached();
}

QString powerValue(const QDir &supply, const QString &key) {
    QFile file(supply.filePath(key));
    return file.open(QFile::ReadOnly) ? QString::fromLatin1(file.read(64).trimmed()) : QString();
}
} // namespace

AppCatalog::AppCatalog() : privatePreview(qEnvironmentVariable("LUMA_PRIVATE_PREVIEW") == "1") {
    const QDir icons(QCoreApplication::applicationDirPath() + "/../share/luma/desktop/icons");
    entries.append(QVariantMap{
        {"id", "files"}, {"name", "Luma Files"}, {"icon", localIcon(icons.filePath("folder.svg"))}});
    entries.append(QVariantMap{
        {"id", "settings"}, {"name", "Luma Settings"}, {"icon", localIcon(icons.filePath("gear.svg"))}});
    entries.append(QVariantMap{
        {"id", "photos"}, {"name", "Luma Photos"}, {"icon", localIcon(icons.filePath("photos.svg"))}});
    entries.append(QVariantMap{
        {"id", "wallpaper"}, {"name", "Luma Wallpaper"}, {"icon", localIcon(icons.filePath("wallpaper.svg"))}});
    // Expose existing XDG folders by stable ids. No path is taken from a search term.
    const auto place = [&](const QString &key, const QString &name, const QString &path,
                           const QString &symbol) {
        const QFileInfo dir(path);
        if (path.isEmpty() || !dir.isDir() || !dir.isReadable() ||
            folders.values().contains(dir.absoluteFilePath()))
            return;
        const QString id = "place:" + key;
        folders.insert(id, dir.absoluteFilePath());
        entries.append(QVariantMap{
            {"id", id},
            {"name", name},
            {"symbol", symbol},
            {"icon", localIcon(icons.filePath("folder.svg"))}});
    };
    place("home", "Home", QDir::homePath(), "home");
    place("downloads", "Downloads", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
          "download");
    place("documents", "Documents", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
          "file");
    place("pictures", "Pictures", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
          "image");
    place("projects", "Projects", QDir::home().filePath("Projects"), "folder");
    place("desktop", "Desktop", QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
          "monitor");
    place("music", "Music", QStandardPaths::writableLocation(QStandardPaths::MusicLocation), "music");
    place("videos", "Videos", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation),
          "monitor");

    if (privatePreview) {
        indexTasks({}, {});
        return;
    }

    QHash<QString, QString> executables, classes;
    const auto builtIns = entries.size();
    // Enumerate the XDG roots in precedence order. A .desktop file in a
    // subdirectory can change without invalidating GLib's directory cache.
    // Always use GIO to validate entries, visibility, field codes and launch.
    for (const auto &root : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
        const QDir folder(QDir(root).filePath("applications"));
        // Follow a missing applications directory up to the nearest existing
        // parent, including fresh XDG_DATA_HOME / Flatpak export directories.
        auto ancestor = folder.absolutePath();
        while (!QFileInfo(ancestor).isDir()) {
            const auto up = QFileInfo(ancestor).absolutePath();
            if (up == ancestor) break;
            ancestor = up;
        }
        watched.insert(ancestor);
        if (!folder.exists()) continue;
        QDirIterator files(folder.absolutePath(), QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const auto path = files.next();
            if (files.fileInfo().isDir()) {
                watched.insert(path);
                continue;
            }
            if (!path.endsWith(".desktop")) continue;
            watched.insert(path);
            const auto desktop = folder.relativeFilePath(path).replace('/', '-');
            // Hidden=true in a higher-priority directory masks system copies.
            if (desktopFiles.contains(desktop)) continue;
            desktopFiles.insert(desktop, path);
            if (desktop == "luma-files.desktop" || desktop == "luma-settings.desktop" ||
                desktop == "luma-photos.desktop" || desktop == "luma-wallpaper.desktop")
                continue;
            g_autoptr(GDesktopAppInfo) info = g_desktop_app_info_new_from_filename(QFile::encodeName(path).constData());
            if (!info || g_desktop_app_info_get_is_hidden(info) || !g_app_info_should_show(G_APP_INFO(info)))
                continue;
            auto *app = G_APP_INFO(info);
            const auto id = "app:" + desktop;
            const auto name = QString::fromUtf8(g_app_info_get_display_name(app)).simplified();
            if (name.isEmpty()) continue;
            desktopIds.insert(id, desktop);
            executables.insert(id, QFileInfo(QString::fromUtf8(g_app_info_get_executable(app))).fileName());
            if (const auto *wmClass = g_desktop_app_info_get_startup_wm_class(info))
                classes.insert(id, QString::fromUtf8(wmClass));
            entries.append(QVariantMap{{"id", id}, {"name", name}, {"icon", iconUrl(g_app_info_get_icon(app))}});
        }
    }
    std::sort(entries.begin() + builtIns, entries.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(
                   b.toMap().value("name").toString()) < 0;
    });

    // Prefer registered default handlers when they also appear in the application menu.
    auto pin = [this](const QString &id, const char *type, const QStringList &fallbacks) {
        if (type) {
            if (auto *app = g_app_info_get_default_for_type(type, false)) {
                const auto desktop = QString::fromUtf8(g_app_info_get_id(app));
                g_object_unref(app);
                if (desktopIds.contains("app:" + desktop)) {
                    desktopIds.insert(id, desktop);
                    return;
                }
            }
        }
        for (const auto &name : fallbacks) {
            const auto executable = QStandardPaths::findExecutable(name);
            if (!executable.isEmpty()) {
                programs.insert(id, executable);
                return;
            }
        }
    };
    pin("browser", "x-scheme-handler/https", {"firefox", "chromium", "brave", "google-chrome"});
    pin("code", nullptr, {"code", "codium", "zed", "kate", "gnome-text-editor", "mousepad"});
    pin("music", "audio/mpeg", {"elisa", "lollypop", "rhythmbox", "audacious", "spotify", "vlc"});
    pin("mail", "x-scheme-handler/mailto", {"thunderbird", "evolution", "geary", "kmail"});
    pin("cube", nullptr, {"plasma-discover", "gnome-software", "pamac-manager", "bauh", "octopi"});

    // Start favorites refer to the real catalog items so unpinning and repinning via
    // All apps operate on a single id, even with multiple browsers or editors installed.
    const auto role = [&](const QString &key, const QString &label) {
        if (!available(key))
            return;
        const QString desktop = desktopIds.value(key);
        const QString executable = QFileInfo(programs.value(key)).fileName();
        const QString fallback = localIcon(icons.filePath(key + ".svg"));
        if (key != "terminal") {
            for (auto &entry : entries) {
                auto app = entry.toMap();
                const QString id = app.value("id").toString();
                if ((!desktop.isEmpty() && id == "app:" + desktop) ||
                    (!executable.isEmpty() && executables.value(id) == executable)) {
                    if (!app.contains("favorite")) {
                        app.insert("favorite", key);
                        if (app.value("icon").toString().isEmpty())
                            app.insert("icon", fallback);
                        entry = app;
                    }
                    return;
                }
            }
        }
        entries.append(QVariantMap{{"id", key}, {"name", label}, {"favorite", key}, {"icon", fallback}});
    };
    role("browser", "Browser");
    role("terminal", "Terminal");
    role("code", "Editor");
    role("mail", "Mail");
    role("music", "Music");
    role("cube", "Software");
    indexTasks(executables, classes);
}

// Only known launchers from the local catalog may become persistent tasks. A
// window's app_id is a lookup key, never a command, file path or icon URL.
void AppCatalog::indexTasks(const QHash<QString, QString> &executables,
                            const QHash<QString, QString> &classes) {
    const QDir icons(QCoreApplication::applicationDirPath() + "/../share/luma/desktop/icons");
    const auto terminal = privatePreview ? QString() : QFileInfo(Terminal::program()).fileName();
    QHash<QString, int> priority;
    auto alias = [&](QString name, const QString &key, int rank) {
        name = name.toCaseFolded();
        if (name.isEmpty() || name.contains('/') || priority.value(name) > rank)
            return;
        // Ambiguous secondary matches (e.g. many apps launched by 'env')
        // must not bind windows to an unrelated launcher.
        if (priority.value(name) == rank && windowTasks.value(name) != key)
            windowTasks.remove(name);
        else
            windowTasks.insert(name, key);
        priority.insert(name, rank);
    };
    for (const auto &value : entries) {
        const auto app = value.toMap();
        const auto id = app.value("id").toString();
        if (id.startsWith("place:"))
            continue;
        QString key = app.value("favorite", id).toString();
        const QString executable = executables.value(id);
        const bool desktop = id.startsWith("app:");
        QString label = app.value("name").toString();
        QString icon = app.value("icon").toString();
        if (desktop) {
            QString file = desktopIds.value(id);
            if (file.endsWith(".desktop"))
                file.chop(8);
            if (!terminal.isEmpty() && (executable == terminal || file == terminal))
                key = "terminal";
            alias(file, key, 4);
            alias(classes.value(id), key, 3);
            alias(executable, key, 2);
            alias(file.section('.', -1), key, 1);
        } else if (isBuiltin(id)) {
            label.remove(0, 5); // Luma Files -> Files
            alias("luma-" + id, key, 6);
        }
        // Keep the configured terminal's launch behavior even if the same
        // application has multiple .desktop entries.
        if (key == "terminal") {
            label = "Terminal";
            icon = localIcon(icons.filePath("terminal.svg"));
        }
        launcherTasks.insert(id, key);
        launcherTasks.insert(key, key);
        taskItems.insert(key, QVariantMap{{"label", label}, {"icon", icon}, {"launch", key}});
    }
    if (!terminal.isEmpty()) {
        alias(terminal, "terminal", 5);
        if (terminal == "weston-terminal")
            alias("org.freedesktop.weston.terminal", "terminal", 5);
    }
    for (auto it = programs.cbegin(); it != programs.cend(); ++it)
        if (taskItems.contains(it.key()))
            alias(QFileInfo(it.value()).fileName(), it.key(), 5);
}

QString AppCatalog::windowIcon(const QString &appId) {
    // Unregistered clients can still provide a standard freedesktop icon.
    // Only look up a simple icon name, never a path or a launch command.
    static const QRegularExpression valid("^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$");
    if (!valid.match(appId).hasMatch())
        return {};
    if (const auto cached = fallbackIcons.constFind(appId); cached != fallbackIcons.cend())
        return cached.value();
    auto *icon = g_themed_icon_new(appId.toUtf8().constData());
    const auto url = iconUrl(icon);
    g_object_unref(icon);
    if (fallbackIcons.size() >= 256)
        fallbackIcons.clear();
    fallbackIcons.insert(appId, url);
    return url;
}

QString AppCatalog::taskForWindow(const QString &appId) const {
    auto key = appId.toCaseFolded();
    // org.telegram.desktop is itself an app ID, not a filename. Only
    // strip a suffix after looking up the actual Wayland app ID.
    if (!windowTasks.contains(key) && key.endsWith(".desktop"))
        key.chop(8);
    if (!windowTasks.contains(key) && key.count('.') >= 2)
        key = key.section('.', -1);
    return windowTasks.value(key);
}

// These are exact app IDs for selecting a running window, never launch instructions.
QStringList AppCatalog::notificationTargets(const QString &entry, const QString &name) const {
    QStringList targets;
    auto add = [&](const QString &candidate) {
        auto word = candidate.simplified().toCaseFolded();
        if (!word.isEmpty() && word.size() <= 160 && !word.contains('/') && !word.contains(QChar::Null)
            && !targets.contains(word))
            targets << word;
    };
    add(entry);
    QString task = taskForWindow(entry);
    if (task.isEmpty() && !entry.isEmpty()) {
        task = taskForLauncher("app:" + entry + ".desktop");
        if (task.isEmpty()) task = taskForLauncher("app:" + entry);
    }
    if (task.isEmpty()) task = taskForWindow(name);
    if (task.isEmpty() && !name.isEmpty()) {
        for (auto it = taskItems.cbegin(); it != taskItems.cend(); ++it) {
            if (it->value("label").toString().compare(name,Qt::CaseInsensitive) != 0) continue;
            if (!task.isEmpty()) { task.clear(); break; }
            task = it.key();
        }
    }
    if (!task.isEmpty()) {
        auto keys = windowTasks.keys(task);
        keys.sort();
        for (const auto &alias : keys) add(alias);
    }
    if (entry.endsWith(".desktop",Qt::CaseInsensitive)) add(entry.chopped(8));
    add(name);
    if (targets.contains("org.mozilla.firefox") || targets.contains("mozilla firefox") || targets.contains("firefox")) {
        add("firefox"); add("org.mozilla.firefox");
    }
    if (targets.contains("com.discordapp.discord") || targets.contains("discord")) {
        add("discord"); add("com.discordapp.discord");
    }
    if (targets.contains("telegramdesktop") || targets.contains("telegram-desktop")) add("org.telegram.desktop");
    if (name.compare("Telegram",Qt::CaseInsensitive)==0 || name.compare("Telegram Desktop",Qt::CaseInsensitive)==0
        || targets.contains("org.telegram.desktop")) {
        add("org.telegram.desktop");
        add("telegram-desktop");
        add("telegram");
    }
    add(name);
    return targets;
}

QString AppCatalog::taskForLauncher(const QString &id) const {
    return launcherTasks.value(id);
}

bool AppCatalog::available(const QString &id) const {
    if (id == "terminal")
        return !privatePreview && !Terminal::program().isEmpty();
    if (isBuiltin(id))
        return QFileInfo(client()).isExecutable();
    if (folders.contains(id))
        return QFileInfo(client()).isExecutable() && QFileInfo(folders.value(id)).isDir();
    return desktopIds.contains(id) || programs.contains(id);
}

bool AppCatalog::launch(const QString &id) const {
    if (id == "terminal")
        return !privatePreview && Terminal::queue(QDir::homePath());
    if (isBuiltin(id))
        return run(client(), {"--" + id});
    if (folders.contains(id))
        return available(id) && run(client(), {"--files", folders.value(id)});
    if (programs.contains(id))
        return run(programs.value(id), {});

    // Only a desktop file from the current catalog may be launched, never search text.
    const auto desktop = desktopIds.value(id);
    if (desktop.isEmpty())
        return false;
    const auto path = desktopFiles.value(desktop);
    if (path.isEmpty()) return false;
    auto *info = g_desktop_app_info_new_from_filename(QFile::encodeName(path).constData());
    if (!info) return false;
    if (g_desktop_app_info_get_is_hidden(info) || !g_app_info_should_show(G_APP_INFO(info))) {
        g_object_unref(info);
        return false;
    }
    // Flatpak's exported Exec line forwards the caller's display even if
    // the activation service predates this session. Keep GIO responsible
    // for argument parsing and field codes. Never rewrite the export on disk.
    const bool flatpak = g_desktop_app_info_has_key(info, "X-Flatpak");
    if (flatpak && g_desktop_app_info_get_boolean(info, "DBusActivatable")) {
        const auto *path = g_desktop_app_info_get_filename(info);
        auto *entry = g_key_file_new();
        if (path && g_key_file_load_from_file(entry, path, G_KEY_FILE_NONE, nullptr) &&
            g_key_file_has_key(entry, "Desktop Entry", "Exec", nullptr)) {
            g_key_file_set_boolean(entry, "Desktop Entry", "DBusActivatable", false);
            if (auto *direct = g_desktop_app_info_new_from_keyfile(entry)) {
                g_object_unref(info);
                info = direct;
            }
        }
        g_key_file_unref(entry);
    }
    auto *context = g_app_launch_context_new();
    g_app_launch_context_unsetenv(context, "QT_WAYLAND_SHELL_INTEGRATION");
    g_app_launch_context_unsetenv(context, "LUMA_CONTROL");
    g_app_launch_context_unsetenv(context, "LUMA_NATIVE_SESSION");
    if (flatpak) {
        // The private installation directory is outside the sandbox.
        for (const auto *var : {"GTK_THEME", "FONTCONFIG_FILE", "QT_QPA_PLATFORM"})
            g_app_launch_context_unsetenv(context, var);
    } else if (!qEnvironmentVariableIsEmpty("DISPLAY") && qgetenv("QT_QPA_PLATFORM") == "wayland") {
        g_app_launch_context_setenv(context, "QT_QPA_PLATFORM", "wayland;xcb");
    }
    GError *error = nullptr;
    const bool launched = g_app_info_should_show(G_APP_INFO(info)) &&
                          g_app_info_launch(G_APP_INFO(info), nullptr, context, &error);
    if (error) {
        qWarning() << "Launch failed:" << desktop << error->message;
        g_error_free(error);
    }
    g_object_unref(context);
    g_object_unref(info);
    return launched;
}

int AppCatalog::battery() const {
    if (privatePreview)
        return -1;
    const QDir power("/sys/class/power_supply");
    for (const auto &name : power.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir supply(power.filePath(name));
        if (powerValue(supply, "type") != "Battery" || powerValue(supply, "scope") == "Device" ||
            powerValue(supply, "present") == "0")
            continue;
        bool ok = false;
        const int capacity = powerValue(supply, "capacity").toInt(&ok);
        if (ok && capacity >= 0 && capacity <= 100)
            return capacity;
    }
    return -1;
}

LiveAppCatalog::LiveAppCatalog(QObject *parent) : QObject(parent) {
    debounce.setSingleShot(true);
    debounce.setInterval(225);
    connect(&debounce, &QTimer::timeout, this, &LiveAppCatalog::refresh);
    // Directory events catch create, remove, rename and atomic replacement.
    // Watches on the actual files also catch edits made in place.
    const auto schedule = [this] { debounce.start(); };
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, schedule);
    connect(&watcher, &QFileSystemWatcher::fileChanged, this, schedule);
    watchPaths();
}

void LiveAppCatalog::watchPaths() {
    const auto paths = watcher.files() + watcher.directories();
    const QSet<QString> previous(paths.cbegin(), paths.cend());
    const auto removed = previous - current.watched;
    const auto added = current.watched - previous;
    if (!removed.isEmpty()) watcher.removePaths(removed.values());
    if (!added.isEmpty()) {
        const auto failed = watcher.addPaths(added.values());
        if (!failed.isEmpty())
            qWarning() << "Could not monitor" << failed.size() << "application paths";
    }
}

void LiveAppCatalog::refresh() {
    debounce.stop();
    if (scanning) {
        pending = true;
        return;
    }
    scanning = true;
    auto result = std::make_shared<std::optional<AppCatalog>>();
    auto *job = QThread::create([result] { result->emplace(); });
    job->setParent(this);
    connect(job, &QThread::finished, job, &QObject::deleteLater);
    connect(job, &QThread::finished, this, [this, result] {
        scanning = false;
        current = std::move(**result);
        watchPaths();
        if (std::exchange(pending, false)) debounce.start();
        emit changed();
    });
    job->start(QThread::LowPriority);
}
