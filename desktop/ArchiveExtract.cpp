#include "ArchiveIO.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <locale.h>
#include <memory>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>

namespace {
using ArchiveIO::Result;
constexpr int MaxEntries = 100000;
constexpr qint64 MaxBytes = 64LL << 30;
constexpr qint64 Reserve = 16LL << 20;
constexpr int Directory = O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC;

struct Fd {
    int value;
    explicit Fd(int fd) : value(fd) {}
    Fd(const Fd &) = delete;
    Fd(Fd &&other) noexcept : value(std::exchange(other.value, -1)) {}
    ~Fd() { if (value >= 0) ::close(value); }
    bool descend(const QByteArray &name) {
        int child = ::openat(value, name.constData(), Directory);
        if (child < 0)
            return false;
        ::close(value);
        value = child;
        return true;
    }
};

Fd openDirectory(const QString &path) {
    if (!path.startsWith('/') || path.contains(QChar::Null))
        return Fd(-1);
    Fd folder(::open("/", Directory));
    for (const auto &part : path.split('/', Qt::SkipEmptyParts)) {
        if (part == ".." || !folder.descend(QFile::encodeName(part)))
            return Fd(-1);
    }
    return folder;
}

Result error(const QString &message) {
    Result result;
    result.error = message;
    return result;
}

Result cancelled() {
    auto result = error("Extraction cancelled.");
    result.cancelled = true;
    return result;
}

Result readError(archive *reader, bool hasPassword, bool encrypted = false) {
    const auto message = QString::fromUtf8(archive_error_string(reader));
    if ((archive_format(reader) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP &&
        (encrypted || message.contains("passphrase", Qt::CaseInsensitive) ||
         message.contains("password", Qt::CaseInsensitive))) {
        auto result = error(hasPassword ? "Incorrect ZIP password. Try again."
                                        : "A password is required to extract this ZIP.");
        result.passwordRequired = true;
        return result;
    }
    return error(message.isEmpty() ? "The archive is damaged or unsupported."
                                  : "Cannot extract this archive. " + message);
}

qint64 available(int fd) {
    struct statvfs fs {};
    if (::fstatvfs(fd, &fs) || !fs.f_frsize)
        return -1;
    const auto blocks = std::min<quint64>(fs.f_bavail, (MaxBytes + Reserve) / fs.f_frsize);
    return qint64(blocks * fs.f_frsize) - Reserve;
}

bool entryPath(archive_entry *entry, QStringList &parts) {
    const char *raw = archive_entry_pathname_utf8(entry);
    if (!raw)
        raw = archive_entry_pathname(entry);
    if (!raw || !*raw || strnlen(raw, 4096) >= 4096 || !QByteArrayView(raw).isValidUtf8())
        return false;
    QString name = QString::fromUtf8(raw).replace('\\', '/');
    if (name.startsWith('/'))
        return false;
    for (const auto &part : name.split('/', Qt::SkipEmptyParts)) {
        if (part == ".")
            continue;
        if (part == ".." || (parts.isEmpty() && part.size() >= 2 && part[1] == ':') ||
            parts.size() >= 128 || part.toUtf8().size() > 255)
            return false;
        parts << part;
    }
    return true;
}

QString uniqueName(const QString &name, bool directory, int number) {
    if (number == 1)
        return name;
    const auto dot = directory ? -1 : name.lastIndexOf('.');
    const auto extension = dot > 0 ? name.mid(dot) : QString();
    auto base = name.chopped(extension.size());
    auto suffix = QString(" (%1)").arg(number) + extension;
    if (suffix.toUtf8().size() >= 255) {
        base = name;
        suffix = QString(" (%1)").arg(number);
    }
    while ((base + suffix).toUtf8().size() > 255)
        base.chop(base.back().isLowSurrogate() ? 2 : 1);
    return base + suffix;
}

// The rename itself arbitrates collisions, including dangling symlinks and
// items created concurrently. Never use a check-then-overwrite sequence.
Result publish(int stage, int parent, const QString &folder, const QString &target,
               const QStringList &roots, const QSet<QString> &directories) {
    Result result;
    const QSet<QString> reserved(roots.begin(), roots.end());
    for (const auto &root : roots) {
        const auto original = QFile::encodeName(root);
        const auto name = target.isEmpty() ? root : target;
        bool moved = false;
        for (int n = 1; n <= 10000; ++n) {
            const auto candidate = uniqueName(name, !target.isEmpty() || directories.contains(root), n);
            if (n > 1 && reserved.contains(candidate))
                continue;
            if (::renameat2(stage, original.constData(), parent, QFile::encodeName(candidate).constData(),
                            RENAME_NOREPLACE) == 0) {
                result.paths << QDir(folder).filePath(candidate);
                moved = true;
                break;
            }
            if (errno != EEXIST && errno != ENOTEMPTY)
                break;
        }
        if (!moved) {
            // Extract Here publishes one root at a time. Undo earlier roots
            // if a later rename fails (e.g. permissions changed).
            for (qsizetype i = result.paths.size(); i-- > 0;) {
                const auto path = QFile::encodeName(QFileInfo(result.paths[i]).fileName());
                if (::renameat2(parent, path.constData(), stage, QFile::encodeName(roots[i]).constData(),
                                RENAME_NOREPLACE) == 0)
                    result.paths.removeAt(i);
            }
            result.error = result.paths.isEmpty() ? "Could not publish the extracted files."
                                                  : "Could not publish all extracted files. Some files remain.";
            return result;
        }
    }
    return result;
}
}

ArchiveIO::Result ArchiveIO::extract(const QString &source, const QString &destination, bool here,
                                     const QString &password, const Progress &progress) {
    const auto target = here ? QString() : QFileInfo(destination).fileName();
    const auto folder = here ? destination : QFileInfo(destination).path();
    if (!source.startsWith('/') || !destination.startsWith('/') || source.contains(QChar::Null) ||
        destination.contains(QChar::Null) || (!here && (target.isEmpty() || target == "." || target == "..")))
        return error("Invalid archive or destination path.");
    auto inputFolder = openDirectory(QFileInfo(source).path());
    Fd input(::openat(inputFolder.value, QFile::encodeName(QFileInfo(source).fileName()).constData(),
                      O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat info {};
    if (input.value < 0 || ::fstat(input.value, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0)
        return error("Cannot open the archive.");
    if (progress && !progress(0, info.st_size))
        return cancelled();

    auto parent = openDirectory(folder);
    if (parent.value < 0)
        return error("Select an existing destination folder without symbolic links.");
    // Pin the destination directory even if an ancestor gets renamed mid-job.
    QTemporaryDir temp(QString("/proc/self/fd/%1/.luma-unpack-XXXXXX").arg(parent.value));
    if (!temp.isValid())
        return error("Cannot create a temporary folder at the destination.");
    Fd stage(::open(temp.path().toUtf8().constData(), Directory));
    if (stage.value < 0 || ::mkdirat(stage.value, "payload", 0700))
        return error("Cannot prepare the extraction folder.");
    Fd payload(::openat(stage.value, "payload", Directory));
    qint64 budget = available(payload.value);
    if (budget < 0)
        return error("Not enough free space to extract this archive.");

    // libarchive uses the calling thread's locale for filename conversion.
    locale_t utf8 = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    locale_t previous = utf8 ? uselocale(utf8) : nullptr;
    const auto resetLocale = qScopeGuard([&] {
        if (previous)
            uselocale(previous);
        if (utf8)
            freelocale(utf8);
    });
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    auto *a = reader.get();
    if (!a)
        return error("Cannot initialize the archive reader.");
    // Only register built-in codecs. libarchive's generic filter registration
    // may otherwise launch a decompression program for missing libraries.
    if (archive_zlib_version()) archive_read_support_filter_gzip(a);
    if (archive_liblzma_version()) archive_read_support_filter_xz(a);
    if (archive_bzlib_version()) archive_read_support_filter_bzip2(a);
    if (archive_libzstd_version()) archive_read_support_filter_zstd(a);
    archive_read_support_format_tar(a);
    archive_read_support_format_zip_seekable(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    const auto pass = password.toUtf8();
    if (!pass.isEmpty() && (pass.contains('\0') || archive_read_add_passphrase(a, pass.constData()) != ARCHIVE_OK))
        return error("Cannot use this archive password.");
    if (archive_read_open_fd(a, input.value, 128 * 1024) != ARCHIVE_OK)
        return readError(a, !pass.isEmpty());

    qint64 written = 0, lastCheck = 0, completed = 0;
    int entries = 0, created = 0;
    QSet<QString> directories, roots;
    QStringList ordered;
    std::array<char, 128 * 1024> buffer;
    const auto proceed = [&] {
        completed = std::max(completed, std::min<qint64>(info.st_size - 1, archive_filter_bytes(a, -1)));
        return !progress || progress(completed, info.st_size);
    };
    while (true) {
        if (!proceed())
            return cancelled();
        archive_entry *entry = nullptr;
        const int status = archive_read_next_header(a, &entry);
        if (status == ARCHIVE_EOF)
            break;
        if (status != ARCHIVE_OK || !entry)
            return readError(a, !pass.isEmpty());
        if (++entries > MaxEntries)
            return error("This archive contains too many items.");
        // Small files and implicit directories consume blocks even when their
        // byte counts are zero. Recheck actual free space periodically.
        if (entries % 128 == 0) {
            budget = available(payload.value);
            lastCheck = written;
            if (budget < 0)
                return error("Not enough free space to extract this archive.");
        }
        const bool directory = archive_entry_filetype(entry) == AE_IFDIR;
        if ((!directory && archive_entry_filetype(entry) != AE_IFREG) ||
            archive_entry_symlink(entry) || archive_entry_hardlink(entry))
            return error("The archive contains a link or special file. Extraction stopped.");
        QStringList parts;
        if (!entryPath(entry, parts) || (!directory && parts.isEmpty()))
            return error("The archive contains an unsafe or invalid path.");
        const bool declared = archive_entry_size_is_set(entry);
        const qint64 size = declared ? archive_entry_size(entry) : -1;
        if ((declared && size < 0) || size > MaxBytes - written || (directory && size > 0))
            return error("Invalid or excessive archive entry size.");
        if (size > budget)
            return error("Not enough free space to extract this archive.");
        if (parts.isEmpty()) // Common leading "./" in a tar archive.
            continue;
        const bool encrypted = archive_entry_is_encrypted(entry) > 0;
        if (encrypted && pass.isEmpty() && (archive_format(a) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP)
            return readError(a, false, true);
        if (!roots.contains(parts.first())) {
            roots.insert(parts.first());
            ordered << parts.first();
        }
        Fd current(::openat(payload.value, ".", Directory));
        const auto leaf = directory ? QString() : parts.takeLast();
        for (qsizetype i = 0; i < parts.size(); ++i) {
            const auto name = parts[i].toUtf8();
            if (!::mkdirat(current.value, name.constData(), 0700)) {
                if (++created > MaxEntries)
                    return error("This archive contains too many items.");
            } else if (errno != EEXIST) {
                return error("Cannot create a folder in this archive.");
            }
            if (!current.descend(name))
                return error("An archive folder conflicts with another item.");
            if (i == 0)
                directories.insert(parts[i]);
        }
        if (directory)
            continue;
        if (++created > MaxEntries)
            return error("This archive contains too many items.");
        const int file = ::openat(current.value, leaf.toUtf8().constData(),
                                  O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        if (file < 0)
            return error("Cannot create a file. Check for duplicate archive paths.");
        QFile output;
        if (!output.open(file, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
            ::close(file);
            return error("Cannot write the extracted file.");
        }
        qint64 count = 0;
        while (true) {
            if (!proceed())
                return cancelled();
            const qint64 bytes = archive_read_data(a, buffer.data(), buffer.size());
            if (bytes < 0)
                return readError(a, !pass.isEmpty(), encrypted);
            if (!bytes)
                break;
            if (bytes > MaxBytes - written || (size >= 0 && bytes > size - count))
                return error("The archive exceeds its declared size or extraction limit.");
            if (written - lastCheck >= Reserve) {
                budget = available(payload.value);
                lastCheck = written;
            }
            if (bytes > budget || output.write(buffer.data(), bytes) != bytes)
                return error("Cannot write the extracted file. Check available disk space.");
            count += bytes;
            written += bytes;
            budget -= bytes;
        }
        if (size >= 0 && size != count)
            return error("An archive entry is truncated.");
        if (!output.flush())
            return error("Cannot finish writing an extracted file.");
        if (archive_entry_mtime_is_set(entry)) {
            timespec times[2] = {{0, UTIME_OMIT}, {archive_entry_mtime(entry), archive_entry_mtime_nsec(entry)}};
            ::futimens(file, times);
        }
        output.close();
        if (output.error() != QFileDevice::NoError)
            return error("Cannot finish writing an extracted file.");
    }
    if (archive_read_close(a) != ARCHIVE_OK)
        return readError(a, !pass.isEmpty());
    if (ordered.isEmpty())
        return error("The archive contains no files or folders.");
    if (available(payload.value) < 0)
        return error("Not enough free space to extract this archive.");
    if (progress && !progress(info.st_size, info.st_size))
        return cancelled();
    if (here)
        return publish(payload.value, parent.value, folder, {}, ordered, directories);
    return publish(stage.value, parent.value, folder, target, {"payload"}, {});
}
