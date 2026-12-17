#include "AccentIcons.h"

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
    // Only these bundled assets may be themed. In particular an app's own
    // folder.svg elsewhere is not a match and never enters the renderer.
    for (const QString &name : {QStringLiteral("folder"), QStringLiteral("planet")}) {
        const auto file = name + ".svg";
        QFile source(icons.filePath(file));
        if (!source.open(QFile::ReadOnly))
            continue;
        originals.insert(name, source.readAll());
        aliases.insert("icons/" + file, name);
        for (const auto &path : {source.fileName(), QDir::cleanPath(source.fileName())}) {
            aliases.insert(path, name);
            aliases.insert(QUrl::fromLocalFile(path).toString(), name);
        }
    }
}

QImage AccentIcons::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    if (size)
        *size = {};
    const auto slash = id.indexOf('/');
    if (slash <= 0 || id.size() != slash + 7)
        return {};
    const auto svg = originals.value(id.left(slash));
    const QColor accent("#" + id.mid(slash + 1));
    if (svg.isEmpty() || !accent.isValid())
        return {};

    // Qt Quick can deliver asynchronous requests on different threads.
    QMutexLocker lock(&mutex);
    const auto key = id + '/' + QString::number(requestedSize.width()) + 'x' +
                     QString::number(requestedSize.height());
    if (const auto *cached = cache.object(key)) {
        if (size)
            *size = cached->size();
        return *cached;
    }
    QSvgRenderer renderer(themed(svg, accent));
    if (!renderer.isValid())
        return {};
    const auto natural = renderer.defaultSize();
    auto target = natural;
    if (requestedSize.width() > 0 || requestedSize.height() > 0) {
        const auto bound = [](int n) { return n <= 0 ? 512 : std::min(n, 512); };
        target.scale(bound(requestedSize.width()), bound(requestedSize.height()), Qt::KeepAspectRatio);
        target = target.expandedTo(QSize(1, 1));
    }
    QImage image(target, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    cache.insert(key, new QImage(image), image.sizeInBytes());
    if (size)
        *size = target;
    return image;
}

QIcon AccentIcons::windowIcon(const QString &name, const QString &accent) {
    const auto image = requestImage(name + '/' + accent.right(6), nullptr, QSize(256, 256));
    return image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(image));
}
