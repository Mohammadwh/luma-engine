#include "QuickBluetooth.h"

#include <QDBusMetaType>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace {
constexpr auto service = "org.bluez";
constexpr auto manager = "org.freedesktop.DBus.ObjectManager";
constexpr auto properties = "org.freedesktop.DBus.Properties";
constexpr auto adapter = "org.bluez.Adapter1";
constexpr auto device = "org.bluez.Device1";
constexpr auto battery = "org.bluez.Battery1";
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QDBusMessage method(const QString &path, const QString &interface, const QString &member) {
    auto request = QDBusMessage::createMethodCall(service, path, interface, member);
    request.setAutoStartService(false);
    return request;
}

QString icon(const QString &value) {
    if (value.contains("head")) return "headphones";
    if (value.contains("mouse")) return "mouse";
    if (value.contains("keyboard")) return "keyboard";
    if (value.contains("audio") || value.contains("speaker")) return "speaker";
    return "bluetooth";
}

QVariantList buildList(const Objects &objects, const QString &controller) {
    QVariantList groups[3];
    static const QRegularExpression unsafe("[\\p{Cc}\\p{Cf}\\x{2028}\\x{2029}]");
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const auto id = it.key().path();
        if (!id.startsWith(controller + "/dev_") || !it->contains(device)) continue;
        const auto data = it->value(device);
        if (data.value("Blocked").toBool()) continue;
        auto name = data.value("Alias", data.value("Name")).toString().remove(unsafe).simplified();
        if (name.isEmpty()) name = data.value("Address").toString().remove(unsafe);
        if (name.isEmpty()) continue;
        const bool connected = data.value("Connected").toBool();
        const bool paired = data.value("Paired").toBool();
        const int charge = it->value(battery).value("Percentage", -1).toInt();
        groups[connected ? 0 : paired ? 1 : 2].append(QVariantMap{
            {"id", id}, {"name", name.left(128)}, {"connected", connected}, {"paired", paired},
            {"phone",data.value("Icon").toString().contains("phone")},
            {"icon", icon(data.value("Icon").toString())},
            {"battery", connected && charge >= 0 && charge <= 100 ? charge : -1}});
    }
    QVariantList result;
    for (auto &group : groups) {
        std::stable_sort(group.begin(), group.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().localeAwareCompare(
                       b.toMap().value("name").toString()) < 0;
        });
        result.append(group);
    }
    return result;
}
} // namespace

QuickBluetooth::QuickBluetooth(QObject *parent)
    : QuickBluetooth(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1
                         ? QDBusConnection("luma-private") : QDBusConnection::systemBus(), parent) {}

QuickBluetooth::QuickBluetooth(QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus), m_private(qEnvironmentVariableIntValue("LUMA_PRIVATE_PREVIEW") == 1) {
    if (m_private) return;
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    m_update.setSingleShot(true);
    m_scanLimit.setSingleShot(true);
    connect(&m_update, &QTimer::timeout, this, &QuickBluetooth::refresh);
    connect(&m_scanLimit, &QTimer::timeout, this, &QuickBluetooth::stopScan);
    auto *watch = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, this, &QuickBluetooth::refresh);
    m_bus.connect(service, "/", manager, "InterfacesAdded", this, SLOT(scheduleRefresh(QDBusMessage)));
    m_bus.connect(service, "/", manager, "InterfacesRemoved", this, SLOT(scheduleRefresh(QDBusMessage)));
    m_bus.connect(service, {}, properties, "PropertiesChanged", this, SLOT(scheduleRefresh(QDBusMessage)));
}

QuickBluetooth::~QuickBluetooth() {
    if (scanning()) m_bus.send(method(m_discovery, adapter, "StopDiscovery"));
}

void QuickBluetooth::scheduleRefresh(const QDBusMessage &message) {
    if (message.interface() == properties) {
        const auto source = message.arguments().value(0).toString();
        if (source != adapter && source != device && source != battery) return;
    }
    // Coalesce bursts of device and RSSI updates during discovery.
    if (!m_update.isActive()) m_update.start(350);
}

void QuickBluetooth::refresh() {
    if (m_private) return;
    if (m_reading) {
        m_readAgain = true;
        return;
    }
    m_reading = true;
    m_update.stop();
    auto *pending = new QDBusPendingCallWatcher(
        m_bus.asyncCall(method("/", manager, "GetManagedObjects"), 3500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
        const QDBusPendingReply<Objects> reply = *pending;
        pending->deleteLater();
        m_reading = false;
        const auto objects = reply.isValid() ? reply.value() : Objects{};
        QString selected;
        bool powered = false;
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            if (!it->contains(adapter)) continue;
            const bool on = it->value(adapter).value("Powered").toBool();
            if (selected.isEmpty() || on || it.key().path() == m_adapter) {
                selected = it.key().path();
                powered = on;
            }
            if (selected == m_adapter) break;
        }
        if (scanning() && (!powered || selected != m_discovery)) stopScan();
        const auto rows = powered ? buildList(objects, selected) : QVariantList{};
        if (m_adapter != selected || powered != m_powered || rows != m_devices) {
            m_adapter = selected;
            m_powered = powered;
            m_devices = rows;
            const auto first = rows.value(0).toMap();
            m_name = first.value("connected").toBool() ? first.value("name").toString() : QString();
            emit changed();
        }
        if (m_readAgain) {
            m_readAgain = false;
            refresh();
        }
    });
}

void QuickBluetooth::perform(const QDBusMessage &request) {
    const auto action = request.member();
    const auto path = request.path();
    const int timeout = action == "Pair" ? 90000 : action == "Connect" ? 30000 : 8000;
    m_busy = true;
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(request, timeout), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending, path, action] {
        const QDBusPendingReply<> reply = *pending;
        pending->deleteLater();
        m_busy = false;
        const auto error = reply.error().name();
        const bool success = reply.isValid() ||
            (action == "Pair" && error == "org.bluez.Error.AlreadyExists") ||
            (action == "Connect" && error == "org.bluez.Error.AlreadyConnected") ||
            (action == "Disconnect" && error == "org.bluez.Error.NotConnected");
        if (action == "StartDiscovery") {
            m_starting = false;
            if (!scanning()) {
                // The pane closed while BlueZ was starting this discovery session.
                if (success || reply.error().type() == QDBusError::NoReply)
                    m_bus.send(method(path, adapter, "StopDiscovery"));
            } else if (success) {
                m_scanLimit.start(20000);
            } else {
                stopScan();
                emit notice("Bluetooth discovery could not start.");
            }
        } else if (action == "Pair") {
            if (success && enabled() && path.startsWith(m_adapter + "/dev_")) {
                perform(method(path, device, "Connect"));
                return;
            }
            if (!success) {
                if (reply.error().type() == QDBusError::NoReply)
                    m_bus.send(method(path, device, "CancelPairing"));
                emit notice("Pairing failed. Check the device and the system Bluetooth pairing agent.");
            }
        } else if (!success) {
            emit notice(action == "Set" ? "Bluetooth power could not be changed."
                                       : "Could not change the Bluetooth connection.");
        }
        refresh();
        emit changed();
    });
    emit changed();
}

void QuickBluetooth::toggle() {
    if (m_private || busy() || !available()) return;
    stopScan();
    auto request = method(m_adapter, properties, "Set");
    request << QString(adapter) << QString("Powered") << QVariant::fromValue(QDBusVariant(!enabled()));
    perform(request);
}

void QuickBluetooth::scan() {
    if (m_private || busy() || !enabled() || scanning()) return;
    m_discovery = m_adapter;
    m_starting = true;
    perform(method(m_adapter, adapter, "StartDiscovery"));
}

void QuickBluetooth::stopScan() {
    if (!scanning()) return;
    // Stop only this client's discovery, never a scan owned by a different app.
    if (!m_starting) m_bus.send(method(m_discovery, adapter, "StopDiscovery"));
    m_scanLimit.stop();
    m_discovery.clear();
    emit changed();
}

void QuickBluetooth::deviceAction(const QString &id, bool connect) {
    if (m_private || busy() || !enabled()) return;
    for (const auto &row : std::as_const(m_devices)) {
        const auto item = row.toMap();
        if (item.value("id").toString() != id || item.value("connected").toBool() == connect) continue;
        // Pair uses BlueZ's default confirmation agent. Never trust or accept a PIN on the user's behalf.
        const auto action = !connect ? "Disconnect" : item.value("paired").toBool() ? "Connect" : "Pair";
        perform(method(id, device, action));
        return;
    }
}

void QuickBluetooth::connectDevice(const QString &id) { deviceAction(id, true); }
void QuickBluetooth::disconnectDevice(const QString &id) { deviceAction(id, false); }
