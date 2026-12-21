#include "AccentIcons.h"
#include "AppActions.h"
#include "Appearance.h"
#include "Fonts.h"
#include "PortalOptions.h"
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

namespace {
constexpr auto frontend = "org.freedesktop.portal.Desktop";
constexpr auto service = "org.freedesktop.impl.portal.desktop.luma";
constexpr auto path = "/org/freedesktop/portal/desktop";
QDir assets() { return QDir(QCoreApplication::applicationDirPath() + "/../share/luma/desktop"); }
}

// Each dialog has its own directory model and QML context. A simultaneous
// request from another application must never change the first selection.
class Request final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
    Q_PROPERTY(QVariantMap options READ options CONSTANT)
    QDBusConnection bus;
    const QDBusMessage call;
    const QString handle;
    const Chooser::Options config;
    Fonts &fonts;
    Appearance &appearance;
    AppActions actions;
    QQmlApplicationEngine engine;
    QPointer<QQuickWindow> window;
    bool finished = false;

  public:
    Request(QDBusConnection connection, QDBusMessage message, QString id, Chooser::Options settings,
            Fonts &typefaces, Appearance &prefs, QObject *parent)
        : QObject(parent), bus(connection), call(message), handle(id), config(std::move(settings)),
          fonts(typefaces), appearance(prefs) {}

    QVariantMap options() const { return config.ui; }
    QString sender() const { return call.service(); }

    void show() {
        if (finished) return;
        const auto resources = assets();
        auto *context = engine.rootContext();
        context->setContextProperty("portalRequest", this);
        context->setContextProperty("appActions", &actions);
        context->setContextProperty("lumaFonts", &fonts);
        context->setContextProperty("lumaAppearance", &appearance);
        auto *icons = AccentIcons::install(&engine, QDir(resources.filePath("icons")));
        const auto style = appearance.options();
        const auto folder = style.value("folderColor").toString();
        QGuiApplication::setWindowIcon(icons->windowIcon("folder",
            folder.isEmpty() ? style.value("accent").toString() : folder,
            style.value("iconPack").toInt(), style.value("customIconPack").toString()));
        engine.addImageProvider("lumaglass", new GlassProvider);
        engine.load(QUrl::fromLocalFile(resources.filePath("PortalChooser.qml")));
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window) {
            complete(2);
            return;
        }
        if (finished) return;
        window->show();
        window->requestActivate();
    }

    void complete(uint code, const QVariantMap &values = {}) {
        if (finished) return;
        finished = true;
        if (window) window->hide();
        bus.unregisterObject(handle);
        bus.send(call.createReply(QVariantList{code, values}));
        emit done(handle);
        deleteLater();
    }
    Q_INVOKABLE void accept(const QVariantList &urls, int filterIndex, const QVariantMap &answers,
                            bool readOnly) {
        QList<QUrl> files;
        for (const auto &url : urls) files.append(url.toUrl());
        const auto result = config.result(files, filterIndex, answers, readOnly);
        if (!result) complete(2);
        else complete(0, *result);
    }
    Q_INVOKABLE void cancel() { complete(1); }

  public slots:
    Q_SCRIPTABLE void Close() {
        if (message().service() != sender()) {
            sendErrorReply(QDBusError::AccessDenied, "Not the owner of this request");
            return;
        }
        cancel();
    }

  signals:
    void done(const QString &id);
    Q_SCRIPTABLE void Created();
};

class FilePortal final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher{frontend, bus, QDBusServiceWatcher::WatchForOwnerChange};
    QHash<QString, Request *> requests;
    Fonts fonts;
    Appearance appearance;

    uint open(Chooser::Mode mode, const QString &id, const QString &appId, const QString &title,
              const QVariantMap &input) {
        const auto owner = bus.interface()->serviceOwner(frontend);
        if (!owner.isValid() || owner.value().isEmpty() || owner.value() != message().service()) {
            sendErrorReply(QDBusError::AccessDenied, "Use the desktop portal");
            return 2;
        }
        if (!id.startsWith(QString(path) + "/request/") ||
            requests.contains(id) || requests.size() >= 12) return 2;
        Chooser::Options options;
        if (!options.parse(mode, appId, title, input)) return 2;
        auto *request = new Request(bus, message(), id, std::move(options), fonts, appearance, this);
        if (!bus.registerObject(id, request, QDBusConnection::ExportScriptableSlots |
                                              QDBusConnection::ExportScriptableSignals)) {
            delete request;
            return 2;
        }
        setDelayedReply(true);
        requests.insert(id, request);
        connect(request, &Request::done, this, [this](const QString &key) { requests.remove(key); });
        emit request->Created();
        QTimer::singleShot(0, request, &Request::show);
        return 0;
    }

  public:
    bool start() {
        if (!bus.isConnected()) return false;
        connect(&watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &oldOwner, const QString &) {
            for (auto *request : requests.values())
                if (request->sender() == oldOwner) request->cancel();
        });
        return bus.registerObject(path, this, QDBusConnection::ExportScriptableSlots)
            && bus.registerService(service);
    }
    ~FilePortal() override {
        for (auto *request : requests.values()) request->cancel();
        // Destroy QML contexts before their shared Fonts and Appearance.
        qDeleteAll(findChildren<Request *>(QString(), Qt::FindDirectChildrenOnly));
    }

  public slots:
    Q_SCRIPTABLE uint OpenFile(const QDBusObjectPath &handle, const QString &appId, const QString &,
                               const QString &title, const QVariantMap &options, QVariantMap &) {
        return open(Chooser::Mode::Open, handle.path(), appId, title, options);
    }
    Q_SCRIPTABLE uint SaveFile(const QDBusObjectPath &handle, const QString &appId, const QString &,
                               const QString &title, const QVariantMap &options, QVariantMap &) {
        return open(Chooser::Mode::Save, handle.path(), appId, title, options);
    }
    Q_SCRIPTABLE uint SaveFiles(const QDBusObjectPath &handle, const QString &appId, const QString &,
                                const QString &title, const QVariantMap &options, QVariantMap &) {
        return open(Chooser::Mode::SaveMany, handle.path(), appId, title, options);
    }
};

int main(int argc, char **argv) {
    // D-Bus activates the chooser independently of the panel. Never use a
    // portal-backed Qt file dialog to implement that same portal.
    if (!qEnvironmentVariable("WAYLAND_DISPLAY").isEmpty())
        qputenv("QT_QPA_PLATFORM", "wayland");
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    qputenv("QT_QPA_PLATFORMTHEME", "generic");
    const auto bin = QFileInfo(QString::fromLocal8Bit(argv[0])).absoluteDir();
    const auto config = bin.absoluteFilePath("../share/luma/desktop/fonts.conf");
    if (QFileInfo(config).isFile()) qputenv("FONTCONFIG_FILE", QFile::encodeName(config));
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    app.setDesktopFileName("luma-files");
    app.setQuitOnLastWindowClosed(false);
    app.setWindowIcon(QIcon(assets().filePath("icons/folder.svg")));
    Chooser::registerTypes();
    FilePortal portal;
    if (!portal.start()) return 1;
    return app.exec();
}

#include "FilePortal.moc"
