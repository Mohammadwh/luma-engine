#include "SceneArchive.h"
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

class SceneArchiveTest final : public QObject {
    Q_OBJECT
    QTemporaryDir dir;

    static QByteArray word(quint32 n) {
        const auto little = qToLittleEndian(n);
        return QByteArray(reinterpret_cast<const char *>(&little), sizeof(little));
    }

    static QByteArray fixture(QByteArray name = "materials\\night.tex", bool reversed = false) {
        const QByteArray scene = R"({"objects":[{"image":"night"}]})";
        const QByteArray texture("sky\0data", 8);
        auto range = [reversed](quint32 offset, quint32 size) {
            return reversed ? word(size) + word(offset) : word(offset) + word(size);
        };
        return word(8) + "PKGV0023" + word(2)
            + word(10) + "scene.json" + range(0, scene.size())
            + word(name.size()) + name + range(scene.size(), texture.size()) + scene + texture;
    }

    static bool save(const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }

private slots:
    void packed() {
        const auto path = dir.filePath("scene.pkg");
        QVERIFY(save(dir.filePath("outside.json"), "{}"));
        for (bool reversed : {false, true}) {
            QVERIFY(save(path, fixture("materials\\night.tex", reversed)));
            SceneArchive scene;
            QVERIFY2(scene.open(path), qPrintable(scene.error()));
            QVERIFY(scene.error().isEmpty());
            QVERIFY(scene.contains("SCENE.json"));
            QVERIFY(!scene.contains("outside.json"));
            QCOMPARE(scene.read("materials/NIGHT.TEX", 8), QByteArray("sky\0data",8));
            QVERIFY(scene.read("materials/night.tex", 7).isEmpty());
            QCOMPARE(scene.read("scene.json"), QByteArray(R"({"objects":[{"image":"night"}]})"));
            QVERIFY(!scene.contains("materials/../scene.json"));
            QVERIFY(!scene.contains("/scene.json"));
            QVERIFY(!scene.contains("file://scene.json"));
        }
    }

    void badDirectory() {
        const auto path = dir.filePath("malformed.pkg");
        auto valid = fixture();
        valid.replace(4, 8, "PKGV0001");
        SceneArchive scene;
        QVERIFY(save(path, valid));
        QVERIFY(scene.open(path));
        QVector<QByteArray> bad{valid.chopped(1), valid.left(17), fixture("../x"),
                                fixture("C:\\f"), fixture("/tmp/x"), fixture("SCENE.JSON"),
                                fixture(QByteArray("bad\0name", 8))};
        bad << QByteArray(valid).replace(4, 8, "PKGV0000")
            << QByteArray(valid).replace(12, 4, word(0xffffffff))
            << QByteArray(valid).replace(16, 4, word(0xffffffff))
            << QByteArray(valid).replace(20, 10, "other.json")
            << QByteArray(valid).replace(30, 4, word(0xffffffff))
            << QByteArray(valid).replace(34, 4, word(0xffffffff));
        for (const auto &data : bad) {
            QVERIFY(save(path, data));
            QVERIFY(!scene.open(path));
            QVERIFY(!scene.error().isEmpty());
            QVERIFY(!scene.contains("scene.json"));
            QVERIFY(scene.read("scene.json").isEmpty());
        }
    }

    void loose() {
        const auto root = dir.filePath("loose");
        QVERIFY(QDir().mkpath(root + "/textures"));
        QVERIFY(save(root + "/scene.json", "{}"));
        QVERIFY(save(root + "/textures/real.png", "data"));
        SceneArchive scene;
        QVERIFY(scene.open(root + "/scene.json"));
        QVERIFY(scene.contains("textures/real.png"));
        QCOMPARE(scene.read("./textures\\real.png", 4), QByteArray("data"));
        QVERIFY(scene.read("textures/real.png", 3).isEmpty());
        QVERIFY(!scene.contains("../outside.json"));
        QVERIFY(!scene.contains("textures"));
        QVERIFY(QFile::link(root + "/scene.json", root + "/link"));
        QVERIFY(!scene.contains("link"));
        QVERIFY(QFile::link(root + "/textures", root + "/subdir"));
        QVERIFY(scene.read("subdir/real.png").isEmpty());
        QVERIFY(QFile::link(root, dir.filePath("redirect")));
        QVERIFY(!scene.open(dir.filePath("redirect/scene.json")));
        QVERIFY(!scene.open("scene.json"));
    }
};

QTEST_GUILESS_MAIN(SceneArchiveTest)
#include "SceneArchiveTest.moc"
