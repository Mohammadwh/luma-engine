#include "ArchiveIO.h"
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryFile>
#include <archive.h>
#include <archive_entry.h>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace ArchiveIO {
namespace {
bool sameNode(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

class Zip {
  public:
    explicit Zip(const Progress &callback) : progress(callback) {}
    Result run(const QStringList &sources, const QString &destination);

  private:
    const Progress &progress;
    struct stat outputDir{}, existing{}, stagingFile{};
    bool haveExisting = false;
    archive *writer = nullptr;
    QByteArray buffer{256 * 1024, Qt::Uninitialized};
    qint64 completed = 0, total = 0;
    Result result;

    bool fail(const QString &message) {
        result.error = message;
        return false;
    }
    bool checkpoint() {
        if (!progress || progress(completed, writer ? total : 0))
            return true;
        result.cancelled = true;
        return fail("Compression cancelled.");
    }
    bool visit(int parent, const QByteArray &name, const QByteArray &member, int depth);
    bool writeEntry(int fd, const QByteArray &member, const struct stat &item);
};

bool Zip::writeEntry(int fd, const QByteArray &member, const struct stat &item) {
    const bool folder = S_ISDIR(item.st_mode);
    auto *entry = archive_entry_new();
    if (!entry)
        return fail("Cannot allocate ZIP metadata.");
    const auto cleanup = qScopeGuard([entry] { archive_entry_free(entry); });
    const QByteArray path = folder ? member + '/' : member;
    archive_entry_set_pathname_utf8(entry, path.constData());
    archive_entry_set_filetype(entry, folder ? AE_IFDIR : AE_IFREG);
    archive_entry_set_perm(entry, item.st_mode & 0777);
    archive_entry_set_mtime(entry, item.st_mtim.tv_sec, item.st_mtim.tv_nsec);
    archive_entry_set_size(entry, folder ? 0 : item.st_size);
    if (archive_write_header(writer, entry) != ARCHIVE_OK)
        return fail("Cannot add to ZIP: " + QString::fromUtf8(member));

    qint64 remaining = folder ? 0 : item.st_size;
    while (remaining > 0) {
        const auto count = ::read(fd, buffer.data(), qMin<qint64>(remaining, buffer.size()));
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return fail("Cannot read file, or its size changed: " + QString::fromUtf8(member));
        for (ssize_t offset = 0; offset < count;) {
            const auto written = archive_write_data(writer, buffer.constData() + offset, count - offset);
            if (written <= 0)
                return fail("Cannot write ZIP data. Check available disk space.");
            offset += written;
        }
        remaining -= count;
        completed += count;
        if (!checkpoint())
            return false;
    }
    if (!folder) {
        struct stat after{};
        if (::fstat(fd, &after) != 0 || after.st_size != item.st_size ||
            after.st_mtim.tv_sec != item.st_mtim.tv_sec || after.st_mtim.tv_nsec != item.st_mtim.tv_nsec)
            return fail("A file changed during compression: " + QString::fromUtf8(member));
    }
    if (archive_write_finish_entry(writer) != ARCHIVE_OK)
        return fail("Could not finish a ZIP entry.");
    ++completed;
    return checkpoint();
}

// The same no-follow walk first measures and validates the selection, then
// streams it. No list of open files or entire file contents is kept in memory.
bool Zip::visit(int parent, const QByteArray &name, const QByteArray &member, int depth) {
    if (!checkpoint())
        return false;
    // Keep names compatible with the ZIP extraction path checks.
    if (depth >= 128 || member.size() >= 4095 || !member.isValidUtf8() || member.contains('\\') ||
        (!depth && QString::fromUtf8(member).mid(1, 1) == ":"))
        return fail("A folder is too deep or a filename is not portable in ZIP.");
    struct stat info{};
    if (::fstatat(parent, name.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0)
        return fail("Cannot inspect: " + QString::fromUtf8(member));
    if (S_ISLNK(info.st_mode))
        return fail("Symbolic links cannot be compressed: " + QString::fromUtf8(member));
    const bool folder = S_ISDIR(info.st_mode);
    if (!folder && !S_ISREG(info.st_mode))
        return fail("Special files cannot be compressed: " + QString::fromUtf8(member));
    if (sameNode(info, outputDir) || (haveExisting && sameNode(info, existing)) ||
        (writer && sameNode(info, stagingFile)))
        return fail("Choose a ZIP destination outside the selected files and folders.");

    const int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (folder ? O_DIRECTORY : 0);
    const int fd = ::openat(parent, name.constData(), flags);
    if (fd < 0)
        return fail("Cannot open: " + QString::fromUtf8(member));
    auto closeFile = qScopeGuard([fd] { ::close(fd); });
    struct stat opened{};
    if (::fstat(fd, &opened) != 0 || !sameNode(info, opened) ||
        (opened.st_mode & S_IFMT) != (info.st_mode & S_IFMT))
        return fail("The selection changed during compression.");
    // Count one unit per entry so empty files and directories report progress too.
    const auto size = folder ? 0 : opened.st_size;
    if (size < 0 || (!writer && size >= std::numeric_limits<qint64>::max() - total))
        return fail("The selection is too large.");
    if (!writer)
        total += size + 1;
    else if (size >= total - completed)
        return fail("The selection changed during compression.");
    else if (!writeEntry(fd, member, opened))
        return false;
    if (!folder)
        return true;

    DIR *dir = ::fdopendir(fd);
    if (!dir)
        return fail("Cannot read folder: " + QString::fromUtf8(member));
    closeFile.dismiss();
    const auto cleanup = qScopeGuard([dir] { ::closedir(dir); });
    for (;;) {
        errno = 0;
        const auto *child = ::readdir(dir);
        if (!child)
            return errno == 0 || fail("Cannot list folder: " + QString::fromUtf8(member));
        const QByteArray leaf(child->d_name);
        if (leaf != "." && leaf != ".." && !visit(fd, leaf, member + '/' + leaf, depth + 1))
            return false;
    }
}

Result Zip::run(const QStringList &sources, const QString &destination) {
    const QFileInfo target(destination);
    const QDir parent = target.absoluteDir();
    if (sources.isEmpty() || !target.isAbsolute() || target.fileName().isEmpty() ||
        destination.contains(QChar::Null) || target.fileName() == "." || target.fileName() == ".." ||
        ::stat(QFile::encodeName(parent.path()).constData(), &outputDir) != 0 || !S_ISDIR(outputDir.st_mode))
        return {"Choose files and a valid ZIP destination.", {}};
    haveExisting = ::lstat(QFile::encodeName(destination).constData(), &existing) == 0;
    QList<QPair<QByteArray, QByteArray>> roots;
    QSet<QString> names;
    for (const QString &source : sources) {
        const QFileInfo input(QDir::cleanPath(source));
        const auto name = input.fileName();
        if (source.contains(QChar::Null) || !input.isAbsolute() || name.isEmpty())
            return {"Choose valid local files or folders.", {}};
        if (names.contains(name))
            return {"Two selected items have the same name: " + name, {}};
        names.insert(name);
        roots.append({QFile::encodeName(input.filePath()), name.toUtf8()});
        if (!visit(AT_FDCWD, roots.last().first, roots.last().second, 0))
            return result;
    }

    QTemporaryFile stage(parent.filePath(".luma-zip-XXXXXX"));
    if (!stage.open() || stage.fileName().isEmpty() || ::fstat(stage.handle(), &stagingFile) != 0)
        return {"Cannot create a temporary ZIP in the destination folder.", {}};
    writer = archive_write_new();
    if (!writer)
        return {"Cannot initialize ZIP compression.", {}};
    const auto release = qScopeGuard([this] { archive_write_free(writer); });
    if (archive_write_set_format_zip(writer) != ARCHIVE_OK ||
        archive_write_zip_set_compression_deflate(writer) != ARCHIVE_OK ||
        archive_write_set_format_option(writer, "zip", "hdrcharset", "UTF-8") != ARCHIVE_OK ||
        archive_write_set_bytes_in_last_block(writer, 1) != ARCHIVE_OK ||
        archive_write_open_fd(writer, stage.handle()) != ARCHIVE_OK)
        return {"Cannot start ZIP compression.", {}};
    for (const auto &[source, member] : std::as_const(roots)) {
        if (!visit(AT_FDCWD, source, member, 0)) {
            archive_write_fail(writer);
            return result;
        }
    }
    if (completed != total)
        return {"The selection changed during compression.", {}};
    if (archive_write_close(writer) != ARCHIVE_OK || ::fsync(stage.handle()) != 0)
        return {"Cannot finish the ZIP. Check available disk space.", {}};
    if (!checkpoint())
        return result;

    const auto temporary = QFile::encodeName(stage.fileName());
    const QString suffix = target.fileName().endsWith(".zip", Qt::CaseInsensitive)
                               ? target.fileName().right(4) : QString();
    auto base = target.fileName().chopped(suffix.size());
    for (int n = 1; n <= 10000; ++n) {
        const auto label = n == 1 ? QString() : QString(" (%1)").arg(n);
        while ((base + label + suffix).toUtf8().size() > 255)
            base.chop(base.back().isLowSurrogate() ? 2 : 1);
        const auto output = parent.filePath(base + label + suffix);
        if (::renameat2(AT_FDCWD, temporary.constData(), AT_FDCWD,
                        QFile::encodeName(output).constData(), RENAME_NOREPLACE) == 0) {
            stage.setAutoRemove(false);
            return {{}, {output}};
        }
        if (errno != EEXIST)
            break;
        if (!checkpoint())
            return result;
    }
    return {"Cannot publish the ZIP without overwriting another file.", {}};
}
} // namespace

Result compress(const QStringList &sources, const QString &destination, const Progress &progress) {
    return Zip(progress).run(sources, destination);
}
} // namespace ArchiveIO
