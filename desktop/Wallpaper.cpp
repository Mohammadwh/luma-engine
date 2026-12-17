#include "Wallpaper.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace {
constexpr float sq(float v) { return v * v; }
constexpr float mix(float a, float b, float t) { return a + t * (b - a); }
constexpr float fade(float t) { return t * t * (3 - 2 * t); }
constexpr float clamp01(float x) { return std::clamp(x, 0.f, 1.f); }
int channel(float v) { return int(std::clamp(v + .5f, 0.f, 255.f)); }

// A fixed seed gives identical stars and filaments at each login.
struct Seed {
    uint32_t state = 0x8f312a27u;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (state >> 8) * (1.f / 16777216.f);
    }
};

struct Sky {
    std::array<float, 256 * 256> values;
    Sky() {
        Seed seed;
        for (auto &v : values)
            v = seed.next();
    }

    float noise(float x, float y) const {
        int i = int(std::floor(x)), j = int(std::floor(y));
        const auto at = [&](int u, int v) { return values[(v & 255) * 256 + (u & 255)]; };
        const float t = fade(x - i);
        return mix(mix(at(i, j), at(i + 1, j), t), mix(at(i, j + 1), at(i + 1, j + 1), t), fade(y - j));
    }

    // Rotate the sampling grid between octaves to avoid horizontal banding.
    float cloud(float x, float y) const {
        float v = 0.f, weight = .48f;
        for (int k = 0; k < 6; ++k) {
            v += weight * noise(x, y);
            const float u = x;
            x = 1.72f * x - 1.14f * y + 15.f;
            y = 1.14f * u + 1.72f * y + 41.f;
            weight *= .53f;
        }
        return v;
    }
};

constexpr float radius = .49f, bottom = .115f;
float limb(float x, float y) { return std::hypot(x, y + radius - bottom) - radius; }

QRgb pixel(const Sky &sky, float x, float y, float dither) {
    const float d = limb(x, y);
    const float flare = std::exp(-sq((x + .277f) * 12.f));
    const float faint = std::exp(-sq((x - .153f) * 21.f));
    const float brightness = .70f + .73f * flare + .29f * faint;
    float red = 5, green = 4, blue = 14;
    if (d < 0.f) {
        const float haze = (1.f + 5.f * flare) * std::exp(d * 31.f);
        red += 5.f * haze;
        green += 2.f * haze;
        blue += 12.f * haze;
    } else {
        // Curled dust lanes run from the upper left towards the lower right.
        const float u = x + y * .34f, v = y - .31f * x;
        const float warp = sky.cloud(u * 3.8f + 47.f, v * 6.f + 87.f) - .5f;
        const float dust = sky.cloud(13.f + u * 4.f, 97.f + v * 9.f + warp * 3.f);
        const float gas = sky.cloud(84.f + u * 8.f + dust, 49.f + v * 25.f + warp * 6.f);
        const float left = std::exp(-sq((x + .37f) * 4.f) - sq(y * 7.f));
        const float ribbon = std::exp(-sq((v - .31f + .17f * warp + .13f * std::sin(u * 4.f)) * 4.f));
        const float field = .45f * std::exp(-sq((y - .76f) * 1.7f)) +
                            .87f * std::exp(-sq((x - .18f) * 1.9f) - sq((y - .49f) * 3.f));
        const float tendrils = .9f * dust + .52f * gas;
        const float mist = (1.1f * left + .48f * ribbon + .87f * field) * (.34f + sq(tendrils));
        red += mist * 22.f;
        green += mist * 14.f;
        blue += mist * 59.f;
        // A narrow band of high-frequency plasma breaks up the outer halo.
        if (d < .28f) {
            const float plasma = sky.cloud(51.f + x * 26.f, 9.f + d * 64.f + 4.f * gas);
            const float pulse = (.36f + sq(1.45f * gas + plasma - .25f)) * brightness;
            const float plume = std::exp(-sq((x + .29f) * 8.f) - sq((y - .018f) * 11.f));
            const float scatter =
                std::exp(-d * 27.f) * pulse + 1.44f * plume * sq(1.4f * gas + .68f * dust);
            const float veil = std::exp(-d * 9.f) * (.4f + sq(dust * 1.4f)) * (1 - d / .28f);
            red += 66.f * scatter + 32.f * veil;
            green += 35.f * scatter + 11.f * veil;
            blue += 110.f * scatter + 69.f * veil;
        }
    }
    if (std::abs(d) < .075f) {
        const float ring = std::exp(-std::abs(d) * 162.f) * brightness;
        const float edge = std::exp(-sq(d * 735.f)) * (1.f + .4f * flare);
        red += 137.f * ring + 219.f * edge;
        green += 75.f * ring + 199.f * edge;
        blue += 245.f * ring + 229.f * edge;
    }
    return qRgb(channel(red + dither), channel(green + dither), channel(blue + dither));
}

void stars(QImage &image) {
    Seed seed;
    const int width = image.width(), height = image.height();
    const float scale = height / 940.f;
    // Uniform density in output-height coordinates, independent of pixel density.
    for (int i = 0; i < int(340.f * width / height); ++i) {
        const float cx = seed.next() * width, cy = seed.next() * height;
        const float size = sq(sq(seed.next()));
        const float amount = (33.f + size * 230.f) * (.4f + .6f * seed.next());
        const float sigma = std::max(.32f, scale * (.32f + .43f * size));
        if (limb((cx - width * .5f) / height, cy / height) <= .01f)
            continue;
        const int extent = int(5 * sigma + 1);
        for (int y = std::max(0, int(cy) - extent); y <= std::min(height - 1, int(cy) + extent); ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = std::max(0, int(cx) - extent); x <= std::min(width - 1, int(cx) + extent);
                 ++x) {
                const float r2 = (sq(cx - x) + sq(cy - y)) / sq(sigma);
                const float sparkle = amount * (std::exp(-r2) + .11f * size * std::exp(-.11f * r2));
                const auto base = row[x];
                row[x] = qRgb(channel(qRed(base) + sparkle), channel(qGreen(base) + sparkle * .94f),
                              channel(qBlue(base) + sparkle * 1.14f));
            }
        }
    }
}
} // namespace

QImage renderEclipse(int width, int height) {
    if (width < 1 || height < 1)
        return {};
    QImage image(width, height, QImage::Format_RGB32);
    if (image.isNull())
        return {};
    static const Sky sky;
    Seed dither;
    for (int y = 0; y < height; ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; ++x)
            row[x] =
                pixel(sky, (x + .5f - width * .5f) / height, (y + .5f) / height, dither.next() - .5f);
    }
    stars(image);
    return image;
}
