#pragma once
#include <QColor>
#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace LumaGlass {
// Bound the work and memory per image. Decode a wallpaper once even when
// windows, popups and the bar ask for different tints and corner radii.
inline QImage backdrop(const QStringList &fields, float frost) {
    const int mode = fields[4].toInt();
    const QColor origin("#" + fields[5]), end("#" + fields[6]);
    QImage small(448, 256, QImage::Format_RGB32);
    small.fill(origin);
    if (mode == 2) {
        const QPointF axis = fields[7] == "1" ? QPointF(448,0) : QPointF(0,256);
        QLinearGradient wash(QPointF(0,0), axis);
        wash.setColorAt(0,origin);
        wash.setColorAt(1,end);
        QPainter paint(&small);
        paint.fillRect(small.rect(),wash);
    } else if (mode == 0 && fields[10].size() < 65536) {
        const auto encoded = QByteArray::fromBase64(fields[10].toLatin1(), QByteArray::Base64UrlEncoding);
        const auto file = QUrl(QUrl::fromPercentEncoding(encoded)).toLocalFile();
        const QFileInfo info(file);
        if (info.isAbsolute() && info.isFile() && info.size() <= 128 * 1024 * 1024) {
            struct Cache { QString key; QImage pic; };
            static thread_local Cache last;
            const auto key = file + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
            if (last.key != key) {
                QImageReader reader(file);
                reader.setAutoTransform(true);
                const auto sz = reader.size();
                last = {key, {}};
                if (sz.isValid() && qint64(sz.width()) * sz.height() <= 64000000) {
                    reader.setScaledSize(sz.scaled(448,256,Qt::KeepAspectRatio));
                    last.pic = reader.read();
                }
            }
            if (!last.pic.isNull()) {
                const int fit = fields[9].toInt();
                QPainter p(&small);
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                if (fit == 4) {
                    const auto tile = last.pic.scaled(168, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    if (!tile.isNull())
                        p.fillRect(small.rect(), QBrush(tile));
                } else {
                    QSize dim = small.size();
                    if (fit != 2)
                        dim = last.pic.size().scaled(dim, fit == 0 ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
                    p.drawImage(QRect((448-dim.width()) / 2,(256-dim.height()) / 2,dim.width(),dim.height()),last.pic);
                }
            }
        }
    }
    // Two low-pass passes soften high-frequency details without a large
    // kernel at full screen resolution. Both are bounded by the sample size.
    const int width = int(448.f / (1.f + 13.f*frost));
    const auto coarse = small.scaledToWidth(width, Qt::SmoothTransformation);
    return coarse.scaled(896,512,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
}

inline QImage frost(const QStringList &fields, QSize *out) {
    // Older clients specify only the palette, radius and wallpaper.
    const bool plain = fields.size() == 12 && fields.last() == "plain";
    const bool shaped = fields.size() == 21;
    if (fields.size() != 11 && !plain && !shaped) return {};
    const QColor base("#" + fields[1]), tint("#" + fields[2]);
    if (!base.isValid() || !tint.isValid()) return {};
    const auto number = [&](int i, int fallback, int low, int high) {
        return shaped ? std::clamp(fields[i].toInt(),low,high) : fallback;
    };
    const float width = number(11,640,2,16384), height = number(12,400,2,16384);
    const float strength = number(13,65,0,100) * .01f;
    const float blur = number(14,48,0,100) * .01f;
    const float intensity = number(15,plain ? 0 : 68,0,100) * .01f;
    const float cx = number(16,500,0,1000)*.001f, cy = number(17,500,0,1000)*.001f;
    const float spanX = number(18,1000,1,2000)*.001f, spanY = number(19,1000,1,2000)*.001f;
    const bool vertical = number(20,0,0,1) != 0;
    const float r = std::min(float(std::clamp(fields[3].toInt(),0,96)),std::min(width,height)*.5f);
    const float brightness = 1.f - std::clamp(fields[8].toInt(),0,70)*.01f;
    const auto paper = backdrop(fields,blur);
    if (paper.isNull()) return {};

    // Use full resolution on narrow controls and cap large window textures.
    const float ratio = std::min({1.f, std::sqrt(950000.f/(width*height)), 4096.f/std::max(width,height)});
    const int w = std::max(2,qRound(width*ratio)), h = std::max(2,qRound(height*ratio));
    QImage image(w,h,QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return {};
    if (out) *out = image.size();
    const float bevelWidth = std::max(1.f,std::min({height*.34f,width*.34f,10.f+strength*17.f}));
    const auto desc = [](float t) { const float a = std::clamp(1.f-t,0.f,1.f); return a*a; };
    const float paperMix = .32f + strength*.36f;
    const float dispersion = .12f + strength*.29f;
    const int red = tint.red(), green = tint.green(), blue = tint.blue();
    const int br = base.red(), bg = base.green(), bb = base.blue();
    quint32 state = 0xc3a5c85d;
    for (int y=0; y<h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        const float v = (y+.5f)/h, dy = std::min(v,1.f-v)*height;
        for (int x=0; x<w; ++x) {
            const float u = (x+.5f)/w, dx = std::min(u,1.f-u)*width;
            // Signed distance to the true rounded rectangle, plus its
            // inward normal. The bevel wraps around the circular corners.
            float d = std::min(dx,dy);
            float nx = dx < dy ? 1.f : 0.f, ny = 1.f-nx;
            if (dx < r && dy < r) {
                const float len = std::sqrt((r-dx)*(r-dx)+(r-dy)*(r-dy));
                d = r - len;
                nx = (r-dx)/len;
                ny = (r-dy)/len;
            }
            if (d*ratio < -.5f) { line[x] = 0; continue; }
            if (u > .5f) nx = -nx;
            if (v > .5f) ny = -ny;
            const float bevel = desc(d/bevelWidth);
            const float warp = bevel * bevelWidth * (1.f+strength*2.35f);
            const float lens = 1.f - .055f*strength;
            const float tx = spanX*((u-.5f)*lens+nx*warp/width);
            const float ty = spanY*((v-.5f)*lens+ny*warp/height);
            const int sx = std::clamp(int((cx+(vertical ? -ty : tx))*paper.width()),0,paper.width()-1);
            const int sy = std::clamp(int((cy+(vertical ? tx : ty))*paper.height()),0,paper.height()-1);
            const auto sample = reinterpret_cast<const QRgb *>(paper.constScanLine(sy))[sx];
            const float lum = (qRed(sample)*.2126f+qGreen(sample)*.7152f+qBlue(sample)*.0722f);
            // Compress bright wallpaper highlights before blending the tint,
            // keeping white controls readable against arbitrary pictures.
            const float exposure = brightness*(1.16f / (1.f + lum*.0078f));
            const float lightDir = nx*.62f + ny*.7846f;
            const float upper = desc((u*.52f+v*.93f)*.96f);
            const float lower = desc((1.f-u)*1.44f+(1.f-v)*.68f);
            const float glint = desc(std::abs(u + .21f*v - .31f)*3.65f);
            const float hueMix = .066f + .11f*upper + .08f*lower + .06f*bevel;
            const float rim = std::clamp(1.65f - d*ratio,0.f,1.f);
            const float flare = desc(std::abs(d*ratio-2.7f)/2.15f);
            const float incidence = lightDir*lightDir;
            const float edgeLight = (26.f+84.f*incidence+20.f*lightDir) *
                (.44f + upper + lower + .65f*glint);
            const float specular = intensity*(rim*edgeLight+flare*(21.f*incidence-11.f)+
                bevel*(11.f+18.f*lightDir+22.f*glint));
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            const float noise = (float(state >> 8)/16777216.f-.5f)*(1.4f+blur*2.6f);
            const float light = 4.f+5.f*blur+specular+noise+strength*(13.f*upper+7.f*lower+6.f*glint);
            const auto blend = [&](int substrate,int hue,int src) {
                const float refracted = (src + dispersion*(src-lum))*exposure;
                const float tone = substrate + paperMix*(refracted-substrate) + hueMix*(hue-substrate);
                return std::clamp(int(tone+light+.5f),0,255);
            };
            line[x] = qPremultiply(qRgba(blend(br,red,qRed(sample)),blend(bg,green,qGreen(sample)),
                                         blend(bb,blue,qBlue(sample)),qRound(255.f*std::clamp(d*ratio+.5f,0.f,1.f))));
        }
    }
    return image;
}
} // namespace LumaGlass
