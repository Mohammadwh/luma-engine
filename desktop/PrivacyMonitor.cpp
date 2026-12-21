#include "PrivacyMonitor.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSet>
#include <QSocketNotifier>
#include <QTimer>
#include <pipewire/pipewire.h>
#include <sys/inotify.h>
#include <unistd.h>
#include <algorithm>
#include <map>

namespace {
QString label(QString value) {
    value = value.simplified().left(80);
    value.removeIf([](QChar c) { return c.category() == QChar::Other_Format || c.category() == QChar::Other_Control; });
    return value;
}
QString prop(const spa_dict *props, const char *key) {
    return props ? QString::fromUtf8(spa_dict_lookup(props, key)) : QString{};
}
QString application(const spa_dict *props) {
    auto app = prop(props, PW_KEY_APP_NAME);
    if (app.isEmpty()) app = prop(props, PW_KEY_APP_PROCESS_BINARY);
    return label(app);
}
}

QStringList CaptureUse::Graph::users(bool video) const {
    const auto source = video ? "Video/Source" : "Audio/Source";
    const auto stream = video ? "Stream/Input/Video" : "Stream/Input/Audio";
    QSet<uint> reachable;
    for (auto i = nodes.cbegin(); i != nodes.cend(); ++i) {
        const auto &n = i.value();
        if (!n.running || n.monitor || !n.mediaClass.startsWith(source)) continue;
        if (video && (n.role == "Screen" || n.role == "ScreenCapture" ||
            (n.role != "Camera" && n.api != "libcamera" && n.api != "v4l2"))) continue;
        reachable.insert(i.key());
    }
    // A filter may sit between a microphone and its consumer. A speaker
    // monitor, a playback stream and screen sharing aren't camera/mic use.
    for (int depth = 0; depth < 12; ++depth) {
        const auto before = reachable.size();
        for (const auto &link : links)
            if (reachable.contains(link.output)) reachable.insert(link.input);
        if (before == reachable.size()) break;
    }
    QStringList result;
    for (const auto id : reachable) {
        const auto n = nodes.value(id);
        if (!n.running || n.mediaClass != stream || n.monitor) continue;
        auto app = n.app.isEmpty() ? clients.value(n.client) : n.app;
        if (app.isEmpty()) app = "Unknown application";
        if (!result.contains(app)) result.append(app);
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

// Drive PipeWire from the Qt event loop. Bind only node/link/client info,
// never media ports. Reconnect after a service restart without polling.
class PrivacyMonitor::Watch : public QObject {
    struct Object {
        Watch *owner;
        uint32_t id;
        pw_proxy *proxy;
        spa_hook listener{};
        ~Object() {
            spa_hook_remove(&listener);
            pw_proxy_destroy(proxy);
        }
    };
    PrivacyMonitor &ui;
    pw_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_registry *registry = nullptr;
    spa_hook coreHook{}, registryHook{};
    QSocketNotifier *events = nullptr;
    QTimer retry, refresh, deviceDelay;
    CaptureUse::Graph graph;
    std::map<uint32_t,std::unique_ptr<Object>> objects;
    int devices = -1;
    QProcess owners;
    QStringList cameraUsers;
    bool dirty = false;

    void closeGraph() {
        delete events;
        events = nullptr;
        objects.clear();
        if (registry) {
            spa_hook_remove(&registryHook);
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(registry));
            registry = nullptr;
        }
        if (core) {
            spa_hook_remove(&coreHook);
            pw_core_disconnect(core);
            core = nullptr;
        }
        if (context) pw_context_destroy(context);
        context = nullptr;
        if (loop) {
            pw_loop_leave(loop);
            pw_loop_destroy(loop);
            loop = nullptr;
        }
        graph = {};
    }
    void publish() {
        const auto audio = graph.users(false);
        auto video = graph.users(true);
        for (const auto &app : cameraUsers) if (!video.contains(app)) video.append(app);
        const bool valid = registry && !retry.isActive();
        if (ui.audio == audio && ui.video == video && ui.online == valid) return;
        ui.audio = audio;
        ui.video = video;
        ui.online = valid;
        emit ui.changed();
    }
    void scheduleRetry() {
        if (events) events->setEnabled(false);
        if (!retry.isActive()) {
            retry.start();
            graph = {};
            refresh.start();
        }
    }
    static void changedNode(void *data, const pw_node_info *info) {
        auto &obj = *static_cast<Object *>(data);
        auto &node = obj.owner->graph.nodes[obj.id];
        if ((info->change_mask & PW_NODE_CHANGE_MASK_PROPS) && info->props) {
            const auto *p = info->props;
            node.mediaClass = prop(p, PW_KEY_MEDIA_CLASS);
            node.api = prop(p, PW_KEY_DEVICE_API);
            node.role = prop(p, PW_KEY_MEDIA_ROLE);
            node.app = application(p);
            node.monitor = prop(p, PW_KEY_STREAM_CAPTURE_SINK) == "true";
            bool ok = false;
            node.client = prop(p, PW_KEY_CLIENT_ID).toUInt(&ok);
            if (!ok) node.client = ~0u;
        }
        node.running = info->state == PW_NODE_STATE_RUNNING;
        obj.owner->refresh.start();
    }
    static void changedLink(void *data, const pw_link_info *info) {
        auto &obj = *static_cast<Object *>(data);
        if (info->state == PW_LINK_STATE_ACTIVE)
            obj.owner->graph.links[obj.id] = {info->output_node_id, info->input_node_id};
        else
            obj.owner->graph.links.remove(obj.id);
        obj.owner->refresh.start();
    }
    static void changedClient(void *data, const pw_client_info *info) {
        auto &obj = *static_cast<Object *>(data);
        if ((info->change_mask & PW_CLIENT_CHANGE_MASK_PROPS) && info->props) obj.owner->graph.clients[obj.id] = application(info->props);
        obj.owner->refresh.start();
    }
    static void add(void *data, uint32_t id, uint32_t, const char *type, uint32_t version, const spa_dict *) {
        auto &self = *static_cast<Watch *>(data);
        const bool node = !strcmp(type, PW_TYPE_INTERFACE_Node);
        const bool link = !strcmp(type, PW_TYPE_INTERFACE_Link);
        if (!node && !link && strcmp(type, PW_TYPE_INTERFACE_Client)) return;
        const uint32_t supported = node ? PW_VERSION_NODE : link ? PW_VERSION_LINK : PW_VERSION_CLIENT;
        auto *proxy = static_cast<pw_proxy *>(pw_registry_bind(self.registry, id, type, std::min(version, supported), 0));
        if (!proxy) return;
        auto &obj = self.objects[id];
        obj.reset(new Object{&self, id, proxy});
        static const pw_node_events nodes{.version=PW_VERSION_NODE_EVENTS, .info=changedNode};
        static const pw_link_events links{.version=PW_VERSION_LINK_EVENTS, .info=changedLink};
        static const pw_client_events clients{.version=PW_VERSION_CLIENT_EVENTS, .info=changedClient};
        if (node) pw_node_add_listener(reinterpret_cast<pw_node *>(proxy), &obj->listener, &nodes, obj.get());
        else if (link) pw_link_add_listener(reinterpret_cast<pw_link *>(proxy), &obj->listener, &links, obj.get());
        else pw_client_add_listener(reinterpret_cast<pw_client *>(proxy), &obj->listener, &clients, obj.get());
    }
    static void remove(void *data, uint32_t id) {
        auto &self = *static_cast<Watch *>(data);
        if (!self.objects.erase(id)) return;
        self.graph.nodes.remove(id);
        self.graph.clients.remove(id);
        self.graph.links.remove(id);
        self.refresh.start();
    }
    void connectGraph() {
        closeGraph();
        loop = pw_loop_new(nullptr);
        if (!loop) return scheduleRetry();
        pw_loop_enter(loop);
        context = pw_context_new(loop, nullptr, 0);
        if (!context || !(core = pw_context_connect(context, nullptr, 0))) return scheduleRetry();
        static const pw_core_events ce{.version=PW_VERSION_CORE_EVENTS,
            .error=[](void *p, uint32_t id, int, int result, const char *) {
                if (id == PW_ID_CORE && (result == -EPIPE || result == -ECONNRESET || result == -ENOTCONN)) static_cast<Watch *>(p)->scheduleRetry();
            }};
        pw_core_add_listener(core, &coreHook, &ce, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        if (!registry) return scheduleRetry();
        static const pw_registry_events re{.version=PW_VERSION_REGISTRY_EVENTS, .global=add, .global_remove=remove};
        pw_registry_add_listener(registry, &registryHook, &re, this);
        events = new QSocketNotifier(pw_loop_get_fd(loop), QSocketNotifier::Read, this);
        connect(events, &QSocketNotifier::activated, this, [this] {
            const int rc = pw_loop_iterate(loop, 0);
            if (rc < 0 && rc != -EINTR && rc != -EAGAIN) scheduleRetry();
        });
        refresh.start();
    }
    // Some clients still open a V4L2 device directly. Inspect its local
    // holders only on open, close or hotplug, with no recurring /proc scan.
    void scanVideo() {
        if (owners.state() != QProcess::NotRunning) { dirty = true; return; }
        QStringList paths;
        for (const auto &name : QDir("/dev").entryList({"video[0-9]*"}, QDir::System)) {
            const auto path = "/dev/" + name;
            if (QFileInfo(path).isSymLink()) continue;
            paths << path;
            if (devices >= 0)
                inotify_add_watch(devices, QFile::encodeName(path), IN_OPEN|IN_CLOSE|IN_DELETE_SELF);
        }
        if (paths.isEmpty()) { cameraUsers.clear(); publish(); return; }
        owners.start("/usr/bin/fuser", paths);
    }
    void setupVideo() {
        devices = inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
        if (devices < 0) return;
        const int root = inotify_add_watch(devices, "/dev", IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO);
        auto *notifier = new QSocketNotifier(devices, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this,root] {
            alignas(inotify_event) char buf[8192];
            ssize_t size;
            while ((size = ::read(devices, buf, sizeof(buf))) > 0) {
                for (ssize_t i = 0; i < size;) {
                    const auto *ev = reinterpret_cast<const inotify_event *>(buf+i);
                    if (ev->wd != root || (ev->len && !strncmp(ev->name, "video", 5))) deviceDelay.start();
                    i += sizeof(*ev) + ev->len;
                }
            }
        });
        deviceDelay.setSingleShot(true);
        deviceDelay.setInterval(130);
        connect(&deviceDelay, &QTimer::timeout, this, &Watch::scanVideo);
        owners.setStandardErrorFile(QProcess::nullDevice());
        connect(&owners, &QProcess::finished, this, [this] {
            cameraUsers.clear();
            const auto pids = owners.readAllStandardOutput().simplified().split(' ');
            for (const auto &pid : pids) {
                if (!pid.toUInt()) continue;
                QFile comm("/proc/" + QString::number(pid.toUInt()) + "/comm");
                if (!comm.open(QIODevice::ReadOnly)) continue;
                const auto app = label(QString::fromUtf8(comm.read(100)));
                if (app.isEmpty() || app == "pipewire" || app == "wireplumber") continue;
                if (!cameraUsers.contains(app)) cameraUsers << app;
            }
            publish();
            if (dirty) { dirty = false; deviceDelay.start(); }
        });
        scanVideo();
    }
  public:
    explicit Watch(PrivacyMonitor &owner) : ui(owner) {
        pw_init(nullptr, nullptr);
        refresh.setSingleShot(true);
        refresh.setInterval(25);
        retry.setSingleShot(true);
        retry.setInterval(4000);
        connect(&refresh, &QTimer::timeout, this, &Watch::publish);
        connect(&retry, &QTimer::timeout, this, &Watch::connectGraph);
        connectGraph();
        setupVideo();
    }
    ~Watch() override {
        if (owners.state() != QProcess::NotRunning) { owners.kill(); owners.waitForFinished(500); }
        if (devices >= 0) ::close(devices);
        closeGraph();
        pw_deinit();
    }
};
PrivacyMonitor::PrivacyMonitor(QObject *parent) : QObject(parent) {}
PrivacyMonitor::~PrivacyMonitor() = default;
void PrivacyMonitor::start() {
    if (!watch && qgetenv("LUMA_PRIVATE_PREVIEW") != "1")
        watch = std::make_unique<Watch>(*this);
}
