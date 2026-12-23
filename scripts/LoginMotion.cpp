// Offline renderer for make-login-motion.sh. The original login backgrounds
// remain stationary. Each field is periodic over the same 12 seconds.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>

namespace {
constexpr int width = 1920, height = 1080, frames = 24 * 12;
constexpr float tau = 6.28318530718f;
using Color = std::array<float, 3>;
using Pixel = std::array<unsigned char, 3>;
std::vector<Pixel> image(width * height);

float unit(float a) { return std::clamp(a, 0.f, 1.f); }
float square(float x) { return x * x; }
unsigned char byte(float c) { return static_cast<unsigned char>(std::clamp(c + .5f, 0.f, 255.f)); }
float hash(uint32_t n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return (n ^ (n >> 16)) * (1.f / 4294967296.f);
}

float noise(float x, float y) {
    int i = std::floor(x), j = std::floor(y);
    auto fade = [](float t) { return t * t * (3 - 2 * t); };
    float u = fade(x - i), v = fade(y - j);
    auto row = [&](int k) {
        uint32_t m = i + k * 23197;
        return (1 - u) * hash(m) + u * hash(m + 1);
    };
    return (1 - v) * row(j) + v * row(j + 1) - .5f;
}

// Bake the spatial part of each travelling light into Fourier coefficients.
// The cubic highlight lobe is ((1 + cos(theta))/2)^3 with the mean removed.
struct Field {
    Color base, cosine[3]{}, sine[3]{};
    void light(float phase, Color tint, float diffuse, float specular) {
        float c = std::cos(phase), s = std::sin(phase);
        float a = c, b = s;
        const float strength[] = {diffuse + .46875f*specular, .1875f*specular, .03125f*specular};
        for (int k = 0; k < 3; ++k) {
            for (int ch = 0; ch < 3; ++ch) {
                cosine[k][ch] += tint[ch] * strength[k] * a;
                sine[k][ch] += tint[ch] * strength[k] * b;
            }
            float next = a*c - b*s;
            b = a*s + b*c;
            a = next;
        }
    }
};

float brightness(int x, int y) {
    auto p = image[std::clamp(y, 0, height-1) * width + std::clamp(x, 0, width-1)];
    return (.32f*p[0] + .55f*p[1] + .13f*p[2]) / 255.f;
}

void bloom(Field &pixel, int x, int y) {
    // Differentiate the relief with a smooth Gaussian kernel. Hard taps
    // would leave a duplicate edge on each side of the folded material.
    static const auto weights = [] {
        std::array<float, 45> w{};
        for (size_t i = 1; i < w.size(); ++i)
            w[i] = i * (std::exp(-square(i)/340.f)/119.f + std::exp(-square(i)/42.f)/43.f);
        return w;
    }();
    float dx = 0, dy = 0;
    for (int d = 1; d < int(weights.size()); ++d) {
        dx += weights[d] * (brightness(x + d, y) - brightness(x - d, y));
        dy += weights[d] * (brightness(x, y + d) - brightness(x, y - d));
    }
    const float grad = std::hypot(dx, dy), inv = 1.f / std::sqrt(.065f + grad*grad);
    const float edge = unit(grad * 2.8f), nx = dx * inv, ny = dy * inv;
    const float luminance = brightness(x, y);
    const float lit = unit(luminance * 1.95f);
    const float u = float(x) / width, v = float(y) / height;
    const float path = tau * (1.14f*u - .41f*v) + .43f*std::sin(5*u + 3*v);
    pixel.light(path + .83f*nx - .52f*ny, {.67f, .98f, .42f},
                17*lit, 39*edge + 25*lit);
    pixel.light(2.1f - path*.74f + ny + 1.7f*nx, {.68f, .16f, .97f},
                18*lit, 27*edge + 8*lit);
    const float ridge = unit(5.f * (luminance - .4f)) * edge;
    pixel.light(2*path - .8f + .41f*ny, {1, .77f, .43f}, 0, 68*ridge);
}

void eclipse(Field &pixel, int x, int y) {
    // Fit the field to the eclipse in login-eclipse.jpg. Sweep turbulent
    // filaments out from the corona, occluded by the unlit lunar disk.
    const float dx = x - 1297, dy = (y - 516)*1.018f;
    const float distance = std::hypot(dx, dy) - 302;
    if (distance < -56 || distance > 930) return;
    const float a = std::atan2(dy, dx);
    const float mask = unit((distance + 8) / 16);
    const float rim = std::exp(-std::abs(distance) * .049f);
    const float plume = mask * std::exp(-std::max(0.f, distance) * .0075f);
    const float intensity = brightness(x, y);
    const float gas = mask * unit(intensity * 2.45f);
    float n = noise(dx/130, dy/130) + .41f*noise(dx/41, dy/41) + .18f*noise(dx/12, dy/12);
    float jet = 5*a + .032f*distance + 2.3f*n;
    float blue = unit(.5f + dx/440);
    Color energy = {.18f + .35f*blue, .97f - .54f*blue, 1};
    // Keep the brightest parts of the corona emissive at minimum light.
    for (unsigned channel = 0; channel < 3; ++channel)
        pixel.base[channel] += energy[channel] * (8*rim + 5*plume + 28*gas*unit(3*intensity - 1));
    pixel.light(jet, energy, 19*plume, (29 + 25*n)*plume + 23*gas);
    pixel.light(.018f*distance - 2*a + 4*n, energy, 15*gas, 17*plume);
    pixel.light(a + 2.25f, {.95f, .97f, 1}, 0, 125*rim + 60*plume);
    pixel.light(2*a - .12f, {.38f, .64f, 1}, 13*rim, 30*plume);
    float strand = noise(dx/51, dy/51) + .35f*noise(dx/17, dy/17);
    pixel.light(.056f*distance + 19*a + 3.1f*strand, energy, 3*plume, (18 + 14*n)*plume);
}

// Subpixel Gaussian point sources. Allocate no extra frame-sized buffers.
void spark(float x, float y, float radius, float power, Color tint) {
    int r = int(3*radius + 1);
    for (int j = std::max(0, int(y)-r); j <= std::min(height-1, int(y)+r); ++j) {
        for (int i = std::max(0, int(x)-r); i <= std::min(width-1, int(x)+r); ++i) {
            float v = power * std::exp(-.5f * (square(i-x) + square(j-y)) / square(radius));
            Pixel &p = image[j*width + i];
            for (int ch = 0; ch < 3; ++ch) p[ch] = byte(p[ch] + v*tint[ch]);
        }
    }
}

void nightSky(float time) {
    for (unsigned i = 1; i < 655; ++i) {
        float x = hash(i*5)*width, y = hash(i*5+1)*height;
        if (std::hypot(x-1297, y-516) < 356) continue;
        float brightness = square(hash(i*5+2));
        float twinkle = .61f + .39f*std::sin((1+i%3)*time + hash(i*5+3)*tau);
        float power = (30 + 165*brightness) * twinkle * (.24f + .76f*unit(x/1100));
        spark(x, y, .54f + .54f*brightness, power, {.78f, .9f, 1});
        if (brightness > .73f) spark(x, y, 4, .135f*power, {.48f, .74f, 1});
    }
    // Dust follows short arcs before dispersing. Each life cycle starts
    // and ends at zero opacity, even when it crosses the video loop point.
    for (unsigned i = 0; i < 430; ++i) {
        float t = std::fmod(hash(i*4+4000) + (1 + i%3)*time/tau, 1.f);
        float a = tau*hash(i*4+4001) + .45f*t;
        float r = 306 + (35 + 235*hash(i*4+4002))*t*t;
        float b = hash(i*4+4003);
        float power = square(std::sin(.5f*tau*t)) * (20 + 124*b*b);
        spark(1297 + r*std::cos(a), 516 + .982f*r*std::sin(a), .64f + .73f*b, power, {.56f, .84f, 1});
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2 || std::fread(image.data(), sizeof(Pixel), image.size(), stdin) != image.size()) return 1;
    const bool dark = std::string_view(argv[1]) == "eclipse-night";
    if (!dark && std::string_view(argv[1]) != "blue-bloom") return 1;
    std::vector<Field> field(image.size());
    for (int y = 0, i = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x, ++i) {
            Field &p = field[i];
            for (int c = 0; c < 3; ++c) p.base[c] = image[i][c];
            if (dark) eclipse(p, x, y);
            else bloom(p, x, y);
        }
    }
    for (int frame = 0; frame < frames; ++frame) {
        const float time = tau*frame/frames;
        float co[3], si[3];
        for (int k = 0; k < 3; ++k) {
            co[k] = std::cos((k+1)*time);
            si[k] = std::sin((k+1)*time);
        }
        for (size_t i = 0; i < field.size(); ++i) {
            const Field &p = field[i];
            for (int c = 0; c < 3; ++c) {
                float v = p.base[c];
                for (int k = 0; k < 3; ++k) v += co[k]*p.cosine[k][c] + si[k]*p.sine[k][c];
                image[i][c] = byte(v);
            }
        }
        if (dark) nightSky(time);
        if (std::fwrite(image.data(), sizeof(Pixel), image.size(), stdout) != image.size()) return 1;
    }
    return std::fflush(stdout) != 0;
}
