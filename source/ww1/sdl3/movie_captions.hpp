#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include "core/graphics.hpp"
#include "core/text.hpp"

namespace ww1 {

struct CaptionCanvas {
    const Resources& resources;
    SoftwareBlitter blitter;
    DrawState draw;
    Surface8 screen{640, 480, std::vector<std::uint8_t>(640 * 480)};
    Surface8 glyph;
    const FrameSurface surfaces = [this](std::uint32_t id, int index, DrawState&) -> Surface8* {
        const auto frame = d3gr_frame(resources.entry(id), index);
        if (!frame) return nullptr;
        glyph = {frame->width, frame->height, {frame->pixels.begin(), frame->pixels.end()}};
        return &glyph;
    };
    TextState text;
    CaptionCanvas(const CaptionCanvas&) = delete;
    CaptionCanvas& operator=(const CaptionCanvas&) = delete;
    explicit CaptionCanvas(const Resources& source) : resources(source) {
        draw.clip = {0, 639, 0, 479};
        set_font(resources, text, resource_id(1, 0xfa));
    }
    TextTarget target() { return {blitter, draw, surfaces, &screen}; }
};

class MovieCaptions {
public:
    // A missing section (LOGOS) yields an inactive track.
    static std::optional<MovieCaptions> load(const std::filesystem::path& profile,
                                             const std::filesystem::path& movie);
    // Call once per video frame, including empty 00dc chunks.
    std::optional<std::int32_t> advance(std::int32_t frame, std::int32_t total_frames);

    // Pass a 320x240 bottom-up bitmap for an indexed frame. For a new RGB
    // picture SDL draws the video separately and we compose only the margins.
    // An empty span without a new RGB picture repeats the previous frame.
    DrawResult compose(std::int32_t frame, std::int32_t total_frames,
                       std::span<const std::uint8_t> bitmap, const Surface8& front,
                       const Resources& resources, TextState& text, const TextTarget& target,
                       bool separate_rgb_picture = false);

private:
    int clears_ = 0;
    struct Cue {
        std::int32_t first, last, message;
    };
    std::vector<Cue> cues_;
    std::size_t next_ = 0;
    Cue current_{0, -1, 0};
    bool enabled_ = false;
};

}  // namespace ww1
