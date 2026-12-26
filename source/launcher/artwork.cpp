#include "artwork.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace launcher {
namespace {

// The launcher has its own static illustration. Drawing it once leaves the
// selector idle while waiting for input and never touches either game's RNG.
struct RGB {
    float r, g, b;
    RGB operator+(RGB c) const { return {r + c.r, g + c.g, b + c.b}; }
    RGB operator*(float f) const { return {r * f, g * f, b * f}; }
    Uint32 pixel() const {
        const auto ch = [](float f) { return Uint32(std::clamp(f, 0.f, 255.f)); };
        return 0xff000000u | (ch(r) << 16) | (ch(g) << 8) | ch(b);
    }
};

float smooth(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
RGB mix(RGB a, RGB b, float t) { return a + (b + a * -1) * smooth(t); }

float grain(int x, int y) {
    auto k = Uint32(x) * 198491317u + Uint32(y) * 6542989u;
    k = (k ^ (k >> 13)) * 1274126177u;
    return float(k ^ (k >> 16)) * (1.f / 4294967296.f);
}

float noise(float x, float y) {
    const auto a = int(std::floor(x)), b = int(std::floor(y));
    const float u = smooth(x - a), v = smooth(y - b);
    return (grain(a, b) * (1-u) + grain(a+1, b) * u) * (1-v) +
           (grain(a, b+1) * (1-u) + grain(a+1, b+1) * u) * v;
}

float terrain(float x, float y, int octaves) {
    float h = 0, amplitude = .44f;
    for (int i = 0; i < octaves; ++i) {
        h += noise(x, y) * amplitude;
        const float next = 1.74f * x - 1.08f * y + 3.1f;
        y = 1.08f * x + 1.74f * y;
        x = next;
        amplitude *= .56f;
    }
    return h;
}

RGB sky(float x, float y, float speck) {
    const float cloud = terrain(x * .006f, y * .009f, 5);
    const float band = std::abs(y + .47f * x - 575 + 265 * (cloud - .5f));
    const float dust = (80 / (80 + band)) * (cloud + .15f);
    const float glow = std::hypot(x - 614, y - 152);
    const float mask = smooth((x - 270) / 270);
    RGB color = RGB{7, 13, 21} + RGB{9, 27, 43} * (dust * (.25f + mask)) +
                RGB{230, 154, 64} * (32 / (45 + glow) * mask);
    if (speck > .9987f) {
        const float intensity = (speck - .9987f) * 720;
        color = color + RGB{221, 235, 255} * (intensity * intensity * (.12f + .88f * mask));
    }
    return color;
}

struct Globe {
    float cx, cy, radius;
    bool moon;

    RGB shade(RGB space, float x, float y, float speck, float& above, float& left) const {
        const float u = (x - cx) / radius, v = (y - cy) / radius;
        const float d = u * u + v * v;
        const float sunlight = -.72f * u - .66f * v;
        if (d > 1) {
            const float alt = (d - 1) * radius;
            if (alt > 190 || moon) return space;
            const float halo = std::exp(-alt / 35) * .3f + std::exp(-alt / 5);
            return space + mix({44, 100, 147}, {255, 201, 128}, sunlight) *
                (halo * (.12f + smooth(sunlight)));
        }

        // Map the relief onto the visible hemisphere. The two previous
        // heights approximate the slopes facing the light at upper left.
        const float z = std::sqrt(1 - d);
        const float a = 3.6f * u / (.68f + z) + 12.35f;
        const float b = 3.6f * v / (.68f + z) + 9.7f;
        const float warp = terrain(a, b, 4);
        const float h = terrain(a + warp, b - .7f * warp, 8);
        const float slope = std::clamp((2*h - left - above) * 5, -.27f, .38f);
        left = above = h;
        const float day = sunlight + z * .16f;
        const float lit = smooth((day + .09f) * 2.2f);
        const float coast = smooth((h - .42f) * 25);
        RGB land = mix({133, 83, 48}, {221, 171, 110}, (h - .45f) * 5);
        land = mix(land, {230, 215, 183}, (h - .58f) * 8);
        const RGB sea = mix({10, 40, 61}, {42, 121, 132}, (h - .23f) * 5);
        RGB ground = moon ? RGB{163, 158, 142} * (.45f + h) : mix(sea, land, coast);
        const float vapour = terrain(a * 2 + warp * 2, b * 4 + h, 6);
        if (!moon) ground = mix(ground, {236, 227, 201}, (vapour - .46f) * 4.4f);
        const float relief = lit * (.78f * day + .22f + slope * (moon ? 1 : coast));
        RGB color = RGB{6, 13, 24} + ground * (.045f + relief) +
                    RGB{16, 33, 56} * ((1 - z) * (1 - lit));
        if (!moon && lit < .5f && h > .445f && h < .53f && speck > .94f) {
            const float cluster = smooth((noise(a * 9, b * 9) - .66f) * 4);
            color = color + RGB{253, 164, 68} * (cluster * (1 - lit) * speck);
        }
        const float rim = std::pow(1 - z, 4.f);
        const RGB air = mix({35, 111, 155}, {255, 221, 160}, sunlight);
        return color + air * (rim * (moon ? .5f : .6f + lit) + .13f * lit * d) +
               RGB{1, 1, 1} * (speck * 8 - 4);
    }
};

}  // namespace

SDL_Surface* draw_sky() {
    constexpr float scale = 1.5f;
    SDL_Surface* surface = SDL_CreateSurface(int(width * scale), int(height * scale), SDL_PIXELFORMAT_ARGB8888);
    if (!surface) return nullptr;
    const Globe planet{797, 327, 249, false}, moon{554, 108, 35, true};
    std::vector<float> heights(surface->w), lunar(surface->w);
    for (int j = 0; j < surface->h; ++j) {
        float left = 0, small = 0;
        auto* pixels = reinterpret_cast<Uint32*>(static_cast<Uint8*>(surface->pixels) + j * surface->pitch);
        for (int i = 0; i < surface->w; ++i) {
            const float x = (i + .5f) / scale, y = (j + .5f) / scale;
            const float speck = grain(i, j);
            RGB color = sky(x, y, speck);
            const float dx = x - planet.cx, dy = y - planet.cy;
            const float along = .87f * dx - .493f * dy, across = .493f * dx + .87f * dy;
            const float orbit = std::hypot(along / 415, across / 135);
            const float line = smooth(1 - std::abs(orbit - 1) * 145);
            const float dash = smooth(1 - std::abs(orbit - 1.08f) * 210);
            const RGB trail = RGB{177, 162, 133} * ((.48f * line + .19f * dash) * smooth((x - 445) / 63));
            if (across < 0) color = color + trail;
            color = planet.shade(color, x, y, speck, heights[i], left);
            if (across >= 0) color = color + trail;
            if (x > 510 && x < 598 && y < 160) color = moon.shade(color, x, y, speck, lunar[i], small);
            const float sx = x - 614, sy = y - 158;
            const float glare = 1 / (1 + (sx*sx + sy*sy) * .003f) +
                                .66f / (1 + .22f * std::abs(sy) + .0008f * sx*sx);
            color = color + RGB{232, 172, 86} * glare;
            pixels[i] = color.pixel();
        }
    }
    return surface;
}

}  // namespace launcher
