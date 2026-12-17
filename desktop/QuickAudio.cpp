#include "QuickAudio.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <utility>

namespace {
QString label(QString value) {
    static const QRegularExpression controls("[\\p{Cc}\\p{Cf}\\x{2028}\\x{2029}]");
    return value.left(160).remove(controls).simplified();
}

QString icon(const QJsonObject &sink) {
    const auto properties = sink.value("properties").toObject();
    const auto hint = (sink.value("name").toString() + " " + sink.value("active_port").toString()
                       + " " + properties.value("device.icon_name").toString() + " "
                       + properties.value("device.form_factor").toString()).toLower();
    if (hint.contains("bluez") || hint.contains("bluetooth"))
        return "bluetooth";
    if (hint.contains("headphone") || hint.contains("headset"))
        return "headphones";
    if (hint.contains("hdmi") || hint.contains("displayport"))
        return "monitor";
    return "speaker";
}

// PulseAudio stores a volume per channel, with 65536 at 100%.
int level(const QJsonObject &device) {
    const auto channels = device.value("volume").toObject();
    qint64 peak = -1;
    for (const auto &channel : channels)
        peak = qMax(peak, channel.toObject().value("value").toInteger(-1));
    return peak < 0 ? -1 : qRound(qMin<qint64>(peak, 65536) * 100.0 / 65536);
}

QVariantList devicesFrom(const QByteArray &data, const QString &current, bool input) {
    QVariantList result;
    QSet<QString> seen;
    static const QRegularExpression validName("\\A[a-zA-Z0-9_][a-zA-Z0-9_.:-]{0,254}\\z");
    const auto items = QJsonDocument::fromJson(data).array();
    for (const auto &item : items) {
        const auto sink = item.toObject();
        const auto id = sink.value("name").toString();
        if (!validName.match(id).hasMatch() || seen.contains(id))
            continue;
        // Monitor sources capture playback. Never list them as microphones.
        if (input && (id.endsWith(".monitor", Qt::CaseInsensitive)
                      || sink.value("properties").toObject().value("device.class") == "monitor"
                      || sink.value("monitor_of_sink").toInteger(-1) >= 0))
            continue;
        seen.insert(id);
        auto description = label(sink.value("description").toString());
        if (description.isEmpty())
            description = id;
        result << QVariantMap{{"id", id}, {"name", description}, {"active", id == current},
                              {"icon", input ? "mic" : icon(sink)}, {"volume", level(sink)}};
    }
    return result;
}

QVariantList streamsFrom(const QByteArray &data) {
    QVariantList result;
    QSet<qint64> seen;
    const auto items = QJsonDocument::fromJson(data).array();
    for (const auto &item : items) {
        const auto stream = item.toObject();
        const auto id = stream.value("index").toInteger(-1);
        if (id < 0 || id >= 0xffffffffLL || seen.contains(id) || !stream.value("mute").isBool())
            continue;
        const int volume = level(stream);
        if (volume < 0)
            continue;
        const auto properties = stream.value("properties").toObject();
        // Do not display media titles, URLs or the process command line.
        auto name = label(properties.value("application.name").toString());
        if (name.isEmpty())
            name = label(properties.value("application.process.binary").toString());
        if (name.isEmpty())
            name = "Audio stream " + QString::number(id);
        seen.insert(id);
        result << QVariantMap{{"id", QString::number(id)}, {"name", name}, {"volume", volume},
                              {"muted", stream.value("mute").toBool()}};
    }
    return result;
}

bool containsId(const QVariantList &rows, const QString &id) {
    for (const auto &row : rows)
        if (row.toMap().value("id").toString() == id)
            return true;
    return false;
}
} // namespace

QuickAudio::QuickAudio(QObject *parent)
    : QObject(parent), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {}

void QuickAudio::run(const QString &tool, const QStringList &arguments, Reply reply) {
    auto *process = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C.UTF-8");
    process->setProcessEnvironment(env);
    process->setStandardInputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    constexpr int limit = 1024 * 1024;
    const auto done = [process, reply](bool ok) {
        process->deleteLater();
        const bool valid = ok && process->bytesAvailable() <= limit;
        reply(valid, valid ? process->readAllStandardOutput() : QByteArray());
    };
    connect(process, &QProcess::readyReadStandardOutput, this, [process] {
        if (process->bytesAvailable() > limit)
            process->kill();
    });
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            done(false);
    });
    connect(process, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(code == 0 && status == QProcess::NormalExit);
    });
    QTimer::singleShot(3000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    process->start(tool, arguments);
}

void QuickAudio::refresh() {
    if (m_private || m_busy || m_pending)
        return;
    // Publish one snapshot so a new output list never uses a stale default.
    m_pending = 6;
    auto read = [this](QByteArray *destination) {
        return [this, destination, generation = m_generation](bool, const QByteArray &data) {
            if (generation != m_generation)
                return;
            *destination = data;
            if (--m_pending == 0)
                update();
        };
    };
    run("pactl", {"-f", "json", "list", "sinks"}, read(&m_sinks));
    run("pactl", {"get-default-sink"}, read(&m_default));
    run("pactl", {"-f", "json", "list", "sink-inputs"}, read(&m_inputs));
    run("pactl", {"-f", "json", "list", "sources"}, read(&m_sources));
    run("pactl", {"get-default-source"}, read(&m_source));
    // Some PipeWire sessions have a valid PulseAudio default source but no
    // WirePlumber default source ID. Use the same provider for read and write.
    run("wpctl", {"get-volume", "@DEFAULT_AUDIO_SOURCE@"},
        [this, generation = m_generation, done = read(&m_mic)](bool ok, const QByteArray &data) {
            if (generation != m_generation)
                return;
            if (ok && data.trimmed().startsWith("Volume:"))
                done(true, data);
            else
                run("pactl", {"get-source-mute", "@DEFAULT_SOURCE@"}, done);
        });
}

void QuickAudio::update() {
    QString name;
    const auto outputs = devicesFrom(m_sinks, QString::fromUtf8(m_default.trimmed()), false);
    for (const auto &row : outputs)
        if (row.toMap().value("active").toBool()) name = row.toMap().value("name").toString();
    const auto microphones = devicesFrom(m_sources, QString::fromUtf8(m_source.trimmed()), true);
    int volume = -1;
    for (const auto &row : microphones)
        if (row.toMap().value("active").toBool()) volume = row.toMap().value("volume").toInt();
    const auto streams = streamsFrom(m_inputs);
    const auto source = m_source.trimmed();
    const auto mic = m_mic.trimmed();
    const bool monitor = source.toLower().endsWith(".monitor") || source == "@DEFAULT_MONITOR@";
    m_usePactlMic = !source.isEmpty() && !monitor && (mic == "Mute: yes" || mic == "Mute: no");
    const bool available = !monitor && (m_usePactlMic || mic.startsWith("Volume:"));
    const bool muted = available && (m_usePactlMic ? mic == "Mute: yes" : mic.contains("[MUTED]"));
    m_inputs.clear();
    m_sources.clear();
    m_sinks.clear();
    if (outputs == m_outputs && streams == m_streams && name == m_outputName &&
        microphones == m_microphones && volume == m_inputVolume &&
        available == m_micAvailable && muted == m_micMuted)
        return;
    m_outputs = outputs;
    m_microphones = microphones;
    m_inputVolume = volume;
    m_outputName = name;
    m_streams = streams;
    m_micAvailable = available;
    m_micMuted = muted;
    emit changed();
}

void QuickAudio::apply(const QString &tool, const QStringList &arguments) {
    if (m_private || m_busy)
        return;
    // In-flight polls must not roll the panel back after a click.
    ++m_generation;
    m_pending = 0;
    m_busy = true;
    emit changed();
    run(tool, arguments, [this, selecting = arguments.first() == "set-default-sink"]
        (bool ok, const QByteArray &) {
        m_busy = false;
        if (!ok)
            emit notice("Could not change audio settings. Check the device or app.");
        else if (selecting)
            emit outputSelected();
        emit changed();
        refresh();
    });
}

void QuickAudio::selectOutput(const QString &id) {
    if (containsId(m_outputs, id))
        apply("pactl", {"set-default-sink", id});
}

void QuickAudio::selectInput(const QString &id) {
    if (containsId(m_microphones, id))
        apply("pactl", {"set-default-source", id});
}

void QuickAudio::setInputVolume(int volume) {
    if (m_inputVolume < 0) return;
    for (const auto &row : std::as_const(m_microphones)) {
        if (!row.toMap().value("active").toBool()) continue;
        apply("pactl", {"set-source-volume", row.toMap().value("id").toString(),
                        QString::number(qBound(0, volume, 100)) + "%"});
        break;
    }
}

void QuickAudio::toggleMic() {
    if (!m_micAvailable)
        return;
    if (m_usePactlMic)
        apply("pactl", {"set-source-mute", "@DEFAULT_SOURCE@", "toggle"});
    else
        apply("wpctl", {"set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle"});
}

void QuickAudio::setStreamVolume(const QString &id, int volume) {
    if (containsId(m_streams, id))
        apply("pactl", {"set-sink-input-volume", id, QString::number(qBound(0, volume, 100)) + "%"});
}

void QuickAudio::toggleStreamMute(const QString &id) {
    if (containsId(m_streams, id))
        apply("pactl", {"set-sink-input-mute", id, "toggle"});
}
