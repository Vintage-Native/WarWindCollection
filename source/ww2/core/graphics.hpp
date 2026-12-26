#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ww2 {

struct IndexedFrame {
    int width = 0;
    int height = 0;
    int x = 0; // signed drawing offset (+8)
    int y = 0; // signed drawing offset (+10)
    std::vector<uint8_t> pixels;
};

/// D3GR sprite/graphics bank.
class D3GRBank {
public:
    static std::optional<D3GRBank> parse(std::span<const uint8_t> data, size_t offset = 0);

    int frame_count() const { return frame_count_; }
    std::optional<IndexedFrame> frame(int index) const;

private:
    std::vector<uint8_t> data_;
    size_t base_ = 0;
    int frame_count_ = 0;
};

/// 256-color palette (768 RGB bytes, 6-bit VGA scaled via v * 255 / 63).
struct Palette {
    std::array<uint8_t, 768> rgb{};

    /// Parses a D3GR palette block dynamically using header[+0x0c] + 4 (0x44a1cf).
    static std::optional<Palette> from_d3gr(std::span<const uint8_t> data, bool system_endpoints = true);
    static std::optional<Palette> from_raw(std::span<const uint8_t> data, size_t offset);

    void to_argb8888(std::array<uint32_t, 256>& out) const;
};

/// 8-bit palettized framebuffer (640x480).
class Surface8 {
public:
    Surface8(int w, int h);

    int width() const { return width_; }
    int height() const { return height_; }
    std::span<uint8_t> pixels() { return pixels_; }
    std::span<const uint8_t> pixels() const { return pixels_; }

    void clear(uint8_t color = 0);
    void blit(const IndexedFrame& f, int dst_x, int dst_y, bool transparent_zero = true);
    void convert_to_argb8888(const std::array<uint32_t, 256>& lut, std::span<uint32_t> dst) const;

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<uint8_t> pixels_;
};

} // namespace ww2
