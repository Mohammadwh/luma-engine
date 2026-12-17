#pragma once
#include <QAbstractListModel>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QPromise>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

// One modal chooser is active per Luma process. Work with local paths all the
// way through directory enumeration, so names containing #, % or ? never
// acquire URL fragment/query semantics. Read metadata outside the UI thread.
class PickerDirectory final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QUrl parentFolder READ parentFolder NOTIFY changed)
    Q_PROPERTY(bool unavailable READ unavailable NOTIFY changed)
    Q_PROPERTY(QUrl createdFolder READ createdFolder NOTIFY createdFolderChanged)

    struct Scan {
        QFileInfoList items;
        bool unreadable = false;
    };
    QString path;
    QStringList patterns;
    QStringList mimeTypes;
    QUrl created;
    QString search;
    QDir::Filters flags;
    Qt::CaseSensitivity globCase = Qt::CaseInsensitive;
    QFileInfoList items;
    QList<int> visible;
    QTimer debounce;
    QFileSystemWatcher watcher;
    quint64 revision = 0;
    bool loaded = false;
    bool missing = false;

  public:
    PickerDirectory() {
        debounce.setSingleShot(true);
        debounce.setInterval(120);
        connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] { debounce.start(); });
        connect(&debounce, &QTimer::timeout, this, [this] { if (!path.isEmpty()) scan(); });
    }

    int count() const { return visible.size(); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    bool ready() const { return loaded && !missing; }
    bool unavailable() const { return missing; }
    QUrl parentFolder() const { return QUrl::fromLocalFile(QFileInfo(path).absolutePath()); }
    QUrl createdFolder() const { return created; }

    Q_INVOKABLE QVariantList mountedLocations() const {
        QVariantList result;
        if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1)
            return result;
        for (const auto &drive : QStorageInfo::mountedVolumes()) {
            const auto dir = drive.rootPath();
            if (!(dir.startsWith("/run/media/") || dir.startsWith("/mnt/") || dir.startsWith("/media/")))
                continue;
            if (!drive.isValid() || !drive.isReady() || !QFileInfo(dir).isReadable())
                continue;
            const auto label = drive.name().isEmpty() ? QFileInfo(dir).fileName() : drive.name();
            result.append(QVariantMap{{"label", label}, {"url", QUrl::fromLocalFile(dir)}});
        }
        return result;
    }

    // Validate a destination without creating, opening or truncating a file.
    // Always keep the supplied name a single local filename, even for URLs.
    Q_INVOKABLE QVariantMap saveTarget(const QString &name) const {
        QVariantMap result{{"url", QUrl()}, {"exists", false}, {"error", QString()}};
        const auto error = destinationError(name);
        if (!error.isEmpty()) {
            result["error"] = error;
            return result;
        }
        const QFileInfo file(QDir(path), name);
        if (file.isSymLink()) {
            result["error"] = "Choose a different name. This is a symbolic link.";
        } else if (file.exists() && (!file.isFile() || !file.isWritable())) {
            result["error"] = "Choose a different name. This item cannot be replaced.";
        } else {
            result["url"] = QUrl::fromLocalFile(file.absoluteFilePath());
            result["exists"] = file.exists();
        }
        return result;
    }

    Q_INVOKABLE QString createFolder(const QString &name) {
        const auto error = destinationError(name);
        if (!error.isEmpty())
            return error;
        const QDir parent(path);
        if (!parent.mkdir(name))
            return "Could not create this folder. Check its name and permissions.";
        created = QUrl::fromLocalFile(parent.filePath(name));
        emit createdFolderChanged();
        return {};
    }

    QVariant data(const QModelIndex &index, int role) const override {
        return role == Qt::DisplayRole && index.isValid() ? get(index.row(), "fileName") : QVariant{};
    }
    Q_INVOKABLE QVariant get(int row, const QString &role) const {
        if (row < 0 || row >= count())
            return {};
        const auto &item = items.at(visible.at(row));
        if (role == "fileName") return item.fileName();
        if (role == "fileUrl") return QUrl::fromLocalFile(item.absoluteFilePath());
        if (role == "fileIsDir") return item.isDir();
        if (role == "fileSize") return item.size();
        if (role == "fileModified") return item.lastModified();
        return {};
    }

    Q_INVOKABLE void close() {
        ++revision;
        debounce.stop();
        if (!watcher.directories().isEmpty())
            watcher.removePaths(watcher.directories());
        path.clear();
        search.clear();
        if (!created.isEmpty()) {
            created.clear();
            emit createdFolderChanged();
        }
        loaded = missing = false;
        beginResetModel();
        items.clear();
        visible.clear();
        endResetModel();
        emit changed();
    }

    Q_INVOKABLE void open(const QUrl &folder, const QStringList &filters, bool foldersOnly, bool hidden) {
        startScan(folder, filters, {}, foldersOnly, hidden, Qt::CaseInsensitive);
    }

    Q_INVOKABLE void openPortal(const QUrl &folder, const QStringList &globs, const QStringList &mimes,
                                bool foldersOnly, bool hidden) {
        startScan(folder, globs, mimes, foldersOnly, hidden, Qt::CaseSensitive);
    }

  private:
    void startScan(const QUrl &folder, const QStringList &globs, const QStringList &mimes,
                   bool foldersOnly, bool hidden, Qt::CaseSensitivity sensitivity) {
        close();
        globCase = sensitivity;
        if (!folder.isLocalFile() || !folder.host().isEmpty() || !QDir::isAbsolutePath(folder.toLocalFile())
            || folder.toLocalFile().contains(QChar::Null))
            return;
        path = folder.toLocalFile();
        patterns = globs;
        mimeTypes = mimes;
        flags = QDir::AllDirs | QDir::Readable | QDir::NoDotAndDotDot;
        if (!foldersOnly) flags |= QDir::Files;
        if (hidden) flags |= QDir::Hidden;
        watcher.addPath(path);
        scan();
    }

  public:
    Q_INVOKABLE void filter(const QString &text) {
        if (text == search) return;
        beginResetModel();
        search = text;
        collect();
        endResetModel();
        emit changed();
    }

  signals:
    void changed();
    void createdFolderChanged();

  private:
    QString destinationError(const QString &name) const {
        if (name.trimmed().isEmpty() || name == "." || name == ".." || name.contains('/') ||
            name.contains(QChar::Null) || QFile::decodeName(QFile::encodeName(name)) != name)
            return "Enter a valid name without path separators.";
        const QFileInfo dir(path);
        if (!ready() || !dir.isDir() || !dir.isWritable() || !dir.isExecutable())
            return "Choose a writable folder.";
        return {};
    }

    // A portal filter is a union of globs and MIME types. Do not parse the
    // user-visible label, or open files to sniff their contents while browsing.
    struct FileFilter {
        QList<QRegularExpression> globs;
        QSet<QString> exact, families;
        bool all;

        FileFilter(const QStringList &patterns, const QStringList &mimes, Qt::CaseSensitivity sensitivity)
            : all((patterns.isEmpty() && mimes.isEmpty()) || patterns.contains("*") ||
                  mimes.contains("*/*")) {
            if (all)
                return;
            for (const auto &pattern : patterns) {
                const auto glob = QRegularExpression::fromWildcard(pattern, sensitivity);
                if (glob.isValid())
                    globs.append(glob);
            }
            for (const auto &mime : mimes) {
                const auto type = mime.toLower();
                if (type.endsWith("/*")) {
                    families.insert(type.chopped(2));
                } else {
                    const auto known = QMimeDatabase().mimeTypeForName(type);
                    exact.insert(known.isValid() ? known.name() : type);
                }
            }
        }

        bool matches(const QFileInfo &file) const {
            if (all)
                return true;
            const auto name = file.fileName();
            for (const auto &glob : globs)
                if (glob.match(name).hasMatch())
                    return true;
            if (exact.isEmpty() && families.isEmpty())
                return false;
            const auto type = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension).name();
            return exact.contains(type) || (!families.isEmpty() && families.contains(type.section('/', 0, 0)));
        }
    };

    void collect() {
        visible.clear();
        visible.reserve(items.size());
        for (int i = 0; i < items.size(); ++i)
            if (search.isEmpty() || items.at(i).fileName().contains(search, Qt::CaseInsensitive))
                visible.append(i);
    }

    void scan() {
        const auto ticket = ++revision;
        auto *result = new QFutureWatcher<Scan>(this);
        connect(result, &QFutureWatcher<Scan>::finished, this, [this, ticket, result] {
            result->deleteLater();
            if (ticket != revision) return;
            auto scan = result->result();
            beginResetModel();
            items = std::move(scan.items);
            loaded = true;
            missing = scan.unreadable;
            collect();
            endResetModel();
            emit changed();
        });
        QPromise<Scan> promise;
        promise.start();
        result->setFuture(promise.future());
        QThreadPool::globalInstance()->start([path = path, patterns = patterns, mimes = mimeTypes, flags = flags,
                                             sensitivity = globCase,
                                             promise = std::move(promise)]() mutable {
            Scan scan;
            const QFileInfo dir(path);
            scan.unreadable = !dir.isDir() || !dir.isReadable() || !dir.isExecutable();
            if (!scan.unreadable) {
                const FileFilter filter(patterns, mimes, sensitivity);
                const auto list = QDir(path).entryInfoList(flags, QDir::Name | QDir::IgnoreCase | QDir::DirsFirst);
                scan.items.reserve(list.size());
                for (const auto &info : list) {
                    if (!info.isDir() && (!info.isFile() || !filter.matches(info))) continue;
                    (void)info.size();
                    (void)info.lastModified();
                    scan.items.append(info);
                }
            }
            promise.addResult(std::move(scan));
            promise.finish();
        });
    }
};
