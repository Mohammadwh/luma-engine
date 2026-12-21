#include "WallpaperAudio.h"
#include <QCoreApplication>
#include <QProcess>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace {
constexpr int samples = 2048; // 42.7 ms at 48 kHz
constexpr int frameBytes = 4; // stereo signed 16-bit
constexpr int windowBytes = samples * frameBytes;
constexpr int bands = 64;
using Levels = std::array<double, 2 * bands>;

// Hann window, in-place radix-2 FFT and peak magnitudes. The 4/N factor
// compensates for both the window gain and the omitted negative frequencies.
void analyze(const char *pcm, int channel, Levels &levels) {
    static const auto window = [] {
        std::array<double, samples> w{};
        for (int i = 0; i < samples; ++i)
            w[i] = .5 - .5 * std::cos(2 * std::numbers::pi * i / samples);
        return w;
    }();
    std::array<std::complex<double>, samples> data;
    double mean = 0;
    for (int i = 0; i < samples; ++i) {
        const auto v = qFromLittleEndian<qint16>(pcm + frameBytes * i + 2 * channel) / 32768.;
        data[i] = v;
        mean += v;
    }
    mean /= samples;
    for (int i = 0; i < samples; ++i) data[i] = (data[i] - mean) * window[i];
    for (int i = 1, j = 0; i < samples; ++i) {
        int bit = samples / 2;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }
    for (int span = 2; span <= samples; span *= 2) {
        const auto step = std::polar(1., -2 * std::numbers::pi / span);
        for (int i = 0; i < samples; i += span) {
            std::complex<double> phase = 1;
            for (int j = i; j < i + span / 2; ++j) {
                const auto odd = data[j + span / 2] * phase;
                data[j + span / 2] = data[j] - odd;
                data[j] += odd;
                phase *= step;
            }
        }
    }
    for (int bin = 1; bin < samples / 2; ++bin) {
        auto &band = levels[channel * bands + bin * bands / (samples / 2)];
        band = std::max(band, std::norm(data[bin]));
    }
    for (int i = channel * bands; i < (channel + 1) * bands; ++i)
        levels[i] = std::min(1., std::sqrt(levels[i]) * (4. / samples));
}

QVariantList silence() {
    return QVariantList(2 * bands, QVariant(0.));
}
}

class WallpaperAudio::Monitor final : public QObject {
public:
    explicit Monitor(QObject *parent) : QObject(parent) {
        for (auto *process : {&recorder, &events}) {
            process->setStandardInputFile(QProcess::nullDevice());
            process->setStandardErrorFile(QProcess::nullDevice());
        }
        frames.setInterval(42);
        connect(&frames, &QTimer::timeout, this, &Monitor::tick);
        retry.setSingleShot(true);
        connect(&retry, &QTimer::timeout, this, &Monitor::start);
        connect(&recorder, &QProcess::started, this, &Monitor::watch);
        connect(&recorder, &QProcess::readyReadStandardOutput, this, [this] {
            const auto bytes = recorder.readAllStandardOutput();
            if (listeners.isEmpty() || stopping) return;
            // Keep only the newest window, preserving partial stereo frames.
            pcm += bytes;
            const auto complete = pcm.size() / frameBytes * frameBytes;
            if (complete > windowBytes) pcm.remove(0, complete - windowBytes);
            if (complete >= windowBytes) fresh = true;
        });
        connect(&recorder, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart) unavailable();
        });
        connect(&recorder, &QProcess::finished, this, [this] {
            if (stopping) {
                stopping = false;
                if (!listeners.isEmpty() && !retry.isActive()) retry.start(0);
            } else unavailable();
        });

        // A monitor stream can stay attached to the previous output when the
        // user switches headphones. Reopen it on a default-device change.
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        events.setProcessEnvironment(env);
        connect(&events, &QProcess::finished, this, [this] {
            // A new surface may have started while a previous watcher was
            // still exiting. Reattach only if capture is still requested.
            if (!listeners.isEmpty()) QTimer::singleShot(1000, this, &Monitor::watch);
        });
        connect(&events, &QProcess::readyReadStandardOutput, this, [this] {
            while (events.canReadLine()) {
                if (events.readLine().contains(" on server ") && !listeners.isEmpty()) {
                    stop();
                    retry.start(200);
                    publish(true);
                }
            }
        });
    }

    ~Monitor() override {
        // Only block for child reaping at application shutdown, never when
        // pausing or switching a wallpaper on the GUI thread.
        for (auto *process : {&recorder, &events}) {
            process->disconnect(this);
            if (process->state() == QProcess::NotRunning) continue;
            process->kill();
            process->waitForFinished(500);
        }
    }

    void add(WallpaperAudio *listener) {
        listeners.append(listener);
        if (listeners.size() == 1) start();
    }
    void remove(WallpaperAudio *listener) {
        listeners.removeAll(listener);
        if (!listeners.isEmpty()) return;
        retry.stop();
        events.kill();
        stop();
    }

    bool ready = false;
    QString problem;
    QVariantList values = silence();

private:
    void watch() {
        if (!listeners.isEmpty() && !stopping && recorder.state() == QProcess::Running &&
            events.state() == QProcess::NotRunning)
            events.start("pactl", {"subscribe"}, QIODevice::ReadOnly);
    }

    void start() {
        if (listeners.isEmpty() || stopping || recorder.state() != QProcess::NotRunning) return;
        if (qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {
            problem = "Audio is disabled in private previews.";
            return;
        }
        frames.start();
        // Never omit the device argument or request the default input.
        recorder.start("parec", {"--device=@DEFAULT_MONITOR@", "--client-name=Luma Wallpaper",
            "--raw", "--format=s16le", "--rate=48000", "--channels=2",
            "--channel-map=front-left,front-right", "--latency-msec=35", "--process-time-msec=12"},
            QIODevice::ReadOnly);
    }

    void stop() {
        stopping = recorder.state() != QProcess::NotRunning;
        if (stopping) recorder.kill();
        frames.stop();
        pcm.clear();
        ready = fresh = false;
        problem.clear();
        values = silence();
    }

    void unavailable() {
        stop();
        if (listeners.isEmpty()) return;
        problem = "Playback monitor unavailable. Check PipeWire Pulse and parec.";
        retry.start(3000);
        publish(true);
    }

    void tick() {
        if (!fresh && !ready) return;
        Levels levels{};
        const bool first = !ready;
        if (fresh) {
            if (std::any_of(pcm.cbegin(), pcm.cbegin() + windowBytes, [](char v) { return v != 0; })) {
                analyze(pcm.constData(), 0, levels);
                analyze(pcm.constData(), 1, levels);
            }
            fresh = false;
            ready = true;
            problem.clear();
        }
        // Fast attack and slower release. A suspended sink may stop sending
        // samples altogether, in which case the bars still decay to zero.
        for (int i = 0; i < 2 * bands; ++i) {
            const auto previous = values.at(i).toDouble();
            const auto v = std::lerp(previous, levels[i], levels[i] > previous ? .88 : .28);
            values[i] = v < .0001 ? 0. : v;
        }
        publish(first);
    }

    void publish(bool status) {
        // A QML handler can deactivate or destroy any surface during delivery.
        const auto snapshot = listeners;
        for (const auto &item : snapshot) {
            if (status && item && item->active()) emit item->statusChanged();
            if (item && item->active()) emit item->spectrumChanged();
        }
    }

    QList<QPointer<WallpaperAudio>> listeners;
    QProcess recorder, events;
    QTimer frames, retry;
    QByteArray pcm;
    bool fresh = false, stopping = false;
};

WallpaperAudio::WallpaperAudio(QObject *parent) : QObject(parent) {}

WallpaperAudio::~WallpaperAudio() {
    if (monitor) monitor->remove(this);
}

bool WallpaperAudio::active() const { return !monitor.isNull(); }
bool WallpaperAudio::available() const { return monitor && monitor->ready; }
QString WallpaperAudio::error() const { return monitor ? monitor->problem : QString(); }
QVariantList WallpaperAudio::spectrum() const { return monitor ? monitor->values : silence(); }

void WallpaperAudio::setActive(bool enabled) {
    if (enabled == active()) return;
    if (enabled) {
        static QPointer<Monitor> shared;
        if (!shared) shared = new Monitor(QCoreApplication::instance());
        monitor = shared;
        monitor->add(this);
    } else {
        monitor->remove(this);
        monitor.clear();
    }
    emit activeChanged();
    emit statusChanged();
    emit spectrumChanged();
}
