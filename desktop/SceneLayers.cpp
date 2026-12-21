#include "SceneLayers.h"
#include "SceneArchive.h"
#include "SceneTexture.h"

#include <QBuffer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSet>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr int maxObjects = 2048;
constexpr qint64 maxPixels = 24 * 1024 * 1024;

// The editor wraps properties with a binding or timeline in { value, ... }.
// Read the stored default, never evaluate a binding or a scene script.
QJsonValue value(const QJsonValue &v) {
    return v.isObject() ? v.toObject().value("value") : v;
}

qreal number(const QJsonValue &v, qreal fallback = 0) {
    const auto raw = value(v);
    if (raw.isBool()) return raw.toBool() ? 1 : 0;
    if (!raw.isDouble() && !raw.isString()) return fallback;
    bool ok = false;
    const auto n = raw.toVariant().toDouble(&ok);
    return ok && std::isfinite(n) && std::abs(n) <= 1e6 ? n : fallback;
}

using Triple = std::array<qreal, 3>;

Triple vectorOf(const QJsonValue &v, Triple fallback = {}) {
    const auto raw = value(v);
    if (raw.isArray()) {
        const auto list = raw.toArray();
        for (int i = 0; i < 3 && i < list.size(); ++i) fallback[i] = number(list[i], fallback[i]);
    } else if (raw.isString()) {
        const auto list = raw.toString().left(160).simplified().split(' ');
        for (int i = 0; i < 3 && i < list.size(); ++i) fallback[i] = number(list[i], fallback[i]);
    }
    return fallback;
}

struct Track {
    struct Key { qreal frame, value; bool step; };
    QList<Key> keys;
    qreal base = 0, fps = 0, length = 0;
    enum Mode { Loop, Mirror, Single } mode = Loop;

    void load(const QJsonValue &property, int channel, qreal initial, int &remaining) {
        base = initial;
        const auto animation = property.toObject()["animation"].toObject();
        const auto options = animation["options"].toObject();
        fps = number(options["fps"]);
        if (fps <= 0 || fps > 1000 || options["startpaused"].toBool()) return;
        const auto id = "c" + QString::number(channel);
        const auto channelData = animation[id];
        const auto frames = channelData.isArray() ? channelData.toArray() : channelData.toObject()["keys"].toArray();
        if (frames.size() > remaining) return;
        remaining -= frames.size();
        const bool relative = options["relative"].toBool() || animation["relative"].toBool();
        for (const auto &v : frames) {
            const auto key = v.toObject();
            const auto frame = number(key["frame"], -1);
            if (frame >= 0 && key.contains("value"))
                keys << Key{frame, number(key["value"]) + (relative ? base : 0), key["step"].toBool()};
        }
        if (keys.isEmpty()) return;
        std::stable_sort(keys.begin(), keys.end(), [](const auto &a, const auto &b) { return a.frame < b.frame; });
        length = std::max(number(options["length"]), keys.last().frame);
        const auto name = options["mode"].toString();
        if (name == "mirror") mode = Mirror;
        if (name == "single") mode = Single;
        if (options["wraploop"].toBool() && keys.last().frame < length)
            keys << Key{length, keys.first().value, false};
    }

    qreal sample(qreal seconds) const {
        if (keys.isEmpty()) return base;
        if (length <= 0 || keys.size() == 1) return keys.first().value;
        auto frame = seconds * fps;
        if (mode == Loop) frame = std::fmod(frame, length);
        if (mode == Mirror) frame = length - std::abs(length - std::fmod(frame, 2 * length));
        const auto end = std::upper_bound(keys.cbegin(), keys.cend(), frame,
            [](qreal f, const Key &key) { return f < key.frame; });
        if (end == keys.cbegin()) return keys.first().value;
        const auto &start = *(end - 1);
        if (end == keys.cend() || start.step) return start.value;
        return std::lerp(start.value, end->value, (frame - start.frame) / (end->frame - start.frame));
    }
};

struct Node {
    Track x, y, sx, sy, angle, alpha;
    bool animated() const {
        for (auto track : {&x, &y, &sx, &sy, &angle, &alpha})
            if (track->keys.size() > 1) return true;
        return false;
    }

    void load(const QJsonObject &obj, Triple fallback, int &remaining) {
        const auto origin = vectorOf(obj["origin"], fallback);
        const auto scale = vectorOf(obj["scale"], {1, 1, 1});
        x.load(obj["origin"], 0, origin[0], remaining);
        y.load(obj["origin"], 1, origin[1], remaining);
        sx.load(obj["scale"], 0, scale[0], remaining);
        sy.load(obj["scale"], 1, scale[1], remaining);
        angle.load(obj["angles"], 2, vectorOf(obj["angles"])[2], remaining);
        alpha.load(obj["alpha"], 0, number(obj["alpha"], 1), remaining);
    }
};

QImage bitmap(const QByteArray &bytes) {
    if (bytes.isEmpty()) return {};
    if (bytes.startsWith("TEXV")) return SceneTexture::decode(bytes);
    QBuffer data;
    data.setData(bytes);
    data.open(QIODevice::ReadOnly);
    const auto type = QImageReader::imageFormat(&data);
    if (type != "png" && type != "jpeg" && type != "webp" && type != "bmp") return {};
    QImageReader reader(&data, type);
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 ||
        qint64(size.width()) * size.height() > maxPixels) return {};
    return reader.read();
}

QImage textLayer(const QJsonObject &object, QSizeF size) {
    const auto text = value(object["text"]).toString().left(1024);
    if (text.trimmed().isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance())) return {};
    const int fontSize = std::clamp(int(number(object["pointsize"], 32)), 4, 512);
    const int width = std::clamp(int(size.width() > 0 ? size.width() : text.size() * fontSize), 1, 4096);
    const int height = std::clamp(int(size.height() > 0 ? size.height() : 2 * fontSize), 1, 2048);
    QImage target(width, height, QImage::Format_ARGB32);
    if (target.isNull()) return {};
    target.fill(Qt::transparent);
    QPainter painter(&target);
    QFont font;
    font.setPixelSize(fontSize);
    font.setBold(object["bold"].toBool());
    font.setItalic(object["italic"].toBool());
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(target.rect(), Qt::AlignCenter | Qt::TextWordWrap, text);
    painter.end();
    return target;
}

void tint(QImage &image, const QJsonObject &object) {
    auto color = vectorOf(object["color"], {1, 1, 1});
    const auto brightness = number(object["brightness"], 1);
    for (auto &c : color) c = std::clamp(c * brightness, 0., 16.);
    if (color == Triple{1, 1, 1}) return;
    image.convertTo(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const auto pixel = line[x];
            line[x] = qRgba(std::min(255, qRound(qRed(pixel) * color[0])),
                            std::min(255, qRound(qGreen(pixel) * color[1])),
                            std::min(255, qRound(qBlue(pixel) * color[2])), qAlpha(pixel));
        }
    }
}

// Shared budgets apply even when a project references one file many times.
struct Assets {
    SceneArchive archive;
    qint64 bytesLeft = 384 * MiB;
    qint64 pixelsLeft = 48 * 1024 * 1024;
    QHash<QString, QImage> loaded;

    QByteArray read(const QString &path, qint64 limit) {
        if (path.isEmpty() || path.size() > 1024 || bytesLeft <= 0) return {};
        const auto data = archive.read(path, std::min(bytesLeft, limit));
        bytesLeft -= data.size();
        return data;
    }

    QJsonObject json(const QString &path) {
        return QJsonDocument::fromJson(read(path, MiB)).object();
    }

    QImage image(const QJsonObject &obj, QString &blend, bool &partial) {
        auto path = value(obj["image"]).toString();
        if (path.isEmpty() || path.size() > 1024) return {};
        if (path.endsWith(".json", Qt::CaseInsensitive)) {
            const auto model = json(path);
            const auto material = model.contains("passes") ? model : json(model["material"].toString());
            const auto passes = material["passes"].toArray();
            const auto pass = passes.at(0).toObject();
            const auto shader = pass["shader"].toString().toLower();
            partial |= passes.size() > 1 || (!shader.isEmpty() && shader != "genericimage" && shader != "genericimage2");
            blend = pass["blending"].toString(blend).toLower();
            path = pass["textures"].toArray().at(0).toString();
            if (path.isEmpty() || path.startsWith("_rt_") || path.size() > 1024) return {};
        }
        if (loaded.contains(path)) return loaded.value(path);
        for (auto base : {path, "materials/" + path}) {
            for (auto ext : {"", ".tex", ".png", ".webp", ".jpg", ".jpeg"}) {
                const auto candidate = base + ext;
                if (!archive.contains(candidate)) continue;
                auto decoded = bitmap(read(candidate, 128 * MiB));
                if (decoded.isNull()) continue;
                if (qint64(decoded.width()) * decoded.height() <= pixelsLeft)
                    loaded.insert(path, decoded);
                return decoded;
            }
        }
        loaded.insert(path, QImage{});
        return {};
    }
};
}

struct ScenePose {
    QList<Node> parents;
    QSizeF size;
    QPointF anchor;
    qreal height = 0;

    void sample(SceneLayer &layer, qreal seconds, bool initial = false) const {
        QTransform transform;
        transform.translate(0, height);
        layer.opacity = 1;
        for (const auto &node : parents) {
            transform.translate(node.x.sample(seconds), -node.y.sample(seconds));
            transform.rotate(-node.angle.sample(seconds));
            transform.scale(node.sx.sample(seconds), node.sy.sample(seconds));
            layer.opacity *= std::clamp(node.alpha.sample(seconds), 0., 1.);
        }
        layer.center = transform.map(anchor);
        const qreal x = std::hypot(transform.m11(), transform.m12());
        const qreal y = std::hypot(transform.m21(), transform.m22());
        layer.size = QSizeF(x * size.width(), y * size.height());
        layer.rotation = qRadiansToDegrees(std::atan2(transform.m12(), transform.m11()));
        if (!std::isfinite(layer.center.x()) || !std::isfinite(layer.center.y()) ||
            std::abs(layer.center.x()) > 1e6 || std::abs(layer.center.y()) > 1e6 ||
            !std::isfinite(layer.size.width()) || !std::isfinite(layer.size.height()) ||
            layer.size.width() > 65536 || layer.size.height() > 65536) {
            layer.center = {};
            layer.size = QSizeF(0, 0);
            layer.rotation = layer.opacity = 0;
        }
        if (initial && transform.determinant() < 0) layer.image = layer.image.mirrored(false, true);
    }
};

qreal SceneLayer::audioScale(const QVariantList &spectrum) const {
    if (strength <= 0 || spectrum.size() != 128) return 1;
    qreal level = 0;
    for (int i = bandFrom; i < bandTo; ++i)
        level = std::max({level, spectrum[i].toDouble(), spectrum[64+i].toDouble()});
    return 1 + std::clamp(level, 0., 1.) * strength;
}

SceneLayer SceneLayer::at(qreal seconds) const {
    SceneLayer copy = *this;
    if (timeline && std::isfinite(seconds)) timeline->sample(copy, std::max(seconds, 0.));
    return copy;
}

SceneLayers SceneLayers::load(const QString &absolutePath) {
    Assets assets;
    SceneLayers scene;
    if (!assets.archive.open(absolutePath)) {
        scene.error = assets.archive.error();
        return scene;
    }
    const auto document = QJsonDocument::fromJson(assets.read("scene.json", 8 * MiB)).object();
    const auto objects = document["objects"].toArray();
    if (objects.isEmpty() || objects.size() > maxObjects) {
        scene.error = "The scene is missing its object list or contains too many objects.";
        return scene;
    }
    const auto general = document["general"].toObject();
    const auto projection = general["orthogonalprojection"].toObject();
    const auto width = number(projection["width"], 1920), height = number(projection["height"], 1080);
    if (width < 1 || height < 1 || width > 32768 || height > 32768) {
        scene.error = "Invalid scene dimensions.";
        return scene;
    }
    scene.canvas = QSizeF(width, height);
    const auto color = vectorOf(general["clearcolor"]);
    scene.background = QColor::fromRgbF(std::clamp(color[0], 0., 1.), std::clamp(color[1], 0., 1.),
                                        std::clamp(color[2], 0., 1.));
    const bool parallax = number(general["cameraparallax"], 1) != 0;
    const auto amount = number(general["cameraparallaxamount"], .03) *
                        number(general["cameraparallaxmouseinfluence"], 1);
    QHash<int, int> ids;
    for (int i = 0; i < objects.size(); ++i) {
        const auto obj = objects[i].toObject();
        if (obj["id"].isDouble()) ids.insert(obj["id"].toInt(), i);
    }
    int keyBudget = 32768;
    for (int i = 0; i < objects.size(); ++i) {
        const auto obj = objects[i].toObject();
        if (!obj["image"].isString() && !obj.contains("text")) {
            if (!obj.contains("null") && !obj.contains("group")) ++scene.skipped;
            continue;
        }
        if (scene.layers.size() >= 256 || assets.pixelsLeft <= 0 || assets.bytesLeft <= 0) {
            ++scene.skipped;
            continue;
        }
        auto pose = std::make_shared<ScenePose>();
        pose->height = height;
        QSet<int> seen;
        auto parent = obj;
        int index = i;
        bool animated = false;
        while (true) {
            if (seen.size() >= 24 || seen.contains(index)) {
                pose->parents.clear();
                ++scene.skipped;
                break;
            }
            seen.insert(index);
            parent = objects[index].toObject();
            if (number(parent["visible"], 1) == 0) {
                pose->parents.clear();
                break;
            }
            const int next = ids.value(parent["parent"].toInt(-1), -1);
            Node node;
            node.load(parent, next >= 0 ? Triple{} : Triple{width/2, height/2, 0}, keyBudget);
            animated |= node.animated();
            pose->parents.prepend(node);
            if (next < 0) break;
            index = next;
        }
        if (pose->parents.isEmpty()) continue;
        const auto dims = vectorOf(obj["size"]);
        SceneLayer layer;
        layer.blend = obj["blending"].toString("normal").toLower();
        const auto audio = obj["audio"].toObject();
        layer.strength = std::clamp(number(audio["strength"]), 0., 4.);
        const auto band = audio["band"].toString();
        if (band == "bass") layer.bandTo = 8;
        if (band == "mid") { layer.bandFrom = 8; layer.bandTo = 32; }
        if (band == "treble") layer.bandFrom = 32;
        bool partial = obj.contains("script");
        for (auto it = obj.begin(); it != obj.end(); ++it)
            partial |= it.value().toObject().contains("script");
        for (const auto &effect : obj["effects"].toArray())
            partial |= number(effect.toObject()["visible"], 1) != 0;
        if (obj["image"].isString()) layer.image = assets.image(obj, layer.blend, partial);
        else layer.image = textLayer(obj, QSizeF(dims[0], dims[1]));
        const qint64 pixels = qint64(layer.image.width()) * layer.image.height();
        if (pixels > assets.pixelsLeft) assets.pixelsLeft = 0;
        if (layer.image.isNull() || pixels > assets.pixelsLeft) {
            ++scene.skipped;
            continue;
        }
        if (partial) ++scene.skipped;
        assets.pixelsLeft -= pixels;
        pose->size = QSizeF(dims[0] > 0 ? dims[0] : layer.image.width(), dims[1] > 0 ? dims[1] : layer.image.height());
        const auto alignment = obj["alignment"].toString().toLower();
        const auto x = alignment.contains("left") ? 1 : alignment.contains("right") ? -1 : 0;
        const auto y = alignment.contains("top") ? 1 : alignment.contains("bottom") ? -1 : 0;
        pose->anchor = QPointF(x * pose->size.width() / 2, y * pose->size.height() / 2);
        const auto depth = vectorOf(parent["parallaxDepth"], general.contains("cameraparallax") ?
                                    Triple{1, 1, 0} : Triple{});
        if (parallax) {
            layer.parallax = QPointF(-width/2 * std::clamp(amount * depth[0], -.5, .5),
                                     -height/2 * std::clamp(amount * depth[1], -.5, .5));
        }
        tint(layer.image, obj);
        pose->sample(layer, 0, true);
        if (animated) layer.timeline = pose;
        scene.layers << layer;
    }
    if (scene.layers.isEmpty()) scene.error = "No supported 2D image or text layers were found in this scene.";
    return scene;
}
