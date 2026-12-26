#include "FileModel.h"
#include "DriveCatalog.h"
#include "AppDefaults.h"
#include "Terminal.h"

#include <QBuffer>
#include <QClipboard>
#include <QCollator>
#include <QDateTime>
#include <QDrag>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusPendingCallWatcher>
#include <QDirIterator>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QPromise>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>
#include <QWindow>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace {
const auto computer = QStringLiteral("computer:///");
QString preferencesPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/luma/files.ini");
}

bool validName(const QString &name) {
    return !name.trimmed().isEmpty() && name != "." && name != ".." &&
           !name.contains('/') && !name.contains(QChar::Null);
}

const QStringList photos{"jpg", "jpeg", "jfif", "png", "gif", "bmp", "webp", "tif",
                         "tiff", "svg", "svgz", "ico", "avif", "heic", "heif"};

// Resolve common types by extension alone. Scrolling should never open a file
// just to sniff its content, especially on removable or network storage.
QString typeLabel(const QFileInfo &file) {
    if (file.isSymLink())
        return QStringLiteral("Symbolic link");
    if (file.isDir())
        return QStringLiteral("File folder");
    if (file.completeBaseName().isEmpty() || file.suffix().isEmpty())
        return QStringLiteral("File");
    const auto ext = file.suffix().toLower();
    if (photos.contains(ext))
        return ext.toUpper() + " image";
    static const QHash<QString, QString> types{
        {"txt", "Text document"},    {"md", "Markdown file"},      {"pdf", "PDF document"},
        {"csv", "CSV file"},         {"docx", "Word document"},    {"xlsx", "Excel worksheet"},
        {"pptx", "PowerPoint presentation"}, {"zip", "ZIP archive"}, {"7z", "7-Zip archive"},
        {"ttf", "TrueType font"}, {"otf", "OpenType font"}, {"tar", "TAR archive"},      {"gz", "Gzip archive"},       {"rar", "RAR archive"},
        {"mp3", "MP3 audio"},        {"wav", "WAV audio"},         {"flac", "FLAC audio"},
        {"mp4", "MP4 video"},        {"mkv", "Matroska video"},    {"webm", "WebM video"},
        {"html", "HTML document"},   {"json", "JSON file"},        {"desktop", "Desktop entry"}};
    const auto found = types.constFind(ext);
    return found == types.cend() ? ext.toUpper() + " file" : *found;
}

QString displayName(const QString &path) {
    if (path == computer)
        return "This PC";
    if (path == QDir::homePath())
        return "Home";
    if (path == "/")
        return "System";
    return QFileInfo(path).fileName();
}

void addMetadata(QVariantMap &result, const QFileInfo &file) {
    result["location"] = file.absolutePath();
    result["created"] = QLocale(QLocale::English).toString(file.birthTime(), "d MMM yyyy HH:mm");
    result["owner"] = file.owner();
    result["target"] = file.isSymLink() ? file.symLinkTarget() : QString();
    struct stat info {};
    if (::lstat(QFile::encodeName(file.absoluteFilePath()).constData(), &info) == 0)
        result["permissions"] = QString::number(info.st_mode & 07777, 8).rightJustified(4, '0');
}
bool available(const QString &path) {
    const QFileInfo item(path);
    return item.isDir() && item.isReadable() && item.isExecutable();
}
QString formatSize(qint64 bytes) {
    return QLocale(QLocale::English).formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

bool localFile(const QUrl &url) {
    return url.isValid() && url.isLocalFile() && url.host().isEmpty() && !url.hasFragment() &&
           !url.hasQuery() && url.toLocalFile().startsWith('/') &&
           !url.toLocalFile().contains(QChar::Null);
}

// Some Wayland Qt versions prefer the document portal for text/uri-list
// even without a running portal. Keep standard URLs for other applications
// and offer an explicit, percent-encoded list between Files windows.
const QString fileListType = QStringLiteral("application/x-luma-uri-list");
void setFileUrls(QMimeData *mime, const QList<QUrl> &urls) {
    mime->setUrls(urls);
    QByteArray encoded;
    for (const auto &url : urls)
        encoded += url.toEncoded() + '\n';
    mime->setData(fileListType, encoded);
}
QList<QUrl> decodeFileUrls(const QByteArray &bytes) {
    if (bytes.size() > 8 * 1024 * 1024)
        return {};
    QList<QUrl> urls;
    for (const auto &line : bytes.split('\n')) {
        if (line.isEmpty())
            continue;
        auto url = QUrl::fromEncoded(line, QUrl::StrictMode);
        if (!localFile(url))
            return {};
        urls.append(url);
    }
    return urls;
}

QMimeData *fileMime(const QList<QUrl> &urls, bool cut) {
    auto *data = new QMimeData;
    setFileUrls(data, urls);
    QByteArray gnome(cut ? "cut" : "copy");
    QStringList paths;
    for (const auto &url : urls) {
        paths << url.toLocalFile();
        gnome += '\n' + url.toEncoded();
    }
    data->setText(paths.join('\n'));
    data->setData("x-special/gnome-copied-files", gnome);
    data->setData("application/x-kde-cutselection", cut ? "1" : "0");
    return data;
}

// Publishing or moving must fail even if another program creates the target
// between preflight and commit. Never replace existing data, including broken links.
bool renameExclusive(const QString &source, const QString &target) {
    return ::renameat2(AT_FDCWD, QFile::encodeName(source).constData(), AT_FDCWD,
                       QFile::encodeName(target).constData(), RENAME_NOREPLACE) == 0;
}

// Copy into a private staging directory. Traverse relative to opened directories
// and never dereference symlinks or read from devices, sockets and FIFOs.
bool copyNode(int parent, const QByteArray &name, const QByteArray &target, int depth = 0) {
    struct stat item{};
    if (depth > 128 || ::fstatat(parent, name.constData(), &item, AT_SYMLINK_NOFOLLOW) != 0)
        return false;
    if (S_ISLNK(item.st_mode)) {
        QByteArray link(65536, Qt::Uninitialized);
        const auto n = ::readlinkat(parent, name.constData(), link.data(), link.size());
        if (n <= 0 || n >= link.size())
            return false;
        link.truncate(n);
        return ::symlink(link.constData(), target.constData()) == 0;
    }
    if (!S_ISDIR(item.st_mode) && !S_ISREG(item.st_mode))
        return false;
    const int fd = ::openat(parent, name.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return false;
    auto closeSource = qScopeGuard([fd] { ::close(fd); });
    struct stat opened{};
    if (::fstat(fd, &opened) != 0 || opened.st_dev != item.st_dev || opened.st_ino != item.st_ino)
        return false;
    const auto mode = item.st_mode & 0777;
    if (S_ISDIR(item.st_mode)) {
        if (::mkdir(target.constData(), mode | S_IRWXU) != 0)
            return false;
        DIR *dir = ::fdopendir(fd);
        if (!dir)
            return false;
        closeSource.dismiss(); // closedir now owns the source descriptor
        const auto cleanup = qScopeGuard([dir] { ::closedir(dir); });
        for (;;) {
            errno = 0;
            const auto *entry = ::readdir(dir);
            if (!entry)
                return errno == 0;
            const QByteArray child(entry->d_name);
            if (child != "." && child != ".." && !copyNode(fd, child, target + '/' + child, depth + 1))
                return false;
        }
    }
    const int out = ::open(target.constData(), O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL, mode);
    if (out < 0)
        return false;
    auto closeTarget = qScopeGuard([out] { ::close(out); });
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    for (;;) {
        const auto n = ::read(fd, buffer.data(), buffer.size());
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            return false;
        if (n == 0)
            break;
        for (ssize_t pos = 0; pos < n;) {
            const auto written = ::write(out, buffer.constData() + pos, n - pos);
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0)
                return false;
            pos += written;
        }
    }
    const timespec times[] = {{0, UTIME_OMIT}, item.st_mtim};
    ::futimens(out, times);
    closeTarget.dismiss();
    return ::close(out) == 0;
}

bool occupied(const QString &path) {
    const QFileInfo file(path);
    return file.exists() || file.isSymLink();
}

// Publish one complete, private PNG. Only create a file on explicit Paste,
// and never trust a clipboard owner's filename or overwrite a previous paste.
QString pastePicture(const QString &folder, const QByteArray &png, QImage image) {
    const QFileInfo dir(folder);
    if (!dir.isAbsolute() || dir.isSymLink() || !dir.isDir() || !dir.isWritable() ||
        dir.canonicalFilePath().isEmpty())
        return "Choose a writable local folder.";
    const auto validSize = [](QSize size) {
        return !size.isEmpty() && qint64(size.width()) * size.height() <= 40'000'000;
    };
    if (!png.isEmpty()) {
        QBuffer buffer;
        buffer.setData(png);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "png");
        if (!validSize(reader.size()))
            return "The clipboard image is too large or unreadable.";
        image = reader.read();
    }
    if (image.isNull() || !validSize(image.size()))
        return "The clipboard image is too large or unreadable.";
    const QDir dest(dir.canonicalFilePath());
    QTemporaryDir stage(dest.filePath(".luma-image-XXXXXX"));
    if (!stage.isValid())
        return "Cannot create an image in this folder.";
    QFile file(stage.filePath("image.png"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFile::ReadOwner | QFile::WriteOwner) ||
        !image.save(&file, "PNG") || !file.flush())
        return "Could not write the clipboard image.";
    file.close();
    const auto stem = QDateTime::currentDateTime().toString("'Screenshot-'yyyyMMdd-HHmmss");
    for (int i = 1; i <= 1000; ++i) {
        const auto name = stem + (i == 1 ? QString() : QString(" (%1)").arg(i)) + ".png";
        if (renameExclusive(file.fileName(), dest.filePath(name)))
            return {};
        if (errno != EEXIST)
            break;
    }
    return "Could not create a new PNG. No file was replaced.";
}

QString duplicateTarget(const QFileInfo &file, const QDir &destination, const QSet<QString> &reserved) {
    const auto suffix = !file.isDir() && !file.suffix().isEmpty() && !file.completeBaseName().isEmpty()
                            ? "." + file.suffix()
                            : QString();
    const auto base = file.fileName().chopped(suffix.size());
    for (int n = 1; n <= 10000; ++n) {
        const auto label = n == 1 ? " - Copy" : QString(" - Copy (%1)").arg(n);
        const auto path = destination.filePath(base + label + suffix);
        if (!reserved.contains(path) && !occupied(path))
            return path;
    }
    return {};
}

QString transfer(const QList<QUrl> &urls, const QString &folder, bool move) {
    const QFileInfo dir(folder);
    if (!dir.isAbsolute() || folder.contains(QChar::Null) || dir.isSymLink() || !dir.isDir() ||
        dir.canonicalFilePath().isEmpty() || !dir.isWritable())
        return "Choose a writable local folder.";
    const QDir dest(dir.canonicalFilePath());
    QList<QPair<QString, QString>> plan;
    QSet<QString> reserved;
    // Refuse conflicting batches before moving any source.
    for (const auto &url : urls) {
        if (!localFile(url))
            return "Only local files and folders are supported.";
        const QString path = url.toLocalFile();
        const QFileInfo file(path);
        if (path == "/" || path != QDir::cleanPath(path) || !occupied(path))
            return "A source is unavailable. Refresh the folder and try again.";
        const auto parent = QFileInfo(file.absolutePath()).canonicalFilePath();
        if (parent.isEmpty())
            return "Cannot access a source folder.";
        const auto source = QDir(parent).filePath(file.fileName());
        if (!file.isSymLink() && file.isDir() &&
            (source == dest.path() || dest.path().startsWith(source + '/')))
            return "A folder cannot be placed inside itself.";
        auto target = dest.filePath(file.fileName());
        if (source == target) {
            if (move)
                return "These items are already in this folder.";
            target = duplicateTarget(file, dest, reserved);
        }
        if (target.isEmpty() || reserved.contains(target) || occupied(target))
            return "Name already in use. Nothing was replaced.";
        reserved.insert(target);
        plan.append({source, target});
    }
    int done = 0;
    bool keptSource = false;
    for (const auto &[source, target] : std::as_const(plan)) {
        if (move) {
            if (renameExclusive(source, target)) {
                ++done;
                continue;
            }
            if (errno != EXDEV)
                return QString("Moved %1 of %2. Check permissions and names.")
                    .arg(done)
                    .arg(plan.size());
            // Different disks cannot be renamed atomically. Keep the original
            // instead of recursively deleting a source that may have changed.
            keptSource = true;
        }
        QTemporaryDir stage(dest.filePath(".luma-transfer-XXXXXX"));
        const auto partial = stage.filePath("item");
        if (!stage.isValid() ||
            !copyNode(AT_FDCWD, QFile::encodeName(source), QFile::encodeName(partial)) ||
            !renameExclusive(partial, target))
            return QString("Transferred %1 of %2. Cannot copy %3.")
                .arg(done)
                .arg(plan.size())
                .arg(QFileInfo(source).fileName());
        ++done;
    }
    return keptSource ? QString("Copied across disks. Originals kept on the source disk.") : QString();
}
} // namespace

FileModel::FileModel(QObject *parent) : QAbstractListModel(parent) {
    const QSettings preferences(preferencesPath(), QSettings::IniFormat);
    const int savedMode = preferences.value("viewMode", int(Mixed)).toInt();
    const int savedSort = preferences.value("sortColumn", 0).toInt();
    mode = savedMode >= Mixed && savedMode <= Content ? savedMode : Mixed;
    sortBy = savedSort >= 0 && savedSort <= 3 ? savedSort : 0;
    reverse = preferences.value("descending", false).toBool();
    hidden = preferences.value("showHidden", false).toBool();
    const QString projects = QDir::home().filePath("Projects");
    pages.append(Tab{{available(projects) ? projects : QDir::homePath()}});
    // Only watch folders whose artwork has been requested by live delegates.
    // A changed child never resets the parent list or disturbs selection.
    folderDelay.setSingleShot(true);
    folderDelay.setInterval(150);
    const auto changed = [this](const QString &path) {
        for (auto it = folderRequests.cbegin(); it != folderRequests.cend(); ++it)
            if (path == it->directory || path == it->file) changedFolders.insert(it.key());
        if (!folderDelay.isActive()) folderDelay.start();
    };
    connect(&folderWatcher, &QFileSystemWatcher::directoryChanged, this, changed);
    connect(&folderWatcher, &QFileSystemWatcher::fileChanged, this, changed);
    connect(&folderDelay, &QTimer::timeout, this, [this] {
        for (int id : std::as_const(changedFolders))
            if (!folderQueue.contains(id)) folderQueue.append(id);
        changedFolders.clear();
        startFolderPreviews();
    });
    connect(this, &QAbstractItemModel::modelAboutToBeReset, this, [this] {
        folderQueue.clear();
        folderRequests.clear();
        changedFolders.clear();
        auto paths = folderWatcher.directories() + folderWatcher.files();
        if (!paths.isEmpty()) folderWatcher.removePaths(paths);
    });
    debounce.setSingleShot(true);
    debounce.setInterval(175);
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!archive.busy())
            debounce.start();
    });
    connect(&archive, &ArchiveJob::finished, this, [this] {
        if (archive.cancelled())
            refresh();
    });
    connect(&debounce, &QTimer::timeout, this, [this] {
        // Resetting the model between press and drag would discard the
        // selection (or change what a row number refers to).
        if (refreshHeld)
            refreshPending = true;
        else
            refresh();
    });
    connect(&archive, &ArchiveJob::changed, this, &FileModel::busyChanged);
    connect(&archive, &ArchiveJob::published, this, [this](const QStringList &paths, const QString &openDir) {
        if (!openDir.isEmpty()) {
            navigate(openDir);
        } else if (!paths.isEmpty() && QFileInfo(paths.first()).absolutePath() == path()) {
            // Keep the user's current view. Reveal new files even in a filtered directory.
            revealItems(paths, false);
        } else {
            refresh();
        }
        if (archive.mode() == "zip" && !paths.isEmpty())
            announce("Created " + QFileInfo(paths.first()).fileName());
        else if (paths.size() == 1)
            announce("Extracted " + QFileInfo(paths.first()).fileName());
        else
            announce(QString("Extracted %1 items.").arg(paths.size()));
    });
    toast.setSingleShot(true);
    toast.setInterval(3500);
    connect(&toast, &QTimer::timeout, this, [this] { announce({}); });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &FileModel::clipboardChanged);
    connect(this, &FileModel::locationChanged, this, &FileModel::placesChanged);
    connect(this, &FileModel::locationChanged, this, &FileModel::breadcrumbsChanged);
    connect(this, &FileModel::drivesChanged, this, &FileModel::breadcrumbsChanged);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            // Another Files window may have updated the user's shortcuts.
            emit placesChanged();
            emit clipboardChanged();
        }
    });
    diskPoll.setInterval(15000);
    connect(&diskPoll, &QTimer::timeout, this, &FileModel::readDrives);
    entered();
    readDrives();
}

bool FileModel::thisPc() const { return path() == computer; }
QString FileModel::path() const { return pages.at(active).path(); }
QString FileModel::name() const { return displayName(path()); }
QHash<int, QByteArray> FileModel::roleNames() const { return {{Kind, "kind"}, {Entries, "entries"}}; }
int FileModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;
    const int lines = count() - folderCount;
    return gridRows() + lines + (lines > 0 ? 1 : 0);
}

QVariant FileModel::data(const QModelIndex &idx, int role) const {
    if (!idx.isValid() || idx.row() < 0 || idx.row() >= rowCount())
        return {};
    const int row = idx.row(), groups = gridRows();
    if (role == Kind)
        return row < groups    ? QStringLiteral("folders")
               : row == groups ? QStringLiteral("headings")
                               : QStringLiteral("line");
    if (role != Entries)
        return {};
    QVariantList out;
    if (row == groups)
        return out;
    const int first = row < groups ? row * columns : folderCount + row - groups - 1;
    const int end = row < groups ? qMin(first + columns, folderCount) : first + 1;
    out.reserve(end - first);
    for (int i = first; i < end; ++i)
        out.append(cell(i));
    return out;
}

QVariantMap FileModel::cell(int position) const {
    if (const auto *cached = cells.object(position))
        return *cached;
    const auto &f = visible.at(position);
    const auto ext = f.suffix().toLower();
    const auto absolute = f.absoluteFilePath();
    const bool image = photos.contains(ext) && f.isFile() && !f.isSymLink() &&
                       f.size() < 16 * 1024 * 1024;
    static const QLocale english(QLocale::English);
    const QVariantMap item{
        {"position", position},
        {"label", f.fileName()},
        {"path", absolute},
        {"folder", f.isDir()},
        {"extension", ext},
        {"archive", !f.isDir() && !ArchiveJob::stem(f.fileName()).isEmpty()},
        {"type", typeLabel(f)},
        {"thumbnail", image ? QUrl::fromLocalFile(absolute).toString() : QString()},
        {"modified", english.toString(f.lastModified(), "d MMM yyyy HH:mm")},
        {"bytes", f.isDir() ? QString() : formatSize(f.size())}};
    cells.insert(position, new QVariantMap(item));
    return item;
}

QVariantMap FileModel::properties(int index) const {
    if (index < 0 || index >= count())
        return {};
    auto result = cell(index);
    addMetadata(result, visible.at(index));
    return result;
}

namespace {
// Read only a bounded, UTF-8 sample. Use the opened descriptor for the final
// check so a changed entry cannot turn the preview into a blocking FIFO read.
QVariantMap readSample(const QString &path, int directory = AT_FDCWD) {
    const int fd = ::openat(directory, QFile::encodeName(path).constData(),
                          O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return {};
    const auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) return {};
    constexpr int limit = 12288;
    QByteArray data(limit + 1, Qt::Uninitialized);
    const auto n = ::read(fd, data.data(), size_t(data.size()));
    if (n < 0) return {};
    data.resize(std::min<int>(n,limit));
    for (const char c : data)
        if (static_cast<unsigned char>(c) < 0x20 && c != '\r' && c != '\n' && c != '\t')
            return {};
    const bool clipped = n > limit;
    // A partial final character at the sample boundary may be discarded.
    QStringDecoder decoder(QStringDecoder::Utf8, clipped ? QStringConverter::Flag::Default
                                                        : QStringConverter::Flag::Stateless);
    const QString text = decoder.decode(data);
    if (decoder.hasError()) return {};
    return {{"text", text}, {"truncated", clipped}};
}

// A small copy keeps QML from reopening an untrusted path on the render thread.
QString folderImage(int directory, const QString &name) {
    const int fd = ::openat(directory, QFile::encodeName(name).constData(),
                            O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return {};
    auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat st {};
    if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 16*1024*1024)
        return {};
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly)) return {};
    QImageReader reader(&file);
    if (reader.format().startsWith("svg")) return {};
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 32000000 ||
        size.width() > 16384 || size.height() > 16384) return {};
    constexpr int extent = 320;
    if (size.width() > extent || size.height() > extent)
        reader.setScaledSize(size.scaled(extent, extent, Qt::KeepAspectRatio).expandedTo({1,1}));
    auto image = reader.read();
    if (image.isNull()) return {};
    if (image.width() > extent || image.height() > extent)
        image = image.scaled(extent, extent, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QBuffer bytes;
    if (!bytes.open(QIODevice::WriteOnly) || !image.save(&bytes, "JPEG", 81)) return {};
    return QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(bytes.data().toBase64());
}

QVariantMap folderSample(const QString &path, bool textEnabled, bool hidden) {
    const int fd = ::open(QFile::encodeName(path).constData(), O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd < 0) return {};
    DIR *dir = ::fdopendir(fd);
    if (!dir) { ::close(fd); return {}; }
    auto closeDir = qScopeGuard([dir] { ::closedir(dir); });
    QStringList pictures;
    QString document;
    // Do not materialize an entire large directory, descend into subfolders,
    // start external tools or follow linked files during a scroll.
    for (int i = 0; i < 128; ++i) {
        const auto *entry = ::readdir(dir);
        if (!entry) break;
        if ((!hidden && entry->d_name[0] == '.') ||
            (entry->d_type != DT_REG && entry->d_type != DT_UNKNOWN)) continue;
        struct stat st {};
        if (::fstatat(fd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
        const auto name = QFile::decodeName(entry->d_name);
        const auto suffix = QFileInfo(name).suffix().toLower();
        if (photos.contains(suffix) && suffix != "svg" && suffix != "svgz" && st.st_size <= 16*1024*1024) {
            pictures.append(name);
        } else if (document.isEmpty() || name < document) {
            document = name;
        }
    }
    pictures.sort(Qt::CaseInsensitive);
    for (const auto &name : pictures.mid(0, 3)) {
        const auto image = folderImage(fd, name);
        if (!image.isEmpty()) return {{"image", image}, {"name", name}};
    }
    if (document.isEmpty() && !pictures.isEmpty()) document = pictures.first();
    if (document.isEmpty()) return {};
    QString suffix = QFileInfo(document).suffix().toUpper().left(6);
    static const QSet<QString> plain{"TXT","MD","CSV","RST"};
    const auto text = textEnabled && plain.contains(suffix)
        ? readSample(document, fd).value("text").toString().left(200) : QString();
    return {{"name", document}, {"extension", suffix.isEmpty() ? QStringLiteral("FILE") : suffix},
            {"text", text}};
}
} // namespace

int FileModel::folderPreview(int index, bool textEnabled) {
    if (index < 0 || index >= count() || folderRequests.size() >= 256) return 0;
    const auto &file = visible.at(index);
    if (file.isSymLink() || !file.isDir()) return 0;
    const int token = ++folderSerial;
    folderRequests.insert(token, FolderRequest{file.absoluteFilePath(), {}, textEnabled});
    folderQueue.append(token);
    startFolderPreviews();
    return token;
}

void FileModel::cancelFolderPreview(int token) {
    auto request = folderRequests.take(token);
    if (request.directory.isEmpty()) return;
    folderQueue.removeAll(token);
    changedFolders.remove(token);
    for (const auto &other : std::as_const(folderRequests))
        if (other.directory == request.directory) return;
    folderWatcher.removePath(request.directory);
    if (!request.file.isEmpty()) folderWatcher.removePath(request.file);
}

void FileModel::startFolderPreviews() {
    // Limit expensive raster decodes even on desktops with many CPU cores.
    while (folderWorkers < 2 && !folderQueue.isEmpty()) {
        const int id = folderQueue.takeFirst();
        if (!folderRequests.contains(id)) continue;
        const auto request = folderRequests.value(id);
        ++folderWorkers;
        auto *job = new QFutureWatcher<QVariantMap>(this);
        connect(job, &QFutureWatcher<QVariantMap>::finished, this, [this,id,job] {
            --folderWorkers;
            job->deleteLater();
            auto it = folderRequests.find(id);
            if (it != folderRequests.end()) {
                const auto sample = job->result();
                const auto file = sample.isEmpty() ? QString() : QDir(it->directory).filePath(sample["name"].toString());
                if (it->file != file && !it->file.isEmpty()) folderWatcher.removePath(it->file);
                it->file = file;
                if (!folderWatcher.directories().contains(it->directory)) folderWatcher.addPath(it->directory);
                if (!file.isEmpty() && !folderWatcher.files().contains(file)) folderWatcher.addPath(file);
                emit folderPreviewReady(id, sample);
            }
            startFolderPreviews();
        });
        QPromise<QVariantMap> result;
        result.start();
        job->setFuture(result.future());
        QThreadPool::globalInstance()->start([result=std::move(result),request,showHidden=hidden]() mutable {
            result.addResult(folderSample(request.directory, request.textEnabled, showHidden));
            result.finish();
        }, -1);
    }
}

int FileModel::previewText(int index) {
    static const QSet<QString> formats{"txt","md","markdown","csv","log","json","xml","html","css",
                                      "js","toml","yaml","yml","ini","conf","qml","cpp","rs","py","sh"};
    if (index < 0 || index >= count()) return 0;
    const auto &file = visible.at(index);
    if (!formats.contains(file.suffix().toLower()) || file.isSymLink() || !file.isFile()) return 0;
    auto *watch = new QFutureWatcher<QVariantMap>(this);
    const int token = ++previewSerial;
    connect(watch, &QFutureWatcher<QVariantMap>::finished, this, [this,watch,token] {
        watch->deleteLater();
        if (token == previewSerial) emit previewReady(token, watch->result());
    });
    QPromise<QVariantMap> result;
    result.start();
    watch->setFuture(result.future());
    QThreadPool::globalInstance()->start([result = std::move(result), path = file.absoluteFilePath()]() mutable {
        result.addResult(readSample(path));
        result.finish();
    });
    return token;
}

QString FileModel::archiveName(int index) const {
    if (index < 0 || index >= count())
        return {};
    const auto &file = visible.at(index);
    return file.isFile() && !file.isSymLink() ? ArchiveJob::stem(file.fileName()) : QString();
}

bool FileModel::prepareArchive(const QString &mode, const QVariantList &selection) {
    QStringList inputs;
    for (const QUrl &url : selectionUrls(selection))
        inputs.append(url.toLocalFile());
    if (busy() || !archive.prepare(mode, inputs)) {
        announce("Select a readable local archive or items to compress.");
        return false;
    }
    return true;
}

QVariantMap FileModel::selectionProperties(const QVariantList &selection) const {
    qint64 bytes = 0;
    int folders = 0, links = 0;
    const auto urls = selectionUrls(selection);
    for (const auto &url : urls) {
        const QFileInfo item(url.toLocalFile());
        if (item.isSymLink())
            ++links;
        else if (item.isDir())
            ++folders;
        else
            bytes += item.size();
    }
    return {{"label", QString("%1 selected items").arg(urls.size())}, {"location", path()},
            {"type", QString("%1 files, %2 folders, %3 links").arg(urls.size()-folders-links).arg(folders).arg(links)},
            {"bytes", formatSize(bytes) + (folders || links ? " (selected files only)" : "")}};
}

bool FileModel::createShortcut(int index) {
    const auto source = entryPath(index);
    if (busy() || source.isEmpty() || !QFileInfo::exists(source))
        return false;
    const auto folder = QDir(path());
    const auto name = QFileInfo(source).fileName();
    for (int i = 1; i <= 1000; ++i) {
        const auto target = folder.filePath(name + " - Shortcut" + (i == 1 ? QString() : QString(" (%1)").arg(i)));
        if (::symlink(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0) {
            revealItems({target}, false);
            announce("Shortcut created.");
            return true;
        }
        if (errno != EEXIST)
            break;
    }
    announce("Could not create a shortcut in this folder.");
    return false;
}

bool FileModel::transferTo(const QList<QUrl> &urls, const QUrl &folder, bool move) {
    if (!localFile(folder) || urls.isEmpty() || !std::all_of(urls.cbegin(), urls.cend(), localFile)) {
        announce("Choose a local folder.");
        return false;
    }
    return runOperation([=] { return transfer(urls, folder.toLocalFile(), move); },
                        move ? "Moved successfully." : "Copied successfully.");
}

QVariantMap FileModel::folderProperties(const QString &directory) const {
    const QFileInfo file(directory);
    if (!file.isAbsolute() || !file.isDir())
        return {};
    QVariantMap result{{"label", displayName(directory)}, {"path", directory}, {"type", typeLabel(file)},
                       {"modified", QLocale(QLocale::English).toString(file.lastModified(), "d MMM yyyy HH:mm")}};
    addMetadata(result, file);
    return result;
}

QVariantList FileModel::breadcrumbs() const {
    QVariantList out;
    auto dir = path();
    if (thisPc())
        return {QVariantMap{{"label",name()},{"path",computer}}};
    // A removable drive has its own root. Do not expose mount internals
    // such as /run/media/user in the breadcrumb trail.
    while (true) {
        for (const auto &entry : storage) {
            const auto drive = entry.toMap();
            if (dir != "/" && dir != QDir::homePath() && drive.value("path") == dir) {
                out.prepend(QVariantMap{{"label",drive.value("label")},{"path",dir}});
                out.prepend(QVariantMap{{"label",displayName(computer)},{"path",computer}});
                return out;
            }
        }
        out.prepend(QVariantMap{{"label", displayName(dir)}, {"path", dir}});
        if (dir == "/" || dir == QDir::homePath())
            break;
        const auto parent = QFileInfo(dir).absolutePath();
        if (parent == dir)
            break;
        dir = parent;
    }
    if (dir == "/")
        out.prepend(QVariantMap{{"label",displayName(computer)},{"path",computer}});
    return out;
}

QStringList FileModel::pinnedPlaces() const {
    return QSettings(preferencesPath(), QSettings::IniFormat).value("pinnedPlaces").toStringList();
}

void FileModel::togglePlace(const QString &directory) {
    auto pins = pinnedPlaces();
    if (!pins.removeAll(directory)) {
        if (!QDir::isAbsolutePath(directory) || !available(directory)) {
            announce("This folder is unavailable.");
            return;
        }
        pins.prepend(directory);
    }
    QSettings(preferencesPath(), QSettings::IniFormat).setValue("pinnedPlaces", pins);
    emit placesChanged();
}

QVariantList FileModel::places() const {
    QVariantList out;
    QSet<QString> added;
    auto add = [&](const QString &label, const QString &icon, const QString &dir) {
        if (!dir.isEmpty() && !added.contains(dir) && available(dir)) {
            added.insert(dir);
            out.append(QVariantMap{{"label", label}, {"icon", icon}, {"path", dir}});
        }
    };
    add("Home", "home", QDir::homePath());
    add("Projects", "folder", QDir::home().filePath("Projects"));
    add("Documents", "file", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    add("Downloads", "download", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add("Pictures", "image", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    add("Desktop", "grid", QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add("Music", "music", QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    add("Videos", "video-camera", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
    // Move pinned standard locations, retaining their specialized icon.
    const auto pinned = pinnedPlaces();
    for (auto it = pinned.crbegin(); it != pinned.crend(); ++it) {
        if (!added.contains(*it)) add(displayName(*it), "folder", *it);
        for (int i = 0; i < out.size(); ++i)
            if (out.at(i).toMap()["path"] == *it) { out.move(i, 0); break; }
    }
    return out;
}

QVariantList FileModel::drives() const {
    QVariantList list;
    for (const auto &row : storage)
        if (row.toMap().value("mounted").toBool()) list << row;
    return list;
}

void FileModel::readDrives() {
    if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) return;
    if (readingDrives) {
        scanAgain = true;
        return;
    }
    readingDrives = true;
    emit scanningChanged();
    auto *watch = new QFutureWatcher<QVariantList>(this);
    connect(watch, &QFutureWatcher<QVariantList>::finished, this, [this,watch] {
        watch->deleteLater();
        readingDrives = false;
        if (storage != watch->result()) {
            storage = watch->result();
            emit drivesChanged();
        }
        emit scanningChanged();
        if (std::exchange(scanAgain,false)) {
            readDrives();
        } else if (thisPc() && !pendingOpen.isEmpty()) {
            const auto device = std::exchange(pendingOpen,QString());
            for (const auto &entry : storage) {
                const auto row = entry.toMap();
                if (row.value("mounted").toBool() && row.value("device") == device) {
                    navigate(row.value("path").toString());
                    return;
                }
            }
            announce("Drive mounted. Refresh to locate its folder.");
        }
    });
    const bool includeUnmounted = thisPc();
    QPromise<QVariantList> promise;
    promise.start();
    watch->setFuture(promise.future());
    QThreadPool::globalInstance()->start([promise = std::move(promise),includeUnmounted]() mutable {
        QByteArray json;
        if (includeUnmounted && QFileInfo("/usr/bin/lsblk").isExecutable()) {
            QProcess query;
            query.start("/usr/bin/lsblk", {"--json","--list","--bytes","--output",
                        "PATH,TYPE,FSTYPE,LABEL,SIZE,MOUNTPOINTS,RO,PARTTYPE"});
            if (query.waitForFinished(4500) && query.exitStatus() == QProcess::NormalExit &&
                query.exitCode() == 0) json = query.readAllStandardOutput();
        }
        promise.addResult(DriveCatalog::merge(DriveCatalog::mounted(), json,
                                             QFileInfo("/usr/bin/udisksctl").isExecutable()));
        promise.finish();
    });
}

void FileModel::mountDrive(const QString &device) {
    if (!thisPc() || mounting() || qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) return;
    const auto found = std::find_if(storage.cbegin(), storage.cend(), [&](const QVariant &entry) {
        const auto row = entry.toMap();
        return row.value("device") == device && row.value("canMount").toBool();
    });
    struct stat dev {};
    if (found == storage.cend() || ::stat(QFile::encodeName(device).constData(), &dev) ||
        !S_ISBLK(dev.st_mode)) {
        announce("This drive is no longer available.");
        readDrives();
        return;
    }
    // A user action requests only this listed volume. UDisks and the system
    // authentication agent decide access. Never execute commands in a shell.
    auto *job = new QProcess(this);
    job->setStandardInputFile(QProcess::nullDevice());
    mountDevice = device;
    emit mountingChanged();
    const int serial = locationSerial;
    auto complete = [this,job,serial,device](bool ok) {
        job->deleteLater();
        mountDevice.clear();
        emit mountingChanged();
        if (!ok) {
            announce("Could not mount this drive. Check access or unlock it first.");
        } else if (serial == locationSerial && thisPc()) {
            // Derive the target from an actual mounted volume, never from localized output.
            pendingOpen = device;
        }
        readDrives();
    };
    connect(job,&QProcess::errorOccurred,this,[complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete(false);
    });
    connect(job,&QProcess::finished,this,[complete](int code,QProcess::ExitStatus status) {
        complete(status == QProcess::NormalExit && code == 0);
    });
    job->start("/usr/bin/udisksctl", {"mount","--block-device",device});
}

QVariantList FileModel::tabs() const {
    QVariantList out;
    for (const auto &tab : pages)
        out.append(QVariantMap{{"label", displayName(tab.path())}, {"path", tab.path()}});
    return out;
}

void FileModel::newTab() { openTab(path()); }
bool FileModel::openTab(const QString &directory) {
    if (directory != computer && (!QDir::isAbsolutePath(directory) || !available(directory))) {
        announce("This folder is unavailable.");
        return false;
    }
    pages.append(Tab{{directory == computer ? computer : QDir::cleanPath(directory)}});
    active = pages.size() - 1;
    entered();
    return true;
}
void FileModel::duplicateTab(int number) {
    if (number < 0 || number >= pages.size())
        return;
    const auto copy = pages.at(number);
    pages.insert(number + 1, copy);
    active = number + 1;
    entered();
}
void FileModel::closeAdjacentTabs(int number, bool rightOnly) {
    if (number < 0 || number >= pages.size())
        return;
    if (rightOnly) {
        pages.resize(number + 1);
        active = qMin(active, number);
    } else {
        pages = pages.mid(number, 1);
        active = 0;
    }
    entered();
}
void FileModel::switchTab(int number) {
    if (number >= 0 && number < pages.size() && active != number) {
        active = number;
        entered();
    }
}
void FileModel::closeTab(int number) {
    if (number < 0 || number >= pages.size() || pages.size() == 1)
        return;
    pages.removeAt(number);
    if (number < active || active >= pages.size())
        --active;
    entered();
}
void FileModel::step(int delta) {
    if ((delta == -1 && canBack()) || (delta == 1 && canForward())) {
        pages[active].position += delta;
        entered();
    }
}
void FileModel::up() {
    if (thisPc()) return;
    if (path() == "/") {
        navigate(computer);
        return;
    }
    for (const auto &entry : storage) {
        if (entry.toMap().value("path") == path()) {
            navigate(computer);
            return;
        }
    }
    navigate(QFileInfo(path()).absolutePath());
}
bool FileModel::navigate(const QString &input) {
    if (input.isEmpty())
        return false;
    QString dir = input;
    if (input == "~" || input.startsWith("~/"))
        dir = QDir::homePath() + input.mid(1);
    else if (input.startsWith("file://")) {
        const auto url = QUrl(input);
        if (!url.isLocalFile() || !url.host().isEmpty()) {
            announce("Only local paths are supported.");
            return false;
        }
        dir = url.toLocalFile();
    }
    if (dir != computer)
        dir = QDir::cleanPath(QDir(thisPc() ? QDir::homePath() : path()).absoluteFilePath(dir));
    if (dir != computer && !available(dir)) {
        announce("This folder is unavailable or cannot be read.");
        return false;
    }
    if (dir != path()) {
        auto &tab = pages[active];
        tab.history = tab.history.mid(0, tab.position + 1);
        tab.history.append(dir);
        if (tab.history.size() > 100)
            tab.history.removeFirst();
        tab.position = tab.history.size() - 1;
    }
    entered();
    return true;
}
bool FileModel::revealItems(const QStringList &paths, bool properties) {
    if (paths.isEmpty())
        return false;
    const QString directory = QFileInfo(paths.first()).absolutePath();
    QSet<QString> requested;
    for (const QString &item : paths) {
        const QFileInfo file(item);
        if (!file.isAbsolute() || file.absolutePath() != directory)
            return false;
        requested.insert(file.fileName());
    }
    // Reveal dotfiles in this window without rewriting the user's preferences.
    if (std::any_of(requested.begin(), requested.end(), [](const QString &s) { return s.startsWith('.'); }))
        hidden = true;
    if (!navigate(directory))
        return false;
    QVariantList positions;
    for (int i = 0; i < visible.size(); ++i)
        if (requested.contains(visible.at(i).fileName()))
            positions.append(i);
    // A download can disappear after the request. Leave its parent open
    // rather than selecting a different file at the same position.
    if (positions.isEmpty() && paths.first() != "/")
        announce("The requested item is no longer in this folder.");
    else
        emit itemsRequested(positions, properties);
    return true;
}
bool FileModel::submit(const QString &input) {
    if (input.trimmed().compare("This PC",Qt::CaseInsensitive) == 0) return navigate(computer);
    return input == "cmd" || input == "terminal" ? terminal() : navigate(input);
}
void FileModel::openEntry(int index) {
    if (index < 0 || index >= count())
        return;
    const auto f = visible.at(index);
    if (f.isDir()) {
        navigate(f.absoluteFilePath());
        return;
    }
    if (f.isFile() && AppDefaults::open(f)) return;
    // Keep the gallery filters in Photos.qml in sync. This is local to Files and
    // does not change the user's system-wide image associations.
    if (f.isFile() && photos.contains(f.suffix().toLower())) {
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("QT_WAYLAND_SHELL_INTEGRATION");
        child.setProcessEnvironment(env);
        child.setProgram(QCoreApplication::applicationDirPath() + "/luma-desktop");
        child.setArguments({"--photos", f.absoluteFilePath()});
        if (!child.startDetached())
            announce("Could not start Luma Photos.");
        return;
    }
    if (!f.isFile() || !QDesktopServices::openUrl(QUrl::fromLocalFile(f.absoluteFilePath())))
        announce("No application could open this file.");
}
bool FileModel::newFolder(const QString &name) {
    if (thisPc() || !validName(name) || !QDir(path()).mkdir(name)) {
        announce("Cannot create this folder. Check the name and permissions.");
        return false;
    }
    refresh();
    return true;
}
bool FileModel::newFile(const QString &name) {
    QFile file(QDir(path()).filePath(name));
    if (thisPc() || !validName(name) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        announce("Cannot create this file. Check the name and permissions.");
        return false;
    }
    file.close();
    refresh();
    return true;
}
QString FileModel::entryName(int index) const {
    return index >= 0 && index < count() ? visible.at(index).fileName() : QString();
}

QString FileModel::entryPath(int index) const {
    return index >= 0 && index < count() ? visible.at(index).absoluteFilePath() : QString();
}

bool FileModel::isFolder(int index) const {
    return index >= 0 && index < count() && visible.at(index).isDir();
}

QList<QUrl> FileModel::selectionUrls(const QVariantList &selection) const {
    QList<QUrl> urls;
    QSet<int> seen;
    for (const auto &value : selection) {
        bool ok;
        const int number = value.toInt(&ok);
        if (!ok || number < 0 || number >= count())
            return {};
        if (!seen.contains(number)) {
            seen.insert(number);
            urls.append(QUrl::fromLocalFile(visible.at(number).absoluteFilePath()));
        }
    }
    return urls;
}

void FileModel::copyPath(const QString &value) {
    if (value.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(value);
    announce("Path copied.");
}

void FileModel::copySelection(const QVariantList &selection, bool pathsOnly) {
    const auto urls = selectionUrls(selection);
    if (pathsOnly) {
        QStringList paths;
        for (const auto &url : urls)
            paths << url.toLocalFile();
        copyPath(paths.isEmpty() ? path() : paths.join('\n'));
    } else if (!urls.isEmpty()) {
        QGuiApplication::clipboard()->setMimeData(fileMime(urls, false));
        announce("Copied to clipboard.");
    }
}

void FileModel::cutSelection(const QVariantList &selection) {
    const auto urls = selectionUrls(selection);
    if (urls.isEmpty())
        return;
    cutData = fileMime(urls, true);
    QGuiApplication::clipboard()->setMimeData(cutData);
    announce("Cut to clipboard. Paste to move.");
}

// The worker only owns immutable paths and a promise. Closing Files while
// copying cannot leave a worker holding a pointer to a destroyed view/model.
bool FileModel::runOperation(std::function<QString()> task, const QString &success, QMimeData *consume) {
    if (busy()) {
        announce("Wait for the current file operation to finish.");
        return false;
    }
    working = true;
    emit busyChanged();
    auto *watch = new QFutureWatcher<QString>(this);
    connect(watch, &QFutureWatcher<QString>::finished, this,
            [this, watch, success, original = QPointer<QMimeData>(consume)] {
                const auto error = watch->result();
                watch->deleteLater();
                if (error.isEmpty() && original && QGuiApplication::clipboard()->mimeData() == original)
                    QGuiApplication::clipboard()->clear();
                refresh();
                working = false;
                emit busyChanged();
                announce(error.isEmpty() ? success : error);
            });
    QPromise<QString> result;
    result.start();
    watch->setFuture(result.future());
    QThreadPool::globalInstance()->start([result = std::move(result), task = std::move(task)]() mutable {
        result.addResult(task());
        result.finish();
    });
    return true;
}

bool FileModel::canPaste() const {
    // Query advertised formats only. Reading a remote payload can block the UI.
    const auto *mime = QGuiApplication::clipboard()->mimeData();
    return mime && (mime->hasFormat(fileListType) || mime->hasUrls() ||
                    mime->hasFormat("image/png") || mime->hasImage());
}

bool FileModel::paste(const QString &destination) {
    if (!QDir::isAbsolutePath(destination)) return false;
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    const auto urls = mime && mime->hasFormat(fileListType) ? decodeFileUrls(mime->data(fileListType))
                      : mime                                ? mime->urls()
                                                            : QList<QUrl>();
    if (urls.isEmpty()) {
        if (mime && (mime->hasFormat("image/png") || mime->hasImage())) {
            const auto png = mime->data("image/png");
            const auto image = png.isEmpty() ? QGuiApplication::clipboard()->image() : QImage{};
            return runOperation([=] { return pastePicture(destination, png, image); },
                                "Pasted clipboard image as a PNG.");
        }
        announce("Copy files or an image first.");
        return false;
    }
    // Never move arbitrary paths supplied by another clipboard owner.
    const bool move = mime == cutData;
    return runOperation([=] { return transfer(urls, destination, move); },
                        move ? "Moved successfully." : "Copied successfully.",
                        move ? cutData.data() : nullptr);
}

bool FileModel::renameEntry(int index, const QString &name) {
    if (index < 0 || index >= count() || !validName(name)) {
        announce("Enter a valid file or folder name.");
        return false;
    }
    const auto source = visible.at(index).absoluteFilePath();
    const auto target = QDir(path()).filePath(name);
    if (source == target)
        return true;
    return runOperation(
        [=]() -> QString {
            if (renameExclusive(source, target))
                return {};
            return "Cannot rename. Check the name and permissions.";
        },
        "Renamed successfully.");
}

bool FileModel::trashSelection(const QVariantList &selection) {
    const auto urls = selectionUrls(selection);
    if (urls.isEmpty())
        return false;
    // The view confirms first. A failed trash operation must never become a hard delete.
    return runOperation(
        [urls]() -> QString {
            int done = 0;
            for (const auto &url : urls) {
                if (!QFile::moveToTrash(url.toLocalFile()))
                    return QString("Moved %1 of %2 to Trash. Check permissions.")
                        .arg(done)
                        .arg(urls.size());
                ++done;
            }
            return {};
        },
        "Moved to Trash.");
}

void FileModel::startDrag(const QVariantList &selection, QObject *sourceWindow,
                          const QColor &panel, const QColor &tint) {
    dragFiles(selectionUrls(selection), sourceWindow, panel, tint, false);
}

void FileModel::dragFiles(const QList<QUrl> &urls, QObject *sourceWindow,
                          const QColor &panel, const QColor &tint, bool copyOnly) {
    if (dragging() || busy() || urls.isEmpty() || !qobject_cast<QWindow *>(sourceWindow))
        return;
    dragUrls = urls;
    shelfDrag = copyOnly;
    auto *drag = new QDrag(sourceWindow);
    auto *mime = new QMimeData;
    setFileUrls(mime, dragUrls);
    mime->setData("application/x-luma-files", "1");
    drag->setMimeData(mime);

    QPixmap badge(186, 44);
    badge.fill(Qt::transparent);
    QPainter painter(&badge);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(tint);
    painter.setBrush(panel);
    painter.drawRoundedRect(1, 1, 184, 42, 9, 9);
    painter.setPen(Qt::NoPen);
    painter.setBrush(tint);
    painter.drawRoundedRect(13, 11, 12, 12, 3, 3);
    painter.drawRoundedRect(13, 15, 25, 18, 3, 3);
    painter.setPen(Qt::white);
    const auto label =
        dragUrls.size() == 1 ? dragUrls.first().fileName() : QString("%1 items").arg(dragUrls.size());
    painter.drawText(QRect(48, 0, 128, 44), Qt::AlignVCenter,
                     painter.fontMetrics().elidedText(label, Qt::ElideMiddle, 128));
    painter.end();
    drag->setPixmap(badge);
    drag->setHotSpot(QPoint(-10, -12));
    emit draggingChanged();
    QPointer<FileModel> guard(this);
    // External consumers (including GTK file inputs) may prefer Move.
    // Only dropUrls may move verified, in-process sources.
    drag->exec(Qt::CopyAction);
    if (guard) {
        dragUrls.clear();
        shelfDrag = false;
        emit draggingChanged();
    }
}

QList<QUrl> FileModel::decodeTransfer(const QString &text) const {
    return decodeFileUrls(text.toLatin1());
}

bool FileModel::newWindow() { return openWindow(path()); }

bool FileModel::newWindowAt(int index) {
    return isFolder(index) && openWindow(visible.at(index).absoluteFilePath());
}

bool FileModel::openWindow(const QString &directory) {
    auto program = QCoreApplication::applicationDirPath() + "/luma-desktop";
    if ((directory == computer || available(directory)) && QProcess::startDetached(program, {"--files", directory}, QDir::homePath()))
        return true;
    announce("Could not open a new window.");
    return false;
}

int FileModel::dragModifiers() const { return int(QGuiApplication::keyboardModifiers()); }

bool FileModel::sameVolume(const QList<QUrl> &urls, const QString &destination) const {
    struct stat dest{};
    if (urls.isEmpty() || ::stat(QFile::encodeName(destination).constData(), &dest) != 0)
        return false;
    for (const auto &url : urls) {
        struct stat source{};
        if (!localFile(url) || ::lstat(QFile::encodeName(url.toLocalFile()).constData(), &source) != 0 ||
            source.st_dev != dest.st_dev)
            return false;
    }
    return true;
}

bool FileModel::dropUrls(const QList<QUrl> &urls, const QString &destination, bool move) {
    if (!QDir::isAbsolutePath(destination)) return false;
    if (urls.isEmpty() || !std::all_of(urls.cbegin(), urls.cend(), localFile)) {
        announce("Drop local files and folders here.");
        return false;
    }
    // An external source is not proof of permission to remove anything. The
    // receiving file manager performs the entire operation for local drags.
    const bool internalMove = move && !shelfDrag && urls == dragUrls;
    return runOperation([=] { return transfer(urls, destination, internalMove); },
                        internalMove ? "Moved successfully." : "Copied successfully.");
}

bool FileModel::terminal() { return terminalAt(path()); }
bool FileModel::terminalAt(const QString &directory) {
    if (directory != computer && qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") != 1 && available(directory) &&
        Terminal::queue(directory))
        return true;
    announce("Could not open a terminal in this folder.");
    return false;
}

void FileModel::setColumns(int number) {
    number = qBound(1, number, 12);
    if (columns != number) {
        beginResetModel();
        columns = number;
        endResetModel();
    }
}
void FileModel::sortOn(int column) {
    setSort(column, sortBy == column ? !reverse : (column == 1 || column == 2));
}
void FileModel::setSort(int column, bool descending) {
    if (column < 0 || column > 3 || (sortBy == column && reverse == descending))
        return;
    reverse = descending;
    sortBy = column;
    QSettings preferences(preferencesPath(), QSettings::IniFormat);
    preferences.setValue("sortColumn", sortBy);
    preferences.setValue("descending", reverse);
    orderEntries();
    rebuild();
}
void FileModel::setViewMode(int value) {
    if (value < Mixed || value > Content || mode == value)
        return;
    mode = value;
    QSettings(preferencesPath(), QSettings::IniFormat).setValue("viewMode", mode);
    rebuild();
}
void FileModel::toggleTiles() { setViewMode(tiles() ? Details : Mixed); }
void FileModel::toggleHidden() {
    hidden = !hidden;
    QSettings(preferencesPath(), QSettings::IniFormat).setValue("showHidden", hidden);
    refresh();
}
void FileModel::filter(const QString &text) {
    if (query == text)
        return;
    query = text;
    rebuild();
}
void FileModel::holdDirectoryRefresh(bool hold) {
    refreshHeld = hold;
    if (!hold && refreshPending)
        debounce.start();
}

void FileModel::refresh() {
    refreshPending = false;
    debounce.stop();
    if (thisPc()) {
        entries.clear();
        rebuild();
        readDrives();
        return;
    }
    QDir dir(path());
    if (available(path())) {
        if (!watcher.directories().contains(path()))
            watcher.addPath(path());
        auto flags = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (hidden)
            flags |= QDir::Hidden;
        entries = dir.entryInfoList(flags, QDir::Unsorted);
        orderEntries();
    } else {
        entries.clear();
        announce("Folder no longer available.");
    }
    rebuild();
}

void FileModel::orderEntries() {
    // Use numeric order even in a minimal C locale (Photo 2 before Photo 10).
    QCollator names(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    names.setNumericMode(true);
    names.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(entries.begin(), entries.end(), [&](const QFileInfo &a, const QFileInfo &b) {
        // Mixed view requires the folders to be one contiguous prefix.
        if (a.isDir() != b.isDir())
            return a.isDir();
        int cmp = 0;
        if (sortBy == 1) {
            const auto x = a.lastModified(), y = b.lastModified();
            cmp = x < y ? -1 : x > y ? 1 : 0;
        } else if (sortBy == 2 && !a.isDir()) {
            const auto x = a.size(), y = b.size();
            cmp = x < y ? -1 : x > y ? 1 : 0;
        } else if (sortBy == 3) {
            cmp = names.compare(typeLabel(a), typeLabel(b));
        }
        if (cmp == 0)
            cmp = names.compare(a.fileName(), b.fileName());
        if (cmp == 0)
            cmp = a.fileName().compare(b.fileName());
        return reverse ? cmp > 0 : cmp < 0;
    });
}
void FileModel::rebuild() {
    beginResetModel();
    cells.clear();
    visible.clear();
    folderCount = 0;
    for (const auto &file : std::as_const(entries)) {
        if (!query.isEmpty() && !file.fileName().contains(query, Qt::CaseInsensitive))
            continue;
        visible.append(file);
        if (mode != Details && (mode != Mixed || file.isDir()))
            ++folderCount;
    }
    endResetModel();
    emit viewChanged();
}
void FileModel::entered() {
    ++locationSerial;
    pendingOpen.clear();
    if (thisPc()) diskPoll.start();
    else diskPoll.stop();
    if (!watcher.directories().isEmpty())
        watcher.removePaths(watcher.directories());
    query.clear();
    announce({});
    refresh();
    emit locationChanged();
}
void FileModel::announce(const QString &message) {
    status = message;
    emit messageChanged();
    if (!status.isEmpty())
        toast.start();
}

namespace {
const auto dropService = QStringLiteral("org.luma.Drop1");
const auto dropPath = QStringLiteral("/org/luma/Drop1");

// Peek never launches file associations. Long-running work stays off the GUI thread.
QVariantMap peekSample(const QFileInfo &file, bool textEnabled, bool hidden) {
    if (file.isSymLink() || !file.isReadable()) return {};
    if (file.isDir()) {
        QStringList names;
        auto flags = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (hidden) flags |= QDir::Hidden;
        QDirIterator iterator(file.absoluteFilePath(), flags);
        while (names.size() < 100 && iterator.hasNext()) {
            iterator.next();
            names.append(iterator.fileName());
        }
        return {{"text", names.isEmpty() ? QStringLiteral("Empty folder") : names.join('\n')},
                {"truncated", iterator.hasNext()}};
    }
    if (!file.isFile()) return {};
    const auto ext = file.suffix().toLower();
    const bool pdf = ext == "pdf";
    const bool video = QStringList{"mp4","webm","mkv","mov","avi","m4v"}.contains(ext);
    if (!pdf && !video) return textEnabled ? readSample(file.absoluteFilePath()) : QVariantMap{};
    // Open once, then pass the verified descriptor rather than reopening a
    // path that could have been replaced with a symlink or blocking FIFO.
    const int fd = ::open(QFile::encodeName(file.absoluteFilePath()).constData(),
                          O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return {};
    const auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || (pdf && st.st_size > 128 * 1024 * 1024))
        return {};
    QProcess render;
    render.setStandardInputFile(QString("/proc/self/fd/%1").arg(fd));
    render.setStandardErrorFile(QProcess::nullDevice());
    if (pdf) {
        render.start("pdftoppm", {"-f","1","-l","1","-singlefile","-scale-to","1440","-png","-"});
    } else {
        render.start("ffmpeg", {"-v","error","-protocol_whitelist","fd,pipe","-i","fd:",
            "-frames:v","1","-vf","scale=1280:900:force_original_aspect_ratio=decrease",
            "-threads","1","-f","image2pipe","-vcodec","png","pipe:1"});
    }
    if (!render.waitForFinished(5500)) {
        render.kill();
        render.waitForFinished(500);
        return {};
    }
    const auto image = render.readAllStandardOutput();
    if (render.exitCode() || image.size() > 12 * 1024 * 1024 || !image.startsWith("\x89PNG")) return {};
    return {{"source", QStringLiteral("data:image/png;base64,") + QString::fromLatin1(image.toBase64())},
            {"note", pdf ? "Page 1" : "First frame"}};
}
} // namespace

int FileModel::peek(int index, bool textEnabled) {
    const int token = ++peekSerial;
    if (index < 0 || index >= count()) return 0;
    auto *watch = new QFutureWatcher<QVariantMap>(this);
    connect(watch, &QFutureWatcher<QVariantMap>::finished, this, [this,watch,token] {
        watch->deleteLater();
        if (token == peekSerial) emit peekReady(token, watch->result());
    });
    QPromise<QVariantMap> result;
    result.start();
    watch->setFuture(result.future());
    QThreadPool::globalInstance()->start([result = std::move(result), item = visible.at(index), textEnabled,
                                         hidden = hidden]() mutable {
        result.addResult(peekSample(item, textEnabled, hidden));
        result.finish();
    });
    return token;
}

FileModel::~FileModel() { closeDrop(); }

QVariantList FileModel::shelf() const {
    QVariantList rows;
    for (const auto &url : collected) {
        const QFileInfo info(url.toLocalFile());
        rows.append(QVariantMap{{"name", info.fileName()}, {"parent", info.absolutePath()}, {"folder", info.isDir()}});
    }
    return rows;
}

bool FileModel::addToDrop(const QList<QUrl> &urls) {
    if (urls.isEmpty() || urls.size() > 256) {
        announce("Choose up to 256 local items.");
        return false;
    }
    auto next = collected;
    for (const auto &url : urls) {
        if (!localFile(url)) {
            announce("Drop local files and folders only.");
            return false;
        }
        const auto path = QDir::cleanPath(url.toLocalFile());
        const QFileInfo item(path);
        if (path == "/" || (!item.isSymLink() && !item.isFile() && !item.isDir())) {
            announce("A source item is missing or cannot be collected.");
            return false;
        }
        const auto normalized = QUrl::fromLocalFile(path);
        if (!next.contains(normalized)) next.append(normalized);
    }
    if (next.size() > 256) {
        announce("Luma Drop holds up to 256 items.");
        return false;
    }
    if (collected != next) {
        collected = next;
        emit shelfChanged();
    }
    return true;
}

void FileModel::removeFromDrop(int position) {
    if (position == -1) collected.clear();
    else if (position >= 0 && position < collected.size()) collected.removeAt(position);
    else return;
    emit shelfChanged();
}

void FileModel::closeDrop() {
    if (ownsDrop) {
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterService(dropService);
        bus.unregisterObject(dropPath);
        ownsDrop = false;
    }
    if (!collected.isEmpty()) removeFromDrop(-1);
}

void FileModel::dragDropItems(QObject *window, const QColor &panel, const QColor &tint) {
    dragFiles(collected, window, panel, tint, true);
}
void FileModel::copyDrop(const QUrl &folder) { transferTo(collected, folder, false); }

bool FileModel::Collect(const QStringList &uris) {
    if (uris.size() > 256) return false;
    QList<QUrl> urls;
    for (const auto &uri : uris)
        urls.append(QUrl::fromEncoded(uri.toLatin1(), QUrl::StrictMode));
    if (!urls.isEmpty() && !addToDrop(urls)) return false;
    emit presentDrop();
    return true;
}

// Each Files window is a separate process. Only the owner keeps the references
// in memory. Other windows can add items but cannot query or delete the list.
void FileModel::showDrop(const QList<QUrl> &urls) {
    if (urls.size() > 256 || !std::all_of(urls.cbegin(), urls.cend(), localFile)) {
        announce("Choose up to 256 local items.");
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    if (!ownsDrop && bus.isConnected() && qEnvironmentVariable("LUMA_PRIVATE_PREVIEW") != "1") {
        if (bus.registerObject(dropPath, this, QDBusConnection::ExportScriptableSlots)) {
            ownsDrop = bus.registerService(dropService);
            if (!ownsDrop) bus.unregisterObject(dropPath);
        }
        if (!ownsDrop) {
            auto message = QDBusMessage::createMethodCall(dropService, dropPath, dropService, "Collect");
            QStringList uris;
            for (const auto &url : urls) uris.append(QString::fromLatin1(url.toEncoded()));
            message << uris;
            auto *call = new QDBusPendingCallWatcher(bus.asyncCall(message, 3000), this);
            connect(call, &QDBusPendingCallWatcher::finished, this, [this,call] {
                const QDBusPendingReply<bool> reply = *call;
                call->deleteLater();
                if (reply.isError() || !reply.value()) announce("Could not add items to Luma Drop.");
            });
            return;
        }
    }
    if (urls.isEmpty() || addToDrop(urls)) emit presentDrop();
}
