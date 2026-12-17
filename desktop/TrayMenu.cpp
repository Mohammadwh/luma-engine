#include "TrayMenu.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QElapsedTimer>
#include <QSet>
#include <utility>

namespace {
constexpr auto menuInterface = "com.canonical.dbusmenu";
constexpr auto itemInterface = "org.kde.StatusNotifierItem";

QDBusMessage call(const QString &service, const QString &path, const QString &interface,
                  const QString &method, const QVariantList &args) {
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setAutoStartService(false);
    message.setArguments(args);
    return message;
}

QString label(const QString &raw) {
    // DBusMenu uses an underscore for a mnemonic, two for a literal underscore.
    QString text;
    for (qsizetype i = 0; i < raw.size() && text.size() < 512; ++i) {
        if (raw.at(i) == '_' && i + 1 < raw.size())
            ++i;
        text += raw.at(i);
    }
    return text.trimmed();
}

struct Node {
    int id = 0;
    QVariantMap properties;
    QVariantList children;

    bool decode(const QVariant &value) {
        if (value.metaType() != QMetaType::fromType<QDBusArgument>())
            return false;
        const auto data = value.value<QDBusArgument>();
        if (data.currentSignature() != "(ia{sv}av)")
            return false;
        data.beginStructure();
        data >> id >> properties >> children;
        data.endStructure();
        return true;
    }
};

QVariantList parseRows(const QDBusMessage &reply, int parent) {
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != "u(ia{sv}av)")
        return {};
    Node root;
    if (!root.decode(reply.arguments().value(1)) || root.id != parent)
        return {};
    QVariantList rows;
    QSet<int> seen;
    bool divider = true;
    for (const auto &child : std::as_const(root.children)) {
        if (rows.size() >= 512)
            break;
        Node node;
        if (!node.decode(child) || node.id == parent || seen.contains(node.id))
            continue;
        const auto &p = node.properties;
        if (!p.value("visible", true).toBool())
            continue;
        const bool separator = p.value("type").toString() == "separator";
        const auto toggle = p.value("toggle-type").toString();
        const auto icon = p.value("icon-name").toString().left(256);
        auto text = label(p.value("label").toString());
        if (text.isEmpty())
            text = p.value("accessible-desc").toString().left(512).trimmed();
        if (text.isEmpty())
            text = icon;
        if (separator ? divider : text.isEmpty())
            continue;
        divider = separator;
        seen.insert(node.id);
        rows << QVariantMap{{"id", node.id}, {"text", text}, {"icon", icon},
                            {"separator", separator}, {"enabled", !separator && p.value("enabled", true).toBool()},
                            {"checkable", toggle == "checkmark" || toggle == "radio"},
                            {"radio", toggle == "radio"}, {"checked", p.value("toggle-state").toInt() == 1},
                            {"submenu", p.value("children-display").toString() == "submenu" ||
                                            !node.children.isEmpty()}};
    }
    if (divider && !rows.isEmpty())
        rows.removeLast();
    return rows;
}
} // namespace

TrayMenu::TrayMenu(QDBusConnection connection) : bus(std::move(connection)) {
    owner.setConnection(bus);
    owner.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&owner, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        if (name == service)
            close();
    });
    refresh.setSingleShot(true);
    refresh.setInterval(75);
    connect(&refresh, &QTimer::timeout, this, [this] {
        if (!loading && !pages.isEmpty())
            load(false);
    });
}

void TrayMenu::open(const QVariantMap &item, int x, int y) {
    close();
    service = item.value("service").toString();
    itemPath = item.value("path").toString();
    menuPath = item.value("menu").toString();
    screenX = x;
    screenY = y;
    pages.append({0, item.value("title").toString()});
    if (!bus.isConnected() || !service.startsWith(':') || !itemPath.startsWith('/')) {
        close();
        return;
    }
    if (!menuPath.startsWith('/') || menuPath == "/" || menuPath == "/NO_DBUSMENU") {
        fallback();
        return;
    }
    owner.setWatchedServices({service});
    for (const auto *signal : {"LayoutUpdated", "ItemsPropertiesUpdated"})
        bus.connect(service, menuPath, menuInterface, signal, this, SLOT(scheduleRefresh(QDBusMessage)));
    load(true);
}

void TrayMenu::load(bool prepare) {
    const auto request = ++generation;
    loading = true;
    emit changed();
    if (request != generation)
        return;
    if (!prepare) {
        getLayout(request);
        return;
    }
    // AboutToShow lets apps populate dynamic menus. Even older exporters
    // without that optional method can still answer GetLayout.
    auto message = call(service, menuPath, menuInterface, "AboutToShow", {pages.last().id});
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(message, 500), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, request](auto *watcher) {
        watcher->deleteLater();
        if (request == generation)
            getLayout(request);
    });
}

void TrayMenu::getLayout(quint64 request) {
    const int parent = pages.last().id;
    const QStringList names{"type", "label", "enabled", "visible", "icon-name", "toggle-type",
                            "toggle-state", "children-display", "accessible-desc"};
    auto message = call(service, menuPath, menuInterface, "GetLayout", {parent, 1, names});
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(message, 1400), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, request, parent](auto *watcher) {
        watcher->deleteLater();
        if (request != generation)
            return;
        auto next = parseRows(watcher->reply(), parent);
        loading = false;
        if (next.isEmpty()) {
            if (canGoBack())
                back();
            else if (shown)
                close();
            else
                fallback();
            return;
        }
        rows = std::move(next);
        const bool first = !std::exchange(shown, true);
        emit changed();
        if (first && request == generation)
            emit opened();
    });
}

void TrayMenu::scheduleRefresh(const QDBusMessage &message) {
    if (!shown || message.service() != service || message.path() != menuPath || refresh.isActive())
        return;
    refresh.start();
}

void TrayMenu::trigger(int id) {
    if (!shown || loading)
        return;
    for (const QVariant &row : std::as_const(rows)) {
        const auto item = row.toMap();
        if (item.value("id").toInt() != id || !item.value("enabled").toBool())
            continue;
        if (item.value("submenu").toBool()) {
            if (pages.size() >= 16)
                return;
            for (const auto &page : std::as_const(pages))
                if (page.id == id)
                    return;
            pages.append({id, item.value("text").toString()});
            rows.clear();
            load(true);
        } else {
            sendMenuEvent(id, "clicked");
            close();
        }
        return;
    }
}

void TrayMenu::sendMenuEvent(int id, const QString &name) {
    QElapsedTimer clock;
    clock.start();
    auto message = call(service, menuPath, menuInterface, "Event",
                        {id, name, QVariant::fromValue(QDBusVariant(0)), uint(clock.msecsSinceReference())});
    bus.asyncCall(message, 1000);
}

void TrayMenu::back() {
    if (!canGoBack())
        return;
    pages.removeLast();
    rows.clear();
    load(true);
}

void TrayMenu::fallback() {
    // Some items draw their own menu instead of exporting DBusMenu.
    auto message = call(service, itemPath, itemInterface, "ContextMenu", {screenX, screenY});
    bus.asyncCall(message, 1000);
    close();
}

void TrayMenu::close() {
    if (pages.isEmpty())
        return;
    ++generation;
    refresh.stop();
    if (!owner.watchedServices().isEmpty()) {
        owner.setWatchedServices({});
        for (const auto *signal : {"LayoutUpdated", "ItemsPropertiesUpdated"})
            bus.disconnect(service, menuPath, menuInterface, signal, this, SLOT(scheduleRefresh(QDBusMessage)));
    }
    pages.clear();
    rows.clear();
    loading = shown = false;
    emit changed();
    emit dismissed();
}
