#include "SceneMesh.h"
#include "SceneArchive.h"

#include <QBuffer>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QSet>
#include <QUrl>
#include <QVector2D>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr int maxVertices = 500000, maxIndices = 1500000;
constexpr int maxParts = 256;

// One error exit for all decoders. Never publish a partly validated model.
struct Invalid { const char *message; };
void require(bool ok, const char *message = "Invalid or incomplete 3D mesh data.") {
    if (!ok) throw Invalid{message};
}

float checked(double value) {
    require(std::isfinite(value) && std::abs(value) <= 1e8, "Invalid 3D coordinate.");
    return float(value);
}

QString relative(QString owner, QString name) {
    owner.replace('\\', '/');
    name.replace('\\', '/');
    require(name.size() <= 2048 && !name.isEmpty() && !name.startsWith('/') && !name.contains(':'));
    while (name.startsWith("./")) name.remove(0, 2);
    return owner.left(owner.lastIndexOf('/') + 1) + name;
}

struct Material {
    QJsonArray color{1, 1, 1, 1};
    QString texture, path;
};

struct Part {
    QList<QVector3D> points, normals;
    QList<QVector2D> uv;
    QList<quint32> indices;
    Material material;

    void triangle(quint32 a, quint32 b, quint32 c) {
        require(indices.size() <= maxIndices - 3);
        indices << a << b << c;
    }
};

template<typename T>
QString encode(const QList<T> &values) {
    static_assert(sizeof(T) == 4);
    QByteArray bytes(values.size() * 4, Qt::Uninitialized);
    qToLittleEndian<T>(values.constData(), values.size(), bytes.data());
    return QString::fromLatin1(bytes.toBase64());
}

struct Import {
    const SceneArchive &archive;
    qint64 remaining;
    qint64 input = 80 * MiB, pixels = 24 * MiB;
    QJsonArray parts{};

    QByteArray read(const QString &path, qint64 limit) {
        const auto bytes = archive.read(path, std::min(limit, input));
        require(!bytes.isEmpty(), "Missing, unsafe or oversized 3D model asset.");
        input -= bytes.size();
        return bytes;
    }

    QString texture(const QByteArray &data) {
        // Re-encode a single, bounded bitmap. Never pass arbitrary source
        // files, links, metadata or SVG through to the renderer.
        QBuffer file;
        file.setData(data);
        file.open(QIODevice::ReadOnly);
        const auto type = QImageReader::imageFormat(&file);
        require(type == "png" || type == "jpeg" || type == "webp", "Unsupported 3D texture.");
        QImageReader reader(&file, type);
        reader.setAutoDetectImageFormat(false);
        const auto size = reader.size();
        const qint64 count = qint64(size.width()) * size.height();
        require(!size.isEmpty() && size.width() <= 4096 && size.height() <= 4096 && count <= pixels);
        pixels -= count;
        const auto image = reader.read();
        require(!image.isNull() && image.size() == size);
        const auto rgba = image.convertToFormat(QImage::Format_RGBA8888);
        require(!rgba.isNull());
        // Borrow pixels only, without retaining the source's text or profiles.
        const QImage clean(rgba.constBits(), size.width(), size.height(), rgba.bytesPerLine(), rgba.format());
        QBuffer out;
        out.open(QIODevice::WriteOnly);
        require(clean.save(&out, "PNG") && out.size() <= remaining, "3D texture exceeds the output limit.");
        return "data:image/png;base64," + QString::fromLatin1(out.data().toBase64());
    }

    void add(Part &part, const QMatrix4x4 &matrix = {}) {
        const auto n = part.points.size();
        auto &ids = part.indices;
        require(n > 0 && n <= maxVertices && !ids.isEmpty() && ids.size() <= maxIndices && ids.size() % 3 == 0);
        require(part.normals.size() == n && part.uv.size() == n && matrix.isAffine());
        // Three float buffers, one index buffer, optional texture and JSON overhead.
        const auto size64 = [](qint64 count) { return ((count + 2) / 3) * 4; };
        remaining -= size64(n * 12) * 2 + size64(n * 8) + size64(ids.size() * 4)
            + part.material.texture.size() + 6 * part.material.path.size() + 256;
        require(remaining >= 0 && parts.size() < maxParts, "3D mesh exceeds the scene budget.");
        bool invertible;
        const auto normalMatrix = matrix.inverted(&invertible).transposed();
        require(invertible, "Invalid model transformation.");
        if (matrix.determinant() < 0)
            for (int i = 0; i < ids.size(); i += 3) std::swap(ids[i+1], ids[i+2]);

        QList<QVector3D> generated(n);
        for (int i = 0; i < n; ++i) {
            auto &point = part.points[i];
            point = matrix.map(point);
            for (int c = 0; c < 3; ++c) checked(point[c]);
        }
        for (int i = 0; i < ids.size(); i += 3) {
            const auto a = ids[i], b = ids[i+1], c = ids[i+2];
            require(a < n && b < n && c < n, "Out-of-range 3D vertex reference.");
            const auto cross = QVector3D::crossProduct(part.points[b] - part.points[a], part.points[c] - part.points[a]);
            generated[a] += cross;
            generated[b] += cross;
            generated[c] += cross;
        }
        QList<float> positions, normals, uv;
        positions.reserve(n * 3);
        normals.reserve(n * 3);
        uv.reserve(n * 2);
        for (int i = 0; i < n; ++i) {
            const auto p = part.points[i];
            auto normal = part.normals[i].isNull() ? generated[i] : normalMatrix.mapVector(part.normals[i]);
            normal.normalize();
            if (normal.isNull()) normal = {0, 0, 1};
            positions << p.x() << p.y() << p.z();
            normals << checked(normal.x()) << checked(normal.y()) << checked(normal.z());
            uv << checked(part.uv[i].x()) << checked(part.uv[i].y());
        }
        QJsonObject result{{"positions", encode(positions)}, {"normals", encode(normals)}, {"uv", encode(uv)},
                           {"indices", encode(ids)}, {"color", part.material.color}};
        if (!part.material.texture.isEmpty()) result["texture"] = part.material.texture;
        if (!part.material.path.isEmpty()) result["material"] = part.material.path;
        parts.append(result);
    }
};

// MDLV static triangle layouts. Skinned puppet data and unknown versions
// must not be guessed from the stride or rendered as a different mesh type.
void mdl(Import &out, QByteArrayView data, int skin) {
    auto take = [&](quint32 n) {
        require(n <= data.size());
        const auto chunk = data.first(n);
        data = data.sliced(n);
        return chunk;
    };
    auto word = [&] { return qFromLittleEndian<quint32>(take(4).data()); };
    auto number = [&] { return checked(qFromLittleEndian<float>(take(4).data())); };
    require(take(4) == "MDLV");
    const auto version = take(4);
    require((version == "0004" || version == "0013" || version == "0014" || version == "0023")
            && take(1)[0] == 0, "Unsupported MDL version.");
    const auto flags = word(), skins = word(), meshes = word();
    require(skins >= 1 && skins <= 64 && skin >= 0 && quint32(skin) < skins && meshes > 0 && meshes <= maxParts);
    require((flags & 1) && !(flags & ~0x2fu) && (flags & 0x28) != 0x28, "Unsupported MDL vertex layout.");
    const int stride = 12 + ((flags & 2) ? 12 : 0) + ((flags & 4) ? 16 : 0)
        + ((flags & 8) ? 8 : 0) + ((flags & 32) ? 16 : 0);
    for (quint32 i = 0; i < meshes; ++i) {
        Part part;
        for (quint32 j = 0; j < skins; ++j) {
            const auto end = data.first(std::min<qsizetype>(data.size(), 2049)).indexOf('\0');
            require(end >= 0);
            const auto path = take(end);
            take(1);
            if (j == quint32(skin) && !path.isEmpty()) {
                require(path.isValidUtf8());
                const auto name = relative({}, QString::fromUtf8(path));
                require(!name.split('/').contains(".."));
                part.material.path = name;
            }
        }
        require(word() == 0, "Unsupported MDL mesh block.");
        if (version == "0023") {
            take(24); // Bounds
            require(word() == flags);
        }
        const auto vertices = word();
        require(vertices % stride == 0 && vertices / stride <= 65536 && vertices <= data.size());
        for (quint32 pos = 0; pos < vertices; pos += stride) {
            part.points << QVector3D{number(), number(), number()};
            part.normals << ((flags & 2) ? QVector3D{number(), number(), number()} : QVector3D{});
            if (flags & 4) take(16);
            part.uv << ((flags & 0x28) ? QVector2D{number(), number()} : QVector2D{});
            if (flags & 0x20) take(8);
        }
        const auto bytes = word();
        require(bytes % 6 == 0 && bytes / 2 <= maxIndices && bytes <= data.size());
        for (quint32 pos = 0; pos < bytes; pos += 6) {
            const auto *p = take(6).data();
            part.triangle(qFromLittleEndian<quint16>(p), qFromLittleEndian<quint16>(p+4), qFromLittleEndian<quint16>(p+2));
        }
        if (version == "0023") take(6);
        out.add(part);
    }
    require(data.isEmpty() || (data.size() == 1 && data[0] == 0), "Animated MDL sections are not supported.");
}

template<typename F>
void lines(QByteArrayView data, F parse) {
    while (!data.isEmpty()) {
        auto end = data.indexOf('\n');
        if (end < 0) end = data.size();
        require(end <= 65536);
        auto line = data.first(end);
        data = data.sliced(std::min(end + 1, data.size()));
        if (const auto comment = line.indexOf('#'); comment >= 0) line = line.first(comment);
        if (line.trimmed().isEmpty()) continue;
        auto words = line.toByteArray().simplified().split(' ');
        const auto command = words.takeFirst();
        parse(command, words);
    }
}

float number(const QByteArray &word) {
    bool ok;
    const auto value = word.toDouble(&ok);
    require(ok);
    return checked(value);
}

void obj(Import &out, const QString &path, QByteArrayView data) {
    QList<QVector3D> points, normals;
    QList<QVector2D> uv;
    QHash<QByteArray, Material> materials;
    QByteArray selected;
    QHash<quint64, quint32> vertices;
    Part part;
    auto finish = [&] {
        if (part.indices.isEmpty()) return;
        part.material = materials.value(selected);
        if (!part.material.texture.isEmpty())
            part.material.texture = out.texture(out.read(part.material.texture, 16 * MiB));
        out.add(part);
        part = {};
        vertices.clear();
    };
    int libraries = 0;
    lines(data, [&](const QByteArray &op, const QByteArrayList &args) {
        if (op == "mtllib") {
            require(++libraries <= 32);
            const auto mtlPath = relative(path, QString::fromUtf8(args.join(' ')));
            const auto bytes = out.read(mtlPath, MiB);
            QByteArray name;
            lines(bytes, [&](const QByteArray &key, const QByteArrayList &fields) {
                if (key == "newmtl") {
                    name = fields.join(' ');
                    require(!name.isEmpty() && name.size() <= 1024 && materials.size() < 1024);
                    materials.insert(name, {});
                } else if (!name.isEmpty() && key == "Kd" && fields.size() >= 3) {
                    for (int i = 0; i < 3; ++i) materials[name].color[i] = std::clamp(number(fields[i]), 0.f, 1.f);
                } else if (!name.isEmpty() && (key == "d" || key == "Tr") && !fields.isEmpty()) {
                    const float alpha = std::clamp(number(fields.last()), 0.f, 1.f);
                    materials[name].color[3] = key == "d" ? alpha : 1 - alpha;
                } else if (!name.isEmpty() && key == "map_Kd" && !fields.isEmpty()) {
                    const auto file = fields.first().startsWith('-') ? fields.last() : fields.join(' ');
                    materials[name].texture = relative(mtlPath, QString::fromUtf8(file));
                }
            });
        } else if (op == "usemtl") {
            finish();
            selected = args.join(' ');
        } else if (op == "v" || op == "vn") {
            auto &list = op == "v" ? points : normals;
            require(args.size() >= 3 && list.size() < maxVertices);
            list << QVector3D(number(args[0]), number(args[1]), number(args[2]));
        } else if (op == "vt") {
            require(args.size() >= 2 && uv.size() < maxVertices);
            uv << QVector2D(number(args[0]), 1 - number(args[1]));
        } else if (op == "f") {
            require(args.size() >= 3 && args.size() <= 4096);
            quint32 first = 0, previous = 0;
            for (int k = 0; k < args.size(); ++k) {
                const auto fields = args[k].split('/');
                require(fields.size() <= 3);
                auto reference = [&](int field, qsizetype count) {
                    const auto word = fields.value(field);
                    if (field > 0 && word.isEmpty()) return -1;
                    const auto value = word.toInt();
                    const auto index = value < 0 ? count + value : qint64(value) - 1;
                    require(index >= 0 && index < count, "Invalid OBJ face index.");
                    return int(index);
                };
                const int p = reference(0, points.size()), t = reference(1, uv.size()), n = reference(2, normals.size());
                const quint64 key = (quint64(p) << 40) | (quint64(t+1) << 20) | quint64(n+1);
                auto it = vertices.find(key);
                if (it == vertices.end()) {
                    require(part.points.size() < maxVertices);
                    it = vertices.insert(key, quint32(part.points.size()));
                    part.points << points[p];
                    part.normals << normals.value(n);
                    part.uv << uv.value(t);
                }
                if (k == 0) first = it.value();
                if (k > 1) part.triangle(first, previous, it.value());
                previous = it.value();
            }
        }
    });
    finish();
}

int integer(const QJsonValue &v, int fallback = -1) {
    if (v.isUndefined() && fallback >= 0) return fallback;
    const int result = v.toInt(-1);
    require(result >= 0, "Invalid glTF reference or offset.");
    return result;
}

QJsonObject object(const QJsonArray &array, int i) {
    require(i >= 0 && i < array.size() && array[i].isObject(), "Missing glTF object.");
    return array[i].toObject();
}

float component(const QJsonArray &vector, int i) {
    require(vector.at(i).isDouble());
    return checked(vector.at(i).toDouble());
}

QMatrix4x4 transform(const QJsonObject &node) {
    QMatrix4x4 result;
    if (node.contains("matrix")) {
        const auto array = node["matrix"].toArray();
        require(array.size() == 16);
        for (int i = 0; i < 16; ++i) result(i % 4, i / 4) = component(array, i);
        require(result.isAffine());
    } else {
        auto vector = [](const QJsonArray &a) {
            require(a.size() == 3);
            return QVector3D(component(a, 0), component(a, 1), component(a, 2));
        };
        if (node.contains("translation")) result.translate(vector(node["translation"].toArray()));
        if (node.contains("rotation")) {
            const auto q = node["rotation"].toArray();
            require(q.size() == 4);
            const QQuaternion rotation(component(q, 3), component(q, 0), component(q, 1), component(q, 2));
            require(!rotation.isNull());
            result.rotate(rotation.normalized());
        }
        if (node.contains("scale")) result.scale(vector(node["scale"].toArray()));
    }
    return result;
}

// glTF 2.0 buffers live for the full import. No view is constructed until
// both its own range and its strided accessor's range have been checked.
struct Gltf {
    Import &out;
    const QString &path;
    QJsonObject doc{};
    QList<QByteArray> buffers{};
    QHash<int, QString> textures{};
    QSet<int> visited{};

    QByteArray resource(const QString &uri) {
        if (uri.startsWith("data:")) {
            const auto start = uri.indexOf(',');
            require(start > 0 && start <= 80 && uri.left(start).endsWith(";base64"));
            auto bytes = QByteArray::fromBase64(uri.mid(start+1).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            require(!bytes.isEmpty() && bytes.size() <= out.input);
            out.input -= bytes.size();
            return bytes;
        }
        require(uri.size() <= 4096);
        return out.read(relative(path, QUrl::fromPercentEncoding(uri.toUtf8())), 32 * MiB);
    }

    QByteArrayView view(int i, int *stride = nullptr) const {
        const auto item = object(doc["bufferViews"].toArray(), i);
        const int id = integer(item["buffer"]);
        require(id < buffers.size());
        const auto &buffer = buffers.at(id);
        const qint64 offset = integer(item["byteOffset"], 0), length = integer(item["byteLength"]);
        require(length > 0 && offset + length <= buffer.size());
        const int step = integer(item["byteStride"], 0);
        require(step == 0 || (stride && step >= 4 && step <= 252 && step % 4 == 0));
        if (stride) *stride = step;
        return QByteArrayView(buffer).sliced(offset, length);
    }

    QList<float> values(const QJsonValue &id, int width) const {
        const auto accessor = object(doc["accessors"].toArray(), integer(id));
        const int count = integer(accessor["count"]), type = integer(accessor["componentType"]);
        const auto name = accessor["type"].toString();
        require(count > 0 && count <= (width == 1 ? maxIndices : maxVertices));
        require(name == (width == 1 ? "SCALAR" : width == 2 ? "VEC2" : "VEC3"));
        const bool normalized = accessor["normalized"].toBool();
        const bool index = width == 1;
        require(index ? (!normalized && (type == 5121 || type == 5123 || type == 5125)) :
                ((type >= 5120 && type <= 5123) || (type == 5126 && !normalized)));
        const int unit = type < 5122 ? 1 : type < 5125 ? 2 : 4;
        auto read = [&](const char *p) -> float {
            switch (type) {
            case 5120: return normalized ? std::max(-1.f, qint8(*p) / 127.f) : qint8(*p);
            case 5121: return quint8(*p) / (normalized ? 255.f : 1.f);
            case 5122: return std::max(normalized ? -1.f : -32768.f, qFromLittleEndian<qint16>(p) / (normalized ? 32767.f : 1.f));
            case 5123: return qFromLittleEndian<quint16>(p) / (normalized ? 65535.f : 1.f);
            case 5125: return checked(qFromLittleEndian<quint32>(p));
            default: return checked(qFromLittleEndian<float>(p));
            }
        };
        QList<float> data(count * width, 0);
        auto readItems = [&](const QJsonObject &desc, int n, const QList<int> &selection) {
            int stride = 0;
            const auto bytes = view(integer(desc["bufferView"]), selection.isEmpty() && !index ? &stride : nullptr);
            if (!stride) stride = width * unit;
            const qint64 offset = integer(desc["byteOffset"], 0);
            require(stride >= width * unit && offset % unit == 0 && offset + (n - 1) * stride + width * unit <= bytes.size());
            for (int i = 0; i < n; ++i) {
                const int dest = selection.isEmpty() ? i : selection[i];
                const char *ptr = bytes.data() + offset + i * stride;
                for (int j = 0; j < width; ++j) data[dest * width + j] = read(ptr + j * unit);
            }
        };
        if (accessor.contains("bufferView")) readItems(accessor, count, {});
        else require(accessor.contains("sparse"));
        if (accessor.contains("sparse")) {
            const auto sparse = accessor["sparse"].toObject();
            const int n = integer(sparse["count"]);
            require(n > 0 && n <= count);
            const auto desc = sparse["indices"].toObject();
            const auto bytes = view(integer(desc["bufferView"]));
            const int kind = integer(desc["componentType"]);
            const int size = kind == 5121 ? 1 : kind == 5123 ? 2 : kind == 5125 ? 4 : 0;
            const qint64 offset = integer(desc["byteOffset"], 0);
            require(size && offset % size == 0 && offset + n * size <= bytes.size());
            QList<int> selection;
            for (int i = 0; i < n; ++i) {
                const auto *p = bytes.data() + offset + size * i;
                quint32 at = size == 1 ? quint8(*p) : size == 2 ? qFromLittleEndian<quint16>(p) : qFromLittleEndian<quint32>(p);
                require(at < quint32(count) && (!i || at > quint32(selection.last())));
                selection << int(at);
            }
            readItems(sparse["values"].toObject(), n, selection);
        }
        return data;
    }

    void primitive(const QJsonObject &shape, const QMatrix4x4 &matrix) {
        const auto attributes = shape["attributes"].toObject();
        const auto points = values(attributes["POSITION"], 3);
        const int count = int(points.size() / 3);
        const auto normals = attributes.contains("NORMAL") ? values(attributes["NORMAL"], 3) : QList<float>{};
        require(normals.isEmpty() || normals.size() == points.size());
        Part part;
        int uvSet = 0;
        if (shape.contains("material")) {
            const auto material = object(doc["materials"].toArray(), integer(shape["material"]));
            const auto pbr = material["pbrMetallicRoughness"].toObject();
            if (pbr.contains("baseColorFactor")) {
                const auto color = pbr["baseColorFactor"].toArray();
                require(color.size() == 4);
                for (int c = 0; c < 4; ++c) part.material.color[c] = std::clamp(component(color, c), 0.f, 1.f);
            }
            if (pbr.contains("baseColorTexture")) {
                const auto texture = pbr["baseColorTexture"].toObject();
                uvSet = integer(texture["texCoord"], 0);
                const auto ref = object(doc["textures"].toArray(), integer(texture["index"]));
                const int source = integer(ref["source"]);
                if (!textures.contains(source)) {
                    const auto image = object(doc["images"].toArray(), source);
                    const auto bytes = image.contains("uri") ? resource(image["uri"].toString())
                                                            : view(integer(image["bufferView"])).toByteArray();
                    textures[source] = out.texture(bytes);
                }
                part.material.texture = textures.value(source);
            }
        }
        const auto uvKey = "TEXCOORD_" + QString::number(uvSet);
        const auto uv = attributes.contains(uvKey) ? values(attributes[uvKey], 2) : QList<float>{};
        require(uv.isEmpty() || uv.size() == count * 2);
        for (int i = 0; i < count; ++i) {
            part.points << QVector3D(points[3*i], points[3*i+1], points[3*i+2]);
            part.normals << QVector3D(normals.value(3*i), normals.value(3*i+1), normals.value(3*i+2));
            part.uv << QVector2D(uv.value(2*i), uv.value(2*i+1));
        }
        QList<quint32> ids;
        if (shape.contains("indices")) {
            for (float id : values(shape["indices"], 1)) {
                require(id < count);
                ids << quint32(id);
            }
        } else {
            ids.resize(count);
            std::iota(ids.begin(), ids.end(), 0);
        }
        const int mode = integer(shape["mode"], 4);
        if (mode == 4) part.indices = std::move(ids);
        else if (mode == 5 || mode == 6) {
            for (int i = 2; i < ids.size(); ++i) {
                if (mode == 6) part.triangle(ids[0], ids[i-1], ids[i]);
                else part.triangle(ids[i-2+(i%2)], ids[i-1-(i%2)], ids[i]);
            }
        } else throw Invalid{"The model does not contain a triangle mesh."};
        out.add(part, matrix);
    }

    void mesh(int id, const QMatrix4x4 &matrix) {
        const auto shapes = object(doc["meshes"].toArray(), id)["primitives"].toArray();
        require(!shapes.isEmpty() && shapes.size() <= maxParts);
        for (const auto &shape : shapes) primitive(shape.toObject(), matrix);
    }

    void node(int id, const QMatrix4x4 &parent, int depth) {
        require(depth < 64 && !visited.contains(id), "Cyclic or excessively nested glTF scene.");
        visited.insert(id);
        const auto item = object(doc["nodes"].toArray(), id);
        const auto world = parent * transform(item);
        if (item.contains("mesh")) mesh(integer(item["mesh"]), world);
        const auto children = item["children"].toArray();
        for (const auto &child : children) node(integer(child), world, depth+1);
    }

    void load(QByteArrayView data, bool glb) {
        QByteArrayView binary, json = data;
        if (glb) {
            auto word = [&](qsizetype offset) { return qFromLittleEndian<quint32>(data.data() + offset); };
            require(data.size() >= 20 && data.startsWith("glTF") && word(4) == 2 && word(8) == data.size());
            for (qsizetype i = 12; i < data.size();) {
                require(i + 8 <= data.size());
                const auto size = word(i), type = word(i+4);
                require(size % 4 == 0 && i + 8 + size <= data.size());
                if (i == 12) {
                    require(type == 0x4e4f534a);
                    json = data.sliced(i+8, size);
                } else if (type == 0x004e4942) {
                    require(binary.isEmpty());
                    binary = data.sliced(i+8, size);
                }
                i += 8 + size;
            }
        }
        require(json.size() <= 24 * MiB);
        doc = QJsonDocument::fromJson(json.toByteArray()).object();
        require(doc["asset"].toObject()["version"] == "2.0", "Only glTF 2.0 assets are supported.");
        const auto entries = doc["buffers"].toArray();
        require(!entries.isEmpty() && entries.size() <= 128);
        for (const auto &entry : entries) {
            const auto buffer = entry.toObject();
            const int size = integer(buffer["byteLength"]);
            require(size > 0 && size <= 32 * MiB);
            if (buffer.contains("uri")) {
                auto bytes = resource(buffer["uri"].toString());
                require(bytes.size() >= size);
                bytes.truncate(size);
                buffers << bytes;
            } else {
                require(buffers.isEmpty() && size <= binary.size() && binary.size() <= size + 3);
                buffers << binary.first(size).toByteArray();
            }
        }
        const auto nodes = doc["nodes"].toArray(), meshes = doc["meshes"].toArray();
        require(nodes.size() <= 8192 && meshes.size() <= maxParts);
        if (doc.contains("scenes")) {
            const auto scene = object(doc["scenes"].toArray(), integer(doc.value("scene"), 0));
            const auto roots = scene["nodes"].toArray();
            for (const auto &id : roots) node(integer(id), {}, 0);
        } else if (!nodes.isEmpty()) {
            QSet<int> children;
            for (const auto &item : nodes) {
                const auto descendants = item.toObject()["children"].toArray();
                for (const auto &child : descendants) children.insert(integer(child));
            }
            for (int i = 0; i < nodes.size(); ++i) if (!children.contains(i)) node(i, {}, 0);
            require(visited.size() == nodes.size());
        } else {
            for (int i = 0; i < meshes.size(); ++i) mesh(i, {});
        }
    }
};
}

QJsonArray SceneMesh::load(const SceneArchive &archive, const QString &path, QString *error, qint64 maxBytes, int skin) {
    if (error) error->clear();
    try {
        require(maxBytes > 256, "3D mesh exceeds the scene budget.");
        Import output{archive, std::min(maxBytes, 64 * MiB)};
        const auto suffix = path.section('.', -1).toLower();
        const auto data = output.read(path, 40 * MiB);
        if (suffix == "obj") obj(output, path, data);
        else if (suffix == "mdl") mdl(output, data, skin);
        else if (suffix == "gltf" || suffix == "glb") Gltf{output, path}.load(data, suffix == "glb");
        else throw Invalid{"Choose an OBJ, GLB, glTF or supported static MDL model."};
        require(!output.parts.isEmpty(), "The model has no visible triangles.");
        return output.parts;
    } catch (Invalid problem) {
        if (error) *error = QString::fromLatin1(problem.message);
        return {};
    }
}
