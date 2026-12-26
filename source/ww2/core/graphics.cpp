#include "core/graphics.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

std::optional<D3GRBank> D3GRBank::parse(std::span<const uint8_t> data, size_t offset) {
    if (offset + 32 > data.size()) return std::nullopt;
    if (std::memcmp(data.data() + offset, "D3GR", 4) != 0) return std::nullopt;
    D3GRBank bank;
    bank.data_.assign(data.begin(), data.end());
    bank.base_ = offset;
    bank.frame_count_ = static_cast<int>(read_u32(data, offset + 24) & 0xffffu);
    return bank;
}

std::optional<IndexedFrame> D3GRBank::frame(int index) const {
    if (index < 0 || index >= frame_count_) return std::nullopt;
    std::span<const uint8_t> d(data_);
    if (base_ + 32 + size_t(index) * 4 > d.size()) return std::nullopt;
    size_t foff = base_ + read_u32(d, base_ + 8) + read_u32(d, base_ + 28 + size_t(index) * 4);
    if (foff + 16 > d.size() || read_u32(d, foff + 4) != 2u) return std::nullopt;
    uint32_t sz = read_u32(d, foff + 12);
    int w = static_cast<int>(sz >> 16);
    int h = static_cast<int>(sz & 0xffffu);
    if (w <= 0 || h <= 0 || foff + 16 + size_t(w) * size_t(h) > d.size()) return std::nullopt;
    uint32_t offs = read_u32(d, foff + 8);
    IndexedFrame out;
    out.width = w;
    out.height = h;
    out.x = static_cast<int>(static_cast<int16_t>(offs & 0xffffu));
    out.y = static_cast<int>(static_cast<int16_t>(offs >> 16));
    out.pixels.assign(d.begin() + static_cast<std::ptrdiff_t>(foff + 16),
                      d.begin() + static_cast<std::ptrdiff_t>(foff + 16 + size_t(w) * size_t(h)));
    return out;
}

std::optional<Palette> Palette::from_raw(std::span<const uint8_t> data, size_t offset) {
    if (offset + 768 > data.size()) return std::nullopt;
    Palette p;
    for (size_t i = 0; i < 768; ++i) {
        int v = (static_cast<int>(data[offset + i]) * 255) / 63;
        p.rgb[i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
    }
    return p;
}

std::optional<Palette> Palette::from_d3gr(std::span<const uint8_t> data, bool system_endpoints) {
    if (data.size() < 16) return std::nullopt;
    size_t pal_base = read_u32(data, 12); // 0x44a1cf: header +0x0c, then 4-byte subheader
    auto p = from_raw(data, pal_base + 4);
    if (!p) return std::nullopt;
    if (system_endpoints) {
        p->rgb[0] = 0; p->rgb[1] = 0; p->rgb[2] = 0;
        p->rgb[765] = 255; p->rgb[766] = 255; p->rgb[767] = 255;
    }
    return p;
}

void Palette::to_argb8888(std::array<uint32_t, 256>& out) const {
    for (size_t i = 0; i < 256; ++i) {
        uint32_t r = rgb[3 * i + 0];
        uint32_t g = rgb[3 * i + 1];
        uint32_t b = rgb[3 * i + 2];
        out[i] = 0xff000000u | (r << 16) | (g << 8) | b;
    }
}

Surface8::Surface8(int w, int h) : width_(w), height_(h), pixels_(size_t(w) * size_t(h), 0) {}

void Surface8::clear(uint8_t color) { std::fill(pixels_.begin(), pixels_.end(), color); }

void Surface8::blit(const IndexedFrame& f, int dst_x, int dst_y, bool transparent_zero) {
    for (int sy = 0; sy < f.height; ++sy) {
        int dy = dst_y + sy;
        if (dy < 0 || dy >= height_) continue;
        const uint8_t* src = f.pixels.data() + size_t(sy) * size_t(f.width);
        uint8_t* dst = pixels_.data() + size_t(dy) * size_t(width_);
        for (int sx = 0; sx < f.width; ++sx) {
            int dx = dst_x + sx;
            if (dx < 0 || dx >= width_) continue;
            uint8_t c = src[sx];
            if (!transparent_zero || c != 0) dst[dx] = c;
        }
    }
}

void Surface8::convert_to_argb8888(const std::array<uint32_t, 256>& lut, std::span<uint32_t> dst) const {
    size_t n = std::min(pixels_.size(), dst.size());
    for (size_t i = 0; i < n; ++i) dst[i] = lut[pixels_[i]];
}

} // namespace ww2
