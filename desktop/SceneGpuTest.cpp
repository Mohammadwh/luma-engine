#include "SceneGpu.h"
#include "SceneArchive.h"

#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

class SceneGpuTest final : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    SceneArchive archive;
    QString error;
    int skipped = 0;

    bool write(const QString &name, const QByteArray &bytes) {
        const auto path = dir.filePath(name);
        QFile file(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) &&
            file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }

    QJsonObject scene(const QByteArray &json) {
        return SceneGpu::load(archive,QJsonDocument::fromJson(json).object(),&skipped,&error);
    }

private slots:
    void initTestCase() {
        QVERIFY(dir.isValid());
        QVERIFY(write("scene.json", "{}"));
        QVERIFY(archive.open(dir.filePath("scene.json")));
    }

    void keepNative2D() {
        QVERIFY(write("models/plain.json", R"({"material":"materials/plain.json"})"));
        QVERIFY(write("materials/plain.json", R"({"passes":[{"shader":"genericimage","textures":["plain"]}]})"));
        const auto project = scene(R"({"objects":[
            {"image":"models/plain.json","audio":{"band":"bass","strength":0.7}},
            {"image":"ordinary.png","effects":[{"file":"effects/absent.json"}]},
            {"shader":"hidden","visible":false},
            {"text":"A title"}]})");
        QVERIFY(project.isEmpty());
        QVERIFY(error.isEmpty());
        QCOMPARE(skipped,0);
    }

    void bundledModelAndShader() {
        const auto folder = QStringLiteral(LUMA_QML_DIR "/interactive/prism-tide/");
        SceneArchive demo;
        QVERIFY(demo.open(folder + "scene.json"));
        const auto doc = QJsonDocument::fromJson(demo.read("scene.json")).object();
        const auto project = SceneGpu::load(demo,doc,&skipped,&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(skipped,0);
        QVERIFY(project["reactive"].toBool());
        const auto layers = project["layers"].toArray();
        QCOMPARE(layers.size(),2);
        QCOMPARE(layers.first()["type"].toString(),"image");
        const auto prism = layers.last().toObject();
        QCOMPARE(prism["type"].toString(),"mesh");
        QVERIFY(!prism["meshes"].toArray().first()["positions"].toString().isEmpty());
        QVERIFY(prism["passes"].toArray().first()["fragment"].toString().contains("void "));
        QCOMPARE(prism["audio"]["band"].toString(),"bass");
    }

    void packagedShaderAndTex() {
        const auto word = [](quint32 n) {
            const auto le = qToLittleEndian(n);
            return QByteArray(reinterpret_cast<const char *>(&le), 4);
        };
        QByteArray tex("TEXV0005\0TEXI0001\0",18);
        for (int n : {0,0,1,1,1,1,0}) tex += word(n);
        tex += QByteArray("TEXB0001\0",9);
        for (int n : {1,1,1,1,4}) tex += word(n);
        tex += QByteArray::fromHex("00ff00ff");
        const QList<QPair<QByteArray,QByteArray>> items{
            {"scene.json",R"({"objects":[{"shader":"paint","textures":[null,null,null,null,null,null,null,null,null,"leaf"]}]})"},
            {"SHADERS/PAINT.FRAG","uniform sampler2D g_Texture9;\nvoid main(){}"},
            {"materials/leaf.tex",tex}
        };
        QByteArray table = word(8) + "PKGV0001" + word(items.size()), data;
        for (const auto &[path,bytes] : items) {
            table += word(path.size()) + path + word(data.size()) + word(bytes.size());
            data += bytes;
        }
        QVERIFY(write("packed.pkg",table + data));
        SceneArchive packed;
        QVERIFY(packed.open(dir.filePath("packed.pkg")));
        const auto doc = QJsonDocument::fromJson(packed.read("scene.json")).object();
        const auto result = SceneGpu::load(packed,doc,&skipped,&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(skipped,0);
        const auto layer = result["layers"].toArray().first().toObject();
        const auto textures = layer["passes"].toArray().first()["textures"].toArray();
        QCOMPARE(textures.size(),10);
        QVERIFY(textures.first().isNull());
        const auto png = QByteArray::fromBase64(textures.last().toString().section(',',1).toLatin1());
        const auto image = QImage::fromData(png,"PNG");
        QCOMPARE(image.size(),QSize(1,1));
        QCOMPARE(image.pixelColor(0,0),Qt::green);
    }

    void materialAndEffect() {
        QVERIFY(write("models/tile.json", R"({"material":"materials/tile.json"})"));
        QVERIFY(write("materials/tile.json", R"({"passes":[
            {"shader":"genericimage","textures":["tile"],"blending":"additive"}]})"));
        QImage image(32,16,QImage::Format_RGBA8888);
        image.fill(Qt::blue);
        QVERIFY(image.save(dir.filePath("materials/tile.png")));
        QVERIFY(write("effects/glow/effect.json",R"({"passes":[{"material":"materials/fx.json"}]})"));
        QVERIFY(write("materials/fx.json",R"({"passes":[{"shader":"glow/filter",
            "combos":{"SHINE":0,"BLOOM":1},"constantshadervalues":{"tint":"1 0.5 0.2"}}]})"));
        QVERIFY(write("shaders/glow/filter.frag",
            "#include \"common.h\"\n#include \"functions.h\"\nvoid main(){}"));
        QVERIFY(write("shaders/glow/functions.h","uniform float g_AudioSpectrum16Left[16];"));
        const auto project = scene(R"({"objects":[{"image":"models/tile.json",
            "origin":{"value":"80 50 2"},"effects":[{"file":"effects/glow/effect.json",
            "passes":[{"combos":{"SHINE":2},"constantshadervalues":{"gain":{"value":0.5}}}]}]}]})");
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(skipped,0);
        QVERIFY(project["reactive"].toBool());
        const auto layer = project["layers"].toArray().first().toObject();
        QCOMPARE(layer["position"].toArray(),QJsonArray({80,50,2}));
        QCOMPARE(layer["size"].toArray(),QJsonArray({32,16}));
        QCOMPARE(layer["blend"].toString(),"additive");
        const auto passes = layer["passes"].toArray();
        QCOMPARE(passes.size(),2);
        QVERIFY(passes.first()["textures"].toArray().first().toString().startsWith("data:image/png;base64,"));
        const auto effect = passes.last().toObject();
        QVERIFY(effect["fragment"].toString().contains("#include \"common.h\""));
        QVERIFY(effect["fragment"].toString().contains("uniform float g_AudioSpectrum"));
        QCOMPARE(effect["combos"]["SHINE"].toInt(),2);
        QCOMPARE(effect["combos"]["BLOOM"].toInt(),1);
        QCOMPARE(effect["uniforms"]["tint"].toArray(),QJsonArray({1,.5,.2}));
        QCOMPARE(effect["uniforms"]["gain"].toDouble(),.5);
    }

    void rejectBadIncludesAndMissingShaders() {
        QVERIFY(write("shaders/cycle.frag","#include \"cycle.frag\""));
        QVERIFY(write("shaders/escape.frag","#include \"../../outside.h\""));
        for (auto shader : {"cycle","escape","missing","https://example.test/file"}) {
            QVERIFY(scene(QByteArray("{\"objects\":[{\"shader\":\"") + shader + "\"}]}").isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }

    void boundsAndNonReactive() {
        QVERIFY(write("shaders/static.frag","void main(){}"));
        auto project = scene(R"({"objects":[{"shader":"static","combos":{"__proto__":5,"OK":1},
            "uniforms":{"constructor":2,"bad name":12,"offset":"4 9"},"alpha":7},
            {"model":"../out.glb"}]})");
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(skipped,1);
        QVERIFY(!project["reactive"].toBool());
        const auto layer = project["layers"].toArray().first().toObject();
        QCOMPARE(layer["opacity"].toDouble(),1.);
        const auto pass = layer["passes"].toArray().first().toObject();
        QCOMPARE(pass["combos"].toObject().keys(),QStringList({"OK"}));
        QCOMPARE(pass["uniforms"].toObject().keys(),QStringList({"offset"}));
        QVERIFY(scene(R"({"general":{"orthogonalprojection":{"width":-1}},"objects":[{"shader":"static"}]})").isEmpty());
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(SceneGpuTest)
#include "SceneGpuTest.moc"
