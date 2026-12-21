#include "SceneLayers.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class SceneLayersTest final : public QObject {
    Q_OBJECT

    static bool write(const QString &path, const QByteArray &data) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }

private slots:
    void bundledSceneHasRealMotion() {
        const auto scene = SceneLayers::load(QStringLiteral(LUMA_QML_DIR "/interactive/moonlit-pines/scene.pkg"));
        QVERIFY2(scene.error.isEmpty(), qPrintable(scene.error));
        QCOMPARE(scene.canvas, QSizeF(1600, 900));
        QCOMPARE(scene.skipped, 0);
        QCOMPARE(scene.layers.size(), 6);
        bool movement = false, fading = false, parallax = false;
        for (const auto &layer : scene.layers) {
            QVERIFY(!layer.image.isNull());
            parallax |= !layer.parallax.isNull();
            if (!layer.animated()) continue;
            const auto later = layer.at(1);
            movement |= layer.center != later.center;
            fading |= layer.opacity != later.opacity;
        }
        QVERIFY(movement);
        QVERIFY(fading);
        QVERIFY(parallax);
    }

    void looseScene() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath("models"));
        QVERIFY(QDir(dir.path()).mkpath("materials"));
        QImage bitmap(16, 20, QImage::Format_ARGB32);
        bitmap.fill(Qt::white);
        QVERIFY(bitmap.save(dir.filePath("materials/star.png")));
        QVERIFY(write(dir.filePath("models/star.json"), R"({"material":"materials/star.json"})"));
        QVERIFY(write(dir.filePath("materials/star.json"), R"({"passes":[{"textures":["star"],"blending":"screen"}]})"));
        const auto path = dir.filePath("scene.json");
        QVERIFY(write(path, R"({
            "general":{"orthogonalprojection":{"width":800,"height":450},"clearcolor":"1 0 0"},
            "objects":[
                {"id":5,"group":true,"origin":"55 86 0"},
                {"id":8,"parent":5,"origin":"25 82 0","image":"models/star.json","scale":"2 3 1","color":"0 0 1",
                 "alpha":{"value":1,"animation":{"options":{"fps":30,"length":60,"mode":"mirror"},
                    "c0":[{"frame":0,"value":1},{"frame":60,"value":0}]}}},
                {"text":"Hello","origin":"400 225 0"},
                {"id":1,"parent":1,"image":"models/star.json"},
                {"visible":{"value":false},"image":"models/star.json"}
            ]
        })"));
        const auto scene = SceneLayers::load(path);
        QVERIFY2(scene.error.isEmpty(), qPrintable(scene.error));
        QCOMPARE(scene.layers.size(), 2);
        QCOMPARE(scene.skipped, 1); // Cyclic parent
        QCOMPARE(scene.background, QColor(Qt::red));
        const auto &layer = scene.layers.first();
        QCOMPARE(layer.center, QPointF(80, 282));
        QCOMPARE(layer.size, QSizeF(32, 60));
        QCOMPARE(layer.blend, QString("screen"));
        QCOMPARE(layer.image.pixelColor(1, 1), QColor(Qt::blue));
        QCOMPARE(layer.at(1).opacity, .5);
        QCOMPARE(layer.at(2).opacity, 0.);
        QCOMPARE(layer.at(3).opacity, .5);
        QVERIFY(!scene.layers.last().image.isNull());
    }

    void audioScaleUsesBothChannels() {
        QTemporaryDir dir;
        const auto path = dir.filePath("scene.json");
        QVERIFY(write(path, R"({"objects":[{"text":"Kick","audio":{"band":"bass","strength":0.6}},
                     {"text":"High","audio":{"band":"treble","strength":20}},{"text":"Static"}]})"));
        const auto layers = SceneLayers::load(path).layers;
        QCOMPARE(layers.size(),3);
        QCOMPARE(layers[0].audioScale({}),1.);
        QVariantList bins(128,0.);
        bins[66] = .5;
        QCOMPARE(layers[0].audioScale(bins),1.3);
        QCOMPARE(layers[1].audioScale(bins),1.);
        bins[49] = 1.;
        QCOMPARE(layers[1].audioScale(bins),5.);
        QCOMPARE(layers[2].audioScale(bins),1.);
    }

    void unsupportedContentIsReported() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("scene.json");
        QVERIFY(write(path, R"({"objects":[
            {"text":"Static","origin":{"value":"20 30 0","script":"ignored"}},
            {"text":"Plain","effects":[{"file":"effects/custom/effect.json"}]},
            {"particle":"particles/rain.json"}
        ]})"));
        const auto partial = SceneLayers::load(path);
        QVERIFY2(partial.error.isEmpty(), qPrintable(partial.error));
        QCOMPARE(partial.layers.size(), 2);
        QCOMPARE(partial.skipped, 3);
        QVERIFY(write(path, R"({"objects":[{"image":"../missing.png"},{"particle":"particles/rain.json"}]})"));
        const auto empty = SceneLayers::load(path);
        QVERIFY(empty.layers.isEmpty());
        QVERIFY(!empty.error.isEmpty());
    }
};

QTEST_MAIN(SceneLayersTest)
#include "SceneLayersTest.moc"
