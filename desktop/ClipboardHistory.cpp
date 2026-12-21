#include "ClipboardHistory.h"
#include "wlr-data-control-client-protocol.h"
#include <QBuffer>
#include <QGuiApplication>
#include <QImageReader>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>
#include <utility>
#include <wayland-client.h>

namespace {
constexpr qsizetype MiB = 1024 * 1024;
constexpr qsizetype maxBytes = 32 * MiB;
constexpr qsizetype maxItems = 25;
constexpr qsizetype maxPinned = 10;
const QByteArray own = "application/x-luma-clipboard-history";
const QByteArray png = "image/png";
const QByteArray files = "application/x-luma-uri-list";
const QByteArray uris = "text/uri-list";
const QByteArray gnome = "x-special/gnome-copied-files";
const QByteArray utf = "text/plain;charset=utf-8";
const QByteArray plain = "text/plain";
qsizetype limit(const QByteArray &format) {
    return format == png ? 16 * MiB : MiB;
}
bool nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) >= 0;
}
} // namespace

QByteArray ClipboardHistory::chooseFormat(const QList<QByteArray> &formats) {
    QByteArray type;
    const QList<QByteArray> order{files, uris, gnome, png, utf, plain, "utf8_string"};
    qsizetype best = order.size();
    for (const auto &raw : formats) {
        auto name = raw.toLower().replace(" ", "");
        // Exclusion markers apply to the entire offer, including plain text alternatives.
        if (name == own || name.contains("password") || name.contains("sensitive") ||
            name.contains("secret") || name.contains("confidential") || name.contains("private") ||
            name.contains("keepass") || name.contains("excludeclip") || name.contains("concealed") ||
            name.contains("1password"))
            return {};
        const auto rank = order.indexOf(name);
        if (rank >= 0 && rank < best) {
            type = raw;
            best = rank;
        }
    }
    return type;
}

ClipboardHistory::Entry ClipboardHistory::decode(const QByteArray &mime, QByteArray data) {
    Entry entry;
    const auto type = mime.toLower().replace(" ", "");
    if (data.isEmpty() || data.size() > limit(type) || chooseFormat({mime}).isEmpty())
        return {};
    if (type == png) {
        if (!data.startsWith("\x89PNG\r\n\x1a\n"))
            return {};
        QBuffer input(&data);
        input.open(QIODevice::ReadOnly);
        QImageReader reader(&input, "png");
        reader.setAutoDetectImageFormat(false);
        const auto size = reader.size();
        if (!size.isValid() || size.isEmpty() || size.width() > 8192 || size.height() > 8192 ||
            qint64(size.width()) * size.height() > 16 * 1024 * 1024)
            return {};
        if (size.width() > 160 || size.height() > 90)
            reader.setScaledSize(size.scaled(160, 90, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
        const QImage image = reader.read();
        QBuffer thumb;
        thumb.open(QIODevice::WriteOnly);
        if (image.isNull() || !image.save(&thumb, "PNG"))
            return {};
        entry.kind = "image";
        entry.title = QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
        entry.thumbnail = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(thumb.data().toBase64());
    } else if (type == files || type == uris || type == gnome) {
        if (data.count('\n') > 4096 || data.contains('\0'))
            return {};
        int count = 0;
        QByteArray encoded;
        QString first;
        for (const auto &raw : data.split('\n')) {
            const auto line = raw.trimmed();
            if (line.isEmpty() || line.startsWith('#') ||
                (type == gnome && (line == "copy" || line == "cut")))
                continue;
            auto url = QUrl::fromEncoded(line, QUrl::StrictMode);
            if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() ||
                !url.path().startsWith('/') || url.path().contains(QChar::Null) ||
                url.hasQuery() || url.hasFragment())
                return {};
            if (!count++)
                first = url.fileName().isEmpty() ? url.path() : url.fileName();
            encoded += url.toEncoded() + '\n';
            if (encoded.size() > MiB)
                return {};
        }
        if (!count)
            return {};
        entry.kind = "files";
        entry.title = first.left(120) + (count > 1 ? QStringLiteral("  +%1").arg(count - 1) : QString());
        data = std::move(encoded);
    } else {
        if (data.endsWith('\0'))
            data.chop(1);
        if (data.isEmpty() || data.contains('\0') || !data.isValidUtf8())
            return {};
        entry.kind = "text";
        entry.title = QString::fromUtf8(data).left(512);
    }
    entry.data = std::move(data);
    return entry;
}

ClipboardHistory::Entry ClipboardHistory::corrected(const Entry &source) {
    if (source.kind != "text" || source.data.size() > 65536)
        return {};
    // Physical US and Iranian (ISIRI 9147) keys. Uppercase letters represent
    // Shift, including H for آ, C for ژ and B for a zero-width non-joiner.
    static const QString us = QStringLiteral("qwertyuiop[]asdfghjkl;'zxcvbnm,1234567890"
                                              "QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?@#$%^&()_");
    static const QString ir = QStringLiteral("ضصثقفغعهخحجچشسیبلاتنمکگظطزرذدپو۱۲۳۴۵۶۷۸۹۰"
                                              "ًٌٍَُِّْ][}{ؤئيإأآة»«:؛كٓژٰ\u200cٔء><؟٬٫﷼٪×،)(ـ");
    Q_ASSERT(us.size() == ir.size());
    QString text = QString::fromUtf8(source.data);
    bool latin = false, persian = false;
    for (const QChar ch : std::as_const(text)) {
        if (ch.isLetter() && ch.script() == QChar::Script_Latin) latin = true;
        if (ch.isLetter() && ch.script() == QChar::Script_Arabic) persian = true;
    }
    // Mixed-language strings have no single unambiguous direction.
    if (latin == persian) return {};
    const auto &from = latin ? us : ir;
    const auto &to = latin ? ir : us;
    for (auto &ch : text) {
        const auto index = from.indexOf(ch);
        if (index >= 0) ch = to.at(index);
    }
    if (text.toUtf8() == source.data) return {};
    auto result = decode(utf, text.toUtf8());
    // This temporary selection must not reorder or change the original pin.
    result.id = -1;
    return result;
}

QList<QByteArray> ClipboardHistory::Entry::formats() const {
    if (kind == "files")
        return {files, uris, gnome, "application/x-kde-cutselection", utf, plain};
    if (kind == "image")
        return {png};
    return {utf, plain, "UTF8_STRING"};
}

QByteArray ClipboardHistory::Entry::encode(const QByteArray &mime) const {
    if (!formats().contains(mime))
        return {};
    if (kind != "files" || mime == files)
        return data;
    // Replaying a history item must never repeat an old Cut operation.
    if (mime == uris)
        return QByteArray(data).replace("\n", "\r\n");
    if (mime == gnome)
        return "copy\n" + data.chopped(1);
    if (mime == "application/x-kde-cutselection")
        return "0";
    QList<QByteArray> paths;
    for (const auto &line : data.split('\n'))
        if (!line.isEmpty())
            paths << QUrl::fromEncoded(line).toLocalFile().toUtf8();
    return paths.join('\n');
}

// A private connection on its own event loop keeps image decoding and slow clipboard
// peers off the taskbar's UI thread. The worker never touches Qt's own Wayland socket.
class ClipboardHistory::Monitor final : public QObject {
    using Device = zwlr_data_control_device_v1;
    using Manager = zwlr_data_control_manager_v1;
    using Offer = zwlr_data_control_offer_v1;
    using Source = zwlr_data_control_source_v1;
    ClipboardHistory *owner;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_seat *seat = nullptr;
    Manager *manager = nullptr;
    Device *device = nullptr;
    // A separate v2 device exists for one explicit correction only. The
    // history monitor stays at v1 and never records highlighted text.
    uint32_t primaryName = 0;
    Device *oneShot = nullptr;
    quint32 fixing = 0, publishingFix = 0;
    QSocketNotifier *reader = nullptr, *writer = nullptr;
    QHash<Offer *, QList<QByteArray>> formats;
    QHash<Source *, Entry> sources;
    wl_callback *confirmation = nullptr;
    Source *pending = nullptr;
    quint64 generation = 0, sequence = 0;
    bool suspended = false, stopped = false;

    struct Transfer : QObject {
        const int fd;
        QByteArray data;
        qsizetype offset = 0;
        QSocketNotifier notifier;
        Transfer(int fd, QSocketNotifier::Type type, QObject *parent)
            : QObject(parent), fd(fd), notifier(fd, type) {}
        ~Transfer() override {
            notifier.setEnabled(false);
            ::close(fd);
        }
    };
    QList<Transfer *> reads;
    Transfer *fixReader = nullptr;
    void closeFix() {
        if (fixReader) endRead(fixReader);
        if (oneShot) zwlr_data_control_device_v1_destroy(oneShot);
        oneShot = nullptr;
        fixing = 0;
    }
    void failFix() {
        closeFix();
        QMetaObject::invokeMethod(owner, [history = owner] {
            history->activating = false;
            emit history->fixFailed("Select English or Persian text, or copy it and use Win+V.");
        });
    }
    int writes = 0;

    void setAvailable(bool ready) {
        QMetaObject::invokeMethod(owner, [history = owner, ready] {
            history->connected = ready;
            if (!ready)
                history->activating = false;
            emit history->changed();
        });
    }
    void stop() {
        if (stopped)
            return;
        stopped = true;
        reader->setEnabled(false);
        writer->setEnabled(false);
        setAvailable(false);
    }
    void flush() {
        if (stopped)
            return;
        const int result = wl_display_flush(display);
        if (result < 0 && errno != EAGAIN)
            stop();
        else
            writer->setEnabled(result < 0);
    }

    void added(wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
        if (version >= 2 && !strcmp(interface, zwlr_data_control_manager_v1_interface.name))
            primaryName = name;
        // Bind v1 deliberately. PRIMARY selection (text merely highlighted) is v2 only.
        if (!manager && !strcmp(interface, zwlr_data_control_manager_v1_interface.name))
            manager = static_cast<Manager *>(
                wl_registry_bind(registry, name, &zwlr_data_control_manager_v1_interface, 1));
        if (!seat && !strcmp(interface, wl_seat_interface.name))
            seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
        if (!manager || !seat || device)
            return;
        static const zwlr_data_control_device_v1_listener listener{
            [](void *arg, Device *, Offer *offer) { static_cast<Monitor *>(arg)->offered(offer); },
            [](void *arg, Device *, Offer *offer) { static_cast<Monitor *>(arg)->selected(offer); },
            [](void *arg, Device *) { static_cast<Monitor *>(arg)->stop(); }, nullptr};
        device = zwlr_data_control_manager_v1_get_data_device(manager, seat);
        zwlr_data_control_device_v1_add_listener(device, &listener, this);
        setAvailable(true);
    }
    void offered(Offer *offer) {
        static const zwlr_data_control_offer_v1_listener listener{
            [](void *arg, Offer *offer, const char *type) {
                auto &types = static_cast<Monitor *>(arg)->formats[offer];
                if (types.size() < 128 && strlen(type) <= 256)
                    types.append(type);
                else if (types.size() <= 128)
                    types.append(own); // Reject the entire malformed offer.
            }};
        formats.insert(offer, {});
        zwlr_data_control_offer_v1_add_listener(offer, &listener, this);
    }
    void selected(Offer *offer) {
        if (fixing) failFix(); // A concurrent Copy always wins.
        if (!offer)
            return;
        const auto mime = chooseFormat(formats.take(offer));
        if (!suspended && !mime.isEmpty())
            receive(offer, mime);
        zwlr_data_control_offer_v1_destroy(offer);
    }
    void endRead(Transfer *pipe) {
        if (fixReader == pipe) fixReader = nullptr;
        reads.removeOne(pipe);
        pipe->notifier.setEnabled(false);
        pipe->deleteLater();
    }
    void receive(Offer *offer, const QByteArray &mime, quint32 token = 0) {
        int fds[2];
        if (::pipe2(fds, O_CLOEXEC) != 0)
            return;
        // Only the reader is nonblocking. Many owners expect blocking writes.
        if (!nonblocking(fds[0])) {
            ::close(fds[0]);
            ::close(fds[1]);
            return;
        }
        if (!token && reads.size() >= 2)
            endRead(reads.first());
        auto *pipe = new Transfer(fds[0], QSocketNotifier::Read, this);
        if (token) fixReader = pipe;
        else reads << pipe;
        const auto order = ++sequence;
        zwlr_data_control_offer_v1_receive(offer, mime.constData(), fds[1]);
        ::close(fds[1]);
        QTimer::singleShot(6000, pipe, [this, pipe] { endRead(pipe); });
        connect(&pipe->notifier, &QSocketNotifier::activated, pipe, [this, pipe, mime, order, token] {
            char chunk[32768];
            for (int i = 0; i < 8; ++i) {
                const ssize_t n = ::read(pipe->fd, chunk, sizeof(chunk));
                if (n < 0 && (errno == EINTR || errno == EAGAIN))
                    return;
                if (n <= 0 || pipe->data.size() + n > (token ? 65536 : limit(mime.toLower()))) {
                    endRead(pipe);
                    if (token) {
                        if (token != fixing) return;
                        const auto entry = n == 0 ? corrected(decode(mime, std::move(pipe->data))) : Entry{};
                        if (entry.data.isEmpty()) {
                            failFix();
                            return;
                        }
                        closeFix();
                        publishingFix = token;
                        publish(entry);
                        return;
                    }
                    if (n != 0)
                        return;
                    auto entry = decode(mime, std::move(pipe->data));
                    entry.sequence = order;
                    if (!entry.data.isEmpty())
                        QMetaObject::invokeMethod(owner, [history = owner, entry, stamp = generation] {
                            history->remember(entry, stamp);
                        });
                    return;
                }
                pipe->data.append(chunk, n);
            }
        });
    }

    void send(Source *source, const char *type, int fd) {
        if (writes >= 8 || !sources.contains(source) || !nonblocking(fd)) {
            ::close(fd);
            return;
        }
        const auto data = sources[source].encode(type);
        if (data.isEmpty()) {
            ::close(fd);
            return;
        }
        auto *pipe = new Transfer(fd, QSocketNotifier::Write, this);
        ++writes;
        pipe->data = data;
        connect(pipe, &QObject::destroyed, this, [this] { --writes; });
        QTimer::singleShot(10000, pipe, &QObject::deleteLater);
        connect(&pipe->notifier, &QSocketNotifier::activated, pipe, [pipe] {
            const auto n = ::write(pipe->fd, pipe->data.constData() + pipe->offset,
                                   std::min<qsizetype>(262144, pipe->data.size() - pipe->offset));
            if (n < 0 && (errno == EINTR || errno == EAGAIN))
                return;
            if (n <= 0 || (pipe->offset += n) == pipe->data.size()) {
                pipe->notifier.setEnabled(false);
                pipe->deleteLater();
            }
        });
    }
    void confirm(int id, quint64 order = 0) {
        const auto token = publishingFix;
        publishingFix = 0;
        QMetaObject::invokeMethod(owner, [history = owner, id, order, token] {
            history->activating = false;
            if (token) {
                if (id && history->connected) emit history->selectionFixed(token);
                else emit history->fixFailed("The selection changed. Select the text and try again.");
                return;
            }
            if (id == 0 || !history->connected)
                return;
            const auto index = history->indexOf(id);
            if (index >= 0) {
                history->history[index].sequence = order;
                if (index > 0) {
                    history->history.move(index, 0);
                    emit history->changed();
                }
            }
            emit history->activated();
        });
    }

  public:
    explicit Monitor(ClipboardHistory *owner) : owner(owner) {}
    ~Monitor() override {
        if (!display)
            return;
        closeFix();
        for (auto *offer : formats.keys())
            zwlr_data_control_offer_v1_destroy(offer);
        for (auto *source : sources.keys())
            zwlr_data_control_source_v1_destroy(source);
        if (confirmation)
            wl_callback_destroy(confirmation);
        if (device)
            zwlr_data_control_device_v1_destroy(device);
        if (manager)
            zwlr_data_control_manager_v1_destroy(manager);
        if (seat)
            wl_seat_destroy(seat);
        wl_registry_destroy(registry);
        delete reader;
        delete writer;
        wl_display_disconnect(display);
    }
    void start() {
        // A peer can close a paste pipe before consuming all data. Block SIGPIPE
        // only on this private thread; write() then returns EPIPE normally.
        sigset_t mask;
        sigemptyset(&mask);
        sigaddset(&mask, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &mask, nullptr);
        display = wl_display_connect(nullptr);
        if (!display)
            return;
        const int fd = wl_display_get_fd(display);
        reader = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        writer = new QSocketNotifier(fd, QSocketNotifier::Write, this);
        connect(reader, &QSocketNotifier::activated, this, [this] {
            if (wl_display_dispatch(display) < 0)
                stop();
            else
                flush();
        });
        connect(writer, &QSocketNotifier::activated, this, &Monitor::flush);
        static const wl_registry_listener listener{
            [](void *arg, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
                static_cast<Monitor *>(arg)->added(registry, name, interface, version);
            },
            [](void *, wl_registry *, uint32_t) {}};
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &listener, this);
        flush();
    }
    void requestSelection(quint32 token) {
        if (!primaryName || !device || stopped || confirmation || !token) {
            failFix();
            return;
        }
        fixing = token;
        static const zwlr_data_control_device_v1_listener listener{
            [](void *arg, Device *, Offer *offer) { static_cast<Monitor *>(arg)->offered(offer); },
            [](void *arg, Device *, Offer *offer) {
                // Ignore CLIPBOARD. There is no fallback to an old copy.
                if (!offer) return;
                static_cast<Monitor *>(arg)->formats.remove(offer);
                zwlr_data_control_offer_v1_destroy(offer);
            },
            [](void *arg, Device *) { static_cast<Monitor *>(arg)->failFix(); },
            [](void *arg, Device *, Offer *offer) {
                auto *self = static_cast<Monitor *>(arg);
                const auto mime = chooseFormat(self->formats.take(offer));
                const auto type = mime.toLower().replace(" ", "");
                if (!offer || self->fixReader || (type != utf && type != plain && type != "utf8_string")) {
                    if (offer) zwlr_data_control_offer_v1_destroy(offer);
                    self->failFix();
                    return;
                }
                self->receive(offer, mime, self->fixing);
                zwlr_data_control_offer_v1_destroy(offer);
            }};
        auto *primary = static_cast<Manager *>(wl_registry_bind(
            registry, primaryName, &zwlr_data_control_manager_v1_interface, 2));
        oneShot = zwlr_data_control_manager_v1_get_data_device(primary, seat);
        zwlr_data_control_device_v1_add_listener(oneShot, &listener, this);
        zwlr_data_control_manager_v1_destroy(primary);
        QTimer::singleShot(750, this, [this, token] {
            if (fixing == token) failFix();
        });
        flush();
    }
    void reset(bool paused, quint64 stamp) {
        if (fixing) failFix();
        suspended = paused;
        generation = stamp;
        while (!reads.empty())
            endRead(reads.first());
    }
    void publish(const Entry &entry) {
        if (stopped || !device || confirmation) {
            confirm(0);
            return;
        }
        static const zwlr_data_control_source_v1_listener listener{
            [](void *arg, Source *source, const char *type, int fd) {
                static_cast<Monitor *>(arg)->send(source, type, fd);
            },
            [](void *arg, Source *source) {
                auto *self = static_cast<Monitor *>(arg);
                if (self->pending == source)
                    self->pending = nullptr;
                self->sources.remove(source);
                zwlr_data_control_source_v1_destroy(source);
            }};
        pending = zwlr_data_control_manager_v1_create_data_source(manager);
        sources.insert(pending, entry);
        zwlr_data_control_source_v1_add_listener(pending, &listener, this);
        for (const auto &type : entry.formats())
            zwlr_data_control_source_v1_offer(pending, type.constData());
        zwlr_data_control_source_v1_offer(pending, own.constData());
        zwlr_data_control_device_v1_set_selection(device, pending);
        // Only dismiss the panel after the compositor has installed the new selection.
        static const wl_callback_listener sync{
            [](void *arg, wl_callback *callback, uint32_t) {
                auto *self = static_cast<Monitor *>(arg);
                self->confirm(self->sources.value(self->pending).id, ++self->sequence);
                wl_callback_destroy(callback);
                self->confirmation = nullptr;
                self->pending = nullptr;
            }};
        confirmation = wl_display_sync(display);
        wl_callback_add_listener(confirmation, &sync, this);
        flush();
    }
};

ClipboardHistory::ClipboardHistory(QObject *parent) : QObject(parent) {
    if (!QGuiApplication::platformName().startsWith("wayland"))
        return;
    monitor = new Monitor(this);
    monitor->moveToThread(&thread);
    connect(&thread, &QThread::started, monitor, &Monitor::start);
    connect(&thread, &QThread::finished, monitor, &QObject::deleteLater);
    thread.start();
}

ClipboardHistory::~ClipboardHistory() {
    thread.quit();
    thread.wait();
}

QVariantList ClipboardHistory::entries() const {
    QVariantList result;
    for (const auto &entry : history)
        result.append(QVariantMap{{"id", entry.id}, {"pinned", entry.pinned}, {"kind", entry.kind},
                                  {"title", entry.title}, {"thumbnail", entry.thumbnail}});
    return result;
}

qsizetype ClipboardHistory::indexOf(int id) const {
    for (qsizetype i = 0; i < history.size(); ++i)
        if (history[i].id == id)
            return i;
    return -1;
}

void ClipboardHistory::remember(Entry entry, quint64 stamp) {
    if (suspended || generation != stamp || entry.data.isEmpty())
        return;
    // A large image may finish after a later text offer. Keep the original
    // copy order even when pipes complete out of order.
    if (!entry.sequence)
        entry.sequence = history.isEmpty() ? 1 : history.first().sequence + 1;
    qsizetype bytes = 0, insertion = 0;
    for (qsizetype i = 0; i < history.size(); ++i) {
        const auto &old = history.at(i);
        if (entry.kind == old.kind && entry.data == old.data) {
            if (old.sequence >= entry.sequence)
                return;
            history[i].sequence = entry.sequence;
            if (i != insertion) {
                history.move(i, insertion);
                emit changed();
            }
            return;
        }
        if (old.sequence > entry.sequence)
            ++insertion;
        bytes += old.data.size();
    }
    // Evict oldest unpinned entries. Never lose existing data if pins leave
    // insufficient space for the new item.
    QList<qsizetype> victims;
    for (qsizetype i = history.size(); bytes + entry.data.size() > maxBytes ||
                                        history.size() - victims.size() >= maxItems;) {
        if (--i < insertion)
            return;
        if (!history.at(i).pinned) {
            bytes -= history.at(i).data.size();
            victims << i;
        }
    }
    for (auto i : victims)
        history.removeAt(i);
    entry.id = nextId++;
    history.insert(insertion, std::move(entry));
    emit changed();
}

void ClipboardHistory::cancelPending() {
    ++generation;
    if (monitor)
        QMetaObject::invokeMethod(monitor, [worker = monitor, paused = suspended, stamp = generation] {
            worker->reset(paused, stamp);
        });
}

void ClipboardHistory::setPaused(bool value) {
    if (suspended == value)
        return;
    suspended = value;
    cancelPending();
    emit changed();
}

bool ClipboardHistory::publish(const Entry &entry) {
    if (entry.data.isEmpty() || !monitor || !connected || activating)
        return false;
    activating = true;
    QMetaObject::invokeMethod(monitor, [worker = monitor, entry] { worker->publish(entry); });
    return true;
}

bool ClipboardHistory::activate(int id) {
    const auto i = indexOf(id);
    return i >= 0 && publish(history.at(i));
}

bool ClipboardHistory::activateCorrected(int id) {
    const auto i = indexOf(id);
    return i >= 0 && publish(corrected(history.at(i)));
}

void ClipboardHistory::fixSelection(quint32 token) {
    if (!monitor || !connected || activating || !token) {
        emit fixFailed("Clipboard is unavailable or busy.");
        return;
    }
    activating = true;
    QMetaObject::invokeMethod(monitor, [worker = monitor, token] { worker->requestSelection(token); });
}

void ClipboardHistory::togglePin(int id) {
    const auto i = indexOf(id);
    if (i < 0)
        return;
    if (!history.at(i).pinned &&
        std::count_if(history.cbegin(), history.cend(), [](const Entry &e) { return e.pinned; }) >= maxPinned)
        return;
    history[i].pinned = !history.at(i).pinned;
    emit changed();
}

void ClipboardHistory::remove(int id) {
    const auto i = indexOf(id);
    if (i >= 0) {
        history.removeAt(i);
        emit changed();
    }
}

void ClipboardHistory::clear() {
    cancelPending();
    history.removeIf([](const Entry &e) { return !e.pinned; });
    emit changed();
}

void ClipboardHistory::clearAll() {
    cancelPending();
    history.clear();
    emit changed();
}
