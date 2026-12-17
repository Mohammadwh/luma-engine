#include "SessionPreferences.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>
#include <sys/sysinfo.h>
#include <unistd.h>
#include <algorithm>

namespace {
QString clean(QString s) {
    s = s.simplified();
    // Only plain user-visible names, never control sequences.
    auto points = s.toUcs4();
    points.erase(std::remove_if(points.begin(), points.end(), [](char32_t c) {
        return !QChar::isPrint(c) && c != 0x200c;
    }), points.end());
    return QString::fromUcs4(points.constData(), qMin(qsizetype(40), points.size())).trimmed();
}
}

SessionPreferences::SessionPreferences(QObject *parent) : QObject(parent) {
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/luma";
    path = dir + "/session.ini";
    if (QDir().mkpath(dir))
        watcher.addPath(dir);
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, &SessionPreferences::read);
    connect(&watcher, &QFileSystemWatcher::fileChanged, this, &SessionPreferences::read);
    read();
}

void SessionPreferences::read() {
    if (QFileInfo::exists(path) && !watcher.files().contains(path))
        watcher.addPath(path);
    QSettings src(path, QSettings::IniFormat);
    src.sync();
    if (src.status() != QSettings::NoError) {
        record = false;
        report("Could not read session preferences. History is paused.");
    } else {
        record = src.value("capture", true).toBool();
        hide = src.value("anonymous", false).toBool();
        initials = src.value("monogram", false).toBool();
        name = clean(src.value("name").toString());
    }
    emit changed();
}

void SessionPreferences::report(const QString &text) {
    last = text;
    emit notice();
}

bool SessionPreferences::save(const QString &key, const QVariant &value) {
    QSettings prefs(path, QSettings::IniFormat);
    prefs.setValue(key, value);
    prefs.sync();
    if (prefs.status() != QSettings::NoError) {
        report("Session settings could not be saved.");
        return false;
    }
    report({});
    read();
    return true;
}

bool SessionPreferences::setName(const QString &value) {
    return save("name", clean(value));
}

QVariantMap SessionPreferences::resources() const {
    QVariantMap info{{"architecture",QSysInfo::currentCpuArchitecture()},
                     {"threads", QThread::idealThreadCount()}};
    QFile cpu("/proc/cpuinfo");
    if (cpu.open(QIODevice::ReadOnly)) {
        for (const auto &line : cpu.read(4096).split('\n'))
            if (line.startsWith("model name") || line.startsWith("Hardware")) {
                info.insert("processor", QString::fromUtf8(line.mid(line.indexOf(':') + 1)).simplified());
                break;
            }
    }
    struct sysinfo status{};
    if (sysinfo(&status) == 0) {
        info.insert("uptime", qlonglong(status.uptime));
        info.insert("memory", double(status.totalram) * status.mem_unit);
        QFile mem("/proc/meminfo");
        if (mem.open(QIODevice::ReadOnly))
            for (const auto &line : mem.read(2048).split('\n'))
                if (line.startsWith("MemAvailable:"))
                    info.insert("available", line.simplified().split(' ').value(1).toDouble() * 1024);
    }
    if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") != 1) {
        info.insert("uid", uint(getuid()));
        info.insert("host", QSysInfo::machineHostName());
    }
    QStorageInfo disk(QDir::homePath());
    if (disk.isValid() && disk.isReady()) {
        info.insert("capacity", disk.bytesTotal());
        info.insert("free", disk.bytesAvailable());
    }
    return info;
}

void SessionPreferences::openHome() {
    if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) return;
    if (!QProcess::startDetached(QCoreApplication::applicationDirPath() + "/luma-desktop",
                                 {"--files", QDir::homePath()}))
        report("Could not open Files.");
}

void SessionPreferences::testBanner() {
    if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {
        report("Notifications are disabled in private previews.");
        return;
    }
    auto msg = QDBusMessage::createMethodCall("org.freedesktop.Notifications",
                "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify");
    msg << QStringLiteral("Luma Settings") << uint(0) << QString()
        << QStringLiteral("Test notification") << QStringLiteral("Your current banner settings are in use.")
        << QStringList{} << QVariantMap{} << int(-1);
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg,3000),this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this,pending] {
        report(pending->isError() ? "The notification service did not respond." : "Test sent to Notification Center.");
        pending->deleteLater();
    });
}
