#include "SceneTexture.h"

#include <QBuffer>
#include <QTest>
#include <QtEndian>
#include <lz4.h>

class SceneTextureTest final : public QObject {
    Q_OBJECT
    static QByteArray texture(quint32 format, QSize size, QByteArray pixels, int version = 3,
                              bool compress = false, QSize visible = {}, quint32 embedded = 0xffffffffu) {
        if (visible.isEmpty()) visible = size;
        QByteArray bytes("TEXV0005\0TEXI0001\0", 18);
        auto word = [&](quint32 value) {
            const auto le = qToLittleEndian(value);
            bytes.append(reinterpret_cast<const char *>(&le), 4);
        };
        word(format); word(0);
        word(size.width()); word(size.height());
        word(visible.width()); word(visible.height()); word(0);
        bytes += "TEXB000";
        bytes += char('0'+version);
        bytes += '\0';
        word(1);
        if (version >= 3) word(embedded);
        if (version == 4) word(0);
        word(1); word(size.width()); word(size.height());
        if (version >= 2) {
            word(compress ? 1 : 0);
            word(pixels.size());
            if (compress) {
                QByteArray block(LZ4_compressBound(pixels.size()), Qt::Uninitialized);
                const int n = LZ4_compress_default(pixels.constData(), block.data(), pixels.size(), block.size());
                pixels = block.left(n);
            }
        }
        word(pixels.size());
        return bytes + pixels;
    }

private slots:
    void versionsAndPadding() {
        const auto rgba = QByteArray::fromHex("ff0000ff0000000000ff008000000000");
        for (int version = 1; version <= 4; ++version) {
            const auto bytes = texture(0, {2,2}, rgba, version, version >= 2, {1,2});
            const auto image = SceneTexture::decode(bytes);
            QCOMPARE(image.size(), QSize(1,2));
            QCOMPARE(image.pixel(0,0), qRgb(255,0,0));
            QCOMPARE(image.pixel(0,1), qRgba(0,255,0,128));
            for (int n = 0; n < bytes.size(); ++n)
                QVERIFY(SceneTexture::decode(bytes.left(n)).isNull());
        }
    }

    void channels() {
        auto red = SceneTexture::decode(texture(9, {2,1}, QByteArray::fromHex("00bf")));
        QCOMPARE(red.pixel(1,0), qRgb(191,191,191));
        auto rg = SceneTexture::decode(texture(8, {1,1}, QByteArray::fromHex("12ef")));
        QCOMPARE(rg.pixel(0,0), qRgb(18,239,0));
    }

    void bc1AndPartialBlocks() {
        const auto data = QByteArray::fromHex("00f81f00e4000000 0000ffff03000000");
        auto image = SceneTexture::decode(texture(7, {5,3}, data, 2, true));
        QCOMPARE(image.size(), QSize(5,3));
        QCOMPARE(image.pixel(0,0), qRgb(255,0,0));
        QCOMPARE(image.pixel(1,0), qRgb(0,0,255));
        QCOMPARE(image.pixel(2,0), qRgb(170,0,85));
        QCOMPARE(image.pixel(3,0), qRgb(85,0,170));
        QCOMPARE(image.pixel(4,0), qRgba(0,0,0,0));
        QCOMPARE(image.pixel(4,1), qRgb(0,0,0));
    }

    void bc2AndBc3Alpha() {
        const auto colors = QByteArray::fromHex("0000ffff03000000");
        auto bc2 = SceneTexture::decode(texture(6, {4,4}, QByteArray::fromHex("f3000000000000a0")+colors));
        QCOMPARE(bc2.pixel(0,0), qRgba(170,170,170,51));
        QCOMPARE(qAlpha(bc2.pixel(1,0)), 255);
        QCOMPARE(qAlpha(bc2.pixel(3,3)), 170);
        auto bc3 = SceneTexture::decode(texture(4, {4,4}, QByteArray::fromHex("10e0fE0000000000")+colors));
        QCOMPARE(qAlpha(bc3.pixel(0,0)), 0);
        QCOMPARE(qAlpha(bc3.pixel(1,0)), 255);
        auto smooth = SceneTexture::decode(texture(4, {4,4}, QByteArray::fromHex("ff00020000000000")+colors));
        QCOMPARE(qAlpha(smooth.pixel(0,0)), 218);
    }

    void embeddedImage() {
        QImage picture(3,2,QImage::Format_RGB32);
        picture.fill(Qt::yellow);
        QBuffer data;
        QVERIFY(data.open(QIODevice::WriteOnly));
        QVERIFY(picture.save(&data, "PNG"));
        const auto bytes = texture(0, {4,4}, data.data(), 4, true, {3,2}, 13);
        const auto image = SceneTexture::decode(bytes);
        QCOMPARE(image.size(), picture.size());
        QCOMPARE(image.pixel(1,1), qRgb(255,255,0));
        QVERIFY(SceneTexture::decode(texture(0, {1,1}, data.data(), 3, false, {}, 13)).isNull());
    }

    void rejectCorrupt() {
        const auto rgba = QByteArray::fromHex("ff0000ff");
        QVERIFY(SceneTexture::decode(texture(15, {1,1}, rgba)).isNull());
        QVERIFY(SceneTexture::decode(texture(0, {1,1}, rgba, 5)).isNull());
        QVERIFY(SceneTexture::decode(texture(0, {1,1}, rgba, 3, false, {2,1})).isNull());
        QVERIFY(SceneTexture::decode(texture(0, {65536,65536}, rgba)).isNull());
        QVERIFY(SceneTexture::decode(texture(4, {4,4}, rgba)).isNull());
        auto compressed = texture(0, {1,1}, rgba, 3, true);
        compressed[87] = char(0xff); // Invalid first LZ4 token for a four-byte output.
        QVERIFY(SceneTexture::decode(compressed).isNull());
        compressed[82] = char(0xff); // Oversized uncompressed length.
        QVERIFY(SceneTexture::decode(compressed).isNull());
    }
};

QTEST_GUILESS_MAIN(SceneTextureTest)
#include "SceneTextureTest.moc"
