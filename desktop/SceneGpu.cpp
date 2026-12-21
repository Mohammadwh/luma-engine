#include "SceneGpu.h"
#include "SceneArchive.h"
#include "SceneMesh.h"
#include "SceneTexture.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 maxOutput = 48 * MiB;
constexpr int maxLayers = 128, maxPasses = 8, maxTextures = 10;

QJsonValue raw(const QJsonValue &v) {
    return v.isObject() ? v.toObject().value("value") : v;
}

double number(const QJsonValue &value, double fallback = 0) {
    const auto v = raw(value);
    if (v.isBool()) return v.toBool() ? 1 : 0;
    if (!v.isDouble() && !v.isString()) return fallback;
    bool ok = false;
    const auto n = v.toVariant().toDouble(&ok);
    return ok && std::isfinite(n) && std::abs(n) <= 1e6 ? n : fallback;
}

QJsonArray vector(const QJsonValue &input, QJsonArray defaults = {0, 0, 0}) {
    const auto v = raw(input);
    auto values = v.toArray();
    if (v.isString()) {
        for (const auto &part : v.toString().left(512).simplified().split(' ')) values << part;
    }
    for (int i = 0; i < defaults.size(); ++i) defaults[i] = number(values.at(i), defaults.at(i).toDouble());
    return defaults;
}

QString name(const QJsonValue &v) {
    const auto s = raw(v).toString();
    return s.size() > 1024 ? QString() : s;
}

void merge(QJsonObject &into, const QJsonObject &overrides) {
    for (auto it = overrides.begin(); it != overrides.end(); ++it) {
        if (it.key() == "constantshadervalues" || it.key() == "combos" || it.key() == "uniforms") {
            auto data = into.value(it.key()).toObject();
            const auto additions = it.value().toObject();
            for (auto p = additions.begin(); p != additions.end() && data.size() < 256; ++p)
                data[p.key()] = p.value();
            into[it.key()] = data;
        } else if (it.key() == "textures") {
            auto textures = into.value("textures").toArray();
            const auto items = it.value().toArray();
            for (int i = 0; i < items.size() && i < maxTextures; ++i) {
                if (i >= textures.size()) textures << items[i];
                else if (!items[i].isNull()) textures[i] = items[i];
            }
            into["textures"] = textures;
        } else if (it.key() == "shader" || it.key() == "vertex" || it.key() == "fragment" ||
                   it.key() == "blending") into[it.key()] = it.value();
    }
}

QJsonObject uniforms(const QJsonObject &pass, bool combos) {
    static const QRegularExpression key(R"(^[a-zA-Z_]\w{0,95}$)");
    QJsonObject output;
    const auto append = [&](const QJsonObject &values) {
        for (auto it = values.begin(); it != values.end() && output.size() < 128; ++it) {
            if (!key.match(it.key()).hasMatch() || it.key() == "__proto__" ||
                it.key() == "constructor" || it.key() == "prototype") continue;
            const auto v = raw(it.value());
            if (combos) output[it.key()] = int(number(v));
            else if (v.isArray() && v.toArray().size() <= 256) {
                QJsonArray numbers;
                for (const auto &part : v.toArray()) numbers << number(part);
                output[it.key()] = numbers;
            } else if (v.isString()) {
                const auto parts = v.toString().left(512).simplified().split(' ');
                QJsonArray numbers;
                for (const auto &part : parts) numbers << number(part);
                output[it.key()] = numbers.size() == 1 ? numbers.at(0) : QJsonValue(numbers);
            } else if (v.isDouble() || v.isBool()) output[it.key()] = number(v);
        }
    };
    if (!combos) append(pass["constantshadervalues"].toObject());
    append(pass[combos ? "combos" : "uniforms"].toObject());
    return output;
}

struct Plan {
    QJsonObject object, image;
    QList<QJsonObject> passes;
    QString texture, model;
    bool partial = false;
};

struct Compiler {
    const SceneArchive &archive;
    // Bound the full job, including repeated file references and includes.
    qint64 input = 160 * MiB, payload = maxOutput, pixels = 32 * MiB;
    qint64 shaderBytes = 2 * MiB, metadata = 16 * MiB;
    int lookups = 8192, meshCount = 0, partsLeft = 1024, skipped = 0;
    bool gpu = false, reactive = false;
    QString error, missingModel;

    QByteArray read(const QString &path, qint64 limit) {
        if (path.isEmpty() || --lookups < 0 || input <= 0) return {};
        const auto data = archive.read(path, std::min(limit, input));
        input -= data.size();
        return data;
    }

    QString find(const QString &path, const QStringList &bases, const QStringList &exts = {""}) {
        if (path.isEmpty() || path.size() > 1024) return {};
        for (const auto &base : bases) for (const auto &ext : exts) {
            if (--lookups < 0) return {};
            const auto candidate = base + path + ext;
            if (archive.contains(candidate)) return candidate;
        }
        return {};
    }

    QJsonObject json(const QString &path) {
        const auto data = read(path, std::min(metadata, MiB));
        metadata -= data.size();
        return QJsonDocument::fromJson(data).object();
    }

    // An object may refer to an image model → material → shader. Each
    // effect may itself have multiple materials with per-pass overrides.
    QList<QJsonObject> material(const QString &path) {
        const auto spec = json(find(path, {"", "materials/"}, {"", ".json"}));
        QList<QJsonObject> passes;
        for (const auto &pass : spec["passes"].toArray()) {
            if (passes.size() >= maxPasses) break;
            passes << pass.toObject();
        }
        return passes;
    }

    QString shaderPath(const QJsonObject &pass, bool vertex) {
        const auto explicitPath = name(pass[vertex ? "vertex" : "fragment"]);
        const QStringList roots{"shaders/", "shader/", ""};
        if (!explicitPath.isEmpty()) return find(explicitPath, roots);
        auto path = name(pass["shader"]);
        if (path.endsWith(".frag") || path.endsWith(".vert")) path.chop(5);
        if (path.isEmpty()) return {};
        return find(path + (vertex ? ".vert" : ".frag"), roots);
    }

    bool hasShader(const QJsonObject &pass) {
        return !shaderPath(pass, false).isEmpty() || !shaderPath(pass, true).isEmpty();
    }

    Plan plan(const QJsonObject &obj) {
        Plan p;
        p.object = obj;
        p.model = name(obj["model"]);
        p.texture = name(obj["image"]);
        if (p.texture.endsWith(".json", Qt::CaseInsensitive)) {
            const auto source = find(p.texture, {"", "models/", "materials/"});
            p.image = json(source);
            const auto file = p.image.contains("passes") ? source : name(p.image["material"]);
            p.passes = material(file);
            p.texture.clear();
        }
        if (obj.contains("material")) p.passes = material(name(obj["material"]));
        const auto overrides = obj["passes"].toArray();
        if (overrides.size() > maxPasses) p.partial = true;
        for (int i = 0; i < overrides.size() && i < maxPasses; ++i) {
            if (i >= p.passes.size()) p.passes << QJsonObject{};
            merge(p.passes[i], overrides.at(i).toObject());
        }
        if (p.passes.isEmpty()) p.passes << QJsonObject{};
        if (obj.contains("texture")) p.texture = name(obj["texture"]);
        merge(p.passes[0], obj);
        for (const auto &entry : obj["effects"].toArray()) {
            const auto effect = entry.toObject();
            if (!number(effect["visible"], 1)) continue;
            if (p.passes.size() >= maxPasses || lookups <= 0) { p.partial = true; break; }
            const auto spec = effect.contains("file") ? json(name(effect["file"])) : effect;
            auto list = spec["passes"].toArray();
            if (list.isEmpty() && (spec.contains("material") || spec.contains("shader"))) list << spec;
            if (list.isEmpty()) p.partial = true;
            const auto overrides = effect["passes"].toArray();
            for (int i = 0; i < list.size(); ++i) {
                if (i >= maxPasses || p.passes.size() >= maxPasses) { p.partial = true; break; }
                const auto stage = list[i].toObject();
                auto group = material(name(stage["material"]));
                if (group.isEmpty()) group << QJsonObject{};
                for (auto pass : group) {
                    if (p.passes.size() >= maxPasses) { p.partial = true; break; }
                    merge(pass, stage);
                    merge(pass, overrides.at(i).toObject());
                    if (!hasShader(pass)) { p.partial = true; continue; }
                    p.passes << pass;
                }
            }
        }
        gpu |= !p.model.isEmpty() || obj.contains("shader") || obj.contains("fragment") ||
               obj.contains("vertex") || obj.contains("spin");
        for (const auto &pass : p.passes) gpu |= hasShader(pass);
        return p;
    }

    // Resolve only archive-local includes. A few stock WE helpers are
    // implemented by the shader adapter when absent from the package.
    QString expand(const QString &path, QSet<QString> stack = {}) {
        if (path.isEmpty()) return {};
        if (stack.size() >= 10 || stack.contains(path) || shaderBytes <= 0) {
            error = "Recursive or oversized shader include.";
            return {};
        }
        stack.insert(path);
        const auto data = read(path, std::min<qint64>(shaderBytes, 256 * 1024));
        shaderBytes -= data.size();
        if (data.isEmpty() || data.contains('\0') || !data.isValidUtf8()) {
            error = "The scene contains an unreadable or oversized shader.";
            return {};
        }
        static const QRegularExpression directive(
            R"rx(^[ \t]*#[ \t]*include[ \t]*["<]([^">\r\n]+)[">][^\n]*)rx",
            QRegularExpression::MultilineOption);
        static const QSet<QString> builtins{"common.h","common_fragment.h","common_vertex.h","common_blending.h"};
        const auto source = QString::fromUtf8(data);
        QString result;
        qsizetype start = 0;
        auto matches = directive.globalMatch(source);
        while (matches.hasNext()) {
            const auto match = matches.next();
            const auto file = match.captured(1);
            const auto include = find(file, {path.left(path.lastIndexOf('/') + 1), "shaders/", "shader/", ""});
            if (include.isEmpty()) {
                if (builtins.contains(file)) continue;
                error = "Shader include missing or outside the project.";
                return {};
            }
            result += source.mid(start, match.capturedStart() - start);
            result += expand(include, stack);
            if (!error.isEmpty()) return {};
            start = match.capturedEnd();
        }
        return result + source.mid(start);
    }

    QString texture(const QString &name, QSize *size = nullptr) {
        if (name.isEmpty() || name.startsWith("_rt_")) return {};
        const auto path = find(name, {"", "materials/"}, {"", ".tex", ".png", ".jpg", ".jpeg", ".webp"});
        auto bytes = read(path, 64 * MiB);
        if (bytes.isEmpty() || pixels <= 0 || payload <= 0) return {};
        QImage image;
        if (bytes.startsWith("TEXV")) image = SceneTexture::decode(bytes);
        else {
            QBuffer inputFile(&bytes);
            inputFile.open(QIODevice::ReadOnly);
            const auto format = QImageReader::imageFormat(&inputFile);
            if (format != "png" && format != "jpeg" && format != "webp" && format != "bmp") return {};
            QImageReader reader(&inputFile, format);
            reader.setAutoDetectImageFormat(false);
            const auto dims = reader.size();
            if (dims.isEmpty() || dims.width() > 8192 || dims.height() > 8192 ||
                qint64(dims.width()) * dims.height() > pixels) return {};
            image = reader.read();
        }
        const auto count = qint64(image.width()) * image.height();
        if (image.isNull()) return {};
        pixels -= count;
        if (pixels < 0) return {};
        if (size) *size = image.size();
        // A fresh view over just the pixels strips source metadata.
        image.convertTo(QImage::Format_RGBA8888);
        if (image.isNull()) return {};
        const QImage clean(image.constBits(),image.width(),image.height(),image.bytesPerLine(),image.format());
        QBuffer png;
        png.open(QIODevice::WriteOnly);
        if (!clean.save(&png, "PNG") || (payload -= 24 + 4 * ((png.size()+2)/3)) < 0) return {};
        return "data:image/png;base64," + QString::fromLatin1(png.data().toBase64());
    }

    QJsonObject compile(const QJsonObject &pass, bool &partial, QSize *size = nullptr) {
        QJsonObject out;
        const auto vertex = expand(shaderPath(pass, true));
        const auto fragment = expand(shaderPath(pass, false));
        if (!vertex.isEmpty()) out["vertex"] = vertex;
        if (!fragment.isEmpty()) out["fragment"] = fragment;
        if (vertex.isEmpty() && fragment.isEmpty()) {
            static const QSet<QString> stock{"", "generic", "generic2", "genericimage", "genericimage2"};
            partial |= !stock.contains(name(pass["shader"]).toLower()) ||
                       pass.contains("vertex") || pass.contains("fragment");
        }
        if (!out.isEmpty()) {
            const auto combos = uniforms(pass,true);
            out["combos"] = combos;
            out["uniforms"] = uniforms(pass,false);
            const auto code = vertex + '\n' + fragment;
            reactive |= code.contains("g_AudioSpectrum") || code.contains("u_audio") || code.contains("uAudio") ||
                        code.contains("AUDIOPROCESSING") || combos["AUDIOPROCESSING"].toInt() > 0;
        }
        QJsonArray textures;
        for (const auto &item : pass["textures"].toArray()) {
            if (textures.size() >= maxTextures) { partial = true; break; }
            const auto file = name(item);
            const auto uri = texture(file, textures.isEmpty() ? size : nullptr);
            if (uri.isEmpty()) {
                partial |= !file.isEmpty() && !(textures.isEmpty() && file.startsWith("_rt_"));
                textures << QJsonValue::Null;
            } else textures << uri;
        }
        if (!textures.isEmpty()) out["textures"] = textures;
        return out;
    }

    QJsonArray meshes(const Plan &plan, bool &partial) {
        const auto path = find(plan.model, {"", "models/"}, {"", ".mdl"});
        if (path.isEmpty() || payload <= 0 || ++meshCount > 32) return {};
        QString why;
        auto result = SceneMesh::load(archive, path, &why, std::min(payload, 32*MiB), int(number(plan.object["skin"])));
        if (!why.isEmpty()) missingModel = why;
        if (result.size() > partsLeft) {
            error = "This scene exceeds the mesh primitive budget.";
            return {};
        }
        partsLeft -= int(result.size());
        for (int i = 0; i < result.size(); ++i) {
            auto primitive = result[i].toObject();
            for (auto key : {"positions","normals","uv","indices","texture"})
                payload -= primitive.value(key).toString().size();
            if (payload < 0) return {};
            const auto file = name(primitive.take("material"));
            if (!file.isEmpty() && !plan.object.contains("material") && !plan.object.contains("shader")) {
                const auto passes = material(file);
                if (!passes.isEmpty()) primitive["passes"] = QJsonArray{compile(passes.first(),partial)};
                partial |= passes.size() != 1;
            }
            result[i] = primitive;
        }
        return result;
    }

    QJsonObject build(const Plan &plan, double width, double height, double parallax) {
        const auto &obj = plan.object;
        const bool mesh = !plan.model.isEmpty();
        bool partial = plan.partial || obj.contains("script") || obj.contains("parent");
        for (auto it = obj.begin(); it != obj.end(); ++it)
            partial |= it.value().toObject().contains("script") || it.value().toObject().contains("animation");
        QJsonObject layer;
        if (mesh) {
            const auto geometry = meshes(plan, partial);
            if (geometry.isEmpty()) return {};
            layer["meshes"] = geometry;
        }
        QSize dims;
        QJsonArray passes;
        for (const auto &pass : plan.passes)
            passes << compile(pass, partial, passes.isEmpty() ? &dims : nullptr);
        const auto first = passes.first().toObject();
        if (!plan.texture.isEmpty()) {
            const auto uri = texture(plan.texture, &dims);
            if (!uri.isEmpty()) layer["texture"] = uri;
            else partial = true;
        }
        if (!mesh && !layer.contains("texture") && !first["textures"].toArray().at(0).isString() &&
            !first.contains("vertex") && !first.contains("fragment")) return {};
        const auto w = number(plan.image["width"], dims.isEmpty() ? width : dims.width());
        const auto h = number(plan.image["height"], dims.isEmpty() ? height : dims.height());
        const auto basePos = mesh ? QJsonArray{0,0,0} : QJsonArray{width/2,height/2,0};
        layer["type"] = mesh ? "mesh" : "image";
        layer["passes"] = passes;
        layer["position"] = vector(obj["origin"], basePos);
        layer["rotation"] = vector(obj["angles"]);
        layer["spin"] = vector(obj["spin"]);
        layer["scale"] = vector(obj["scale"], {1,1,1});
        layer["size"] = vector(obj["size"], {w,h});
        const auto depth = vector(obj["parallaxDepth"],{1,1});
        layer["parallax"] = vector(obj["parallax"], mesh ? QJsonArray{0,0} :
            QJsonArray{-width/2 * std::clamp(parallax * depth[0].toDouble(),-.5,.5),
                       -height/2 * std::clamp(parallax * depth[1].toDouble(),-.5,.5)});
        auto color = vector(obj["color"], {1,1,1});
        const auto brightness = number(obj["brightness"],1);
        for (int i = 0; i < 3; ++i) color[i] = std::clamp(color[i].toDouble()*brightness,0.,16.);
        layer["color"] = color;
        layer["opacity"] = std::clamp(number(obj["alpha"],1),0.,1.);
        const auto blend = name(plan.passes.first()["blending"]).toLower();
        layer["blend"] = blend.isEmpty() ? QStringLiteral("normal") : blend;
        const auto audio = obj["audio"].toObject();
        const auto strength = std::clamp(number(audio["strength"]),0.,4.);
        if (strength > 0) {
            const auto band = name(audio["band"]);
            static const QSet<QString> bands{"bass","mid","treble"};
            layer["audio"] = QJsonObject{{"band",bands.contains(band) ? band : "all"}, {"strength",strength}};
            reactive = true;
        }
        if (partial) ++skipped;
        return layer;
    }

    QJsonObject run(const QJsonObject &doc) {
        const auto objects = doc["objects"].toArray();
        if (objects.isEmpty() || objects.size() > 2048) return {};
        QList<Plan> plans;
        for (const auto &entry : objects) {
            const auto obj = entry.toObject();
            if (!number(obj["visible"],1) || obj.contains("group") || obj.contains("null")) continue;
            if (plans.size() >= maxLayers || lookups < 0) { ++skipped; continue; }
            plans << plan(obj);
        }
        if (!gpu) return {};
        const auto general = doc["general"].toObject();
        const auto projection = general["orthogonalprojection"].toObject();
        const auto w = number(projection["width"],1920), h = number(projection["height"],1080);
        if (w < 1 || h < 1 || w > 32768 || h > 32768) {
            error = "Invalid 3D scene dimensions.";
            return {};
        }
        QJsonArray layers;
        qint64 budget = maxOutput - 4096;
        const auto parallax = number(general["cameraparallax"]) ?
            number(general["cameraparallaxamount"],.03) * number(general["cameraparallaxmouseinfluence"],1) : 0.;
        for (const auto &p : plans) {
            const auto layer = build(p,w,h,parallax);
            if (!error.isEmpty()) return {};
            if (payload < 0 || (budget -= QJsonDocument(layer).toJson(QJsonDocument::Compact).size()+1) < 0) {
                error = "This scene exceeds the 48 MiB GPU project budget.";
                return {};
            }
            if (layer.isEmpty()) ++skipped;
            else layers << layer;
        }
        if (layers.isEmpty()) {
            error = missingModel.isEmpty() ? QStringLiteral("No readable meshes or shaders were found in this scene.")
                                           : missingModel;
            return {};
        }
        const auto cam = doc["camera"].toObject();
        const auto light = doc["light"].toObject();
        const auto nearPlane = std::clamp(number(cam["near"],number(general["nearz"],.1)),.001,1000.);
        const auto farPlane = number(cam["far"],number(general["farz"],10000));
        const auto fov = number(cam["fov"],number(general["fov"],50));
        return {{"width", w}, {"height", h}, {"layers", layers}, {"reactive", reactive},
            {"background", vector(general["clearcolor"])},
            {"camera", QJsonObject{{"eye",vector(cam["eye"],{0,0,5})}, {"center",vector(cam["center"])},
                {"up",vector(cam["up"],{0,1,0})}, {"fov",std::clamp(fov,.1,179.9)},
                {"near",nearPlane}, {"far",std::max(nearPlane+1,farPlane)},
                {"parallax",number(cam["parallax"],.15)}}},
            {"light", QJsonObject{{"direction",vector(light["direction"],{.5,.7,1})},
                {"color",vector(light["color"],{1,1,1})}, {"ambient",number(light["ambient"],.25)}}}};
    }
};
}

QJsonObject SceneGpu::load(const SceneArchive &archive, const QJsonObject &document,
                           int *skipped, QString *error) {
    Compiler compiler{archive};
    auto output = compiler.run(document);
    if (skipped) *skipped = compiler.gpu ? compiler.skipped : 0;
    if (error) *error = compiler.error;
    return output;
}
