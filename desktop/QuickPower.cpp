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

// Compositor settings include the DRM card, Qt's screen names usually don't.
// Only accept a bare name if it identifies one connector unambiguously.
QString connectorName(const QString &root, const QString &name) {
    static const QRegularExpression full(R"(^card[0-9]+-)");
    if (full.match(name).hasMatch()) return name;
    const auto matches = QDir(root + "/drm").entryList({"card*-" + name},
        QDir::Dirs | QDir::NoDotAndDotDot);
    return matches.size() == 1 ? matches.first() : QString();
}

bool panel(const QString &name) {
    static const QRegularExpression internal(R"(^card[0-9]+-(eDP|LVDS|DSI)-[0-9]+$)",
                                             QRegularExpression::CaseInsensitiveOption);
    return internal.match(name).hasMatch();
}

bool connected(const QString &root, const QString &name) {
    const QString path = root + "/drm/" + name + "/";
    return read(path + "enabled") == "enabled" && read(path + "status") == "connected";
}

// Revalidate the connector, EDID and DDC route on each write. Never use
// ddcutil's default display when a second monitor might be affected.
QByteArray activeMonitor(const QString &root, const QString &requested, QStringList &selector) {
    const QDir drm(root + "/drm");
    QStringList active;
    QStringList connectedOutputs;
    for (const auto &name : drm.entryList({"card*-*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (read(drm.filePath(name) + "/status") != "connected") continue;
        connectedOutputs.append(name);
        if (read(drm.filePath(name) + "/enabled") == "enabled") active.append(name);
    }
    const auto name = requested.isEmpty() ? active.value(0) : requested;
    if (!active.contains(name)) return {};
    const auto path = drm.filePath(name) + "/";
    auto device = QFileInfo(QFileInfo(path + "ddc").canonicalFilePath()).fileName();
    if (device.isEmpty()) {
        const auto children = QDir(path).entryList({"i2c-*"}, QDir::Dirs);
        if (children.size() == 1) device = children.first();
    }
    static const QRegularExpression bus(R"(^i2c-([0-9]+)$)");
    const auto match = bus.match(device);
    auto edidFor = [&drm](const QString &port) {
        QFile edid(drm.filePath(port) + "/edid");
        return edid.open(QIODevice::ReadOnly) ? edid.read(4096) : QByteArray();
    };
    const auto edid = edidFor(name);
    if (match.hasMatch()) {
        selector = QStringList{"--bus", match.captured(1)};
    } else if (connectedOutputs.size() == 1) {
        selector = QStringList{"--display", "1"};
    } else {
        // Some drivers expose no I²C symlink. ddcutil can select a
        // monitor by its raw EDID base block if it is unique.
        const auto block = edid.left(128);
        if (block.size() != 128) return {};
        for (const auto &other : connectedOutputs) {
            if (other == name) continue;
            const auto otherBlock = edidFor(other).left(128);
            if (otherBlock.size() < 128 || otherBlock == block) return {};
        }
        selector = QStringList{"--edid", QString::fromLatin1(block.toHex())};
    }
    return name.toUtf8() + '\0' + edid;
}
} // namespace

QuickPower::QuickPower(QObject *parent)
    : QObject(parent), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {}

// Each target has its own read cache, drag queue and in-flight command.
// Changing monitors while a command finishes cannot redirect that command.
QuickPower *QuickPower::forOutput(const QString &name) {
    if (name.isEmpty()) return this;
    if (!m_output.isEmpty()) return nullptr;
    static const QRegularExpression allowed(R"(^[A-Za-z0-9_.-]{1,80}$)");
    if (!allowed.match(name).hasMatch()) return nullptr;
    const auto connector = connectorName(m_root, name);
    if (connector.isEmpty()) return nullptr;
    if (auto *existing = m_outputs.value(connector)) return existing;
    if (m_outputs.size() >= 32) return nullptr;
    auto *target = new QuickPower(this);
    target->m_root = m_root;
    target->m_output = connector;
    connect(target, &QuickPower::notice, this, &QuickPower::notice);
    m_outputs.insert(connector, target);
    return target;
}

QuickPower::Display QuickPower::readDisplay(const QString &root, const QString &outputName) {
    Display display;
    QString output;
    display.output = outputName;
    if (!outputName.isEmpty() && !connected(root, outputName)) return display;
    if ((outputName.isEmpty() || panel(outputName)) && hasBacklight(root)) {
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
    display.connector = activeMonitor(root, outputName, display.selector);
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
        return (current.output.isEmpty() || (panel(current.output) && connected(root, current.output))) &&
               hasBacklight(root) &&
               command("brightnessctl", {"-c", "backlight", "set", QString::number(value) + "%"});
    QStringList selector;
    if ((current.output.isEmpty() && hasBacklight(root)) || activeMonitor(root, current.output, selector) != current.connector || selector != current.selector)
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
        (m_externalRead.isValid() && m_externalRead.elapsed() < 15000 && (!m_output.isEmpty() || !hasBacklight(m_root))))
        return;
    m_reading = true;
    emit changed();
    run(this, [root = m_root, name = m_output] { return readDisplay(root, name); }, [this](const Display &data) {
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
