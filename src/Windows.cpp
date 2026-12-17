#include "Windows.h"
#include "HyprIPC.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QRegularExpression>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

namespace {
using Map = QVariantMap;
struct Catalog {
    QVariantList list;
    QHash<QString, QString> addresses;
    Map find(const QString &key) const {
        for (const auto &entry : list) {
            const auto item = entry.toMap();
            if (item.value("key") == key)
                return item;
        }
        return {};
    }
};

// Treat app metadata as untrusted. Only an address from a fresh compositor
// reply may enter a dispatcher, never a user-supplied string or window title.
bool readCatalog(const QString &dir, QDeadlineTimer deadline, Catalog &out) {
    if (dir.isEmpty())
        return false;
    const auto clients = HyprIPC::query(dir, "j/clients", deadline);
    if (!clients.isArray())
        return false;
    static const QRegularExpression addressPattern("^0x[0-9a-fA-F]{1,16}\\z");
    static const QRegularExpression idPattern("^[0-9a-fA-F]{1,16}\\z");
    static const QRegularExpression controls("[\\p{Cc}\\p{Cf}]");
    out = {};
    for (const auto &value : clients.array()) {
        const auto c = value.toObject();
        const auto address = c["address"].toString();
        const auto stable = c["stableId"].toString();
        const auto pid = c["pid"].toInt();
        auto app = c["class"].toString().left(100).remove(controls);
        if (!c["mapped"].toBool() || c["hidden"].toBool() || app == "luma" || pid <= 0 ||
            pid == QCoreApplication::applicationPid() || !addressPattern.match(address).hasMatch() ||
            !idPattern.match(stable).hasMatch())
            continue;
        const auto ws = c["workspace"].toObject();
        const int workspace = ws["id"].toInt();
        const int monitor = c["monitor"].toInt(-1);
        const auto at = c["at"].toArray(), size = c["size"].toArray();
        if (at.size() != 2 || size.size() != 2 || !at[0].isDouble() || !at[1].isDouble() ||
            size[0].toInt() <= 0 || size[1].toInt() <= 0)
            continue;
        const bool full = c["fullscreen"].toInt(-1) != 0;
        const bool blocked = full || c["pinned"].toBool() || !c["grouped"].toArray().isEmpty() ||
                             workspace <= 0 || ws["type"].toString() == "special" || monitor < 0 ||
                             !c["floating"].isBool();
        const auto identity = dir + ":" + address + ":" + QString::number(pid) + ":" + stable;
        const auto key = QString::fromLatin1(
            QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
        out.addresses.insert(key, address);
        out.list.append(Map{{"key", key},
                            {"app", app},
                            {"monitor", monitor},
                            {"workspace", workspace},
                            {"x", at[0].toInt()},
                            {"y", at[1].toInt()},
                            {"w", size[0].toInt()},
                            {"h", size[1].toInt()},
                            {"floating", c["floating"].toBool()},
                            {"fullscreen", full},
                            {"blocked", blocked}});
    }
    return true;
}

QRect placement(const QJsonArray &monitors, int monitor, const QString &mode, int gap) {
    for (const auto &entry : monitors) {
        const auto m = entry.toObject();
        if (m["id"].toInt(-1) != monitor)
            continue;
        const auto scale = m["scale"].toDouble();
        const auto r = m["reserved"].toArray();
        int w = m["width"].toInt(), h = m["height"].toInt();
        const int x = m["x"].toInt(), y = m["y"].toInt();
        if (scale < .25 || scale > 8 || w < 1 || h < 1 || w > 65536 || h > 65536 || x < -1000000 ||
            x > 1000000 || y < -1000000 || y > 1000000 || r.size() != 4)
            return {};
        for (const auto &v : r)
            if (v.toInt(-1) < 0 || v.toInt() > 65536)
                return {};
        if (m["transform"].toInt() & 1)
            std::swap(w, h);
        QRect area(x, y, qRound(w / scale), qRound(h / scale));
        area.adjust(r[0].toInt() + gap, r[1].toInt() + gap, -r[2].toInt() - gap, -r[3].toInt() - gap);
        if (mode == "left" || mode == "right") {
            const int left = (area.width() - gap) / 2;
            if (mode == "left")
                area.setWidth(left);
            else
                area.setLeft(area.left() + left + gap);
        } else if (mode == "center") {
            const int dx = qRound(area.width() * .15), dy = qRound(area.height() * .15);
            area.adjust(dx, dy, -dx, -dy);
        }
        return area.width() >= 80 && area.height() >= 60 ? area : QRect();
    }
    return {};
}

QRect geometry(const Map &m) {
    return {m.value("x").toInt(), m.value("y").toInt(), m.value("w").toInt(), m.value("h").toInt()};
}
bool sameDesktop(const Map &a, const Map &b) {
    return !a.isEmpty() && a.value("monitor") == b.value("monitor") &&
           a.value("workspace") == b.value("workspace");
}
} // namespace

Windows::Result Windows::execute(Operation operation, const QString &key, const QString &action, int gap,
                                 const QVariantMap &previous) {
    const auto dir = HyprIPC::socketDirectory();
    QDeadlineTimer deadline(3400);
    Result result;
    result.undo = previous;
    Catalog catalog;
    auto read = [&] {
        if (!readCatalog(dir, deadline, catalog)) {
            result.error = "Cannot read Hyprland windows. Check your session and refresh.";
            return false;
        }
        result.items = catalog.list;
        return true;
    };
    auto fail = [&](const QString &error) {
        result.error = error;
        return result;
    };
    if (!read())
        return result;
    if (!previous.isEmpty() && !sameDesktop(catalog.find(previous.value("key").toString()), previous))
        result.undo.clear();
    if (operation == Operation::List)
        return result;
    const bool restoring = operation == Operation::Restore;
    const auto before = catalog.find(key);
    if (before.isEmpty() || (restoring && result.undo.isEmpty()))
        return fail("That window is no longer available. Refresh and select it again.");
    const bool focus = action == "focus";
    const bool snap = action == "left" || action == "right" || action == "center" || action == "fill";
    if (gap < 0 || gap > 32 || (!restoring && !snap && !focus && action != "tile" && action != "float"))
        return fail("Unsupported action or gap.");
    if (!focus && before.value("blocked").toBool())
        return fail("Only Focus is available for this window.");
    const bool floating = restoring ? previous.value("floating").toBool() : action != "tile";
    const bool changeMode = before.value("floating").toBool() != floating;
    QRect target;
    if (snap) {
        const auto monitors = HyprIPC::query(dir, "j/monitors", deadline);
        target = placement(monitors.array(), before.value("monitor").toInt(), action, gap);
        if (!target.isValid())
            return fail("No usable monitor area for this placement.");
    } else if (restoring && floating)
        target = geometry(previous);
    if (!focus && !changeMode && (!target.isValid() || target == geometry(before))) {
        if (restoring)
            result.undo.clear();
        result.notice = "Already in that position.";
        return result;
    }
    bool sent = false;
    auto dispatch = [&](const QString &name, const QString &params) {
        if ((target.isValid() || sent) && !read())
            return false;
        const auto current = catalog.find(key);
        if (!sameDesktop(current, before) || (!focus && current.value("blocked").toBool())) {
            result.error = "Window changed or moved to another workspace. Refresh and retry.";
            return false;
        }
        if ((name == "window.resize" || name == "window.move") && !current.value("floating").toBool()) {
            result.error = "The window is still tiled. No resize or move was sent.";
            return false;
        }
        const auto address = catalog.addresses.value(key);
        const auto cmd =
            "/dispatch hl.dsp." + name + "({window='address:" + address + "'" + params + "})";
        if (HyprIPC::requestBytes(dir, cmd.toLatin1(), deadline).trimmed() != "ok") {
            result.error = "Action not confirmed. Check Hyprland Lua support and refresh.";
            return false;
        }
        sent = true;
        if (!restoring && !focus)
            result.undo = before;
        return true;
    };
    if (focus) {
        if (dispatch("focus", {}))
            result.notice = "Focus requested.";
        return result;
    }
    if (changeMode && !dispatch("window.float", floating ? ",action='enable'" : ",action='disable'"))
        return result;
    if (target.isValid()) {
        auto coords = [](int x, int y) { return QString(",x=%1,y=%2,relative=false").arg(x).arg(y); };
        if (!dispatch("window.resize", coords(target.width(), target.height())) ||
            !dispatch("window.move", coords(target.x(), target.y())))
            return result;
    }
    // Give clients and compositor animations time to settle, off the GUI thread.
    for (int delay : {20, 60, 100, 150, 220}) {
        QThread::msleep(delay);
        if (!read())
            return result;
        const auto now = catalog.find(key);
        if (!sameDesktop(now, before))
            return fail("Window closed or moved during the action. Refresh and retry.");
        if (now.value("floating").toBool() == floating &&
            (!target.isValid() || geometry(now) == target)) {
            if (restoring)
                result.undo.clear();
            result.notice = restoring ? "Previous placement restored." : "Placement applied.";
            return result;
        }
    }
    return fail("Requested placement was not confirmed. The app may limit its size.");
}

Windows::Windows(QObject *parent) : QObject(parent) {
    connect(&job, &QFutureWatcher<Result>::finished, this, [this] {
        result = job.result();
        working = false;
        emit changed();
    });
}
void Windows::start(Operation operation, const QString &key, const QString &action, int gap) {
    if (working)
        return;
    working = true;
    result.error.clear();
    result.notice.clear();
    job.setFuture(QtConcurrent::run(&Windows::execute, operation, key, action, gap, result.undo));
    emit changed();
}
void Windows::refresh() { start(Operation::List); }
void Windows::run(const QString &key, const QString &action, int gap) {
    start(Operation::Apply, key, action, gap);
}
void Windows::undo() {
    if (undoAvailable())
        start(Operation::Restore, result.undo.value("key").toString());
}
