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
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QUrl folder READ folder NOTIFY changed)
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
        rows.clear();
        scanning = true;
        status = "Looking for local Wallpaper Engine projects…";
        emit changed();
        pool.start([this, token, path = selected] {
            const auto result = scan(path, token);
            QMetaObject::invokeMethod(this, [this, token, result] {
                if (token != generation) return;
                rows = result.rows;
                status = result.message;
                scanning = false;
                emit changed();
            }, Qt::QueuedConnection);
        });
    }

    static QVariantMap forVideo(const QUrl &url) { return SteamProject::forVideo(url); }

signals:
    void changed();

private:
    static constexpr int maxProjects = 4096;
    static constexpr int maxJson = 1024 * 1024;
    struct Result { QVariantList rows; QString message; };

    static QStringList autoPaths() {
        const auto home = QDir::homePath();
        const QStringList clients{QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Steam",
                                  home + "/.local/share/Steam", home + "/.steam/steam", home + "/.steam/root",
                                  home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam"};
        QStringList libraries;
        for (const auto &client : clients) {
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
        if (visited.isEmpty())
            result.message = path.isEmpty() ? "No local Wallpaper Engine library found." : "The selected library is unavailable.";
        else
            result.message = count == 1 ? "1 local wallpaper" : QString("%1 local wallpapers").arg(count);
        if (total > count) result.message += QString(" • %1 unsupported or invalid projects").arg(total - count);
        if (total >= maxProjects) result.message += QString(" • Scan limited to %1 projects").arg(maxProjects);
        return result;
    }

    QSettings settings;
    QUrl selected;
    QVariantList rows;
    QString status;
    bool scanning = false;
    QThreadPool pool;
    std::atomic<quint64> generation{0};
};
