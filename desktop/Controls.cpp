#include "Controls.h"
#include "Notifications.h"
#include "Terminal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <cmath>
#include <utility>

namespace {
QString executable(const QString &name) { return QStandardPaths::findExecutable(name); }

// Only expose explicit desktop utilities. No caller-provided program, arguments or shell string.
QStringList command(const QString &tool) {
    if (tool == "effects-toggle") return {"easyeffects","--bypass-toggle"};
    if (tool == "effects") return {"easyeffects"};
    if (tool == "inbox") return {"xdg-open","mailto:"};
    if (tool == "network") {
        if (!executable("nmtui-connect").isEmpty() && !executable("kitty").isEmpty())
            return {"kitty", "-e", "nmtui-connect"};
        return {"nm-connection-editor"};
    }
    if (tool == "audio")
        return {"pavucontrol"};
    if (tool == "bluetooth")
        return {"blueman-manager"};
    if (tool == "terminal")
        return {Terminal::program()};
    return {};
}

} // namespace

Controls::Controls(QObject *parent)
    : QObject(parent), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {
    auto bind = [this]<typename T>(T *source) {
        connect(source, &T::changed, this, &Controls::changed);
        connect(source, &T::notice, this, &Controls::notify);
    };
    bind(m_wireless);
    bind(m_blue);
    bind(m_audio);
    bind(m_energy);
    connect(m_audio, &QuickAudio::outputSelected, this, &Controls::refresh);
    m_clear.setSingleShot(true);
    connect(&m_clear, &QTimer::timeout, this, [this] {
        m_message.clear();
        emit changed();
    });
    QTimer::singleShot(0, this, &Controls::refresh);
}

QVariantMap Controls::systemInfo() const {
    return {{"user", m_private ? QString() : qEnvironmentVariable("USER")},
            {"home", m_private ? QString() : QDir::homePath()},
            {"system", QSysInfo::prettyProductName()},
            {"kernel", QSysInfo::kernelVersion()},
            {"qt", QString::fromLatin1(qVersion())},
            {"version", QCoreApplication::applicationVersion()}};
}

void Controls::request(const QString &key, const QString &program, const QStringList &args,
                       Reply callback) {
    if (m_private || m_pending.contains(key))
        return;
    const auto path = executable(program);
    if (path.isEmpty()) {
        callback(false, {});
        emit changed();
        return;
    }
    m_pending.insert(key);
    auto *p = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    p->setProcessEnvironment(env);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());
    auto finish = [this, p, key, callback](bool ok) {
        m_pending.remove(key);
        const auto data = p->readAllStandardOutput();
        p->deleteLater();
        callback(ok && data.size() < 131072, QString::fromUtf8(data));
        emit changed();
    };
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false);
    });
    connect(p, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QTimer::singleShot(3000, p, [p] {
        if (p->state() != QProcess::NotRunning)
            p->kill();
    });
    p->start(path, args);
}

void Controls::useNotifications(Notifications *service) {
    m_notifications = service;
    m_focusTool = "luma";
    m_focus = service->dnd();
    connect(service, &Notifications::changed, this, [this] {
        if (m_focus != m_notifications->dnd()) {
            m_focus = m_notifications->dnd();
            emit changed();
        }
    });
    emit changed();
}

void Controls::refresh() {
    if (m_private || busy())
        return;
    m_wireless->refresh();
    m_blue->refresh();
    m_energy->refresh();
    m_audio->refresh();
    if (!m_pending.contains("write-volume"))
        request("volume", "wpctl", {"get-volume", "@DEFAULT_AUDIO_SINK@"},
                [this, revision=m_volumeRevision](bool ok, const QString &data) {
            if (revision != m_volumeRevision) return;
            static const QRegularExpression volume("Volume:\\s+([0-9]+(?:\\.[0-9]+)?)");
            const auto m = volume.match(data);
            m_volume = ok && m.hasMatch() ? qRound(qBound(0., m.captured(1).toDouble(), 10.) * 100) : -1;
            m_muted = m_volume >= 0 && data.contains("[MUTED]");
        });
    if (QFileInfo("/dev/rfkill").isWritable()) {
        request("airplane", "rfkill", {"-J", "-o", "ID,TYPE,SOFT"},
                [this](bool ok, const QString &data) {
                    const auto radios =
                        QJsonDocument::fromJson(data.toUtf8()).object()["rfkilldevices"].toArray();
                    m_hasAirplane = ok && !radios.isEmpty();
                    m_airplane = m_hasAirplane;
                    for (const auto &radio : radios) {
                        const auto state = radio.toObject()["soft"].toString();
                        if (state != "blocked")
                            m_airplane = false;
                        if (state != "blocked" && state != "unblocked")
                            m_hasAirplane = false;
                    }
                });
    }
    if (m_notifications)
        return;
    if (!executable("dunstctl").isEmpty())
        request("focus", "dunstctl", {"is-paused"}, [this](bool ok, const QString &data) {
            m_focusTool = ok ? "dunstctl" : "";
            m_focus = ok && data.trimmed() == "true";
        });
    else if (!executable("swaync-client").isEmpty())
        request("focus", "swaync-client", {"-D"}, [this](bool ok, const QString &data) {
            m_focusTool = ok ? "swaync-client" : "";
            m_focus = ok && data.trimmed() == "true";
        });
}

void Controls::notify(const QString &text) {
    m_message = text;
    m_clear.start(3800);
    emit changed();
}

void Controls::apply(const QString &program, const QStringList &args) {
    if (busy() || m_private)
        return;
    request("action", program, args, [this](bool ok, const QString &) {
        if (!ok)
            notify("Could not apply this change. Check device permissions.");
        QTimer::singleShot(200, this, &Controls::refresh);
    });
    emit changed();
}

void Controls::loadEffect(const QString &preset) {
    if (m_private || preset.isEmpty() || preset.size()>120 || preset.contains('/') || preset.contains(QChar::Null)) return;
    if (!hasTool("effects")) { notify("Install EasyEffects first."); return; }
    apply("easyeffects",{"--load-preset="+preset});
}

void Controls::readScheme() {
    if (m_private || executable("gsettings").isEmpty()) return;
    request("app-scheme","gsettings",{"get","org.gnome.desktop.interface","color-scheme"},
        [this](bool ok,const QString &value) {
            m_scheme = ok ? value.trimmed().remove(QChar(39)) : QString();
            emit changed();
        });
}

void Controls::toggle(const QString &control) {
    if (m_private)
        return;
    if (control == "app-scheme" && !m_scheme.isEmpty()) {
        request("action","gsettings",{"set","org.gnome.desktop.interface","color-scheme",
            m_scheme=="prefer-dark" ? "default" : "prefer-dark"},[this](bool ok,const QString &) {
                if (!ok) notify("Cannot change application colors.");
                readScheme();
            });
    } else if (control == "wifi")
        m_wireless->toggle();
    else if (control == "bluetooth")
        m_blue->toggle();
    else if (control == "saver") {
        if (m_energy->profile() == "power-saver")
            m_energy->setProfile(m_energy->profiles().contains(m_beforeSaver) ? m_beforeSaver : "balanced");
        else {
            m_beforeSaver = m_energy->profile();
            m_energy->setProfile("power-saver");
        }
    }
    else if (control == "muted" && m_volume >= 0)
        apply("wpctl", {"set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"});
    else if (control == "airplane" && m_hasAirplane)
        apply("rfkill", {m_airplane ? "unblock" : "block", "all"});
    else if (control == "focus" && m_notifications)
        m_notifications->setDnd(!m_notifications->dnd());
    else if (control == "focus" && m_focusTool == "dunstctl")
        apply("dunstctl", {"set-paused", "toggle"});
    else if (control == "focus" && m_focusTool == "swaync-client")
        apply("swaync-client", {"-d"});
}

void Controls::setLevel(const QString &control, int value) {
    if (control == "volume" && m_volume >= 0 && !m_private)
        writeVolume(qBound(0, value, 100));
    else if (control == "brightness")
        m_energy->setBrightness(value);
}

// Serialize wpctl writes independently of the other quick actions. A slow
// sink only needs the most recent pending position, including a drag back.
void Controls::writeVolume(int value) {
    if (m_pending.contains("write-volume")) {
        m_nextVolume = value;
        return;
    }
    ++m_volumeRevision;
    request("write-volume", "wpctl", {"set-volume", "@DEFAULT_AUDIO_SINK@", QString::number(value) + "%"},
            [this, value](bool ok, const QString &) {
        const int next = std::exchange(m_nextVolume, -1);
        if (next >= 0 && (next != value || !ok)) {
            writeVolume(next);
            return;
        }
        if (ok) m_volume = value;
        else notify("Could not adjust the volume. Check your audio output.");
    });
}

bool Controls::hasTool(const QString &tool) const {
    const auto args = command(tool);
    return !m_private && !args.isEmpty() && !executable(args.first()).isEmpty();
}

void Controls::openTool(const QString &tool) {
    auto args = command(tool);
    if (!hasTool(tool)) {
        notify("No compatible utility is installed.");
        return;
    }
    if (tool == "terminal") {
        if (!Terminal::queue(QDir::homePath()))
            notify("Could not start the terminal.");
        return;
    }
    const auto path = executable(args.takeFirst());
    if (!QProcess::startDetached(path, args))
        notify("Could not launch the selected utility.");
}
