#include "WindowPreviews.h"

#include <QMutex>
#include <QSocketNotifier>
#include <QtEndian>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/socket.h>
#include <unistd.h>

namespace {
constexpr int MaxWindows = 8;
constexpr int Header = 9;
constexpr QSize Legacy(208, 128);
constexpr int MaxWidth = 640, MaxHeight = 400;
constexpr int MaxBytes = Header + MaxWidth * MaxHeight * 4;
constexpr QLatin1StringView Prefix("image://lumawindows/");
} // namespace

// The QML loader runs off-thread and may outlive the shell controller. Never
// give it access to the socket, QObject properties or the event loop.
struct WindowPreviews::Store {
    QMutex mutex;
    QHash<QString, QImage> images;
};

class WindowPreviews::Provider final : public QQuickImageProvider {
    std::shared_ptr<Store> store;

  public:
    explicit Provider(std::shared_ptr<Store> data)
        : QQuickImageProvider(Image, ForceAsynchronousImageLoading), store(std::move(data)) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override {
        QImage result;
        {
            QMutexLocker lock(&store->mutex);
            result = store->images.value(id);
        }
        if (size)
            *size = result.size();
        if (!result.isNull() && !requested.isEmpty() &&
            (requested.width() < result.width() || requested.height() < result.height()))
            return result.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return result;
    }
};

int WindowPreviews::takeSocket() {
    const auto value = qgetenv("LUMA_PREVIEW_FD");
    qunsetenv("LUMA_PREVIEW_FD");
    bool ok = false;
    const int socket = value.toInt(&ok);
    if (!ok || socket <= STDERR_FILENO)
        return -1;
    // Ignore stale environment entries without touching unrelated descriptors.
    int type = 0;
    socklen_t length = sizeof(type);
    sockaddr_storage peer{};
    socklen_t peerLength = sizeof(peer);
    if (::getsockopt(socket, SOL_SOCKET, SO_TYPE, &type, &length) || type != SOCK_DGRAM ||
        ::getpeername(socket, reinterpret_cast<sockaddr *>(&peer), &peerLength) || peer.ss_family != AF_UNIX)
        return -1;
    const int flags = ::fcntl(socket, F_GETFL);
    if (::fcntl(socket, F_SETFD, FD_CLOEXEC) < 0 || flags < 0 ||
        ::fcntl(socket, F_SETFL, flags | O_NONBLOCK) < 0) {
        ::close(socket);
        return -1;
    }
    return socket;
}

WindowPreviews::WindowPreviews(int socketFd, QObject *parent)
    : QObject(parent), store(std::make_shared<Store>()), fd(socketFd) {
    if (fd < 0)
        return;
    notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &WindowPreviews::receive);
    timer.setInterval(350);
    connect(&timer, &QTimer::timeout, this, &WindowPreviews::refresh);
}

WindowPreviews::~WindowPreviews() {
    if (fd >= 0) {
        notifier->setEnabled(false);
        if (!visible.isEmpty())
            ::send(fd, "C", 1, MSG_DONTWAIT | MSG_NOSIGNAL);
        ::close(fd);
    }
    QMutexLocker lock(&store->mutex);
    store->images.clear();
}

QQuickImageProvider *WindowPreviews::createProvider() const {
    return new Provider(store);
}

void WindowPreviews::setRefreshMode(int mode) {
    const bool snapshot = mode == 2;
    const int ms = mode == 1 ? 1000 : 350;
    if (fd < 0 || (timer.interval() == ms && once == snapshot))
        return;
    timer.setInterval(ms);
    once = snapshot;
    snapshots.clear();
    if (once) {
        for (auto id : std::as_const(visible))
            if (sources.contains(QString::number(id)))
                snapshots.insert(id);
    }
    schedule();
}

void WindowPreviews::schedule() {
    // Snapshot mode only retries missing replies for a bounded time.
    retryBudget = 9;
    if (visible.isEmpty() || (once && snapshots.size() == visible.size()))
        timer.stop();
    else if (!timer.isActive())
        timer.start();
}

void WindowPreviews::show(const QVariantList &keys, int width, int height) {
    if (fd < 0)
        return;
    QList<quint32> next;
    for (const auto &key : keys) {
        bool ok = false;
        const auto id = key.toDouble(&ok);
        if (!ok || !(id >= 1 && id <= std::numeric_limits<quint32>::max()) ||
            id != quint32(id) || next.contains(quint32(id)))
            continue;
        next.append(quint32(id));
        if (next.size() == MaxWindows)
            break;
    }
    // Keep the original five-byte request for standard and compact cards.
    const QSize desired = next.isEmpty() || (width <= 222 && height <= Legacy.height())
        ? Legacy
        : QSize(qBound(Legacy.width(), width, MaxWidth), qBound(Legacy.height(), height, MaxHeight));
    const bool resizing = desired != bounds;
    if (next == visible && !resizing)
        return;
    bounds = desired;
    if (resizing)
        snapshots.clear();
    bool changed = false, removed = resizing && !visible.isEmpty();
    for (const auto key : std::as_const(visible)) {
        if (!next.contains(key)) {
            removed = true;
            snapshots.remove(key);
            changed |= publish(key, {});
        }
    }
    if (removed) {
        ::send(fd, "C", 1, MSG_DONTWAIT | MSG_NOSIGNAL);
        pending.clear();
    }
    for (const auto key : std::as_const(next))
        if (!snapshots.contains(key) && (resizing || !visible.contains(key) || (removed && !sources.contains(QString::number(key)))))
            request(key);
    visible = next;
    schedule();
    if (changed)
        emit framesChanged();
}

bool WindowPreviews::request(quint32 key) {
    char packet[Header] = {'V'};
    const ssize_t bytes = bounds == Legacy ? 5 : Header;
    qToBigEndian(quint16(bounds.width()), packet + 5);
    qToBigEndian(quint16(bounds.height()), packet + 7);
    qToBigEndian(key, packet + 1);
    // A full queue is transient. Retry from the timer, without waiting here.
    if (::send(fd, packet, bytes, MSG_DONTWAIT | MSG_NOSIGNAL) != bytes)
        return false;
    pending.insert(key, 1);
    return true;
}

void WindowPreviews::refresh() {
    if (once && --retryBudget == 0) {
        timer.stop();
        return;
    }
    bool changed = false;
    for (const auto key : std::as_const(visible)) {
        if (snapshots.contains(key))
            continue;
        // Keep at most one outstanding request per window. Discard an old
        // image if the compositor stops returning frames for this task.
        auto inFlight = pending.find(key);
        if (inFlight != pending.end()) {
            if (++inFlight.value() <= 3)
                continue;
            pending.erase(inFlight);
            changed |= publish(key, {});
        }
        if (!request(key))
            changed |= publish(key, {});
    }
    if (changed)
        emit framesChanged();
}

void WindowPreviews::receive() {
    if (receiveBuffer.isEmpty())
        receiveBuffer.resize(MaxBytes);
    bool changed = false;
    // Limit work per activation so input and the main control socket stay live.
    for (int i = 0; i < MaxWindows; ++i) {
        const auto n = ::recv(fd, receiveBuffer.data(), MaxBytes, MSG_DONTWAIT | MSG_TRUNC);
        if (n < 0)
            break;
        const char *data = receiveBuffer.constData();
        if (n < Header || n > MaxBytes || data[0] != 'V')
            continue;
        const auto key = qFromBigEndian<quint32>(data + 1);
        const int width = qFromBigEndian<quint16>(data + 5);
        const int height = qFromBigEndian<quint16>(data + 7);
        if (!pending.contains(key) || width > bounds.width() || height > bounds.height() ||
            (width == 0) != (height == 0) || n != Header + width * height * 4)
            continue;
        pending.remove(key);
        QImage image;
        if (width) {
            image = QImage(width, height, QImage::Format_RGBA8888_Premultiplied);
            if (image.isNull())
                continue;
            std::memcpy(image.bits(), data + Header, size_t(n - Header));
        }
        if (once) {
            snapshots.insert(key);
            if (snapshots.size() == visible.size())
                timer.stop();
        }
        changed |= publish(key, image);
    }
    if (changed)
        emit framesChanged();
}

bool WindowPreviews::publish(quint32 key, const QImage &image) {
    const auto name = QString::number(key);
    const auto old = sources.value(name).toString();
    const auto id = old.mid(Prefix.size());
    QMutexLocker lock(&store->mutex);
    if (store->images.value(id) == image)
        return false;
    store->images.remove(id);
    if (image.isNull()) {
        sources.remove(name);
    } else {
        const auto token = name + '/' + QString::number(++serial);
        store->images.insert(token, image);
        sources.insert(name, Prefix + token);
    }
    return true;
}
