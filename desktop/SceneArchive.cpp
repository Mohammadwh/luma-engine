#include "SceneArchive.h"

#include <QDataStream>
#include <QFileInfo>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 maxTable = 16 * MiB;
constexpr qint64 maxScene = 16 * MiB;
constexpr quint32 maxEntries = 65536;

QString keyFor(QString name) {
    if (name.isEmpty() || name.size() > 4096 || name.contains(QChar::Null) || name.contains(':'))
        return {};
    name.replace('\\', '/');
    while (name.startsWith("./")) name.remove(0, 2);
    const auto parts = name.split('/');
    if (parts.size() > 64 || parts.contains("") || parts.contains(".") || parts.contains(".."))
        return {};
    return name;
}

// Resolve each directory through a descriptor so replacing an intermediate
// directory with a symlink cannot redirect a later loose-asset read.
bool openRegular(QFile &file, const QString &path) {
    if (!path.startsWith('/') || path.contains(QChar::Null) || path.size() > 8192) return false;
    const auto parts = QFile::encodeName(path.mid(1)).split('/');
    if (parts.size() > 128 || parts.contains("") || parts.contains(".") || parts.contains("..")) return false;
    int fd = ::open("/", O_DIRECTORY | O_PATH | O_CLOEXEC);
    if (fd < 0) return false;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const int mode = i + 1 == parts.size() ? O_RDONLY | O_NONBLOCK : O_PATH | O_DIRECTORY;
        const int next = ::openat(fd, parts[i].constData(), mode | O_CLOEXEC | O_NOFOLLOW);
        ::close(fd);
        if (next < 0) return false;
        fd = next;
    }
    struct stat info{};
    if (::fstat(fd, &info) == 0 && S_ISREG(info.st_mode)
        && file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) return true;
    ::close(fd);
    return false;
}
}

bool SceneArchive::open(const QString &path) {
    *this = {};
    const auto fail = [this](const QString &why) { problem = why; return false; };
    const auto input = QSharedPointer<QFile>::create();
    if (!openRegular(*input, path)) return fail("Choose a readable local scene without symbolic links.");
    const QFileInfo file(path);
    if (file.fileName() == "scene.json") {
        if (file.absolutePath() == "/" || input->size() <= 0 || input->size() > maxScene)
            return fail("Invalid scene.json location or size.");
        directory = file.absolutePath();
        return true;
    }
    if (file.suffix().compare("pkg", Qt::CaseInsensitive))
        return fail("Choose a Wallpaper Engine .pkg or scene.json file.");

    // PKGV strings carry little-endian byte lengths. Entry offsets are
    // relative to the first byte after the complete directory table.
    QDataStream stream(input.data());
    stream.setByteOrder(QDataStream::LittleEndian);
    quint32 length = 0, count = 0;
    stream >> length;
    if (length != 8) return fail("Invalid scene package header.");
    const auto tag = input->read(8);
    if (tag.size() != 8 || !tag.startsWith("PKGV") || tag.endsWith("0000") ||
        !std::all_of(tag.cbegin()+4, tag.cend(), [](char c) { return c >= '0' && c <= '9'; }))
        return fail("Unsupported scene package format.");
    stream >> count;
    if (!count || count > maxEntries || input->size() < 16 + qint64(count) * 13)
        return fail("Invalid scene package directory size.");

    QHash<QString, Entry> entries;
    for (quint32 i = 0; i < count; ++i) {
        stream >> length;
        if (!length || length > 4096 || input->pos() + length + 8 > maxTable)
            return fail("Invalid package entry name length.");
        const auto bytes = input->read(length);
        quint32 offset = 0, size = 0;
        stream >> offset >> size;
        if (stream.status() != QDataStream::Ok || bytes.size() != length || !bytes.isValidUtf8())
            return fail("Unreadable scene package directory.");
        const auto key = keyFor(QString::fromUtf8(bytes)).toCaseFolded();
        if (key.isEmpty() || entries.contains(key))
            return fail("Unsafe or duplicate asset name in the scene package.");
        entries.insert(key, {offset, size});
    }
    if (!entries.contains("scene.json")) return fail("This package has no scene.json.");
    const qint64 base = input->pos(), available = input->size() - base;
    auto valid = [&](bool reversed) {
        const auto scene = entries.value("scene.json");
        const auto length = reversed ? scene.offset : scene.size;
        if (length <= 0 || length > maxScene) return false;
        QList<Entry> sorted;
        for (Entry e : entries) {
            if (reversed) std::swap(e.offset, e.size);
            if (e.offset + e.size > available) return false;
            if (e.size) sorted.append(e);
        }
        std::sort(sorted.begin(), sorted.end(), [](Entry a, Entry b) { return a.offset < b.offset; });
        qint64 end = 0;
        for (Entry e : sorted) {
            if (e.offset < end || (reversed && e.offset != end)) return false;
            end = e.offset + e.size;
        }
        return !reversed || end == available;
    };
    // Some producers store size before offset. Accept that variant only
    // if it accounts for every byte of the payload with no overlaps or gaps.
    const bool reversed = !valid(false);
    if (reversed && !valid(true)) return fail("Invalid or incomplete scene package data.");
    for (auto &entry : entries) {
        if (reversed) std::swap(entry.size, entry.offset);
        entry.offset += base;
    }
    index.swap(entries);
    package = input;
    return true;
}

bool SceneArchive::contains(const QString &relative) const {
    const auto key = keyFor(relative);
    if (key.isEmpty()) return false;
    if (package) return index.contains(key.toCaseFolded());
    QFile file;
    return !directory.isEmpty() && openRegular(file, directory + '/' + key);
}

QByteArray SceneArchive::read(const QString &relative, qint64 maxBytes) const {
    const auto key = keyFor(relative);
    if (key.isEmpty() || maxBytes <= 0) return {};
    QFile loose;
    Entry entry{};
    if (package) {
        entry = index.value(key.toCaseFolded());
    } else {
        if (directory.isEmpty() || !openRegular(loose, directory + '/' + key)) return {};
        entry.size = loose.size();
    }
    if (entry.size <= 0 || entry.size > maxBytes || entry.size > 256 * MiB) return {};
    QByteArray data(entry.size, Qt::Uninitialized);
    const int fd = package ? package->handle() : loose.handle();
    qint64 done = 0;
    while (done < entry.size) {
        const auto n = ::pread(fd, data.data() + done, entry.size - done, entry.offset + done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return {};
        done += n;
    }
    return data;
}
