#include "Diagnostics.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int maxHistoryBytes = 8192;
constexpr auto historyName = "crashes.log";

struct HistoryDirectory {
    int fd;
    int error = 0;
    HistoryDirectory() {
        const auto state = qEnvironmentVariable("XDG_STATE_HOME");
        const QString path =
            (state.startsWith('/') ? state : QDir::homePath() + "/.local/state") + "/luma";
        fd =
            ::open(QFile::encodeName(path).constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            error = errno;
    }
    ~HistoryDirectory() {
        if (fd >= 0)
            ::close(fd);
    }
    bool remove() const {
        struct stat st{};
        if (fd < 0)
            return error == ENOENT;
        // The compositor locks this directory while replacing the log.
        // Do not let a concurrent append restore a cleared history.
        if (::flock(fd, LOCK_EX | LOCK_NB) != 0)
            return false;
        if (::fstatat(fd, historyName, &st, AT_SYMLINK_NOFOLLOW) != 0)
            return errno == ENOENT;
        return S_ISREG(st.st_mode) && st.st_uid == ::getuid() && ::unlinkat(fd, historyName, 0) == 0;
    }
};

bool socketReady(const QByteArray &path) {
    struct stat st{};
    return path.startsWith('/') && ::lstat(path.constData(), &st) == 0 && S_ISSOCK(st.st_mode) &&
           st.st_uid == ::getuid();
}

bool executable(const QString &path) {
    const QFileInfo file(path);
    return file.isFile() && file.isExecutable();
}
} // namespace

void Diagnostics::readHistory() {
    m_incidents.clear();
    m_warning.clear();
    const HistoryDirectory dir;
    int fd =
        dir.fd < 0 ? -1 : ::openat(dir.fd, historyName, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0 && (dir.fd < 0 ? dir.error : errno) == ENOENT)
        return;
    struct stat st{};
    QFile log;
    if (fd < 0 || ::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::getuid() ||
        st.st_size > maxHistoryBytes ||
        !log.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        if (fd >= 0)
            ::close(fd);
        m_warning = "Cannot read the local crash history. Check its permissions and size.";
        return;
    }
    const auto bytes = log.read(maxHistoryBytes + 1);
    if (log.error() != QFileDevice::NoError || bytes.size() > maxHistoryBytes) {
        m_warning = "Crash history could not be loaded. Refresh to try again.";
        return;
    }

    // Match the compositor's fixed record format. Unknown fields must never
    // reach the UI or an exported report, even after local file corruption.
    static const QRegularExpression row(
        R"(\A([0-9]{1,12}) (shell|auth|cast|compositor|xwayland) (signal|exit|spawn|panic) ([0-9]{1,3}) ([0-9]{1,10})\z)");
    for (const auto &line : bytes.split('\n')) {
        if (line.isEmpty())
            continue;
        const auto match = row.match(QString::fromLatin1(line));
        const auto epoch = match.captured(1).toLongLong();
        const auto code = match.captured(4).toUInt();
        bool validCount = false;
        const auto restarts = match.captured(5).toUInt(&validCount);
        if (!match.hasMatch() || epoch < 1 || epoch > 253402300799LL || code > 255 || !validCount) {
            m_warning = "Unrecognized crash entries were skipped.";
            continue;
        }
        m_incidents.prepend(QVariantMap{{"epoch", epoch},
                                        {"service", match.captured(2)},
                                        {"event", match.captured(3)},
                                        {"code", code},
                                        {"restarts", restarts}});
        if (m_incidents.size() > 64)
            m_incidents.removeLast();
    }
}

void Diagnostics::refresh() {
    m_message.clear();
    m_checks.clear();
    m_issues = 0;
    const auto check = [&](const QString &title, bool ok, const QString &help) {
        m_checks.append(QVariantMap{{"title", title}, {"ok", ok}, {"help", help}});
        if (!ok)
            ++m_issues;
    };
    const auto bin = QCoreApplication::applicationDirPath() + "/";
    const auto share = bin + "../share/luma/";
    check("Session control socket", socketReady(qgetenv("LUMA_CONTROL")),
          "Open Settings from the Luma session. If controls are unavailable, save your work and sign in "
          "again.");
    QStringList missing;
    for (const auto *name : {"luma-desktop", "luma-compositor", "luma-auth", "luma-update",
                             "luma-file-chooser", "luma-widget-service", "luma-cast"})
        if (!executable(bin + name))
            missing.append(name);
    if (!QFileInfo(bin + "luma-cast.so").isFile())
        missing.append("luma-cast.so");
    check("Desktop components", missing.isEmpty(),
          "Repair the Luma installation to restore " + missing.join(", ") + ".");
    check("Lock screen and fallback",
          executable("/usr/bin/quickshell") && executable("/usr/bin/swaylock") &&
              QFileInfo(share + "lock/shell.qml").isFile() &&
              QFileInfo(share + "desktop/LoginFace.qml").isFile(),
          "Check the quickshell and swaylock packages and reinstall missing Luma lock files.");
    check("X11 app support", executable("/usr/bin/Xwayland"),
          "Install xorg-xwayland for older desktop apps.");
    const auto runtime = qgetenv("XDG_RUNTIME_DIR");
    check("Default PipeWire socket", !runtime.isEmpty() && socketReady(runtime + "/pipewire-0"),
          "Check PipeWire and WirePlumber if audio or screen sharing fails. A custom socket can also "
          "cause this result.");
    const QStorageInfo home(QDir::homePath());
    check("Home storage",
          home.isValid() && home.isReady() && !home.isReadOnly() &&
              home.bytesAvailable() >= 512LL * 1024 * 1024,
          "Check that your home drive is writable and has at least 512 MiB free.");
    readHistory();
    emit changed();
}

void Diagnostics::clearHistory() {
    const bool removed = HistoryDirectory().remove();
    readHistory();
    m_message =
        removed ? "Crash history cleared." : "Could not clear crash history. Try again in a moment.";
    emit changed();
}

void Diagnostics::exportReport(const QUrl &folder) {
    // Only export the reviewed snapshot. Do not silently add newer events.
    const QString path = folder.toLocalFile();
    m_message = "Choose a writable local folder that supports private files.";
    if (!folder.isLocalFile() || !folder.host().isEmpty() || !path.startsWith('/') ||
        m_checks.isEmpty()) {
        emit changed();
        return;
    }
    QJsonArray results;
    for (const auto &item : std::as_const(m_checks)) {
        const auto check = item.toMap();
        results.append(QJsonObject{{"check", check["title"].toString()}, {"ok", check["ok"].toBool()}});
    }
    QJsonObject report{{"format", "luma-diagnostics-1"},
                       {"qt", qVersion()},
                       {"checks", results},
                       {"incidents", QJsonArray::fromVariantList(m_incidents)}};
    const auto version = QCoreApplication::applicationVersion();
    if (QRegularExpression(R"(\A[0-9]{1,5}\.[0-9]{1,5}\.[0-9]{1,5}(-r[0-9]{1,5})?\z)")
            .match(version)
            .hasMatch())
        report["luma"] = version;
    QFile revision(QCoreApplication::applicationDirPath() + "/../REVISION");
    if (revision.open(QIODevice::ReadOnly)) {
        const auto sha = QString::fromLatin1(revision.read(42)).trimmed();
        if (QRegularExpression(R"(\A[0-9a-f]{40}\z)").match(sha).hasMatch())
            report["revision"] = sha;
    }
    const auto data = QJsonDocument(report).toJson();
    QTemporaryFile file(QDir(path).filePath("Luma-diagnostics-XXXXXX.json"));
    struct stat st{};
    if (file.open() && ::fstat(file.handle(), &st) == 0 && st.st_uid == ::getuid() &&
        !(st.st_mode & 0077) && file.write(data) == data.size() && file.flush()) {
        const auto name = file.fileName();
        if (!name.isEmpty()) {
            file.setAutoRemove(false);
            m_message = "Saved to " + name;
        }
    }
    emit changed();
}
