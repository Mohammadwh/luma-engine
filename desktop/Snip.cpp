#include "Snip.h"
#include "AccentIcons.h"
#include <QFileInfo>
#include "SnipLens.h"
#include "Appearance.h"

#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QImage>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <cerrno>
#include <cstdio>
#include <unistd.h>
#include <utility>

namespace {
class FrozenScreen final : public QQuickImageProvider {
  public:
    explicit FrozenScreen(QImage image) : QQuickImageProvider(Image), frame(std::move(image)) {}

    QImage requestImage(const QString &name, QSize *size, const QSize &) override {
        if (name != QStringLiteral("screen"))
            return {};
        if (size)
            *size = frame.size();
        return frame;
    }

  private:
    const QImage frame;
};

// LayerShellQt added setDesiredSize after 6.3. Older versions use the QWindow size.
void anchorToOutput(auto *layer) {
    if constexpr (requires { layer->setDesiredSize(QSize(0, 0)); })
        layer->setDesiredSize(QSize(0, 0));
}
} // namespace

int runSnip(QGuiApplication &app, const QStringList &args, const QUrl &qml) {
    if (!QGuiApplication::platformName().startsWith("wayland") || args.size() != 5 || isatty(STDIN_FILENO))
        return 2;
    const int width = args[2].toInt();
    const int height = args[3].toInt();
    if (width <= 0 || height <= 0 || qint64(width) * height > 40'000'000)
        return 2;

    const auto screens = app.screens();
    QScreen *screen = screens.size() == 1 ? screens.first() : nullptr;
    for (QScreen *candidate : screens) {
        if (candidate->name() == args[4]) {
            screen = candidate;
            break;
        }
    }
    // Don't expose one monitor's contents on another if the original disappeared.
    if (!screen)
        return 3;

    QImage image(width, height, QImage::Format_RGBA8888);
    if (image.isNull())
        return 3;
    auto *bytes = image.bits();
    for (qsizetype offset = 0; offset < image.sizeInBytes();) {
        const auto n = ::read(STDIN_FILENO, bytes + offset, image.sizeInBytes() - offset);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return 3;
        offset += n;
    }

    Appearance appearance;
    SnipLens lens(image);
    QQuickView view;
    view.rootContext()->setContextProperty("lumaLens", &lens);
    view.rootContext()->setContextProperty("lumaAppearance", &appearance);
    view.engine()->addImageProvider("lumaglass", new GlassProvider);
    view.engine()->addImageProvider("snip", new FrozenScreen(std::move(image)));
    view.rootContext()->setContextProperty("framePixels", QSize(width, height));
    const bool canRecord = !QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty();
    view.rootContext()->setContextProperty("recorderAvailable", canRecord);
    view.setScreen(screen);
    view.setFlags(Qt::FramelessWindowHint);
    view.setColor(Qt::black);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(screen->size());
    using Layer = LayerShellQt::Window;
    auto *layer = Layer::get(&view);
    layer->setScope("luma-snip");
    layer->setLayer(Layer::LayerOverlay);
    layer->setAnchors(Layer::Anchors(Layer::AnchorLeft) | Layer::AnchorRight | Layer::AnchorTop |
                      Layer::AnchorBottom);
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(Layer::KeyboardInteractivityExclusive);
    layer->setCloseOnDismissed(true);
    anchorToOutput(layer);
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QCoreApplication::quit);
    QObject::connect(&app, &QGuiApplication::screenRemoved, &view, [screen](QScreen *removed) {
        if (screen == removed)
            QCoreApplication::quit();
    });
    QObject::connect(screen, &QScreen::geometryChanged, &view, &QCoreApplication::quit);
    AccentIcons::install(view.engine(), QFileInfo(qml.toLocalFile()).dir().filePath("icons"));
    view.setSource(qml);
    if (view.status() != QQuickView::Ready || !view.rootObject())
        return 3;
    view.show();
    // An abandoned overlay must eventually release exclusive keyboard focus.
    QTimer::singleShot(120'000, &view, &QCoreApplication::quit);
    const int result = app.exec();
    if (result != 0 || !view.rootObject())
        return result;
    const auto text = view.rootObject()->property("copiedText").toString().toUtf8();
    if (!text.isEmpty()) {
        if (text.size() > 1024 * 1024 || text.contains('\0') || text.trimmed().isEmpty())
            return 3;
        if (std::fwrite("text ", 1, 5, stdout) != 5 ||
            std::fwrite(text.constData(), 1, size_t(text.size()), stdout) != size_t(text.size()) ||
            std::fflush(stdout) != 0)
            return 3;
        return 0;
    }
    const QRect region = view.rootObject()->property("selection").toRect();
    if (region.isEmpty())
        return 0;
    if (!QRect(0, 0, width, height).contains(region))
        return 3;
    const bool video = view.rootObject()->property("videoMode").toBool();
    if (video && (!canRecord || region.width() < 2 || region.height() < 2))
        return 3;
    if (std::printf("%s%d %d %d %d\n", video ? "video " : "", region.x(), region.y(),
                    region.width(), region.height()) < 0 ||
        std::fflush(stdout) != 0)
        return 3;
    return 0;
}
