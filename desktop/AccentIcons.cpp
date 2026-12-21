#include "AccentIcons.h"
#include "CustomIconPack.h"

#include <QImageReader>
#include <QQmlContext>
#include <QQmlEngine>

#include <QFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {
const QColor eclipse("#733ed0");

// Map the stock purple to the requested accent. Preserve the relative depth
// of the shadows and highlights on either side, even for white/black accents.
QColor tint(const QColor &source, const QColor &accent) {
    const auto angle = source.hslHue();
    if (angle < 230 || angle > 310 || source.hslSaturationF() < .15f)
        return source;
    const auto hue = std::fmod(1.f + std::max(0.f, accent.hslHueF()) +
                              (source.hslHueF() - eclipse.hslHueF()) * .4f, 1.f);
    const auto saturation = std::min(1.f, source.hslSaturationF() * accent.hslSaturationF() /
                                             eclipse.hslSaturationF());
    const auto mid = std::clamp(accent.lightnessF(), .20f, .76f);
    const auto original = eclipse.lightnessF();
    const auto value = source.lightnessF();
    const auto light = value < original ? value * mid / original
                                        : 1.f - (1.f - value) * (1.f - mid) / (1.f - original);
    return QColor::fromHslF(hue, saturation, light);
}

QByteArray themed(const QByteArray &svg, const QColor &accent) {
    if (accent == eclipse)
        return svg;
    static const QRegularExpression paint(
        QStringLiteral("(?:stop-color|fill|stroke)=\"(#[0-9a-fA-F]{6})\""));
    const QString source = QString::fromUtf8(svg);
    QString result = source;
    // Six-digit replacements keep all match offsets stable. Never modify
    // geometry, gradient stops, opacity values or references such as url(#tab).
    auto matches = paint.globalMatch(source);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result.replace(match.capturedStart(1), 7, tint(QColor(match.captured(1)), accent).name());
    }
    return result.toUtf8();
}
} // namespace

AccentIcons::AccentIcons(const QDir &icons) : QQuickImageProvider(Image) {
    // Resolve only Luma's own app URLs. Never match a third-party icon by basename.
    const QDir bundled(icons.filePath("fluent"));
    for (const auto &name : lumaIconNames()) {
        for (const auto &key : {"line-" + name, "app-" + name}) {
            QFile source(bundled.filePath(key + ".svg"));
            if (!source.open(QFile::ReadOnly)) continue;
            fluent.insert(key, source.readAll());
            if (key.startsWith("line-")) lineKeys.insert(name, true);
        }
        const auto file = name + ".svg";
        QFile source(icons.filePath(file));
        if (!source.open(QFile::ReadOnly)) continue;
        originals.insert(name, source.readAll());
        aliases.insert("icons/" + file, name);
        for (const auto &path : {source.fileName(), QDir::cleanPath(source.fileName())}) {
            aliases.insert(path, name);
            aliases.insert(QUrl::fromLocalFile(path).toString(), name);
        }
    }
}

AccentIcons *AccentIcons::install(QQmlEngine *engine, const QDir &icons) {
    auto *provider = new AccentIcons(icons);
    engine->addImageProvider("lumaaccent", provider);
    engine->rootContext()->setContextProperty("lumaIconSources", provider->sources());
    engine->rootContext()->setContextProperty("lumaIconKeys", provider->lineKeys);
    return provider;
}

QImage AccentIcons::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    if (size) *size = {};
    if (id.size() > 120) return {};
    const auto parts = id.split('/');
    const bool line = parts.size() == 4 && parts[0] == "line";
    const bool app = parts.size() == 3 && parts[0] == "app";
    const bool original = parts.size() == 2 && (parts[0] == "folder" || parts[0] == "planet");
    if (!line && !app && !original) return {};
    const auto name = original ? parts[0] : parts[2];
    const QString token = original ? QString() : parts[1];
    const bool custom = !original && token != "fluent";
    if (custom && !CustomIconPack::validId(token)) return {};
    const auto svg = original ? originals.value(name) : fluent.value((line ? "line-" : "app-") + name);
    if (svg.isEmpty()) return {};
    QColor color;
    if (!app) {
        const auto hex = parts.last();
        if (hex.size() != 6 && !(line && hex.size() == 8)) return {};
        color = QColor("#" + hex);
        if (!color.isValid()) return {};
    }

    // An immutable pack ID is part of both the QML and native cache keys.
    QMutexLocker lock(&mutex);
    const auto key = id + '/' + QString::number(requestedSize.width()) + 'x' +
                     QString::number(requestedSize.height());
    if (const auto *cached = cache.object(key)) {
        if (size) *size = cached->size();
        return *cached;
    }
    const auto bound = [](int n) { return n <= 0 ? 512 : std::min(n, 512); };
    const QSize bounds = requestedSize.width() > 0 || requestedSize.height() > 0
        ? QSize(bound(requestedSize.width()), bound(requestedSize.height()))
        : app ? QSize(128, 128) : QSize();
    QImage image;
    if (custom) {
        const auto path = CustomIconPack::iconPath(token, name);
        if (!path.isEmpty()) {
            QImageReader reader(path, "png");
            reader.setAutoDetectImageFormat(false);
            const auto dims = reader.size();
            if (!dims.isEmpty() && dims.width() <= 256 && dims.height() <= 256)
                image = reader.read();
            if (!image.isNull() && bounds.isValid())
                image = image.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
    }
    if (image.isNull()) {
        QSvgRenderer renderer(original ? themed(svg, color) : svg);
        if (!renderer.isValid()) return {};
        auto target = renderer.defaultSize();
        if (bounds.isValid()) target.scale(bounds, Qt::KeepAspectRatio);
        image = QImage(target.expandedTo(QSize(1, 1)), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        renderer.render(&painter);
        if (line) {
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.fillRect(image.rect(), color);
        }
    }
    cache.insert(key, new QImage(image), image.sizeInBytes());
    if (size) *size = image.size();
    return image;
}

QIcon AccentIcons::windowIcon(const QString &name, const QString &accent, int pack, const QString &custom) {
    const auto token = pack == 2 && CustomIconPack::validId(custom) ? custom : QStringLiteral("fluent");
    const auto id = pack == 1 ? name + '/' + accent.right(6) : "app/" + token + '/' + name;
    const auto image = requestImage(id, nullptr, QSize(256, 256));
    return image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(image));
}
