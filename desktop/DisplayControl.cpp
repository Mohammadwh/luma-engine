#include "DisplayControl.h"
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
QString settingsPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
           + "/luma/displays.ini";
}

bool validMode(const QString &mode) {
    const auto dimensions = mode.split(',');
    if (dimensions.size() != 3) return false;
    for (const auto &value : dimensions)
        if (value.toInt() <= 0) return false;
    return true;
}

bool validScale(const QString &mode, int percent) {
    const auto size = mode.split(',');
    return percent >= 100 && percent <= 300 && percent % 25 == 0 && size.size() == 3
        && size[0].toLongLong() * 100 >= 640 * percent
        && size[1].toLongLong() * 100 >= 480 * percent;
}
} // namespace

DisplayControl::DisplayControl(QObject *parent) : QObject(parent) {
    const auto path = qgetenv("LUMA_CONTROL");
    if (path.isEmpty() || qgetenv("LUMA_PRIVATE_PREVIEW") == "1") return;
    const auto remote = path + ".display";
    const auto local = remote + "." + QByteArray::number(QRandomGenerator::system()->generate64(), 16)
                                           .rightJustified(16, '0');
    sockaddr_un addr{};
    if (local.size() >= qsizetype(sizeof(addr.sun_path))) return;
    const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, local.constData(), size_t(local.size()) + 1);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return;
    }
    std::memset(addr.sun_path, 0, sizeof(addr.sun_path));
    std::memcpy(addr.sun_path, remote.constData(), size_t(remote.size()));
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::unlink(local.constData());
        ::close(fd);
        return;
    }
    m_local = local;
    attach(fd);
}

void DisplayControl::attach(int fd) {
    m_socket = fd;
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_message = "No reply from the display service. Unconfirmed changes expire after 15 seconds.";
        m_previewing = false;
        emit changed();
    });
    auto *watch = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(watch, &QSocketNotifier::activated, this, [this] {
        char buffer[65536];
        const auto n = ::recv(m_socket, buffer, sizeof(buffer), 0);
        if (n > 0 && n < qsizetype(sizeof(buffer))) receive(QByteArray(buffer, n));
    });
}

DisplayControl::~DisplayControl() {
    if (m_socket < 0) return;
    if (m_previewing && !busy()) ::send(m_socket, "REVERT", 6, 0);
    ::close(m_socket);
    if (!m_local.isEmpty()) ::unlink(m_local.constData());
}

void DisplayControl::sendCommand(const QByteArray &command) {
    if (busy() || m_socket < 0) return;
    if (::send(m_socket, command.constData(), size_t(command.size()), 0) != command.size()) {
        m_message = "The display service is unavailable.";
        m_previewing = false;
    } else {
        m_timeout.start(3000);
        m_message.clear();
    }
    emit changed();
}

void DisplayControl::refresh() {
    if (!m_previewing) sendCommand("LIST");
}

void DisplayControl::preview(const QString &output, const QString &mode, int scale) {
    if (m_previewing || busy() || !validScale(mode, scale)) return;
    for (const auto &row : std::as_const(m_outputs)) {
        auto entry = row.toMap();
        if (entry.value("name") == output && entry.value("modes").toStringList().contains(mode)) {
            m_pendingOutput = output;
            sendCommand("PREVIEW " + output.toLatin1() + " " + mode.toLatin1() + " " +
                        QByteArray::number(scale));
            return;
        }
    }
}

void DisplayControl::decide(bool keep) {
    if (m_previewing) sendCommand(keep ? "KEEP" : "REVERT");
}

void DisplayControl::receive(const QByteArray &message) {
    m_timeout.stop();
    auto rows = QString::fromLatin1(message).split('\n');
    const QString result = rows.takeFirst();
    m_previewing = result == "PREVIEW";
    m_message.clear();
    if (result.startsWith("ERROR ")) m_message = result.mid(6);
    else if (result == "RESTORED") m_message = "Previous display settings restored.";
    else if (result == "KEPT") m_message = "Changes kept. You can load this preset next session.";

    QSettings prefs(settingsPath(), QSettings::IniFormat);
    static const QRegularExpression safeName("^[a-zA-Z0-9_.-]{1,80}$");
    QVariantList outputs;
    for (const auto &row : rows) {
        const auto parts = row.split(' ', Qt::SkipEmptyParts);
        if (parts.size() < 5 || !safeName.match(parts[0]).hasMatch() ||
            !validMode(parts[1]) || parts[2].toInt() <= 0 || !validMode(parts[3])) continue;
        QStringList modes;
        for (const auto &candidate : parts.mid(4))
            if (validMode(candidate) && validScale(candidate, 100)) modes.append(candidate);
        modes.removeDuplicates();
        if (modes.isEmpty()) continue;
        // Presets are opt-in on next login. The connector may now have a
        // different monitor, so never silently replay a modeset on startup.
        prefs.beginGroup(parts[0]);
        if (result == "KEPT" && parts[0] == m_pendingOutput) {
            prefs.setValue("mode", parts[1]);
            prefs.setValue("scale", parts[2].toInt());
            prefs.sync();
            if (prefs.status() != QSettings::NoError)
                m_message = "Changes kept for this session. The preset could not be saved.";
        }
        auto preset = prefs.value("mode").toString();
        const int scale = prefs.value("scale").toInt();
        if (!modes.contains(preset) || !validScale(preset, scale)) preset.clear();
        prefs.endGroup();
        outputs.append(QVariantMap{{"name", parts[0]}, {"active", parts[1]},
                                   {"scale", parts[2].toInt()}, {"preferred", parts[3]},
                                   {"modes", modes}, {"preset", preset}, {"presetScale", scale}});
    }
    m_outputs = outputs;
    emit outputsChanged();
    emit changed();
}
