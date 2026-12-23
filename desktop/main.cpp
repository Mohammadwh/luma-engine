#include "LumaUpdate.h"
#include "ShellControl.h"
#include "PrivacyMonitor.h"
#include "Diagnostics.h"
#include "Fonts.h"
#include <QFont>
#include "AppActions.h"
#include "ClipboardHistory.h"
#include "Appearance.h"
#include "CaptureHistory.h"
#include "QuickShellManager.h"
#include "WallpaperLibrary.h"
#include "PhotoInbox.h"
#include "WallpaperHub.h"
#include "WallpaperWeb.h"
#include "WallpaperAudio.h"
#include "SceneSurface.h"
#include "WallpaperFrames.h"
#include "BarLayer.h"
#include "Accounts.h"
#include "StoreBridge.h"
#include "LoginSettings.h"
#include "WidgetData.h"
#include "NativeCatalog.h"
#include "WidgetFeeds.h"
#include "WidgetImages.h"
#include "DesktopItems.h"
#include "SessionPreferences.h"
#include "DisplayControl.h"
#include "SettingsApps.h"
#include "AccentIcons.h"
#include "WindowPreviews.h"
#include "Notifications.h"
#include "Tray.h"
#include "TrayMenu.h"
#include "Snip.h"
#include "Controls.h"
#include "Desk.h"
#include "FileModel.h"
#include "OpenWith.h"
#include "FileManagerService.h"
#include "Terminal.h"
#include <LayerShellQt/Window>
#include <QDir>
#include <QGuiApplication>
#include <QFileInfo>
#include <QUrl>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickView>
#include <QQuickItem>
#include <QScreen>
#include <QStandardPaths>
#include <QFile>
#include <QTimer>
#include <QIcon>
#include <map>
#include <memory>

// LayerShellQt 6.3 takes its initial size from QWindow. Newer releases
// also provide a separate desired size for surfaces anchored on both edges.
static void sizeLayer(auto *layer, const QSize &size) {
    if constexpr (requires { layer->setDesiredSize(size); })
        layer->setDesiredSize(size);
}

int main(int argc, char **argv) {
    const int previewFd = WindowPreviews::takeSocket();
    QCoreApplication::setApplicationName("luma-desktop");
    if (argc == 2 && QByteArray(argv[1]) == "--restart-shell") {
        QCoreApplication app(argc, argv);
        return ShellHost::requestFromTerminal();
    }
    if (argc == 2 && QString::fromLocal8Bit(argv[1]) == "--terminal") {
        QCoreApplication app(argc, argv);
        return Terminal::start(QDir::homePath()) ? 0 : 1;
    }
    QQuickWindow::setDefaultAlphaBuffer(true);
    const bool webCapable = argc > 1 && (QByteArray(argv[1]) == "--shell" ||
        QByteArray(argv[1]) == "--wallpaper" || QByteArray(argv[1]) == "--settings");
    if (webCapable) WallpaperWeb::initialize();
    QGuiApplication app(argc, argv);
    QFile release(QCoreApplication::applicationDirPath()+"/../RELEASE");
    QString version = "0.16.0";
    if (release.open(QIODevice::ReadOnly)) {
        const QString stamp = QString::fromLatin1(release.read(48)).trimmed();
        if (stamp.startsWith("v" + version + "-r") && stamp.mid(version.size() + 3).toUInt() > 0) version = stamp.mid(1);
    }
    app.setApplicationVersion(version);
    QQuickStyle::setStyle("Basic");
    Fonts fonts;
    auto args = app.arguments();
    const auto mode = args.value(1);
    if (mode == "--snip") {
        const QDir root(QCoreApplication::applicationDirPath() + "/../share/luma/desktop");
        return runSnip(app, args, QUrl::fromLocalFile(root.filePath("Snip.qml")));
    }
    const bool shell = mode == "--shell";
    const bool files = mode == "--files" || mode == "--show-items" || mode == "--show-properties";
    const bool photos = mode == "--photos";
    const bool wallpaper = mode == "--wallpaper";
    if ((!shell && !files && !photos && !wallpaper && mode != "--settings") ||
        (!files && args.size() > (photos ? 3 : 2)) || (files && mode != "--files" && args.size() < 3)) {
        qWarning() << "Use luma-desktop --shell, --restart-shell, --terminal, --settings, --wallpaper, --files [path or URI ...], "
                      "--show-items path ..., --show-properties path ... or --photos [image]";
        return 2;
    }
    QUrl initialPhoto;
    if (photos && args.size() == 3) {
        const QFileInfo photo(args.at(2));
        if (!photo.isFile() || !photo.isReadable()) {
            qWarning() << "The selected image is unavailable.";
            return 2;
        }
        initialPhoto = QUrl::fromLocalFile(photo.absoluteFilePath());
    }
    const QDir assets(QCoreApplication::applicationDirPath() + "/../share/luma/desktop");
    const auto file = [&](const QString &name) {
        return QUrl::fromLocalFile(assets.absoluteFilePath(name + ".qml"));
    };
    QGuiApplication::setDesktopFileName(files ? "luma-files" : "luma-" + mode.mid(2));
    OpenWith openWith;
    AppActions actions;
    std::unique_ptr<ClipboardHistory> history;
    Desk desk(shell);
    std::unique_ptr<Notifications> alerts;
    std::unique_ptr<Tray> tray;
    std::unique_ptr<TrayMenu> trayMenu;
    WindowPreviews previews(previewFd);
    const bool native = shell && qEnvironmentVariable("LUMA_NATIVE_SESSION") == "1";
    std::unique_ptr<Controls> controls;
    if (!files && !photos && !wallpaper)
        controls = std::make_unique<Controls>();
    if (controls) {
        alerts = std::make_unique<Notifications>(QDBusConnection::sessionBus());
        if (native)
            alerts->start();
        if (!shell || native)
            controls->useNotifications(alerts.get());
    }
    if (shell) {
        tray = std::make_unique<Tray>();
        trayMenu = std::make_unique<TrayMenu>();
        if (native && tray->start() && qgetenv("LUMA_PRIVATE_PREVIEW") != "1")
            desk.setSessionTray(tray.get());
    }
    std::unique_ptr<FileModel> model;
    QStringList reveal;
    if (files) {
        model = std::make_unique<FileModel>();
        if (mode == "--files" && args.size() == 3 && args.at(2) == "computer:///") {
            model->navigate(args.at(2));
        } else if (args.size() > 2) {
            auto groups = FileManagerService::requests(mode, args.mid(2), false);
            if (groups.isEmpty()) {
                qWarning() << "Expected local paths or file URIs.";
                return 2;
            }
            const auto first = groups.takeFirst();
            if (first.first() != "--files")
                reveal = first.mid(1);
            else if (!model->navigate(first.at(1))) {
                qWarning() << "The folder is unavailable.";
                return 2;
            }
            for (const auto &arguments : groups)
                if (!FileManagerService::launchWindow(arguments))
                    qWarning() << "Could not open another Files window.";
        }
    }
    Appearance appearance;
    std::unique_ptr<DesktopItems> desktop;
    if (shell) desktop = std::make_unique<DesktopItems>();
    std::unique_ptr<DisplayControl> displays;
    std::unique_ptr<SettingsApps> apps;
    std::unique_ptr<Accounts> accounts;
    std::unique_ptr<StoreBridge> store;
    std::unique_ptr<LoginSettings> loginSettings;
    if (native && !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW")) {
        // Only the unprivileged shell fetches daily photos, never the greeter.
        loginSettings = std::make_unique<LoginSettings>();
        auto *timer = new QTimer(loginSettings.get());
        timer->setInterval(30 * 60 * 1000);
        QObject::connect(timer, &QTimer::timeout, loginSettings.get(), &LoginSettings::refreshSpotlight);
        QTimer::singleShot(10000, loginSettings.get(), &LoginSettings::refreshSpotlight);
        timer->start();
    }
    std::unique_ptr<CaptureHistory> captures;
    std::unique_ptr<WidgetData> widgets;
    std::unique_ptr<WidgetFeeds> feeds;
    std::unique_ptr<WidgetImages> images;
    std::unique_ptr<SessionPreferences> session;
    if (controls)
        session = std::make_unique<SessionPreferences>();
    qmlRegisterType<WallpaperAudio>("Luma.Scene", 1, 0, "WallpaperAudio");
    qmlRegisterType<SceneSurface>("Luma.Scene", 1, 0, "SceneSurface");
    WallpaperWeb web;
    QQmlApplicationEngine engine;
    auto applyPreferences = [&] {
        const auto options = appearance.options();
        if (shell) {
            desk.setInputPreferences(options);
            desktop->setEnabled(options.value("desktopIcons").toBool());
        }
        if (alerts)
            alerts->configureBanners(options.value("toastDuration", 6).toInt(),
                                     options.value("toastCount", 3).toInt());
        const auto family = options.value("uiFont").toString();
        QFont font;
        font.setFamilies({family.isEmpty() ? fonts.uiFamily() : family, "Tahoma",
                          "Noto Sans Arabic UI", "Noto Sans Arabic", "Noto Color Emoji"});
        font.setPixelSize(qRound(15 * options.value("textScale", 100).toInt() / 100.0));
        if (QGuiApplication::font() != font)
            QGuiApplication::setFont(font);
    };
    if (shell) {
        QObject::connect(&desk, &Desk::fullscreenOutputsChanged, &engine, [&] {
            desk.setInputPreferences(appearance.options());
        });
        QObject::connect(&desk, &Desk::gameModeChanged, &engine, [&] {
            alerts->setGameMode(desk.gameModeActive());
        });
    }
    QObject::connect(&appearance, &Appearance::changed, &engine, applyPreferences);
    QObject::connect(&fonts, &Fonts::changed, &engine, applyPreferences);
    applyPreferences();
    auto *context = engine.rootContext();
    if (webCapable) context->setContextProperty("wallpaperWeb", &web);
    context->setContextProperty("lumaFonts", &fonts);
    context->setContextProperty("appActions", &actions);
    context->setContextProperty("lumaAppearance", &appearance);
    if (shell || mode == "--settings") {
        auto *privacy = new PrivacyMonitor(&engine);
        context->setContextProperty("lumaPrivacy", privacy);
        if (native) privacy->start();
    }
    auto *icons = AccentIcons::install(&engine, QDir(assets.filePath("icons")));
    const QString icon = files ? "folder" : photos ? "photos" : wallpaper ? "wallpaper" : shell ? "planet" : "gear";
    const QIcon original(assets.filePath("icons/" + icon + ".svg"));
    {
        auto updateIcon = [icons, &appearance, icon, original, last = QString()]() mutable {
            const auto options = appearance.options();
            const auto folder = options.value("folderColor").toString();
            const QString accent = (icon == "folder" && !folder.isEmpty())
                ? folder : options.value("accent").toString();
            const auto pack = options.value("iconPack").toInt();
            const auto custom = options.value("customIconPack").toString();
            const auto key = QString::number(pack) + '/' + custom + '/' + accent;
            if (last == key) return;
            last = key;
            const auto themed = icons->windowIcon(icon, accent, pack, custom);
            QGuiApplication::setWindowIcon(themed.isNull() ? original : themed);
        };
        updateIcon();
        QObject::connect(&appearance, &Appearance::changed, &engine, updateIcon);
    }
    if (session)
        context->setContextProperty("lumaSession", session.get());
    if (wallpaper || shell || mode == "--settings")
        context->setContextProperty("wallpaperFrames", new WallpaperFrames(&engine));
    if (wallpaper) {
        auto *library = new WallpaperLibrary(&appearance, assets.absolutePath(), false);
        context->setContextProperty("wallHub", new WallpaperHub(&appearance, library, &engine));
        context->setContextProperty("photoInbox", new PhotoInbox(&engine));
    }
    if (shell || mode == "--settings") {
        context->setContextProperty("wallpaperLibrary", new WallpaperLibrary(&appearance,assets.absolutePath(),shell));
        captures = std::make_unique<CaptureHistory>();
        context->setContextProperty("lumaCaptures", captures.get());
        feeds = std::make_unique<WidgetFeeds>();
        images = std::make_unique<WidgetImages>();
        context->setContextProperty("widgetFeeds", feeds.get());
        context->setContextProperty("widgetImages", images.get());
        context->setContextProperty("lumaFaces",nativeCatalog());
        widgets = std::make_unique<WidgetData>();
        auto updateSampler = [&appearance, &desk, service=widgets.get()] {
            service->setPowerSaver(desk.gameModeActive() || appearance.options().value("widgetSaver").toBool());
        };
        QObject::connect(&appearance, &Appearance::changed, widgets.get(), updateSampler);
        QObject::connect(&desk, &Desk::gameModeChanged, widgets.get(), updateSampler);
        updateSampler();
        context->setContextProperty("widgetData", widgets.get());
    }
    if (mode == "--settings") {
        context->setContextProperty("quickShellManager", new QuickShellManager(&engine));
        accounts = std::make_unique<Accounts>();
        store = std::make_unique<StoreBridge>();
        context->setContextProperty("lumaStore", store.get());
        loginSettings = std::make_unique<LoginSettings>();
        context->setContextProperty("lumaAccounts", accounts.get());
        context->setContextProperty("lumaLogin", loginSettings.get());
        context->setContextProperty("lumaUpdate", new LumaUpdate(&engine));
        context->setContextProperty("lumaShellControl", new ShellControl(&engine));
        context->setContextProperty("lumaDiagnostics", new Diagnostics(&engine));
        apps = std::make_unique<SettingsApps>();
        displays = std::make_unique<DisplayControl>();
        context->setContextProperty("lumaDisplays", displays.get());
        context->setContextProperty("lumaApps", apps.get());
        context->setContextProperty("initialSettingsPage", qEnvironmentVariable("LUMA_SETTINGS_PAGE"));
        qunsetenv("LUMA_SETTINGS_PAGE");
    }
    engine.addImageProvider("lumaglass", new GlassProvider);
    context->setContextProperty("desk", &desk);
    if (controls)
        context->setContextProperty("controls", controls.get());
    if (model) {
        context->setContextProperty("filesModel", model.get());
        context->setContextProperty("openWithModel", &openWith);
    }
    if (!shell) {
        if (photos)
            context->setContextProperty("initialPhoto", initialPhoto);
        engine.load(file(files ? "Files" : photos ? "Photos" : wallpaper ? "WallpaperApp" : "Settings"));
        if (engine.rootObjects().isEmpty())
            return 3;
        if (!reveal.isEmpty() && !model->revealItems(reveal, mode == "--show-properties")) {
            qWarning() << "The containing folder is unavailable.";
            return 2;
        }
        return app.exec();
    }
    if (!QGuiApplication::platformName().startsWith("wayland")) {
        qWarning() << "Luma shell requires a Wayland session.";
        return 4;
    }
    app.setQuitOnLastWindowClosed(false);
    ShellHost shellHost(desk, &engine);
    std::unique_ptr<FileManagerService> manager;
    engine.addImageProvider("lumawindows", previews.createProvider());
    context->setContextProperty("lumaDesktop", desktop.get());
    context->setContextProperty("windowPreviews", &previews);
    context->setContextProperty("trayModel", tray.get());
    context->setContextProperty("trayMenu", trayMenu.get());
    context->setContextProperty("notifications", alerts.get());
    if (native) {
        auto *updates = new LumaUpdate(&engine, true);
        QObject::connect(updates, &LumaUpdate::updateReady, alerts.get(), [service = alerts.get()](const QString &summary) {
            service->Notify("Luma Update", 0, "", "Updates available",
                            summary + "\nOpen Settings → Updates to review and install.", {}, {}, 9000);
        });
    }
    if (native) {
        // The desktop-specific association takes priority over another
        // desktop's generic mimeapps.list. Never replace an existing choice.
        const QDir config(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation));
        const auto defaults = config.filePath("luma-mimeapps.list");
        const auto source = assets.absoluteFilePath("../../applications/luma-mimeapps.list");
        if (!QFileInfo::exists(defaults) && QFileInfo::exists(source) &&
            (!QDir().mkpath(config.absolutePath()) || !QFile::copy(source, defaults)))
            qWarning() << "Could not initialize the Luma folder association.";
        manager = std::make_unique<FileManagerService>(QDBusConnection::sessionBus());
        if (!manager->publish())
            qWarning() << "FileManager1 unavailable. Existing service owners were left intact.";
    }
    history = std::make_unique<ClipboardHistory>();
    const auto updateHistory = [&]{ history->setPaused(!session->capture()); };
    QObject::connect(session.get(), &SessionPreferences::changed, history.get(), updateHistory);
    updateHistory();
    context->setContextProperty("historyModel", history.get());
    QObject::connect(history.get(), &ClipboardHistory::activated, &desk, &Desk::pasteHistory);
    QObject::connect(&desk, &Desk::fixLayoutRequested, history.get(), &ClipboardHistory::fixSelection);
    QObject::connect(history.get(), &ClipboardHistory::selectionFixed, &desk, &Desk::replaceSelection);
    QObject::connect(history.get(), &ClipboardHistory::fixFailed, &desk, &Desk::launchNotice);
    using Layer = LayerShellQt::Window;
    auto surface = [&](const QString &name, QScreen *screen) {
        auto window = std::make_unique<QQuickView>(&engine, nullptr);
        window->setScreen(screen);
        window->setFlags(Qt::FramelessWindowHint);
        window->setColor(Qt::transparent);
        window->setResizeMode(QQuickView::SizeRootObjectToView);
        auto *layer = Layer::get(window.get());
        const bool bar = name == "Bar", wallpaper = name == "Background";
        layer->setScope("luma-" + name.toLower());
        layer->setLayer(wallpaper ? Layer::LayerBackground
                        : bar     ? Layer::LayerTop
                                  : Layer::LayerOverlay);
        layer->setKeyboardInteractivity(bar || wallpaper ? Layer::KeyboardInteractivityNone
                                                         : Layer::KeyboardInteractivityExclusive);
        if (bar) {
            new BarLayer(window.get(), layer, appearance, desk);
        } else {
            layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorBottom |
                              Layer::AnchorLeft | Layer::AnchorRight);
            if (wallpaper) {
                layer->setExclusiveZone(-1);
            } else {
                // Start and the power dialog share this layer. Only the modal
                // backdrop spans the reserved taskbar area on the active output.
                const auto updateZone = [view = window.get(), layer, &desk] {
                    const int zone = desk.popup() == "power" ? -1 : 0;
                    if (layer->exclusionZone() != zone) {
                        layer->setExclusiveZone(zone);
                        view->requestUpdate();
                    }
                };
                updateZone();
                QObject::connect(&desk, &Desk::popupChanged, window.get(), updateZone);
            }
            window->resize(screen->size());
            sizeLayer(layer, QSize(0, 0));
        }
        window->setSource(file(name));
        if (window->status() == QQuickView::Error)
            qFatal("Failed to load Luma layer");
        window->show();
        return window;
    };
    std::multimap<QScreen *, std::unique_ptr<QQuickView>> layers;
    auto addScreen = [&](QScreen *screen) {
        if (!screen || layers.contains(screen))
            return;
        layers.emplace(screen, surface("Background", screen));
        layers.emplace(screen, surface("Bar", screen));
    };
    for (auto *screen : QGuiApplication::screens())
        addScreen(screen);
    // Hover cards and toasts get a compact input region and no keyboard
    // focus. A full-screen overlay would swallow clicks on the application.
    auto smallSurface = [&](bool preview, QScreen *screen) {
        auto view = std::make_unique<QQuickView>(&engine, nullptr);
        auto *v = view.get();
        v->setScreen(screen);
        v->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        v->setColor(Qt::transparent);
        v->setResizeMode(QQuickView::SizeRootObjectToView);
        auto *layer = Layer::get(v);
        layer->setScope(preview ? "luma-previews" : "luma-notifications");
        layer->setLayer(Layer::LayerOverlay);
        layer->setExclusiveZone(0);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        v->setSource(file(preview ? "TaskPreviews" : "NotificationToasts"));
        auto *root = v->rootObject();
        if (!root)
            return std::unique_ptr<QQuickView>();
        auto reposition = [v, layer, root, preview, &desk, &appearance] {
            if (!v->screen())
                return;
            const auto prefs = appearance.options();
            const int barHeight = qBound(44, prefs.value("barHeight", 48).toInt(), 84);
            // Position 0 follows the taskbar. Explicit toast corners are
            // ordered by row: upper right/left, then lower right/left.
            const int corner = preview ? 0 : prefs.value("toastPosition").toInt();
            const int edge = prefs.value("barEdge").toInt();
            const bool vertical = edge >= 2;
            const bool top = preview ? vertical || edge == 1 : corner ? corner <= 2 : edge == 1;
            const bool left = preview ? edge != 3 : corner ? corner == 2 || corner == 4 : edge == 2;
            const QSize area = v->screen()->size();
            const int freeWidth = area.width() - (vertical ? barHeight : 0);
            const int freeHeight = area.height() - (vertical ? 0 : barHeight);
            const int w = qBound(1, qCeil(root->implicitWidth()), qMax(1, freeWidth - 16));
            const int h = qBound(1, qCeil(root->implicitHeight()), qMax(1, freeHeight - 16));
            const int mode = prefs.value("barAutoHide").toInt();
            const bool over = mode == 2 || (mode != 0 && desk.barCovered(v->screen()->name()));
            const int x = preview ? vertical ? 6 : qBound(8, desk.taskCenter() - w / 2, qMax(8, freeWidth - w - 8)) : 14;
            const int y = preview ? vertical ? qBound(8,desk.taskCenter() - h / 2,qMax(8,freeHeight - h - 8)) : 6 : 12;
            const int inset = over && preview ? barHeight : 0;
            layer->setAnchors(Layer::Anchors(top ? Layer::AnchorTop : Layer::AnchorBottom)
                              | (left ? Layer::AnchorLeft : Layer::AnchorRight));
            layer->setMargins(QMargins(left ? x + (edge == 2 ? inset : 0) : 0,
                                       top ? y + (edge == 1 ? inset : 0) : 0,
                                       left ? 0 : x + (edge == 3 ? inset : 0),
                                       top ? 0 : y + (edge == 0 ? inset : 0)));
            sizeLayer(layer, QSize(w, h));
            v->resize(w, h);
            v->requestUpdate();
        };
        QObject::connect(&appearance, &Appearance::changed, v, reposition);
        QObject::connect(root, &QQuickItem::implicitWidthChanged, v, reposition);
        QObject::connect(root, &QQuickItem::implicitHeightChanged, v, reposition);
        QObject::connect(screen, &QScreen::geometryChanged, v, reposition);
        QObject::connect(&desk, &Desk::barCoverageChanged, v, reposition);
        if (preview)
            QObject::connect(&desk, &Desk::popupChanged, v, reposition);
        reposition();
        v->show();
        return view;
    };
    std::unique_ptr<QQuickView> menu, preview, toasts;
    auto hide = [](auto &surface) {
        if (surface) {
            surface->hide();
            surface.release()->deleteLater();
        }
    };
    auto screenAtPointer = [&]() -> QScreen * {
        auto *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!layers.contains(screen))
            screen = app.primaryScreen();
        return layers.contains(screen) ? screen : nullptr;
    };
    auto refreshToasts = [&] {
        if (desk.popup() == "notifications" && alerts->unread())
            alerts->markRead();
        if (!desk.popup().isEmpty() || alerts->popups().isEmpty())
            hide(toasts);
        else if (!toasts) {
            if (auto *screen = screenAtPointer())
                toasts = smallSurface(false, screen);
        }
    };
    auto refreshPopups = [&] {
        const auto popup = desk.popup();
        auto *screen = screenAtPointer();
        // A mapped layer belongs to one output. Recreate it before showing
        // another task group or menu on a different monitor.
        if (preview && preview->screen() != screen)
            preview.reset();
        if (menu && menu->screen() != screen)
            menu.reset();
        if (popup != "preview")
            hide(preview);
        if (popup.isEmpty() || popup == "preview")
            hide(menu);
        else if (!menu && screen)
            menu = surface("Overlay", screen);
        if (popup == "preview" && !preview && screen)
            preview = smallSurface(true, screen);
        if (popup == "quick")
            controls->refresh();
        if (popup != "tray")
            trayMenu->close();
        if (popup == "notifications")
            alerts->markRead();
        refreshToasts();
    };
    // Disconnect callbacks before their captured views and helpers go away.
    QObject shellConnections;
    QObject::connect(&desk, &Desk::captureResult, alerts.get(), &Notifications::captureResult);
    QObject::connect(alerts.get(), &Notifications::activateApplication, &desk, &Desk::activateApplication);
    QObject::connect(alerts.get(), &Notifications::saveCapture, &desk, &Desk::saveCapture);
    QObject::connect(alerts.get(), &Notifications::changed, &shellConnections, refreshToasts, Qt::QueuedConnection);
    QObject::connect(&desk, &Desk::popupChanged, &shellConnections, refreshPopups, Qt::QueuedConnection);
    QObject::connect(&app, &QGuiApplication::screenAdded, &shellConnections, [&](QScreen *screen) {
        addScreen(screen);
        if (!menu && !preview)
            QTimer::singleShot(0, &shellConnections, refreshPopups);
    });
    QObject::connect(&app, &QGuiApplication::screenRemoved, &shellConnections, [&](QScreen *screen) {
        // Qt otherwise moves these windows to the primary screen, reserving
        // the taskbar twice. Let the output list settle before reopening UI.
        layers.erase(screen);
        for (auto *view : {&preview, &menu, &toasts}) {
            if (*view && (*view)->screen() == screen)
                view->reset();
        }
        QTimer::singleShot(0, &shellConnections, refreshPopups);
    });
    refreshToasts();
    return app.exec();
}
