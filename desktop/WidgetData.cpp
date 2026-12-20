#include "WidgetData.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QStorageInfo>
#include <QDirIterator>
#include <QDateTime>
#include <QTimeZone>
#include <time.h>
#include <QStandardPaths>
#include <algorithm>
#include <QtEndian>

namespace {
constexpr int bands = 32;
constexpr auto busName = "org.freedesktop.DBus";
constexpr auto playerInterface = "org.mpris.MediaPlayer2.Player";

QVariantMap dictionary(const QVariant &v) {
    if (v.metaType() != QMetaType::fromType<QDBusArgument>())
        return v.toMap();
    const auto arg = v.value<QDBusArgument>();
    return arg.currentSignature() == "a{sv}" ? qdbus_cast<QVariantMap>(arg) : QVariantMap{};
}
}

WidgetData::WidgetData(QObject *parent) : QObject(parent) {
    connect(&screenTimer, &QTimer::timeout, this, &WidgetData::pollSession);
    connect(&systemTimer, &QTimer::timeout, this, &WidgetData::sampleSystem);
    connect(&mediaTimer, &QTimer::timeout, this, &WidgetData::pollPlayers);
    monitor.setStandardErrorFile(QProcess::nullDevice());
    monitor.setStandardInputFile(QProcess::nullDevice());
    connect(&waveTimer,&QTimer::timeout,this,&WidgetData::readWave);
    retry.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, &WidgetData::startAudio);
    visualizer.setStandardErrorFile(QProcess::nullDevice());
    visualizer.setStandardInputFile(QProcess::nullDevice());
    connect(&visualizer, &QProcess::readyReadStandardOutput, this, [this] {
        const auto bytes = visualizer.readAllStandardOutput();
        if (audioUsers) readAudio(bytes);
    });
    connect(&visualizer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (audioUsers && error == QProcess::FailedToStart) resetAudio("CAVA unavailable");
    });
    connect(&visualizer, &QProcess::finished, this, [this] {
        scratch.reset();
        if (!audioUsers) return;
        // Builds without the PipeWire backend can use the PulseAudio bridge.
        const bool noFrame = bars.isEmpty() && !pulse;
        pulse = !pulse;
        resetAudio("Output unavailable");
        retry.start(noFrame ? 200 : 15000);
    });
}

WidgetData::~WidgetData() {
    waveTimer.stop();
    if (monitor.state()!=QProcess::NotRunning) { monitor.kill(); monitor.waitForFinished(250); }
    if (visualizer.state() != QProcess::NotRunning) {
        audioUsers = 0;
        visualizer.kill();
        visualizer.waitForFinished(200);
    }
}

void WidgetData::watch(const QString &kind, bool enabled) {
    auto update = [enabled](int &count) {
        const int before = count;
        count = enabled ? count + 1 : qMax(0, count - 1);
        return (before > 0) != (count > 0);
    };
    if (kind == "system" && update(systemUsers)) {
        if (enabled) {
            sampleSystem();
            systemTimer.start(1500);
        } else {
            systemTimer.stop();
            previousIdle = previousTotal = 0;
        }
    } else if (kind == "screen" && update(screenUsers)) {
        if (enabled) {
            screenClock.start();
            pollSession();
            screenTimer.start(10000);
        } else {
            ++sessionPoll;
            screenTimer.stop();
            screenClock.invalidate();
        }
    } else if (kind == "media" && update(mediaUsers)) {
        if (enabled) {
            pollPlayers();
            mediaTimer.start(2400);
        } else {
            ++mediaPoll;
            mediaTimer.stop();
            setTrack({});
        }
    } else if (kind == "waveform" && update(waveUsers)) {
        if (enabled) readWave();
        else {
            waveTimer.stop();
            monitor.kill();
            samples.clear();
            points.clear();
            emit waveChanged();
        }
    } else if (kind == "spectrum" && update(audioUsers)) {
        if (enabled) {
            pulse = false;
            startAudio();
        } else {
            retry.stop();
            visualizer.kill();
            resetAudio({});
        }
    }
}

// Only the default playback monitor. Never fall back to a microphone.
void WidgetData::readWave() {
    if (!waveUsers) return;
    if (monitor.state()==QProcess::NotRunning) {
        if (!points.isEmpty()) { points.clear(); emit waveChanged(); }
        samples.clear();
        monitor.start("/usr/bin/parec",{"--device=@DEFAULT_MONITOR@","--format=s16le","--rate=16000",
            "--channels=1","--latency-msec=30","--raw"},QIODevice::ReadOnly);
        waveTimer.start(250);
        return;
    }
    waveTimer.setInterval(33);
    samples.append(monitor.readAllStandardOutput());
    constexpr int frame=64*8*2;
    const int end = samples.size() & ~1;
    if (end<frame) return;
    int peak=0, values[64]={};
    for (int i=0;i<64;++i) {
        for (int j=0;j<8;++j) {
            const int x=qFromLittleEndian<qint16>(samples.constData()+end-frame+16*i+2*j);
            if (qAbs(x)>qAbs(values[i])) values[i]=x;
            peak=qMax(peak,qAbs(x));
        }
    }
    samples.remove(0,end);
    QVariantList next;
    if (peak>8) {
        next.reserve(64);
        for (int v:values) next.append(v/double(qMax(peak,500)));
    }
    if (points!=next) { points=next; emit waveChanged(); }
}

int WidgetData::localMailCount() const {
    const auto inbox = QDir::homePath()+"/Maildir/new";
    if (!QDir(inbox).isReadable()) return -1;
    QDirIterator entries(inbox,QDir::Files | QDir::NoSymLinks);
    int count=0;
    while (count<1000 && entries.hasNext()) { entries.next(); ++count; }
    return count;
}

void WidgetData::sampleSystem() {
    int nextCpu = -1, nextRam = -1;
    QFile stat("/proc/stat");
    if (stat.open(QIODevice::ReadOnly)) {
        const auto row = stat.readLine(512).simplified().split(' ');
        if (row.size() >= 9 && row[0] == "cpu") {
            quint64 total = 0;
            // Guest ticks are already included in the first two counters.
            for (int i = 1; i <= 8; ++i) total += row[i].toULongLong();
            const quint64 idle = row[4].toULongLong() + row[5].toULongLong();
            if (previousTotal && total > previousTotal && idle >= previousIdle) {
                const double busy = 1. - double(idle - previousIdle) / double(total - previousTotal);
                nextCpu = std::clamp(qRound(100 * busy), 0, 100);
            }
            previousTotal = total;
            previousIdle = idle;
        }
    }
    QFile mem("/proc/meminfo");
    if (mem.open(QIODevice::ReadOnly)) {
        quint64 total = 0;
        for (const auto &line : mem.read(8192).split('\n')) {
            if (line.startsWith("MemTotal:")) total = line.simplified().split(' ').value(1).toULongLong();
            if (total && line.startsWith("MemAvailable:")) {
                const auto free = line.simplified().split(' ').value(1).toULongLong();
                nextRam = std::clamp(qRound(100. * (1. - double(free) / total)), 0, 100);
                break;
            }
        }
    }
    QStorageInfo disk(QDir::homePath());
    const int used = disk.isReady() && disk.bytesTotal()>0 ?
        std::clamp(qRound(100.*(1.-double(disk.bytesAvailable())/disk.bytesTotal())),0,100) : -1;
    int hottest = -1;
    QDir sensors("/sys/class/hwmon");
    for (const auto &folder : sensors.entryList({"hwmon*"}, QDir::Dirs)) {
        QDir sensor(sensors.filePath(folder));
        QFile name(sensor.filePath("name"));
        if (!name.open(QIODevice::ReadOnly)) continue;
        const auto chip = name.readLine().trimmed();
        if (chip!="coretemp" && chip!="k10temp" && chip!="zenpower" && chip!="cpu_thermal") continue;
        for (const auto &file : sensor.entryList({"temp*_input"}, QDir::Files)) {
            QFile input(sensor.filePath(file));
            if (!input.open(QIODevice::ReadOnly)) continue;
            bool ok;
            const auto temp = input.readLine().trimmed().toInt(&ok);
            if (ok && temp>0 && temp<150000) hottest=qMax(hottest,qRound(temp/1000.));
        }
    }
    if (cpuPercent == nextCpu && memoryPercent == nextRam && used==diskPercent && hottest==degrees) return;
    diskPercent = used;
    degrees = hottest;
    cpuPercent = nextCpu;
    memoryPercent = nextRam;
    emit systemChanged();
}

void WidgetData::resetAudio(const QString &message) {
    bars.clear();
    partial.clear();
    status = message;
    emit audioChanged();
}

void WidgetData::startAudio() {
    if (!audioUsers || visualizer.state() != QProcess::NotRunning) return;
    const auto executable = QStandardPaths::findExecutable("cava");
    if (executable.isEmpty()) {
        resetAudio("Install CAVA");
        return;
    }
    // Only the output monitor. CAVA sends frequency levels over stdout, no
    // samples or audio files. Isolate configuration from the user's own CAVA.
    scratch = std::make_unique<QTemporaryDir>();
    if (!scratch->isValid()) {
        resetAudio("Output unavailable");
        return;
    }
    const QByteArray config = QByteArray("[general]\nframerate = 30\nbars = ") + QByteArray::number(bands)
        + "\n[input]\nmethod = " + (pulse ? "pulse" : "pipewire") + "\nsource = auto\n"
          "[output]\nmethod = raw\nraw_target = /dev/stdout\nchannels = mono\n"
          "data_format = ascii\nascii_max_range = 100\nbar_delimiter = 59\nframe_delimiter = 10\n";
    QFile file(scratch->filePath("spectrum.conf"));
    if (!file.open(QIODevice::WriteOnly) || file.write(config) != config.size() || !file.flush()) {
        resetAudio("Output unavailable");
        return;
    }
    file.close();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("XDG_CONFIG_HOME", scratch->path());
    visualizer.setProcessEnvironment(env);
    resetAudio("Connecting");
    visualizer.start(executable, {"-p", file.fileName()}, QIODevice::ReadOnly);
}

void WidgetData::readAudio(const QByteArray &bytes) {
    // Frames may arrive split across reads. Coalesce to the newest complete
    // frame after a busy event loop and cap retained partial input.
    partial.append(bytes);
    const auto end = partial.lastIndexOf('\n');
    if (end < 0) {
        if (partial.size() > 1024) partial.clear();
        return;
    }
    const auto start = end ? partial.lastIndexOf('\n', end - 1) + 1 : 0;
    auto last = partial.mid(start, end - start).trimmed();
    partial.remove(0, end + 1);
    if (partial.size() > 1024) partial.clear();
    if (last.size() > 1024) return;
    if (last.endsWith(';')) last.chop(1);
    const auto fields = last.split(';');
    if (fields.size() != bands) return;
    QVariantList values;
    values.reserve(bands);
    for (const auto &value : fields) {
        bool ok;
        const int level = value.toInt(&ok);
        if (!ok || level < 0 || level > 100) return;
        values.append(level);
    }
    if (bars == values) return;
    status.clear();
    bars = std::move(values);
    emit audioChanged();
}

void WidgetData::setTrack(const QVariantMap &player, const QString &owner) {
    const auto metadata = dictionary(player.value("Metadata"));
    const auto nextTrack = metadata.value("xesam:title").toString().left(256).simplified();
    const auto nextArtist = metadata.value("xesam:artist").toStringList().mid(0, 4).join(", ").left(256).simplified();
    const bool nextActive = player.value("PlaybackStatus").toString() == "Playing";
    QStringList allowed;
    if (owner.startsWith(':') && player.value("CanControl").toBool()) {
        if (player.value("CanGoPrevious").toBool()) allowed << "Previous";
        if (player.value(nextActive ? "CanPause" : "CanPlay").toBool()) allowed << "PlayPause";
        if (player.value("CanGoNext").toBool()) allowed << "Next";
    }
    playerOwner = owner;
    if (nextTrack == track && nextArtist == performer && active == nextActive && actions == allowed) return;
    actions = allowed;
    track = nextTrack;
    performer = nextArtist;
    active = nextActive;
    emit mediaChanged();
}

void WidgetData::mediaCommand(const QString &command) {
    // Pin commands to the unique D-Bus sender of the selected GetAll reply.
    // An app taking over the same well-known name must not receive the click.
    if (!mediaUsers || !actions.contains(command)) return;
    auto request = QDBusMessage::createMethodCall(playerOwner, "/org/mpris/MediaPlayer2", playerInterface, command);
    request.setAutoStartService(false);
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 1500), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this,call,owner = playerOwner] {
        call->deleteLater();
        if (!mediaUsers || playerOwner != owner) return;
        if (call->isError()) emit mediaFailed();
        pollPlayers();
    });
}

void WidgetData::pollPlayers() {
    // Only inspect already-running MPRIS services. Never launch a player or
    // load remote cover URLs from track metadata.
    const auto serial = ++mediaPoll;
    const auto bus = QDBusConnection::sessionBus();
    const auto names = QDBusMessage::createMethodCall(busName, "/org/freedesktop/DBus", busName, "ListNames");
    auto *query = new QDBusPendingCallWatcher(bus.asyncCall(names, 800), this);
    connect(query, &QDBusPendingCallWatcher::finished, this, [this, query, serial, bus] {
        query->deleteLater();
        if (serial != mediaPoll) return;
        const QDBusPendingReply<QStringList> reply = *query;
        QStringList players;
        if (!reply.isError()) {
            for (const auto &name : reply.value())
                if (name.startsWith("org.mpris.MediaPlayer2.") && players.size() < 12) players << name;
        }
        if (players.isEmpty()) {
            setTrack({});
            return;
        }
        struct Batch { int pending = 0, rank = 0; QVariantMap best; QString owner; };
        auto batch = std::make_shared<Batch>();
        batch->pending = players.size();
        for (const auto &player : players) {
            auto request = QDBusMessage::createMethodCall(player, "/org/mpris/MediaPlayer2",
                                                          "org.freedesktop.DBus.Properties", "GetAll");
            request.setAutoStartService(false);
            request << QString(playerInterface);
            auto *call = new QDBusPendingCallWatcher(bus.asyncCall(request, 850), this);
            connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, serial, batch] {
                call->deleteLater();
                if (serial != mediaPoll) return;
                const QDBusPendingReply<QVariantMap> result = *call;
                const auto data = result.isError() ? QVariantMap{} : result.value();
                const auto state = data.value("PlaybackStatus").toString();
                const auto owner = call->reply().service();
                const int rank = state == "Playing" ? 2 : state == "Paused" ? 1 : 0;
                if (rank > batch->rank || (rank && rank == batch->rank && owner == playerOwner)) {
                    batch->rank = rank;
                    batch->best = data;
                    batch->owner = owner;
                }
                if (--batch->pending == 0) setTrack(batch->best,batch->owner);
            });
        }
    });
}

QStringList WidgetData::zones() const {
    // Limit user choices to identifiers in this system's time-zone database.
    static const QStringList list = [] {
        QStringList result{"UTC"};
        for (const auto &name : QTimeZone::availableTimeZoneIds())
            if (name.contains('/') && name.size() <= 100) result << QString::fromLatin1(name);
        return result;
    }();
    return list;
}

QVariantMap WidgetData::worldTime(const QString &zone, bool twelveHour) const {
    const QString id = zones().contains(zone) ? zone : QStringLiteral("UTC");
    const auto now = QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone(id.toLatin1()));
    const int minutes = now.offsetFromUtc() / 60;
    const auto offset = QStringLiteral("UTC%1%2:%3")
        .arg(minutes < 0 ? "-" : "+")
        .arg(qAbs(minutes) / 60, 2, 10, QLatin1Char('0'))
        .arg(qAbs(minutes) % 60, 2, 10, QLatin1Char('0'));
    return {{"city", id.section('/', -1).replace('_',' ')},
            {"time", now.toString(twelveHour ? "h:mm AP" : "HH:mm")},
            {"date", now.date().toString("ddd, d MMM")}, {"offset", offset}};
}

qint64 WidgetData::uptimeSeconds() const {
    timespec stamp{};
    return clock_gettime(CLOCK_BOOTTIME, &stamp) == 0 ? stamp.tv_sec : -1;
}

bool WidgetData::refreshDue() {
    // Multiple identical cards and monitors share the existing quick controls.
    if (lastRefresh.isValid() && lastRefresh.elapsed() < 8500) return false;
    lastRefresh.start();
    return true;
}

void WidgetData::pollSession() {
    // Track aggregate time while the card is on the desktop, without reading
    // input events, application names or window titles. CLOCK_MONOTONIC
    // excludes suspend. Some compositors do not publish an idle hint.
    const auto serial = ++sessionPoll;
    auto request = QDBusMessage::createMethodCall("org.freedesktop.login1",
        "/org/freedesktop/login1/session/self", "org.freedesktop.DBus.Properties", "GetAll");
    request.setAutoStartService(false);
    request << QStringLiteral("org.freedesktop.login1.Session");
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 900), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, serial, call] {
        call->deleteLater();
        if (serial != sessionPoll || !screenUsers) return;
        const QDBusPendingReply<QVariantMap> result = *call;
        recordInterval(result.isError() ? QVariantMap{} : result.value(), screenClock.restart());
    });
}

void WidgetData::recordInterval(const QVariantMap &state, qint64 milliseconds) {
    const bool paused = !state.value("Active",true).toBool() ||
        state.value("IdleHint").toBool() || state.value("LockedHint").toBool();
    if (!paused && milliseconds > 0) activeMs += milliseconds;
    activeLabel = paused ? "Paused · idle or locked" :
        state.isEmpty() ? "Session · idle included" : "Session · sleep excluded";
    emit screenChanged();
}
