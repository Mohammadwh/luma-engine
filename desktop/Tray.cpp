#include "Tray.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <utility>

namespace {
constexpr auto watcherName = "org.kde.StatusNotifierWatcher";
constexpr auto watcherPath = "/StatusNotifierWatcher";
constexpr auto itemInterface = "org.kde.StatusNotifierItem";
constexpr auto properties = "org.freedesktop.DBus.Properties";

QString taskbarFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma/taskbar.ini";
}

// StatusNotifierItem.Id is the application identifier. Unique D-Bus
// owners change each login, and a tooltip may contain private message text.
QString pinKey(const QString &appId, const QString &service, const QString &owner, const QDBusConnection &bus) {
    if (!appId.trimmed().isEmpty())
        return "app:" + appId.trimmed();
    if (!service.startsWith(':'))
        return "service:" + service;
    // Legacy items registered by path sometimes omit Id. Only remember
    // the executable name, never the dynamic owner or full path.
    const auto pid = bus.interface()->servicePid(owner).value();
    const auto name = QFileInfo(QFileInfo(QString("/proc/%1/exe").arg(pid)).symLinkTarget()).fileName();
    return name.isEmpty() ? QString() : "exe:" + name;
}

bool validPath(const QString &path) {
    static const QRegularExpression pattern(QStringLiteral("^/(?:[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)*)?$"));
    return path.size() <= 1024 && pattern.match(path).hasMatch();
}

QDBusMessage getAll(const QString &owner, const QString &path, const QString &interface) {
    auto request = QDBusMessage::createMethodCall(owner, path, properties, "GetAll");
    request << interface;
    return request;
}

// The SNI wire format is a(iiay), with pixels in network-order ARGB32.
QImage pixmap(const QDBusArgument &arg) {
    QImage best;
    int score = 100000;
    arg.beginArray();
    while (!arg.atEnd()) {
        int width, height;
        QByteArray bytes;
        arg.beginStructure();
        arg >> width >> height >> bytes;
        arg.endStructure();
        if (width <= 0 || height <= 0 || width > 1024 || height > 1024 ||
            bytes.size() != width * height * 4)
            continue;
        const int extent = qMax(width, height);
        const int distance = extent < 48 ? (48 - extent) * 3 : extent - 48;
        if (distance >= score)
            continue;
        best = QImage(width, height, QImage::Format_ARGB32);
        if (best.isNull())
            continue;
        qFromBigEndian<quint32>(bytes.constData(), width * height, best.bits());
        score = distance;
    }
    arg.endArray();
    if (best.width() > 64 || best.height() > 64)
        best = best.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return best;
}

QImage imageFile(const QString &path) {
    QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile() || info.size() > 4 * 1024 * 1024)
        return {};
    QImageReader reader(path);
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 4096 || size.height() > 4096)
        return {};
    reader.setScaledSize(size.scaled(48, 48, Qt::KeepAspectRatio));
    return reader.read();
}

QImage icon(const QVariantMap &data, const QString &prefix) {
    const auto raw = data.value(prefix + "Pixmap");
    const auto args = raw.value<QDBusArgument>();
    if (raw.metaType() == QMetaType::fromType<QDBusArgument>() && args.currentSignature() == "a(iiay)") {
        auto result = pixmap(args);
        if (!result.isNull())
            return result;
    }
    const auto name = data.value(prefix + "Name").toString();
    if (name.isEmpty() || name.size() > 1024)
        return {};
    if (name.startsWith('/'))
        return imageFile(name);
    if (name.contains('/'))
        return {};
    // AppIndicator provides a per-item theme path. Do not change the global
    // icon theme or search paths for other clients.
    const auto directory = data.value("IconThemePath").toString();
    if (directory.startsWith('/')) {
        const QDir dir(directory);
        for (const auto *suffix : {".png", ".svg", ".xpm", ""}) {
            auto image = imageFile(dir.filePath(name + suffix));
            if (!image.isNull())
                return image;
        }
    }
    return QIcon::fromTheme(name).pixmap(48, 48).toImage();
}

QString iconUrl(const QVariantMap &data, bool attention) {
    auto image = attention ? icon(data, "AttentionIcon") : QImage{};
    if (image.isNull())
        image = icon(data, "Icon");
    if (image.isNull())
        return {};
    const auto overlay = icon(data, "OverlayIcon");
    if (!overlay.isNull()) {
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&image);
        painter.drawImage(QRect(image.width() / 2, image.height() / 2, image.width() / 2, image.height() / 2),
                          overlay);
    }
    QBuffer out;
    out.open(QIODevice::WriteOnly);
    if (!image.save(&out, "PNG"))
        return {};
    return "data:image/png;base64," + QString::fromLatin1(out.data().toBase64());
}

QVariantMap metadata(const QString &owner, const QString &path, const QVariantMap &data) {
    const QString status = data.value("Status", "Active").toString();
    auto title = data.value("Title").toString().trimmed();
    const auto tipData = data.value("ToolTip");
    const auto tooltip = tipData.value<QDBusArgument>();
    QString label, detail;
    if (tipData.metaType() == QMetaType::fromType<QDBusArgument>() &&
        tooltip.currentSignature() == "(sa(iiay)ss)") {
        QString unused;
        tooltip.beginStructure();
        tooltip >> unused;
        pixmap(tooltip);
        tooltip >> label >> detail;
        tooltip.endStructure();
    }
    if (title.isEmpty())
        title = !label.isEmpty() ? label : data.value("Id").toString();
    if (title.isEmpty())
        title = "Tray application";
    QString tip = label.isEmpty() ? title : label;
    if (!detail.isEmpty())
        tip += '\n' + detail;
    auto menu = data.value("Menu").value<QDBusObjectPath>().path();
    if (menu == "/NO_DBUSMENU" || !validPath(menu))
        menu.clear();
    return {{"id", owner + path}, {"service", owner}, {"path", path}, {"menu", menu},
            {"appId", data.value("Id").toString().left(160)},
            {"menuOnly", data.value("ItemIsMenu").toBool()}, {"title", title.left(256)},
            {"tooltip", tip.left(1024)}, {"status", status}, {"category", data.value("Category").toString()},
            {"icon", iconUrl(data, status == "NeedsAttention")}};
}
} // namespace

QStringList TrayWatcher::registrations() const {
    QStringList result;
    for (const auto &item : model->entries)
        if (!item.row.isEmpty())
            result.append(item.published());
    return result;
}

void TrayWatcher::RegisterStatusNotifierItem(const QString &service) {
    if (calledFromDBus())
        model->add(service, message().service());
}

void TrayWatcher::RegisterStatusNotifierHost(const QString &service) {
    // Luma is itself a host while it owns the watcher.
    if (!service.isEmpty())
        emit StatusNotifierHostRegistered();
}

Tray::Tray(QDBusConnection connection, QObject *parent)
    : QObject(parent), bus(std::move(connection)),
      names(watcherName, bus, QDBusServiceWatcher::WatchForOwnerChange) {
    pins = QSettings(taskbarFile(), QSettings::IniFormat).value("trayPins").toStringList();
    pins.removeAll(QString());
    pins.removeDuplicates();
    connect(&names, &QDBusServiceWatcher::serviceOwnerChanged, this, &Tray::ownerChanged);
}

Tray::~Tray() {
    disconnect(&names, nullptr, this, nullptr);
    if (owned) {
        bus.unregisterObject(watcherPath);
        bus.unregisterService(watcherName);
    }
    if (!host.isEmpty())
        bus.unregisterService(host);
}

QVariantList Tray::items() const {
    QVariantList result;
    for (const auto &entry : entries) {
        if (entry.row.isEmpty()) continue;
        auto row = entry.row;
        row.insert("pinned", pins.contains(entry.pinKey));
        row.insert("pinnable", !entry.pinKey.isEmpty());
        result.append(row);
    }
    return result;
}

QVariantList Tray::pinnedItems() const {
    QVariantList result;
    // Never launch dormant applications. Reconnect their live icon as soon
    // as it registers, in user order rather than registration order.
    for (const auto &key : pins) {
        for (const auto &entry : entries) {
            if (entry.pinKey != key || entry.row.isEmpty()) continue;
            result.append(entry.row);
            break;
        }
    }
    return result;
}

bool Tray::setPinned(const QString &id, bool enabled) {
    const int index = find(id);
    if (index < 0 || entries.at(index).pinKey.isEmpty()) return false;
    const auto &key = entries.at(index).pinKey;
    if (pins.contains(key) == enabled) return true;
    auto next = pins;
    if (enabled) next.append(key);
    else next.removeOne(key);
    QSettings prefs(taskbarFile(), QSettings::IniFormat);
    prefs.setValue("trayPins", next);
    prefs.sync();
    if (prefs.status() != QSettings::NoError) return false;
    pins = next;
    emit itemsChanged();
    return true;
}

bool Tray::start() {
    if (!host.isEmpty())
        return true;
    if (!bus.isConnected())
        return false;
    const auto name = QStringLiteral("org.kde.StatusNotifierHost-%1-%2")
                          .arg(QCoreApplication::applicationPid())
                          .arg(bus.baseService().mid(1).replace('.', '-'));
    if (!bus.registerService(name))
        return false;
    host = name;
    bindWatcher();
    return owned || !external.isEmpty();
}

// A Flatpak can outlive the compositor and keep its single-instance socket.
// Remember the unique owner only after seeing a window on our own task list.
// An icon on the user-wide bus alone does not establish session membership.
void Tray::noteTelegramWindow() {
    if (owned && bus.isConnected())
        telegramOwner = bus.interface()->serviceOwner("org.telegram.desktop").value();
}

void Tray::prepareLogout(std::function<void()> finish) {
    if (!owned || telegramOwner.isEmpty() || !bus.isConnected() ||
        bus.interface()->serviceOwner("org.telegram.desktop").value() != telegramOwner) {
        finish();
        return;
    }
    // Telegram exports the tray and the GTK application on separate connections
    // of the same process (or the same Flatpak bus proxy).
    const auto pid = bus.interface()->servicePid(telegramOwner).value();
    const bool registered = pid && std::any_of(entries.cbegin(), entries.cend(), [&](const Entry &entry) {
        return !entry.row.isEmpty() && (entry.owner == telegramOwner ||
            bus.interface()->servicePid(entry.owner).value() == pid);
    });
    if (!registered) {
        finish();
        return;
    }

    // Ask the verified instance to quit while its Wayland display still exists.
    // No autostart, process termination or blocking wait on the desktop thread.
    auto *deadline = new QTimer(this);
    deadline->setSingleShot(true);
    auto *watch = new QDBusServiceWatcher(telegramOwner, bus,
        QDBusServiceWatcher::WatchForUnregistration, deadline);
    auto resume = [deadline, finish = std::move(finish)]() mutable {
        if (auto once = std::exchange(finish, {})) {
            deadline->stop();
            deadline->deleteLater();
            once();
        }
    };
    connect(deadline, &QTimer::timeout, deadline, std::move(resume));
    connect(watch, &QDBusServiceWatcher::serviceUnregistered, deadline,
            [deadline] { deadline->start(0); });
    auto quit = QDBusMessage::createMethodCall(telegramOwner, "/org/telegram/desktop",
                                               "org.gtk.Actions", "Activate");
    quit.setAutoStartService(false);
    quit << QStringLiteral("quit") << QVariantList{} << QVariantMap{};
    deadline->start(bus.send(quit) ? 1800 : 0);
}

void Tray::bindWatcher() {
    if (host.isEmpty() || owned)
        return;
    if (!external.isEmpty()) {
        bus.disconnect(external, watcherPath, watcherName, "StatusNotifierItemRegistered",
                       this, SLOT(registered(QString)));
        bus.disconnect(external, watcherPath, watcherName, "StatusNotifierItemUnregistered",
                       this, SLOT(unregistered(QString)));
        external.clear();
    }
    const auto exports = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals |
                         QDBusConnection::ExportAllProperties;
    if (bus.registerObject(watcherPath, &watcher, exports)) {
        owned = bus.registerService(watcherName);
        if (owned) {
            emit watcher.StatusNotifierHostRegistered();
            return;
        }
        bus.unregisterObject(watcherPath);
    }
    // Another desktop may already run a watcher. Subscribe before reading
    // its initial list so a registration during startup is never missed.
    external = bus.interface()->serviceOwner(watcherName).value();
    if (external.isEmpty() || external == bus.baseService())
        return;
    bus.connect(external, watcherPath, watcherName, "StatusNotifierItemRegistered",
                this, SLOT(registered(QString)));
    bus.connect(external, watcherPath, watcherName, "StatusNotifierItemUnregistered",
                this, SLOT(unregistered(QString)));
    auto request = QDBusMessage::createMethodCall(external, watcherPath, watcherName,
                                                 "RegisterStatusNotifierHost");
    request << host;
    bus.asyncCall(request, 2500);
    auto *pending = new QDBusPendingCallWatcher(
        bus.asyncCall(getAll(external, watcherPath, watcherName), 2500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending, source = external] {
        pending->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *pending;
        if (external == source && reply.isValid())
            for (const auto &name : reply.value().value("RegisteredStatusNotifierItems").toStringList())
                registered(name);
    });
}

void Tray::registered(const QString &name) { add(name, {}); }

void Tray::unregistered(const QString &name) {
    for (int i = entries.size() - 1; i >= 0; --i)
        if (entries[i].published() == name || entries[i].id() == name || entries[i].name == name)
            remove(i);
}

void Tray::ownerChanged(const QString &name, const QString &oldOwner, const QString &newOwner) {
    if (host.isEmpty())
        return;
    if (name == watcherName) {
        if (!owned && newOwner != external)
            bindWatcher();
        return;
    }
    if (!oldOwner.isEmpty())
        unregistered(name);
}

int Tray::find(const QString &id) const {
    for (int i = 0; i < entries.size(); ++i)
        if (entries.at(i).id() == id)
            return i;
    return -1;
}

void Tray::add(const QString &service, const QString &sender) {
    if (service.isEmpty() || entries.size() >= 128)
        return;
    const auto split = service.indexOf('/');
    const auto path = split < 0 ? QStringLiteral("/StatusNotifierItem") : service.mid(split);
    const auto name = split == 0 ? sender : service.left(split);
    if (!validPath(path) || name.isEmpty() || name.size() > 255 || name == watcherName || name == host)
        return;
    // Only the bus daemon is queried synchronously. Never wait for a client
    // in the desktop event loop, including while its registration is pending.
    const auto owner = name.startsWith(':') ? name : bus.interface()->serviceOwner(name).value();
    if (owner.isEmpty() || owner == bus.baseService())
        return;
    // Some clients use a separate bus connection for every exported item.
    if (!sender.isEmpty() && sender != owner) {
        const auto pid = bus.interface()->servicePid(owner);
        if (!pid.isValid() || pid.value() != bus.interface()->servicePid(sender).value())
            return;
    }
    const auto id = owner + path;
    if (find(id) >= 0) {
        refresh(id);
        return;
    }
    if (!names.watchedServices().contains(name))
        names.addWatchedService(name);
    entries.append(Entry{name, owner, path, {}, ++serial});
    bus.connect(owner, path, itemInterface, QString(), this, SLOT(changed(QDBusMessage)));
    bus.connect(owner, path, properties, "PropertiesChanged", this, SLOT(changed(QDBusMessage)));
    refresh(id);
}

void Tray::remove(int index) {
    const auto item = entries.takeAt(index);
    bus.disconnect(item.owner, item.path, itemInterface, QString(), this, SLOT(changed(QDBusMessage)));
    bus.disconnect(item.owner, item.path, properties, "PropertiesChanged", this, SLOT(changed(QDBusMessage)));
    if (std::none_of(entries.cbegin(), entries.cend(), [&](const Entry &e) { return e.name == item.name; }))
        names.removeWatchedService(item.name);
    if (!item.row.isEmpty()) {
        if (owned)
            emit watcher.StatusNotifierItemUnregistered(item.published());
        emit itemsChanged();
    }
}

void Tray::changed(const QDBusMessage &signal) {
    if (signal.member().startsWith("New") || signal.member() == "PropertiesChanged")
        refresh(signal.service() + signal.path());
}

void Tray::refresh(const QString &id) {
    const int index = find(id);
    if (index < 0)
        return;
    auto &item = entries[index];
    if (item.busy) {
        item.dirty = true;
        return;
    }
    item.busy = true;
    item.dirty = false;
    auto *pending = new QDBusPendingCallWatcher(
        bus.asyncCall(getAll(item.owner, item.path, itemInterface), 2500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
            [this, pending, id, generation = item.generation] {
        pending->deleteLater();
        const int current = find(id);
        if (current < 0 || entries[current].generation != generation)
            return;
        auto &entry = entries[current];
        entry.busy = false;
        QDBusPendingReply<QVariantMap> reply = *pending;
        if (!reply.isValid() || reply.value().isEmpty()) {
            if (++entry.failures >= 3) {
                remove(current);
                return;
            }
            QTimer::singleShot(entry.failures * 300, this, [this, id] { refresh(id); });
            return;
        }
        entry.failures = 0;
        if (entry.dirty)
            QTimer::singleShot(50, this, [this, id] { refresh(id); });
        const auto row = metadata(entry.owner, entry.path, reply.value());
        if (row == entry.row)
            return;
        const bool fresh = entry.row.isEmpty();
        if (fresh || row.value("appId") != entry.row.value("appId"))
            entry.pinKey = pinKey(row.value("appId").toString(), entry.name, entry.owner, bus);
        entry.row = row;
        if (fresh && owned)
            emit watcher.StatusNotifierItemRegistered(entry.published());
        emit itemsChanged();
    });
}

void Tray::send(const QString &id, const QString &method, const QVariantList &arguments) {
    const int index = find(id);
    if (index < 0 || entries[index].row.isEmpty())
        return;
    const auto &entry = entries[index];
    auto request = QDBusMessage::createMethodCall(entry.owner, entry.path, itemInterface, method);
    request.setArguments(arguments);
    bus.asyncCall(request, 2500);
}

void Tray::activate(const QString &id, int x, int y) { send(id, "Activate", {x, y}); }
void Tray::secondaryActivate(const QString &id, int x, int y) { send(id, "SecondaryActivate", {x, y}); }
void Tray::contextMenu(const QString &id, int x, int y) { send(id, "ContextMenu", {x, y}); }
void Tray::scroll(const QString &id, int delta, const QString &orientation) {
    if (orientation == "vertical" || orientation == "horizontal")
        send(id, "Scroll", {delta, orientation});
}
