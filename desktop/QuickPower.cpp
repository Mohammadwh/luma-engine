#include "QuickPower.h"

#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QProcess>
#include <QPromise>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>

namespace {
// Some displays take several seconds to answer DDC. Keep both sysfs and tool
// calls off the UI thread, with no reference to the controller in the worker.
template <typename Work, typename Done>
void run(QObject *owner, Work work, Done done) {
    using Result = decltype(work());
    auto *watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, done] {
        watcher->deleteLater();
        done(watcher->result());
    });
    QPromise<Result> result;
    result.start();
    watcher->setFuture(result.future());
    QThreadPool::globalInstance()->start([work, result = std::move(result)]() mutable {
        result.addResult(work());
        result.finish();
    });
}

bool command(const QString &program, const QStringList &arguments, QString *output = nullptr) {
    const auto path = QStandardPaths::findExecutable(program);
    if (path.isEmpty())
        return false;
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    env.insert("NO_COLOR", "1");
    process.setProcessEnvironment(env);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(path, arguments);
    if (!process.waitForFinished(program == "ddcutil" ? 6500 : 3000)) {
        process.kill();
        process.waitForFinished(500);
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() || process.bytesAvailable() > 65536)
        return false;
    if (output)
        *output = QString::fromUtf8(process.readAllStandardOutput());
    return true;
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(4096).trimmed() : QByteArray();
}

struct Power {
    int battery = -1;
    bool charging = false;
    QStringList profiles;
    QString profile;
};

Power readPower(const QString &root) {
    Power state;
    const QDir supplies(root + "/power_supply");
    int count = 0, total = 0;
    for (const auto &name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto path = supplies.filePath(name) + "/";
        if (read(path + "type") != "Battery" || read(path + "scope") == "Device" ||
            read(path + "present") == "0")
            continue;
        bool valid = false;
        const int percent = read(path + "capacity").toInt(&valid);
        if (!valid || percent < 0 || percent > 100)
            continue;
        total += percent;
        ++count;
        state.charging |= read(path + "status") == "Charging";
    }
    if (count)
        state.battery = qRound(double(total) / count);

    QString list;
    if (command("powerprofilesctl", {"list"}, &list)) {
        static const QRegularExpression row(R"(^\s*(\*)?\s*(performance|balanced|power-saver):\s*$)");
        for (const auto &line : list.split('\n')) {
            const auto match = row.match(line);
            if (!match.hasMatch())
                continue;
            const auto id = match.captured(2);
            if (!state.profiles.contains(id))
                state.profiles.append(id);
            if (!match.captured(1).isEmpty())
                state.profile = id;
        }
    }
    return state;
}

bool hasBacklight(const QString &root) {
    return !QDir(root + "/backlight").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
}

// Never guess I2C bus numbers. On drivers without a DDC symlink use the
// first ddcutil display, and recheck the connector before applying changes.
QByteArray activeMonitor(const QString &root, QStringList &selector) {
    const QDir drm(root + "/drm");
    for (const auto &name : drm.entryList({"card*-*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto path = drm.filePath(name) + "/";
        if (read(path + "enabled") != "enabled" || read(path + "status") != "connected")
            continue;
        static const QRegularExpression bus(R"(^i2c-([0-9]+)$)");
        const auto match = bus.match(QFileInfo(QFileInfo(path + "ddc").canonicalFilePath()).fileName());
        selector = match.hasMatch() ? QStringList{"--bus", match.captured(1)} : QStringList{"--display", "1"};
        return name.toUtf8() + read(path + "edid");
    }
    return {};
}
} // namespace

QuickPower::QuickPower(QObject *parent)
    : QObject(parent), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {}

QuickPower::Display QuickPower::readDisplay(const QString &root) {
    Display display;
    QString output;
    if (hasBacklight(root)) {
        if (command("brightnessctl", {"-c", "backlight", "-m", "info"}, &output)) {
            const auto fields = output.section('\n', 0, 0).split(',');
            bool valid = false;
            const int percent = fields.value(3).section('%', 0, 0).toInt(&valid);
            if (fields.value(1) == "backlight" && fields.value(3).endsWith('%') &&
                valid && percent >= 0 && percent <= 100)
                display.level = percent;
        }
        return display;
    }
    display.connector = activeMonitor(root, display.selector);
    if (!display.connector.isEmpty() &&
        command("ddcutil", display.selector + QStringList{"getvcp", "10", "--terse"}, &output)) {
        static const QRegularExpression value(R"(^\s*VCP\s+10\s+C\s+([0-9]{1,5})\s+([0-9]{1,5})\s*$)");
        const auto match = value.match(output);
        const int current = match.captured(1).toInt();
        const int maximum = match.captured(2).toInt();
        if (match.hasMatch() && maximum > 0 && maximum <= 65535 && current <= maximum) {
            display.level = qRound(current * 100.0 / maximum);
            display.maximum = maximum;
        }
    }
    return display;
}

bool QuickPower::writeDisplay(const QString &root, const Display &current, int value) {
    if (current.level < 0)
        return false;
    if (current.selector.isEmpty())
        return hasBacklight(root) &&
               command("brightnessctl", {"-c", "backlight", "set", QString::number(value) + "%"});
    QStringList selector;
    if (hasBacklight(root) || activeMonitor(root, selector) != current.connector || selector != current.selector)
        return false;
    const int raw = qMax(1, qRound(current.maximum * value / 100.0));
    return command("ddcutil", selector + QStringList{"setvcp", "10", QString::number(raw)});
}

void QuickPower::refresh() {
    if (m_private || m_refreshing || m_busy)
        return;
    m_refreshing = true;
    run(this, [root = m_root] { return readPower(root); }, [this, revision = m_revision](const Power &data) {
        m_refreshing = false;
        if (revision != m_revision)
            return;
        m_battery = data.battery;
        m_charging = data.charging;
        m_profile = data.profile;
        m_profiles = data.profiles;
        emit changed();
    });
    // Only refresh a built-in backlight on the periodic timer.
    if (hasBacklight(m_root))
        refreshDisplay();
}

void QuickPower::refreshDisplay() {
    if (m_private || m_reading || m_busy ||
        (m_externalRead.isValid() && m_externalRead.elapsed() < 15000 && !hasBacklight(m_root)))
        return;
    m_reading = true;
    emit changed();
    run(this, [root = m_root] { return readDisplay(root); }, [this](const Display &data) {
        if (data.connector != m_display.connector || data.selector != m_display.selector)
            m_nextBrightness = -1;
        m_display = data;
        m_reading = false;
        if (data.selector.isEmpty())
            m_externalRead.invalidate();
        else
            m_externalRead.start();
        flushBrightness();
        emit changed();
    });
}

void QuickPower::setBrightness(int value) {
    if (m_private || brightness() < 0) return;
    m_nextBrightness = qBound(1, value, 100);
    flushBrightness();
}

// DDC writes may take longer than a drag. Keep only the latest target and
// never run overlapping commands against a monitor.
void QuickPower::flushBrightness() {
    if (m_busy || m_reading || m_nextBrightness < 0) return;
    const int value = m_nextBrightness;
    m_nextBrightness = -1;
    if (brightness() < 0) return;
    if (value == brightness())
        return;
    m_target = value;
    m_busy = true;
    emit changed();
    run(this, [root = m_root, display = m_display, value] { return writeDisplay(root, display, value); },
        [this, value](bool success) {
            m_busy = false;
            m_target = -1;
            if (success) {
                m_display.level = value;
                flushBrightness();
            } else {
                m_nextBrightness = -1;
                m_display = {};
                m_externalRead.invalidate();
                emit notice("Could not set display brightness. Check the monitor and permissions.");
            }
            emit changed();
        });
}

void QuickPower::setProfile(const QString &id) {
    if (m_private || m_busy || !m_profiles.contains(id) || m_profile == id)
        return;
    ++m_revision;
    m_busy = true;
    emit changed();
    run(this, [id] { return command("powerprofilesctl", {"set", id}); }, [this, id](bool success) {
        m_busy = false;
        if (success)
            m_profile = id;
        else
            emit notice("Power mode is unavailable. Check power profile permissions.");
        flushBrightness();
        emit changed();
        refresh();
    });
}
