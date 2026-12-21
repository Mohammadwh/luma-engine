#include "SceneTexture.h"

#include <QBuffer>
#include <QImageReader>
#include <QtEndian>
#include <lz4.h>

namespace {
constexpr quint32 maxBytes = 128 * 1024 * 1024;
constexpr quint32 maxDimension = 8192;
constexpr quint32 rawPixels = 0xffffffffu;
enum Format : quint32 { Rgba = 0, Bc3 = 4, Bc2 = 6, Bc1 = 7, Rg = 8, Red = 9 };

struct Cursor {
    QByteArrayView data;

    QByteArrayView take(qsizetype size) {
        if (size > data.size()) {
            data = {};
            return {};
        }
        const auto head = data.first(size);
        data = data.sliced(size);
        return head;
    }
    quint32 word() {
        const auto bytes = take(4);
        return bytes.isEmpty() ? 0 : qFromLittleEndian<quint32>(bytes.data());
    }
};

QRgb rgb565(quint16 color) {
    const int r = color >> 11, g = (color >> 5) & 63, b = color & 31;
    return qRgb((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
}

QRgb blend(QRgb a, QRgb b, int wa, int wb) {
    const int sum = wa + wb;
    return qRgb((qRed(a)*wa + qRed(b)*wb) / sum,
                (qGreen(a)*wa + qGreen(b)*wb) / sum,
                (qBlue(a)*wa + qBlue(b)*wb) / sum);
}

// All three BC formats end with four colour choices for sixteen texels.
// BC2 prefixes literal 4-bit alpha. BC3 prefixes an indexed alpha palette.
void paintBlock(QImage &out, int x, int y, const uchar *block, quint32 format) {
    const auto *colors = block + (format == Bc1 ? 0 : 8);
    const auto a = qFromLittleEndian<quint16>(colors);
    const auto b = qFromLittleEndian<quint16>(colors + 2);
    QRgb palette[4]{rgb565(a), rgb565(b), 0, 0};
    if (format == Bc1 && a <= b) {
        palette[2] = blend(palette[0], palette[1], 1, 1);
    } else {
        palette[2] = blend(palette[0], palette[1], 2, 1);
        palette[3] = blend(palette[0], palette[1], 1, 2);
    }
    const auto indices = qFromLittleEndian<quint32>(colors + 4);
    quint64 alphaBits = 0;
    int alpha[8]{};
    if (format == Bc2) {
        alphaBits = qFromLittleEndian<quint64>(block);
    } else if (format == Bc3) {
        alphaBits = qFromLittleEndian<quint64>(block) >> 16;
        alpha[0] = block[0];
        alpha[1] = block[1];
        const int steps = alpha[0] > alpha[1] ? 7 : 5;
        alpha[7] = 255;
        for (int i = 1; i < steps; ++i)
            alpha[i+1] = ((steps-i)*alpha[0] + i*alpha[1]) / steps;
    }
    for (int dy = 0; dy < 4 && y+dy < out.height(); ++dy) {
        auto *row = reinterpret_cast<QRgb *>(out.scanLine(y+dy));
        for (int dx = 0; dx < 4 && x+dx < out.width(); ++dx) {
            const int n = 4*dy + dx;
            const auto color = palette[(indices >> (2*n)) & 3];
            int opacity = qAlpha(color);
            if (format == Bc2) opacity = int((alphaBits >> (4*n)) & 15) * 17;
            if (format == Bc3) opacity = alpha[(alphaBits >> (3*n)) & 7];
            row[x+dx] = qRgba(qRed(color), qGreen(color), qBlue(color), opacity);
        }
    }
}

QImage embedded(QByteArrayView bytes, QSize visible, QSize mip) {
    QByteArray codec;
    if (bytes.startsWith("\x89PNG\r\n\x1a\n")) codec = "png";
    else if (bytes.startsWith("\xff\xd8\xff")) codec = "jpeg";
    else if (bytes.size() >= 12 && bytes.startsWith("RIFF") && bytes.sliced(8,4) == "WEBP") codec = "webp";
    else if (bytes.startsWith("GIF89a") || bytes.startsWith("GIF87a")) codec = "gif";
    else return {};
    QBuffer buffer;
    buffer.setData(QByteArray::fromRawData(bytes.data(), bytes.size()));
    if (!buffer.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buffer, codec);
    reader.setAutoDetectImageFormat(false);
    const auto dims = reader.size();
    if ((dims != mip && dims != visible) || qint64(dims.width()) * dims.height() > maxBytes / 4) return {};
    auto image = reader.read();
    if (image.size() != dims) return {};
    return dims == visible ? image : image.copy(QRect(QPoint(), visible));
}
}

QImage SceneTexture::decode(const QByteArray &bytes) {
    Cursor input{bytes};
    if (input.take(18) != QByteArrayView("TEXV0005\0TEXI0001\0", 18)) return {};
    const quint32 format = input.word(), flags = input.word();
    const quint32 textureW = input.word(), textureH = input.word();
    const quint32 width = input.word(), height = input.word();
    input.word(); // Reserved header word.
    if ((flags & 0x60) || !width || !height || width > textureW || height > textureH ||
        textureW > maxDimension || textureH > maxDimension || width * height > maxBytes / 4)
        return {}; // No embedded videos or 3D colour lookup tables.

    const auto tag = input.take(9);
    if (tag.size() != 9 || !tag.startsWith("TEXB000") || tag[8] != '\0') return {};
    const int version = tag[7] - '0';
    const auto images = input.word();
    if (version < 1 || version > 4 || !images || images > 65536) return {};
    const auto fileFormat = version >= 3 ? input.word() : rawPixels;
    if (version == 4 && input.word()) return {};
    const auto mips = input.word(), w = input.word(), h = input.word();
    if (!mips || mips > 32 || w < width || h < height || w > maxDimension || h > maxDimension)
        return {};

    const auto packed = version >= 2 ? input.word() : 0;
    const auto unpacked = version >= 2 ? input.word() : 0;
    const auto stored = input.word();
    if (packed > 1 || !stored || stored > maxBytes || (packed && (!unpacked || unpacked > maxBytes)))
        return {};
    auto payload = input.take(stored);
    if (payload.isEmpty()) return {};
    const quint32 channels = format == Rgba ? 4 : format == Rg ? 2 : format == Red ? 1 : 0;
    const quint32 blockBytes = format == Bc1 ? 8 : (format == Bc2 || format == Bc3) ? 16 : 0;
    const quint32 stride = channels ? w * channels : ((w+3) / 4) * blockBytes;
    const quint32 expected = stride * (channels ? h : (h+3) / 4);
    if (fileFormat == rawPixels && expected != (packed ? unpacked : stored)) return {};

    QByteArray decoded;
    if (packed) {
        decoded.resize(unpacked);
        if (LZ4_decompress_safe(payload.data(), decoded.data(), int(stored), int(unpacked)) != int(unpacked))
            return {};
        payload = decoded;
    }
    if (fileFormat != rawPixels)
        return embedded(payload, QSize(int(width), int(height)), QSize(int(w), int(h)));

    // The mip row pitch includes padding, while the returned image does not.
    QImage out(int(width), int(height), QImage::Format_ARGB32);
    if (out.isNull()) return {};
    const auto *pixels = reinterpret_cast<const uchar *>(payload.data());
    if (blockBytes) {
        for (int y = 0; y < out.height(); y += 4)
            for (int x = 0; x < out.width(); x += 4)
                paintBlock(out, x, y, pixels + (y/4)*stride + (x/4)*blockBytes, format);
    } else {
        for (int y = 0; y < out.height(); ++y) {
            auto *dest = reinterpret_cast<QRgb *>(out.scanLine(y));
            const auto *src = pixels + y*stride;
            for (int x = 0; x < out.width(); ++x, src += channels)
                dest[x] = channels == 4 ? qRgba(src[0], src[1], src[2], src[3])
                          : channels == 2 ? qRgb(src[0], src[1], 0) : qRgb(src[0], src[0], src[0]);
        }
    }
    return out;
}
