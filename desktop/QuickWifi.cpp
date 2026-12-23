#include "QuickWifi.h"
#include <QDBusServiceWatcher>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QRegularExpression>
#include <algorithm>
#include <memory>
#include <utility>

namespace {
constexpr auto manager = "org.freedesktop.NetworkManager";
constexpr auto root = "/org/freedesktop/NetworkManager";
constexpr auto device = "org.freedesktop.NetworkManager.Device";
constexpr auto radio = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr auto ap = "org.freedesktop.NetworkManager.AccessPoint";
constexpr auto connection = "org.freedesktop.NetworkManager.Settings.Connection";
constexpr auto properties = "org.freedesktop.DBus.Properties";
constexpr auto wireless = "802-11-wireless";
constexpr auto security = "802-11-wireless-security";
constexpr int scanDelayMs = 3200;
using Path = QDBusObjectPath;
using Paths = QList<Path>;

QVariant object(const QString &path) { return QVariant::fromValue(Path(path)); }

template<class Callback>
void call(QObject *owner, const QDBusConnection &bus, const QString &path, const QString &interface, const QString &method,
          const QVariantList &arguments, Callback callback, int timeout = 4000) {
    auto request = QDBusMessage::createMethodCall(manager, path, interface, method);
    request.setAutoStartService(false);
    request.setArguments(arguments);
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(request, timeout), owner);
    QObject::connect(pending, &QDBusPendingCallWatcher::finished, owner, [pending, callback] {
        pending->deleteLater();
        callback(pending->reply());
    });
}

QString auth(const QVariantMap &data) {
    // NetworkManager NM80211ApSecurityFlags. Do not treat unknown protected
    // networks as open, or send a personal password to an enterprise network.
    const uint flags = data.value("WpaFlags").toUInt() | data.value("RsnFlags").toUInt();
    if (flags & (0x0200 | 0x2000)) return "enterprise";
    if (flags & 0x0100) return "wpa-psk";
    if (flags & 0x0400) return "sae";
    if (flags & (0x0800 | 0x1000)) return "owe";
    if (flags || (data.value("Flags").toUInt() & 1)) return "legacy";
    return {};
}

bool matches(const QString &key, const QString &saved) {
    if (key == "enterprise")
        return saved == "wpa-eap" || saved == "wpa-eap-suite-b-192" || saved == "ieee8021x";
    if (key == "legacy") return saved == "none";
    return key == saved || (key == "sae" && saved == "wpa-psk");
}
} // namespace

QuickWifi::QuickWifi(QObject *parent)
    : QuickWifi(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1
                    ? QDBusConnection("luma-private") : QDBusConnection::systemBus(), parent) {}

QuickWifi::QuickWifi(QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {
    qDBusRegisterMetaType<Settings>();
    qDBusRegisterMetaType<Objects>();
    qDBusRegisterMetaType<QList<QVariantMap>>();
    if (!m_private) {
        auto *watch = new QDBusServiceWatcher(manager, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, this, &QuickWifi::refresh);
        for (const auto signal : {"DeviceAdded", "DeviceRemoved"})
            m_bus.connect(manager, root, manager, signal, this, SLOT(refresh()));
        m_bus.connect(manager, {}, device, "StateChanged", this, SLOT(refresh()));
    }
    m_scanPoll.setInterval(900);
    connect(&m_scanPoll, &QTimer::timeout, this, [this] {
        if (--m_polls <= 0) {
            endScan(m_networks.isEmpty() ? "No scan results received. Try scanning again."
                                         : "No new scan results yet. Showing the previous networks.");
            emit changed();
        }
        refresh();
    });
}

void QuickWifi::refresh() {
    if (m_private) return;
    if (m_loading) {
        m_again = true;
        return;
    }
    m_loading = true;
    call(this, m_bus, "/org/freedesktop", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", {},
         [this](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage) {
            m_selecting = false;
            m_loading = false;
            m_serviceIssue = "NetworkManager is unavailable. Check the service and refresh.";
            update({}, {});
            if (std::exchange(m_again, false)) refresh();
            return;
        }
        m_serviceIssue.clear();
        const auto all = qdbus_cast<Objects>(reply.arguments().value(0));
        // Read only available Wi-Fi profile metadata. Profile names are not
        // necessarily SSIDs. NetworkManager's GetSettings excludes secrets.
        Paths paths;
        for (const auto &interfaces : all) {
            if (interfaces.contains(radio))
                paths += qdbus_cast<Paths>(interfaces.value(device).value("AvailableConnections"));
        }
        struct Batch { int remaining; QMap<QString, Settings> profiles; };
        const auto batch = std::make_shared<Batch>();
        batch->remaining = qMin(64, int(paths.size()));
        auto publish = [this, all, batch] {
            update(all, batch->profiles);
            m_loading = false;
            if (std::exchange(m_again, false)) refresh();
        };
        if (!batch->remaining) return publish();
        for (const auto &path : paths.first(batch->remaining)) {
            call(this, m_bus, path.path(), connection, "GetSettings", {}, [batch, path, publish](const QDBusMessage &msg) {
                if (msg.type() == QDBusMessage::ReplyMessage)
                    batch->profiles.insert(path.path(), qdbus_cast<Settings>(msg.arguments().value(0)));
                if (--batch->remaining == 0) publish();
            });
        }
    });
}

void QuickWifi::update(const Objects &all, const QMap<QString, Settings> &profiles) {
    const auto settings = all.value(Path(root)).value(manager);
    const auto oldDevice = m_device;
    m_device.clear();
    m_adapter.clear();
    m_links.clear();
    m_devices.clear();
    m_adapters.clear();
    m_adapterIssue.clear();
    m_wired = false;
    bool connected = false;
    const bool networking = settings.value("NetworkingEnabled").toBool();
    const bool hardware = settings.value("WirelessHardwareEnabled").toBool();
    const bool radioOn = settings.value("WirelessEnabled").toBool();
    const auto radios = std::count_if(all.cbegin(), all.cend(), [](const Settings &s) { return s.contains(radio); });
    int rank = -1;
    const auto primary = settings.value("PrimaryConnection").value<Path>().path();
    for (const auto &[path, interfaces] : all.asKeyValueRange()) {
        const auto data = interfaces.value(device);
        const bool isWifi = interfaces.contains(radio);
        if (!isWifi && data.value("DeviceType").toUInt() != 1) continue;
        const auto id = data.value("Interface", path.path().section('/', -1)).toString();
        const auto driver = data.value("Driver").toString();
        const auto status = data.value("State").toUInt();
        const bool up = status == 100; // NM_DEVICE_STATE_ACTIVATED
        const bool activeOrStarting = status >= 40 && status <= 100;
        const bool managed = data.value("Managed").toBool() && status != 10;
        const bool missing = data.value("FirmwareMissing").toBool();
        const bool controlsRadio = isWifi && radios == 1;
        const bool canToggle = managed && networking && !missing && status != 110
                               && (!isWifi || (hardware && (radioOn || controlsRadio)));
        // A disconnected device may still be enabled (e.g. no Ethernet carrier).
        // With a single WLAN the adapter switch mirrors the actual radio switch.
        const bool enabled = managed && networking && !missing && (!isWifi || (hardware && radioOn))
                             && (controlsRadio || activeOrStarting || data.value("Autoconnect", true).toBool());
        const bool unplugged = !isWifi && !interfaces.value("org.freedesktop.NetworkManager.Device.Wired")
                                               .value("Carrier", status != 20).toBool();
        const QString label = !managed ? "Unmanaged" : !networking ? "Networking disabled" :
                              missing ? "Firmware missing" : isWifi && !hardware ? "Hardware blocked" :
                              status == 110 ? "Disconnecting…" : !enabled ? "Disabled" : up ? "Connected" :
                              activeOrStarting ? "Connecting…" : unplugged ? "Cable unplugged" :
                              status == 20 ? "Unavailable" : "Disconnected";
        m_devices.insert(id, {path.path(), isWifi, controlsRadio, enabled, activeOrStarting, canToggle});
        const auto active = data.value("ActiveConnection").value<Path>().path();
        if (!isWifi && up) m_wired = true;
        QVariantMap link{{"id", id}, {"type", isWifi ? "Wi-Fi" : "Ethernet"},
                         {"status", label}, {"enabled", enabled}, {"canToggle", canToggle},
                         {"connected", up}, {"primary", up && primary.size() > 1 && primary == active},
                         {"driver", driver}, {"mtu", data.value("Mtu").toUInt()},
                         {"speed", isWifi ? interfaces.value(radio).value("Bitrate").toUInt() / 1000 :
                           interfaces.value("org.freedesktop.NetworkManager.Device.Wired").value("Speed").toUInt()}};
        if (up) {
            QStringList dns;
            for (const auto family : {"4", "6"}) {
                const QString key = QString("Ip%1Config").arg(family);
                const auto config = all.value(data.value(key).value<Path>())
                        .value(QString("org.freedesktop.NetworkManager.IP%1Config").arg(family));
                auto addresses = [&](const QString &field) {
                    QStringList values;
                    for (const auto &item : qdbus_cast<QList<QVariantMap>>(config.value(field))) {
                        const auto addr = item.value("address").toString();
                        if (!addr.isEmpty()) values << addr;
                    }
                    return values;
                };
                link.insert(QString("ipv%1").arg(family), addresses("AddressData").join(", "));
                if (!config.value("Gateway").toString().isEmpty() && !link.contains("gateway"))
                    link.insert("gateway", config.value("Gateway"));
                dns += addresses("NameserverData");
            }
            dns.removeDuplicates();
            link.insert("dns", dns.join(", "));
        }
        m_links << link;
        if (!isWifi || !managed) continue;
        const auto name = driver.isEmpty() ? id : id + " · " + driver;
        m_adapters << QVariantMap{{"id", id}, {"name", name}, {"connected", up}, {"enabled", enabled}};
        const int score = !enabled ? 0 : id == m_preferred ? 4 : up ? 3 : status >= 30 ? 2 : 1;
        if (rank < score || (rank == score && path.path() == oldDevice)) {
            m_device = path.path();
            m_adapter = id;
            connected = up;
            rank = score;
        }
    }
    if (m_adapter != m_preferred) m_preferred.clear();
    m_available = !m_device.isEmpty() && hardware && networking;
    m_enabled = m_available && radioOn;
    const auto interfaces = m_device.isEmpty() ? Settings{} : all.value(Path(m_device));
    const auto wifi = interfaces.value(radio);
    const auto last = wifi.value("LastScan", -1).toLongLong();
    const auto state = interfaces.value(device).value("State").toUInt();
    const bool usable = m_enabled && m_devices.value(m_adapter).enabled;
    if (m_device.isEmpty()) m_adapterIssue = radios ? "Wi-Fi is not managed by NetworkManager." :
                                                      "No Wi-Fi adapter detected.";
    else if (!networking) m_adapterIssue = "Networking is disabled.";
    else if (!hardware) m_adapterIssue = "Wi-Fi is blocked by a hardware switch.";
    else if (interfaces.value(device).value("FirmwareMissing").toBool()) m_adapterIssue = "The Wi-Fi adapter needs firmware.";
    else if (m_enabled && !usable) m_adapterIssue = "Enable a Wi-Fi adapter to scan.";
    else if (m_enabled && state != 30 && state != 100) m_adapterIssue = "Waiting for the Wi-Fi adapter.";
    // Some backends publish fresh APs without advancing LastScan. Signal
    // fluctuations and expired entries alone are not evidence of a new scan.
    const auto paths = qdbus_cast<Paths>(wifi.value("AccessPoints"));
    QMap<QString, qint64> seen;
    bool fresh = last >= 0 && last > m_lastScan;
    if (usable) {
        for (const auto &path : paths) {
            const auto data = all.value(path).value(ap);
            if (data.isEmpty()) continue;
            const auto stamp = data.value("LastSeen", -1).toLongLong();
            if (!m_lastSeen.contains(path.path()) || stamp > m_lastSeen.value(path.path())) fresh = true;
            seen.insert(path.path(), stamp);
        }
    }
    m_lastSeen = std::move(seen);
    if (!canScan() || m_device != oldDevice) {
        endScan();
        m_sinceScan.invalidate();
    } else if (fresh && !m_scanQueued) {
        const bool pendingScan = m_scanning;
        endScan();
        if (pendingScan && !m_private) {
            m_sinceScan.start();
            QTimer::singleShot(1100, this, &QuickWifi::refresh);
        }
    }
    m_lastScan = last;
    m_points.clear();
    m_ssid.clear();
    m_networks.clear();
    if (usable) {
        const auto active = wifi.value("ActiveAccessPoint").value<Path>();
        const auto available = qdbus_cast<Paths>(interfaces.value(device).value("AvailableConnections"));
        // Keep legitimate Persian joiners while excluding text direction overrides.
        static const QRegularExpression unsafe(R"([\p{Cc}\x{061c}\x{200b}\x{200e}\x{200f}\x{2028}-\x{202e}\x{2066}-\x{2069}\x{feff}])");
        for (const auto &path : paths) {
            const auto data = all.value(path).value(ap);
            const auto bytes = data.value("Ssid").toByteArray();
            const auto name = QString::fromUtf8(bytes);
            if (bytes.size() > 32 || name.trimmed().isEmpty() || name.toUtf8() != bytes || name.contains(unsafe))
                continue;
            AccessPoint entry{path.path(), auth(data), {}, qBound(0, data.value("Strength").toInt(), 100),
                              connected && active == path};
            if (entry.connected) m_ssid = name;
            // Prefer the actual connection, then a protected AP and the
            // strongest radio when several APs broadcast the same SSID.
            const auto old = m_points.value(name);
            if (!entry.connected && !old.path.isEmpty() &&
                (old.connected || (!old.key.isEmpty() && entry.key.isEmpty()) ||
                 (old.key.isEmpty() == entry.key.isEmpty() && old.strength >= entry.strength))) continue;
            for (const auto &profile : available) {
                const auto config = profiles.value(profile.path());
                const auto mode = config.value(wireless).value("mode", "infrastructure").toString();
                if (mode == "infrastructure" && config.value(wireless).value("ssid").toByteArray() == bytes
                    && matches(entry.key, config.value(security).value("key-mgmt").toString())) {
                    entry.profile = profile.path();
                    break;
                }
            }
            m_points.insert(name, entry);
        }
        for (const auto &[name, point] : std::as_const(m_points).asKeyValueRange()) {
            const auto &key = point.key;
            const QString label = key == "enterprise" ? "Enterprise" : key == "legacy" ? "Legacy" :
                                  key == "sae" ? "WPA3" : key == "wpa-psk" ? "WPA2" :
                                  key == "owe" ? "Enhanced open" : "Open";
            const auto frequency = all.value(Path(point.path)).value(ap).value("Frequency").toUInt();
            m_networks << QVariantMap{{"name", name}, {"connected", point.connected}, {"security", label},
                {"frequency", frequency},
                {"signal", point.strength}, {"secure", !key.isEmpty() && key != "owe"},
                {"enterprise", key == "enterprise" || key == "legacy"}, {"saved", !point.profile.isEmpty()}};
        }
        std::stable_sort(m_networks.begin(), m_networks.end(), [](const QVariant &a, const QVariant &b) {
            const auto x = a.toMap(), y = b.toMap();
            if (x.value("connected") != y.value("connected")) return x.value("connected").toBool();
            return x.value("signal").toInt() > y.value("signal").toInt();
        });
    }
    const bool selected = std::exchange(m_selecting, false);
    emit changed();
    if (selected && m_enabled) scan();
}

void QuickWifi::selectAdapter(const QString &id) {
    if (m_busy || id == m_adapter || m_private) return;
    for (const auto &item : std::as_const(m_adapters)) {
        if (item.toMap().value("id") != id || !item.toMap().value("enabled").toBool()) continue;
        m_preferred = id;
        m_selecting = true;
        endScan();
        refresh();
        break;
    }
}

void QuickWifi::endScan(const QString &issue) {
    ++m_scanToken;
    m_scanIssue = issue;
    m_scanPoll.stop();
    m_scanning = false;
    m_scanQueued = false;
}

void QuickWifi::scan() {
    if (m_private || m_busy || m_scanning || m_selecting || !canScan()) return;
    m_scanning = true;
    m_scanIssue.clear();
    const auto token = ++m_scanToken;
    // Queue rapid repeat clicks instead of racing a scan that's just finished.
    const auto delay = m_sinceScan.isValid() ? qMax<qint64>(0, scanDelayMs - m_sinceScan.elapsed()) : 0;
    m_scanQueued = delay > 0;
    emit changed();
    if (delay) QTimer::singleShot(int(delay), this, [this, token] { requestScan(token, false); });
    else requestScan(token, false);
}

void QuickWifi::requestScan(quint64 token, bool retry) {
    if (token != m_scanToken || !m_scanning || !canScan()) return;
    m_scanQueued = false;
    call(this, m_bus, m_device, radio, "RequestScan", {QVariantMap{}}, [this, token, retry](const QDBusMessage &reply) {
        if (token != m_scanToken || !m_scanning) return;
        if (reply.type() != QDBusMessage::ReplyMessage) {
            const auto error = reply.errorName();
            const bool denied = error.endsWith("PermissionDenied") || error.endsWith("AccessDenied");
            if (!retry && (error.endsWith(".NotAllowed") || error.endsWith(".Busy") ||
                           error.endsWith(".ScanInProgress"))) {
                QTimer::singleShot(scanDelayMs, this, [this, token] { requestScan(token, true); });
                refresh();
                return;
            }
            endScan(denied ? "NetworkManager denied this scan. Check network permissions."
                           : "The adapter could not scan yet. Wait a few seconds and refresh.");
            emit changed();
            if (!denied) QTimer::singleShot(2600, this, &QuickWifi::refresh);
        } else {
            m_polls = 16;
            m_scanPoll.start();
        }
        refresh();
    });
}

void QuickWifi::finish(const QString &error) {
    m_busy = false;
    if (!error.isEmpty()) emit notice(error);
    emit changed();
    refresh();
}

void QuickWifi::toggle() {
    if (m_private || !m_available || m_busy) return;
    endScan();
    m_busy = true;
    const bool turnOn = !m_enabled;
    emit changed();
    call(this, m_bus, root, properties, "Set", {manager, "WirelessEnabled", QVariant::fromValue(QDBusVariant(turnOn))},
         [this, turnOn](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage)
            return finish("Could not change Wi-Fi. Check permissions.");
        finish();
        if (turnOn) QTimer::singleShot(1300, this, &QuickWifi::scan);
    });
}

void QuickWifi::setAdapterEnabled(const QString &id, bool enabled) {
    if (m_private || m_busy || m_selecting || !m_devices.contains(id)) return;
    const auto adapter = m_devices.value(id);
    if (!adapter.canToggle || adapter.enabled == enabled) return;
    if (adapter.controlsRadio) return toggle();
    if (adapter.wifi && adapter.path == m_device) endScan();
    m_busy = true;
    emit changed();
    // Disconnect blocks automatic reconnection on this device. For an idle
    // device (including an unplugged Ethernet port), change the device policy
    // directly. Do not edit saved profiles or disable networking globally.
    const auto done = [this, id, enabled](const QDBusMessage &reply) {
        if (reply.type() != QDBusMessage::ReplyMessage)
            return finish(QString("Could not %1 %2. Check network permissions and adapter status.")
                          .arg(enabled ? "enable" : "disable", id));
        finish();
        QTimer::singleShot(600, this, &QuickWifi::refresh);
    };
    if (!enabled && adapter.active)
        call(this, m_bus, adapter.path, device, "Disconnect", {}, done);
    else
        call(this, m_bus, adapter.path, properties, "Set",
             {device, "Autoconnect", QVariant::fromValue(QDBusVariant(enabled))}, done);
}

void QuickWifi::disconnectWifi() {
    if (m_private || m_busy || m_selecting || !m_enabled || m_ssid.isEmpty()) return;
    endScan();
    m_busy = true;
    emit changed();
    call(this, m_bus, m_device, device, "Disconnect", {}, [this](const QDBusMessage &reply) {
        finish(reply.type() == QDBusMessage::ReplyMessage ? QString() : "Could not disconnect Wi-Fi.");
        QTimer::singleShot(900, this, &QuickWifi::refresh);
    });
}

void QuickWifi::join(const QString &name, const QString &passphrase, bool autoConnect) {
    if (m_private || !m_enabled || m_busy || m_selecting) return;
    const auto point = m_points.value(name);
    if (point.path.isEmpty()) return emit notice("Network is no longer in range. Refresh and try again.");
    if (point.connected) return;
    QVariantList args;
    const bool saved = !point.profile.isEmpty();
    if (saved) {
        args << object(point.profile) << object(m_device) << object(point.path);
    } else {
        if (point.key == "enterprise" || point.key == "legacy")
            return emit notice("Set up this network in the connection manager.");
        Settings config{{"connection", {{"id", name}, {"type", wireless}, {"autoconnect", autoConnect}}},
                        {wireless, {{"ssid", name.toUtf8()}, {"mode", "infrastructure"}}}};
        if (!point.key.isEmpty()) config[security].insert("key-mgmt", point.key);
        if (point.key == "wpa-psk" || point.key == "sae") {
            static const QRegularExpression hex("^[A-Fa-f0-9]{64}$");
            const auto size = passphrase.toUtf8().size();
            if (passphrase.isEmpty() || passphrase.contains(QChar::Null) ||
                (point.key == "wpa-psk" && (size < 8 || size > 63) && !hex.match(passphrase).hasMatch()))
                return emit notice("Check the Wi-Fi password and try again.");
            config[security].insert("psk", passphrase);
        } else if (!passphrase.isEmpty()) {
            return emit notice("Network security changed. Select the network again.");
        }
        // Send credentials directly to NetworkManager. Never put them into
        // a command, temporary file, QML property, error message or log.
        args << QVariant::fromValue(config) << object(m_device) << object(point.path)
             << QVariantMap{{"persist", "volatile"}};
    }
    endScan();
    m_busy = true;
    emit changed();
    call(this, m_bus, root, manager, saved ? "ActivateConnection" : "AddAndActivateConnection2", args,
         [this, saved, autoConnect](const QDBusMessage &reply) {
        const auto active = reply.arguments().value(saved ? 0 : 1).value<Path>().path();
        if (reply.type() != QDBusMessage::ReplyMessage || active.isEmpty())
            return finish("Could not connect. Check the network and permissions.");
        const auto save = !saved && autoConnect ? reply.arguments().value(0).value<Path>().path() : QString();
        watchActivation(active, save, 45);
    }, 15000);
}

void QuickWifi::watchActivation(const QString &active, const QString &save, int attempts) {
    // Activation returns an object before association and DHCP have finished.
    // Only remember a new profile after a verified successful connection.
    QTimer::singleShot(800, this, [this, active, save, attempts] {
        call(this, m_bus, active, properties, "Get", {"org.freedesktop.NetworkManager.Connection.Active", "State"},
             [this, active, save, attempts](const QDBusMessage &reply) {
            const auto state = reply.arguments().value(0).value<QDBusVariant>().variant().toUInt();
            if (reply.type() == QDBusMessage::ReplyMessage && state == 2) {
                if (save.isEmpty()) return finish();
                call(this, m_bus, save, connection, "Save", {}, [this](const QDBusMessage &saved) {
                    finish(saved.type() == QDBusMessage::ReplyMessage ? QString() :
                           "Connected for now. Could not save this network.");
                });
            } else if (reply.type() == QDBusMessage::ReplyMessage && state <= 1 && attempts > 1) {
                watchActivation(active, save, attempts - 1);
            } else {
                finish("Could not connect. Check the Wi-Fi password and signal.");
            }
        });
    });
}
