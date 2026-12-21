#include "Notifications.h"

#include <QBuffer>
#include <QDBusMessage>
#include <QDateTime>
#include <QFileInfo>
#include <QProcess>
#include <QtEndian>
#include <cstring>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTime>
#include <algorithm>
#include <utility>

namespace {
constexpr auto service = "org.freedesktop.Notifications";
constexpr auto path = "/org/freedesktop/Notifications";
constexpr int maxHistory = 40;


QString preferences() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath("luma/notifications.ini");
}

QString plain(const QString &input, int length) {
    // Keep Persian joining characters. Remove control and bidi override codes.
    static const QRegularExpression controls(
        "[\\x00-\\x09\\x0b-\\x1f\\x7f-\\x9f\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}]");
    return input.left(length).replace(controls, " ").trimmed();
}

// A desktop entry is an opaque identifier, never a path or a command.
// In particular, "org.telegram.desktop" is a valid Flatpak application ID.
QString desktopId(const QVariantMap &hints) {
    static const QRegularExpression safe(R"(\A[A-Za-z0-9_][A-Za-z0-9_.+-]{0,191}\z)");
    for (const auto *key : {"desktop-entry", "x-kde-appname"}) {
        const auto value = hints.value(key).toString();
        if (safe.match(value).hasMatch()) return value;
    }
    return {};
}

QString applicationName(const QString &name) {
    static const QRegularExpression safe(
        R"(\A[\p{L}\p{N}][\p{L}\p{N}\p{M} ._+()\x{200c}\x{200d}-]{0,95}\z)");
    return safe.match(name).hasMatch() ? name : QString{};
}

bool openKey(const QString &key) {
    return key.compare("open",Qt::CaseInsensitive) == 0 || key.compare("view",Qt::CaseInsensitive) == 0;
}

QImage pixels(const QVariant &hint) {
    if (hint.metaType() != QMetaType::fromType<QDBusArgument>())
        return {};
    const auto args = hint.value<QDBusArgument>();
    if (args.currentSignature() != "(iiibiiay)")
        return {};
    int w, h, stride, bits, channels;
    bool alpha;
    QByteArray bytes;
    args.beginStructure();
    args >> w >> h >> stride >> alpha >> bits >> channels >> bytes;
    args.endStructure();
    if (w < 1 || h < 1 || w > 1024 || h > 1024 || bits != 8 || channels != (alpha ? 4 : 3) ||
        stride < w * channels || stride > 4096 || bytes.size() < (h - 1) * stride + w * channels)
        return {};
    // QImage expects complete scan lines. The last one may lack padding in D-Bus.
    bytes.resize(h * stride, '\0');
    const QImage source(reinterpret_cast<const uchar *>(bytes.constData()), w, h, stride,
                        alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    return source.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation).copy();
}

QString iconUrl(const QString &appIcon, const QVariantMap &hints) {
    QImage image;
    for (const auto *key : {"image-data", "image_data", "icon_data"}) {
        image = pixels(hints.value(key));
        if (!image.isNull())
            break;
    }
    // Never pass a client's URL or an arbitrary local path to QML.
    static const QRegularExpression name("^[A-Za-z0-9][A-Za-z0-9._+-]{0,127}$");
    if (image.isNull() && qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        for (const QString &candidate : {hints.value("image-path").toString(), appIcon,
                                         hints.value("desktop-entry").toString()}) {
            if (candidate.size() <= 128 && name.match(candidate).hasMatch()) {
                image = QIcon::fromTheme(candidate).pixmap(64, 64).toImage();
                if (!image.isNull())
                    break;
            }
        }
    }
    QBuffer out;
    if (image.isNull() || !out.open(QIODevice::WriteOnly) || !image.save(&out, "PNG"))
        return {};
    return "data:image/png;base64," + QString::fromLatin1(out.data().toBase64());
}
// The private compositor channel supplies a fixed-size header and bounded RGB
// data. No clipboard access, application-supplied path or disk cache is needed.
QString capturePreview(const QByteArray &packet) {
    if (packet.size() < 13)
        return {};
    const int width = qFromBigEndian<quint16>(packet.constData() + 9);
    const int height = qFromBigEndian<quint16>(packet.constData() + 11);
    if (width < 1 || width > 240 || height < 1 || height > 135 ||
        packet.size() != 13 + 3 * width * height)
        return {};
    QImage image(width, height, QImage::Format_RGB888);
    if (image.isNull())
        return {};
    for (int row = 0; row < height; ++row)
        std::memcpy(image.scanLine(row), packet.constData() + 13 + row * width * 3, width * 3);
    QBuffer out;
    if (!out.open(QIODevice::WriteOnly) || !image.save(&out, "PNG"))
        return {};
    return "data:image/png;base64," + QString::fromLatin1(out.data().toBase64());
}

bool openCapture(quint64 stamp, bool reveal) {
    const auto path = QDir::home().filePath(QStringLiteral("Pictures/Screenshots/Screenshot-%1.png").arg(stamp));
    const QFileInfo file(path);
    if (!file.isFile() || file.isSymLink() || !file.isReadable())
        return false;
    QProcess client;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    client.setProcessEnvironment(env);
    client.setProgram(QCoreApplication::applicationFilePath());
    client.setArguments({reveal ? "--show-items" : "--photos", path});
    client.setWorkingDirectory(QDir::homePath());
    return client.startDetached();
}
} // namespace

Notifications::Notifications(QDBusConnection connection, QObject *parent)
    : QObject(parent), bus(std::move(connection)) {
    wakeTimer.setSingleShot(true);
    wakeTimer.setTimerType(Qt::PreciseTimer);
    connect(&wakeTimer, &QTimer::timeout, this, [this] {
        const auto now = QDateTime::currentMSecsSinceEpoch();
        QList<uint> due;
        for (const auto &entry : std::as_const(history))
            if (entry.wakeAt && entry.wakeAt <= now)
                due.append(entry.id);
        for (uint id : due)
            wake(id);
        scheduleWake();
    });
    const auto directory = QFileInfo(preferences()).absolutePath();
    if (QDir().mkpath(directory))
        settings.addPath(directory);
    connect(&settings, &QFileSystemWatcher::directoryChanged, this, &Notifications::reload);
    connect(&settings, &QFileSystemWatcher::fileChanged, this, &Notifications::reload);
    reload();
}

Notifications::~Notifications() {
    if (listening) {
        bus.unregisterService(service);
        bus.unregisterObject(path);
    }
}

bool Notifications::start() {
    if (listening || !bus.isConnected())
        return owned;
    using Interface = QDBusConnectionInterface;
    if (!bus.registerObject(path, this, QDBusConnection::ExportScriptableSlots |
                                        QDBusConnection::ExportScriptableSignals))
        return false;
    auto *iface = bus.interface();
    connect(iface, &Interface::serviceRegistered, this, [this](const QString &name) {
        if (name == service && listening && !owned) {
            owned = true;
            emit changed();
        }
    });
    // D-Bus grants replacement only if the previous owner explicitly permits it.
    // Otherwise wait for the name to become free. Never terminate another daemon.
    auto result = iface->registerService(service, Interface::ReplaceExistingService);
    if (result.isValid() && result.value() == Interface::ServiceNotRegistered)
        result = iface->registerService(service, Interface::QueueService);
    listening = result.isValid() && result.value() != Interface::ServiceNotRegistered;
    if (!listening)
        bus.unregisterObject(path);
    owned = listening && result.value() == Interface::ServiceRegistered;
    if (owned)
        emit changed();
    return owned;
}

void Notifications::setGameMode(bool active) {
    if (gaming == active) return;
    gaming = active;
    if (gaming) {
        for (auto &entry : history)
            if (entry.data.value("urgency").toInt() != 2) hidePopup(entry);
    }
    emit changed();
}

void Notifications::reload() {
    const auto file = preferences();
    if (QFileInfo::exists(file) && !settings.files().contains(file))
        settings.addPath(file);
    const bool enabled = QSettings(file, QSettings::IniFormat).value("dnd", false).toBool();
    if (enabled == quiet)
        return;
    quiet = enabled;
    if (quiet) {
        for (auto &entry : history)
            hidePopup(entry);
    }
    emit changed();
}

void Notifications::setDnd(bool value) {
    QSettings prefs(preferences(), QSettings::IniFormat);
    prefs.setValue("dnd", value);
    prefs.sync();
    reload();
}

int Notifications::indexOf(uint id) const {
    for (int i = 0; i < history.size(); ++i)
        if (history.at(i).id == id)
            return i;
    return -1;
}

int Notifications::unread() const {
    return std::count_if(history.cbegin(), history.cend(), [](const Entry &e) {
        return !e.transient && e.unread;
    });
}

void Notifications::configureBanners(int seconds, int count) {
    defaultDuration = 1000 * std::clamp(seconds, 2, 20);
    count = std::clamp(count, 1, 4);
    if (maxPopups == count) return;
    maxPopups = count;
    limitPopups();
    emit changed();
}

void Notifications::limitPopups() {
    int visible = 0;
    for (auto &entry : history)
        if (entry.popup && ++visible > maxPopups)
            hidePopup(entry);
}

void Notifications::markRead() {
    if (!unread())
        return;
    for (auto &entry : history) {
        if (!entry.transient) {
            entry.unread = false;
            hidePopup(entry);
        }
    }
    emit changed();
}

QVariantList Notifications::entries() const {
    QVariantList list;
    for (const auto &entry : history)
        if (!entry.transient && !entry.wakeAt)
            list.append(entry.data);
    return list;
}

QVariantList Notifications::snoozed() const {
    QVariantList list;
    for (const auto &entry : history) {
        if (!entry.wakeAt) continue;
        auto data = entry.data;
        data["until"] = QDateTime::fromMSecsSinceEpoch(entry.wakeAt);
        list.append(data);
    }
    return list;
}

void Notifications::scheduleWake() {
    qint64 next = 0;
    for (const auto &entry : history)
        if (entry.wakeAt && (!next || entry.wakeAt < next))
            next = entry.wakeAt;
    if (!next) {
        wakeTimer.stop();
        return;
    }
    // One timer for the whole session. Re-check wall time after suspend,
    // since the platform's monotonic clock may pause during sleep.
    const auto remaining = next - QDateTime::currentMSecsSinceEpoch();
    wakeTimer.start(int(std::clamp<qint64>(remaining, 0, 30000)));
}

bool Notifications::snooze(uint id, int delayMs) {
    const int index = indexOf(id);
    if (index < 0 || delayMs <= 0 || delayMs > 24 * 60 * 60 * 1000)
        return false;
    auto &entry = history[index];
    // Transient notices (including screenshots) must never enter history.
    if (entry.transient || entry.data.contains("capture")) return false;
    entry.wakeAt = QDateTime::currentMSecsSinceEpoch() + delayMs;
    entry.popup = entry.unread = false;
    entry.paused = -1;
    if (entry.timer) entry.timer->stop();
    scheduleWake();
    emit changed();
    return true;
}

bool Notifications::wake(uint id) {
    const int index = indexOf(id);
    if (index < 0 || !history.at(index).wakeAt) return false;
    auto entry = history.takeAt(index);
    const bool banner = !quiet && (!gaming || entry.data.value("urgency").toInt() == 2);
    entry.wakeAt = 0;
    entry.unread = true;
    entry.popup = banner;
    entry.data["time"] = QTime::currentTime().toString("HH:mm");
    // A historical reminder gets a local popup timer only. An expired
    // notification never regains its actions or a live D-Bus identity.
    if (!entry.timer && banner) {
        entry.timer = expiryTimer(id);
        entry.timer->start(defaultDuration);
    } else if (entry.timer && entry.timer->interval() > 0) {
        entry.timer->start(defaultDuration);
    }
    history.prepend(std::move(entry));
    limitPopups();
    scheduleWake();
    emit changed();
    if (banner) emit bannerArrived();
    return true;
}

QVariantList Notifications::popups() const {
    QVariantList list;
    for (const auto &entry : history)
        if (entry.popup)
            list.append(entry.data);
    return list;
}

QStringList Notifications::GetCapabilities() const {
    return {"actions", "body", "icon-static"};
}

void Notifications::GetServerInformation(QString &name, QString &vendor, QString &version,
                                         QString &specVersion) const {
    name = "Luma Notifications";
    vendor = "Luma";
    version = QCoreApplication::applicationVersion();
    if (version.isEmpty())
        version = "1.0";
    specVersion = "1.2";
}

uint Notifications::Notify(const QString &appName, uint replacesId, const QString &appIcon,
                           const QString &summary, const QString &body, const QStringList &actions,
                           const QVariantMap &hints, int expireTimeout) {
    auto resolved = hints;
    if (calledFromDBus() && desktopId(hints).isEmpty() && bus.interface()) {
        const auto pid = bus.interface()->servicePid(message().service());
        if (pid.isValid() && pid.value()) {
            const auto exe = QFileInfo(QString("/proc/%1/exe").arg(pid.value())).symLinkTarget();
            const auto sender = QFileInfo(exe).fileName().toLower();
            if (!sender.isEmpty() && !sender.startsWith("xdg-desktop-portal")
                && !QStringList{"notify-send","gdbus","busctl","python","python3","bash","sh","node","electron"}.contains(sender))
                resolved["desktop-entry"] = sender;
        }
    }
    return enqueue(appName, replacesId, appIcon, summary, body, actions, resolved, expireTimeout, {});
}

void Notifications::captureResult(const QByteArray &packet) {
    if (packet.isEmpty()) return;
    if (openAfterSave && packet.front() == 'P' && packet.size() >= 9
        && qFromBigEndian<quint64>(packet.constData()+1) == openAfterSave) {
        const auto stamp = openAfterSave;
        openAfterSave = 0;
        if (openCapture(stamp,false)) return;
    }
    if (packet.front() != 'P') openAfterSave = 0;
    if (quiet)
        return;
    QString summary, body;
    QStringList actions;
    QVariantMap local{{"capture",true}};
    const char tag = packet.front();
    if (tag == 'S' || tag == 'P' || tag == 'C' || tag == 'U') {
        if (packet.size() < 9)
            return;
        const auto stamp = qFromBigEndian<quint64>(packet.constData() + 1);
        local["stamp"] = stamp;
        local["thumbnail"] = capturePreview(packet);
        summary = tag == 'P' ? "Screenshot saved" : "Screenshot copied to clipboard";
        if (tag == 'S' || tag == 'P') {
            body = "Saved in Pictures/Screenshots";
            actions = {"default","Open","open","Open","folder","Show in folder"};
        } else {
            body = tag == 'U' ? "Could not save a copy. Check disk space and permissions."
                              : "Paste with Ctrl+V or save a copy.";
            local["clipboardOnly"] = true;
            body += " Click to save and open.";
            actions = {"default","Save and open","save","Save screenshot"};
        }
        // Only the latest screenshot has a matching clipboard selection.
        // Keep ordinary app banners untouched when replacing its toast.
        for (int i = history.size() - 1; i >= 0; --i)
            if (history.at(i).data.contains("stamp"))
                closeAt(i, 2);
    } else if (tag == 'F') {
        summary = "Could not take a screenshot";
    } else if (tag == 'Z') {
        summary = "This screenshot is no longer on the clipboard";
    } else if (tag == 'X') {
        summary = "Could not save this screenshot";
        body = "Check your Pictures folder and available space.";
    } else if (tag == 'D') {
        summary = "Recording saved in Videos/Recordings";
    } else if (tag == 'E') {
        summary = "Could not record the screen";
        body = "Check FFmpeg and available disk space.";
    } else {
        return;
    }
    // Never persist screenshot pixels or forward them to the session bus.
    enqueue("Snipping Tool",0,{},summary,body,actions,{{"transient",true}},-1,local);
}

uint Notifications::enqueue(const QString &appName, uint replacesId, const QString &appIcon,
                            const QString &summary, const QString &body, const QStringList &actions,
                            const QVariantMap &hints, int expireTimeout, const QVariantMap &local) {
    const int old = indexOf(replacesId);
    const bool replacing = old >= 0 && history.at(old).active() && !history.at(old).data.contains("capture");
    const qint64 pending = replacing ? history.at(old).wakeAt : 0;
    uint id = replacesId;
    if (replacing) {
        delete history.takeAt(old).timer;
    } else {
        do {
            id = nextId++;
        } while (!id || indexOf(id) >= 0);
    }
    if (history.size() >= maxHistory) {
        int last = history.size() - 1;
        while (last > 0 && history.at(last).wakeAt) --last;
        closeAt(last, 4);
    }

    bool hasDefault = false;
    QVariantList buttons;
    for (int i = 0; i + 1 < actions.size() && i < 64; i += 2) {
        const auto &key = actions.at(i);
        const auto label = plain(actions.at(i + 1), 64);
        if (key == "default")
            hasDefault = true;
        else if (!key.isEmpty() && key.size() <= 256 && !label.isEmpty() && buttons.size() < 3)
            buttons.append(QVariantMap{{"key", key}, {"label", label}});
    }
    const int urgency = std::clamp(hints.value("urgency", 1).toInt(), 0, 2);
    const QString app = plain(appName, 96).simplified();
    QVariantMap data{{"id", id}, {"app", app.isEmpty() ? QString("Notification") : app},
                     {"summary", plain(summary, 256).simplified()}, {"body", plain(body, 2048)},
                     {"icon", iconUrl(appIcon, hints)}, {"time", QTime::currentTime().toString("HH:mm")},
                     {"urgency", urgency}, {"actions", buttons}, {"hasDefault", hasDefault},
                     {"expired", false}};
    if (local.isEmpty()) {
        const QString appId = desktopId(hints);
        const QString name = applicationName(app);
        data["desktopEntry"] = appId;
        data["applicationName"] = name;
        data["canFocus"] = !appId.isEmpty() || !name.isEmpty();
        for (const auto &button : buttons) {
            const auto key = button.toMap().value("key").toString();
            if (openKey(key)) {
                data["openAction"] = key;
                break;
            }
        }
    }
    data.insert(local);
    auto *timer = expiryTimer(id);
    const bool transient = hints.value("transient").toBool();
    data["canSnooze"] = !transient && local.isEmpty();
    // Application progress updates replace the content, not the user's deadline.
    const qint64 wakeAt = transient ? 0 : pending;
    const bool banner = !wakeAt && !quiet && (!gaming || urgency == 2);
    history.prepend({id, std::move(data), timer, -1, transient, hints.value("resident").toBool(),
                     banner, !wakeAt, wakeAt});
    limitPopups();
    if (pending && !wakeAt) scheduleWake();
    // Zero requests persistence. Critical notifications also persist by default.
    const int duration = expireTimeout < 0 ? (urgency == 2 ? 0 : defaultDuration) : expireTimeout;
    if (wakeAt)
        timer->setInterval(duration);
    else if (transient && !banner)
        timer->start(0);
    else if (duration > 0)
        timer->start(duration);
    emit changed();
    // Progress updates may replace a banner repeatedly without a new alert.
    if (banner && !replacing)
        emit bannerArrived();
    return id;
}

QTimer *Notifications::expiryTimer(uint id) {
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, id] {
        const int index = indexOf(id);
        if (index >= 0) {
            closeAt(index, 1);
            emit changed();
        }
    });
    return timer;
}

void Notifications::hidePopup(Entry &entry) {
    if (!entry.popup)
        return;
    entry.popup = false;
    setHovered(entry.id, false);
    // There is no history card to dismiss a displaced transient alert.
    if (entry.transient)
        entry.timer->start(0);
}

void Notifications::setHovered(uint id, bool hovered) {
    const int index = indexOf(id);
    if (index < 0)
        return;
    auto &entry = history[index];
    if (!entry.timer)
        return;
    if (hovered && entry.popup && entry.timer->isActive()) {
        entry.paused = std::max(1000, entry.timer->remainingTime());
        entry.timer->stop();
    } else if (!hovered && entry.paused >= 0) {
        entry.timer->start(entry.paused);
        entry.paused = -1;
    }
}

void Notifications::closeAt(int index, uint reason) {
    auto &entry = history[index];
    const uint id = entry.id;
    const bool report = entry.active() && !entry.data.contains("capture");
    const bool pending = entry.wakeAt != 0;
    if (entry.timer) {
        entry.timer->stop();
        entry.timer->deleteLater();
        entry.timer = nullptr;
    }
    if (reason == 1 && !entry.transient) {
        // History can focus an existing window by identity, but an expired
        // ID must never receive another action or second close signal.
        entry.popup = false;
        entry.data["expired"] = true;
        entry.data["actions"] = QVariantList{};
        entry.data["hasDefault"] = false;
        entry.data.remove("openAction");
    } else {
        history.removeAt(index);
    }
    if (pending) scheduleWake();
    if (report)
        emit NotificationClosed(id, reason);
}

void Notifications::CloseNotification(uint id) {
    const int index = indexOf(id);
    if (index < 0 || !history.at(index).active() || history.at(index).data.contains("capture")) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, "No active notification with that ID");
        return;
    }
    closeAt(index, 3);
    emit changed();
}

void Notifications::dismiss(uint id) {
    const int index = indexOf(id);
    if (index >= 0) {
        closeAt(index, 2);
        emit changed();
    }
}

void Notifications::finishActivation(uint id) {
    const int index = indexOf(id);
    if (index < 0) return;
    auto &entry = history[index];
    if (!entry.resident) {
        dismiss(id);
        return;
    }
    entry.unread = false;
    hidePopup(entry);
    emit changed();
}

bool Notifications::activate(uint id) {
    const int index = indexOf(id);
    if (index < 0 || history.at(index).wakeAt) return false;
    const auto data = history.at(index).data;
    if (data.value("hasDefault").toBool()) return invoke(id);
    if (data.contains("capture")) return false;
    const auto open = data.value("openAction").toString();
    if (!open.isEmpty()) return invoke(id,open);
    if (!data.value("canFocus").toBool()) return false;
    // Never choose an arbitrary secondary button as the default. Dismissing
    // an expired item is local and never reuses a D-Bus notification ID.
    emit activateApplication(data.value("desktopEntry").toString(),
                             data.value("applicationName").toString(),false);
    finishActivation(id);
    return true;
}

bool Notifications::invoke(uint id, const QString &key) {
    const int index = indexOf(id);
    if (index < 0 || !history.at(index).active() || history.at(index).wakeAt)
        return false;
    const auto &entry = history.at(index);
    const auto buttons = entry.data.value("actions").toList();
    bool known = key == "default" && entry.data.value("hasDefault").toBool();
    for (const auto &button : buttons)
        known |= button.toMap().value("key").toString() == key;
    if (!known)
        return false;
    if (entry.data.contains("capture")) {
        const auto stamp = entry.data.value("stamp").toULongLong();
        const bool saveAndOpen = key == "default" && entry.data.value("clipboardOnly").toBool();
        dismiss(id);
        if (key == "save" || saveAndOpen) {
            openAfterSave = saveAndOpen ? stamp : 0;
            emit saveCapture(stamp);
        } else if (!openCapture(stamp, key == "folder")) {
            enqueue("Snipping Tool", 0, {}, "Could not open this screenshot",
                    "The saved file may have moved.", {}, {{"transient",true}}, -1, {{"capture",true}});
        }
        return true;
    }
    const bool resident = entry.resident;
    const bool opens = key == "default" || openKey(key);
    if (opens) {
        const QString desktop = entry.data.value("desktopEntry").toString();
        const QString name = entry.data.value("applicationName").toString();
        emit activateApplication(desktop,name,true);
    }
    emit ActionInvoked(id, key);
    if (opens) finishActivation(id);
    else if (!resident) dismiss(id);
    return true;
}

void Notifications::clear(bool includeSnoozed) {
    for (int i = history.size() - 1; i >= 0; --i)
        if (includeSnoozed || !history.at(i).wakeAt)
            closeAt(i, 2);
    emit changed();
}
