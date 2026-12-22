#pragma once

#include "SteamProject.h"
#include "WebProject.h"
#include "SceneProject.h"
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <algorithm>
#include <atomic>

// Read Steam's installed projects in place. Only an explicitly declared video, Web page or scene
// can become a wallpaper. A scene's animated poster is never its main media.
class SteamWallpapers final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QUrl folder READ folder NOTIFY changed)
    Q_PROPERTY(bool clientInstalled READ clientInstalled NOTIFY changed)
    Q_PROPERTY(bool knownAccount READ knownAccount NOTIFY changed)
public:
    explicit SteamWallpapers(QObject *parent = nullptr)
        : QObject(parent), settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                    + "/luma/steam-wallpapers.ini", QSettings::IniFormat),
          selected(settings.value("folder").toUrl()) {
        pool.setMaxThreadCount(1);
    }
    ~SteamWallpapers() override {
        ++generation;
        pool.clear();
        pool.waitForDone();
    }

    QVariantList items() const { return rows; }
    bool busy() const { return scanning; }
    QString message() const { return status; }
    QUrl folder() const { return selected; }
    bool clientInstalled() const { return installedClient; }
    bool knownAccount() const { return rememberedAccount; }

    Q_INVOKABLE void choose(const QUrl &url) {
        if (!SteamProject::local(url) || !QFileInfo(url.toLocalFile()).isDir()) {
            status = "Choose a local Steam library or Wallpaper Engine project folder.";
            emit changed();
            return;
        }
        selected = url;
        settings.setValue("folder", selected);
        refresh();
    }

    Q_INVOKABLE void reset() {
        selected.clear();
        settings.remove("folder");
        refresh();
    }

    Q_INVOKABLE void refresh() {
        const auto token = ++generation;
        pool.clear();
        scanning = true;
        status = "Looking for local Wallpaper Engine projects…";
        emit changed();
        pool.start([this, token, path = selected] {
            const auto result = scan(path, token);
            QMetaObject::invokeMethod(this, [this, token, result] {
                if (token != generation) return;
                const bool different = rows != result.rows;
                rows = result.rows;
                status = result.message;
                installedClient = result.installed;
                rememberedAccount = result.account;
                scanning = false;
                if (different) emit itemsChanged();
                emit changed();
            }, Qt::QueuedConnection);
        });
    }

    static QVariantMap forVideo(const QUrl &url) { return SteamProject::forVideo(url); }

signals:
    void itemsChanged();
    void changed();

private:
    static constexpr int maxProjects = 4096;
    static constexpr int maxJson = 1024 * 1024;
    struct Result { QVariantList rows; QString message; bool installed = false; bool account = false; };

    static QStringList clientPaths() {
        const auto home = QDir::homePath();
        return QStringList{QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Steam",
                                  home + "/.local/share/Steam", home + "/.steam/steam", home + "/.steam/root",
                                  home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam"};
    }

    static QStringList autoPaths() {
        QStringList libraries;
        for (const auto &client : clientPaths()) {
            const auto base = QFileInfo(client + "/steamapps").canonicalFilePath();
            if (base.isEmpty() || libraries.contains(base)) continue;
            libraries << base;
            QFile index(base + "/libraryfolders.vdf");
            if (!QFileInfo(index).isFile() || !index.open(QIODevice::ReadOnly)) continue;
            static const QRegularExpression path("^\\s*\"path\"\\s*\"([^\"]+)\"",
                                                QRegularExpression::CaseInsensitiveOption |
                                                QRegularExpression::MultilineOption);
            auto matches = path.globalMatch(QString::fromUtf8(index.read(maxJson)));
            while (matches.hasNext() && libraries.size() < 64) {
                const auto dir = matches.next().captured(1);
                if (dir.startsWith('/') && !dir.contains(QChar::Null)) libraries << dir + "/steamapps";
            }
        }
        for (auto &library : libraries) library += "/workshop/content/431960";
        return libraries;
    }

    static QString manualPath(const QUrl &url) {
        if (!SteamProject::local(url)) return {};
        const QDir dir(url.toLocalFile());
        if (dir.exists("steamapps")) return dir.filePath("steamapps/workshop/content/431960");
        if (dir.exists("workshop")) return dir.filePath("workshop/content/431960");
        if (dir.exists("content/431960")) return dir.filePath("content/431960");
        if (dir.exists("431960")) return dir.filePath("431960");
        return dir.absolutePath();
    }

    Result scan(const QUrl &path, quint64 token) const {
        const auto paths = path.isEmpty() ? autoPaths() : QStringList{manualPath(path)};
        Result result;
        result.installed = !QStandardPaths::findExecutable("steam").isEmpty();
        for (const auto &client : clientPaths()) {
            if (QFileInfo(client + "/steamapps").isDir() || QFileInfo(client + "/steam.sh").isFile())
                result.installed = true;
            // A local profile indicates an account was used, not that its
            // current online session is authenticated. Never inspect tokens.
            QFile users(client + "/config/loginusers.vdf");
            if (QFileInfo(users).isFile() && users.size() <= maxJson &&
                users.open(QIODevice::ReadOnly)) {
                static const QRegularExpression account(QStringLiteral(R"rx("7656119[0-9]{10}"\s*\{)rx"));
                if (account.match(QString::fromUtf8(users.read(maxJson))).hasMatch())
                    result.account = true;
            }
        }
        QSet<QString> visited;
        int total = 0;
        auto add = [&](const QString &dir) {
            ++total;
            auto row = SteamProject::readProject(dir);
            if (row.isEmpty()) row = WebProject::fromProject(dir);
            if (row.isEmpty()) row = SceneProject::item(QUrl::fromLocalFile(dir+"/project.json"));
            if (!row.isEmpty()) result.rows << row;
        };
        for (const auto &candidate : paths) {
            const QFileInfo info(candidate);
            if (!info.isDir() || !info.isReadable()) continue;
            const auto root = info.canonicalFilePath();
            if (root.isEmpty() || root == "/" || visited.contains(root)) continue;
            visited.insert(root);
            if (QFileInfo::exists(root + "/project.json")) {
                add(root);
                continue;
            }
            QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
            while (it.hasNext() && total < maxProjects) {
                if (token != generation) return {};
                const auto dir = it.next();
                if (QFileInfo::exists(dir + "/project.json")) add(dir);
            }
        }
        std::sort(result.rows.begin(), result.rows.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0;
        });
        const auto count = result.rows.size();
        if (!path.isEmpty() && visited.isEmpty())
            result.message = "The selected library is unavailable.";
        else if (!count && !result.installed)
            result.message = "Steam was not detected. Install Steam and sign in to use Wallpaper Engine Workshop.";
        else if (!count && !result.account)
            result.message = "Sign in to Steam, install Wallpaper Engine (using Proton if needed), and subscribe to wallpapers in its Workshop. Downloads will appear here automatically.";
        else if (!count)
            result.message = "No downloaded Workshop wallpapers yet. Open Steam, confirm you are signed in, and subscribe to Wallpaper Engine items.";
        else
            result.message = count == 1 ? "1 local wallpaper" : QString("%1 local wallpapers").arg(count);
        if (count && path.isEmpty() && !result.account)
            result.message += " · Sign in to Steam for new subscriptions.";
        if (total > count) result.message += QString(" • %1 unsupported or invalid projects").arg(total - count);
        if (total >= maxProjects) result.message += QString(" • Scan limited to %1 projects").arg(maxProjects);
        return result;
    }

    QSettings settings;
    QUrl selected;
    QVariantList rows;
    QString status;
    bool scanning = false, installedClient = false, rememberedAccount = false;
    QThreadPool pool;
    std::atomic<quint64> generation{0};
};
