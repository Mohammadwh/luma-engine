#include "SceneMesh.h"
#include "SceneArchive.h"
#include <QBuffer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

class SceneMeshTest final : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    SceneArchive archive;
    QString error;

    void save(const QString &name, const QByteArray &bytes) {
        const auto path = dir.filePath(name);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    template<typename T = quint32>
    static QByteArray word(T value) {
        QByteArray data(sizeof(T), Qt::Uninitialized);
        qToLittleEndian(value, data.data());
        return data;
    }

    static QByteArray u32(quint32 value) { return word(value); }

    static QByteArray triangle() {
        QByteArray data;
        for (float value : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f}) data += word(value);
        return data;
    }

    template<typename T = float>
    static QList<T> decoded(const QJsonObject &part, const QString &field) {
        const auto bytes = QByteArray::fromBase64(part[field].toString().toLatin1());
        QList<T> out;
        for (int i = 0; i + 4 <= bytes.size(); i += 4) out << qFromLittleEndian<T>(bytes.constData()+i);
        return out;
    }

    static QByteArray glb(QByteArray json, QByteArray data) {
        while (json.size() % 4) json += ' ';
        while (data.size() % 4) data += '\0';
        return "glTF" + u32(2) + u32(28 + json.size() + data.size())
            + u32(json.size()) + "JSON" + json + u32(data.size()) + u32(0x004e4942) + data;
    }

    static QByteArray json() {
        return R"({
            "asset":{"version":"2.0"}, "buffers":[{"byteLength":42}],
            "bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                         {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],
            "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],
            "materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.5,1,0,1]}}],
            "nodes":[{"translation":[3,1,2],"children":[1]},{"mesh":0,"scale":[-2,1,1]}],
            "scenes":[{"nodes":[0]}]
        })";
    }

    static QByteArray png() {
        QImage image(2,2,QImage::Format_ARGB32);
        image.fill(Qt::cyan);
        QBuffer out;
        out.open(QIODevice::WriteOnly);
        image.save(&out,"PNG");
        return out.data();
    }

private slots:
    void initTestCase() {
        save("scene.json", "{}");
        QVERIFY(archive.open(dir.filePath("scene.json")));
    }

    void wavefront() {
        save("models/cloud.obj", R"(mtllib clouds.mtl
v 0 0 0
v 1 0 0
v 1 1 0
v 0 1 0
vt 0 0
vt 1 0
vt 1 1
vt 0 1
usemtl Mist
f -4/1 -3/2 -2/3 -1/4
usemtl Dark
vn 0 0 -1
f 1//1 3//1 2//1
)");
        save("models/clouds.mtl", "newmtl Mist\nKd 0.5 0 1\nd 0.25\nmap_Kd map.png\nnewmtl Dark\nKd 0 0 0\n");
        save("models/map.png", png());
        const auto result = SceneMesh::load(archive, "models/cloud.obj", &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(result.size(), 2);
        const auto cloud = result.first().toObject();
        QCOMPARE(decoded<quint32>(cloud, "indices"), QList<quint32>({0,1,2,0,2,3}));
        QCOMPARE(decoded(cloud, "normals"), QList<float>({0,0,1, 0,0,1, 0,0,1, 0,0,1}));
        QCOMPARE(decoded(cloud, "uv"), QList<float>({0,1, 1,1, 1,0, 0,0}));
        QCOMPARE(cloud["color"].toArray(), QJsonArray({0.5,0,1,0.25}));
        QVERIFY(cloud["texture"].toString().startsWith("data:image/png;base64,"));
        QCOMPARE(decoded(result.last().toObject(), "normals"), QList<float>({0,0,-1, 0,0,-1, 0,0,-1}));
    }

    void packedGlb() {
        const auto data = triangle() + QByteArray::fromHex("000001000200");
        const auto mesh = glb(json(), data);
        const auto package = u32(8) + "PKGV0022" + u32(2)
            + u32(10) + "scene.json" + u32(0) + u32(2)
            + u32(8) + "pick.glb" + u32(2) + u32(mesh.size()) + "{}" + mesh;
        save("scene.pkg", package);
        SceneArchive packed;
        QVERIFY(packed.open(dir.filePath("scene.pkg")));
        const auto parts = SceneMesh::load(packed, "pick.glb", &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(parts.size(), 1);
        const auto part = parts.first().toObject();
        QCOMPARE(decoded(part, "positions"), QList<float>({3,1,2, 1,1,2, 3,2,2}));
        QCOMPARE(decoded<quint32>(part, "indices"), QList<quint32>({0,2,1}));
        QCOMPARE(decoded(part, "normals"), QList<float>({0,0,1, 0,0,1, 0,0,1}));
        QCOMPARE(part["color"].toArray(), QJsonArray({0.5,1,0,1}));
        QVERIFY(SceneMesh::load(packed, "pick.glb", &error, 16).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void interleavedAndSparse() {
        QByteArray bytes;
        for (int i = 0; i < 3; ++i) bytes += triangle().mid(12*i,12) + QByteArray::fromHex("00ff0000");
        bytes += QByteArray::fromHex("01000000ff00");
        save("g/mesh data.bin", bytes);
        auto text = QByteArray(R"({
            "asset":{"version":"2.0"},
            "buffers":[{"uri":"mesh%20data.bin","byteLength":54}],
            "bufferViews":[{"buffer":0,"byteLength":48,"byteStride":16},
                           {"buffer":0,"byteOffset":48,"byteLength":1},{"buffer":0,"byteOffset":52,"byteLength":2}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                         {"bufferView":0,"byteOffset":12,"componentType":5121,"count":3,"type":"VEC2","normalized":true,
                          "sparse":{"count":1,"indices":{"bufferView":1,"componentType":5121},"values":{"bufferView":2}}}],
            "meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"material":0}]}],
            "images":[{"uri":"data:image/png;base64,IMAGE"}],"textures":[{"source":0}],
            "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}],
            "nodes":[{"mesh":0,"rotation":[0,0,1,0]}]
        })");
        text.replace("IMAGE", png().toBase64());
        save("g/one.gltf", text);
        const auto parts = SceneMesh::load(archive, "g/one.gltf", &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(parts.size(), 1);
        const auto part = parts.first().toObject();
        QCOMPARE(decoded(part,"uv"), QList<float>({0,1, 1,0, 0,1}));
        QCOMPARE(decoded(part,"positions"), QList<float>({0,0,0, -1,0,0, 0,-1,0}));
        QVERIFY(part["texture"].toString().startsWith("data:image/png;base64,"));
        for (const auto &name : {"%2e%2e/mesh%20data.bin", "https://invalid.example/mod", "/a", "file:///a"}) {
            save("mesh data.bin", bytes);
            save("g/reject.gltf", QByteArray(text).replace("mesh%20data.bin", name));
            QVERIFY(SceneMesh::load(archive,"g/reject.gltf",&error).isEmpty());
        }
    }

    void staticMdl() {
        for (const auto &version : {QByteArray("0004"), QByteArray("0013"), QByteArray("0014"), QByteArray("0023")}) {
            QByteArray bytes = "MDLV" + version + char(0) + u32(9) + u32(2) + u32(1)
                + "materials/one.json" + char(0) + "materials/two.json" + char(0) + u32(0);
            if (version == "0023") bytes += QByteArray(24, 0) + u32(9);
            bytes += u32(60);
            for (int i = 0; i < 3; ++i) bytes += triangle().mid(12*i, 12) + word(float(i)) + word(0.f);
            bytes += u32(6) + QByteArray::fromHex("000002000100");
            if (version == "0023") bytes += QByteArray(6, 0);
            bytes += char(0);
            save("stars.mdl", bytes);
            const auto parts = SceneMesh::load(archive, "stars.mdl", &error, 4096, 1);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QCOMPARE(parts.size(), 1);
            const auto part = parts.first().toObject();
            QCOMPARE(part["material"].toString(), QString("materials/two.json"));
            QCOMPARE(decoded<quint32>(part,"indices"), QList<quint32>({0,1,2}));
            QCOMPARE(decoded(part,"uv"), QList<float>({0,0,1,0,2,0}));
            save("bad.mdl",bytes.chopped(4));
            QVERIFY(SceneMesh::load(archive, "bad.mdl", &error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }

    void malformed() {
        auto data = triangle() + QByteArray::fromHex("000001000200");
        const QList<QByteArray> examples{
            glb(json(),data).chopped(1),
            glb(json(),data.chopped(2)),
            glb(json(),data.left(40)+QByteArray::fromHex("ff00")),
            glb(json(),u32(0x7fc00000)+data.mid(4)),
            glb(json().replace("\"count\":3", "\"count\":2147483647"), data),
            glb(json().replace("\"byteOffset\":36", "\"byteOffset\":2147483647"),data),
            glb(json().replace("\"children\":[1]", "\"children\":[0]"),data),
            glb(json().replace("\"nodes\":[0]", "\"nodes\":[999]"),data),
            glb(json().replace("\"componentType\":5123", "\"componentType\":5126"),data)
        };
        for (const auto &bytes : examples) {
            save("bad.glb", bytes);
            QVERIFY(SceneMesh::load(archive, "bad.glb", &error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
        for (const auto &face : {"f -4 2 3", "f -2147483648 2 3", "f 1 2 3/1", "f 0 1 2", "f 1 2 3\nusemtl next\nf 1 2 4"}) {
            save("bad.obj", QByteArray("v 0 0 0\nv 1 0 0\nv 0 1 0\n")+face);
            QVERIFY(SceneMesh::load(archive, "bad.obj", &error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(SceneMeshTest)
#include "SceneMeshTest.moc"
