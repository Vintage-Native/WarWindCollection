#include "movie_captions.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

namespace ww1 {

std::optional<MovieCaptions> MovieCaptions::load(const std::filesystem::path& profile,
                                                  const std::filesystem::path& movie) {
    std::ifstream file(profile);
    if (!file) return std::nullopt;
    MovieCaptions track;
    const auto section = "[" + movie.stem().string() + "]";
    bool selected = false;
    // Installed VIDS.CAP syntax at the GetPrivateProfileStringA boundary (0x41255b).
    for (std::string line; std::getline(file, line);) {
        if (line.ends_with('\r')) line.pop_back();
        if (line.starts_with('[')) {
            selected = line == section;
        } else if (selected && line.starts_with("CAPTION = ")) {
            std::istringstream values(line.substr(10));
            while (values >> std::ws && !values.eof()) {
                Cue cue{};
                if (!(values >> cue.first >> cue.last >> cue.message)) return std::nullopt;
                track.cues_.push_back(cue);
            }
            track.enabled_ = !track.cues_.empty();
            break;
        }
    }
    return track;
}

std::optional<std::int32_t> MovieCaptions::advance(std::int32_t frame, std::int32_t total_frames) {
    if (!enabled_) return std::nullopt;
    // 0x411da0 starts the end at -1. 0x412aff consumes at most one triplet.
    if (frame > current_.last) {
        if (next_ < cues_.size()) {
            current_ = cues_[next_++];
        } else {
            // 0x412b1e clears the bit for future frames and still falls
            // through to the signed range checks for this dispatch.
            enabled_ = false;
            current_.last = static_cast<std::int32_t>(static_cast<std::uint32_t>(total_frames) + 1u);
        }
    }
    if (frame < current_.first || frame > current_.last) return std::nullopt;
    return current_.message;
}

DrawResult MovieCaptions::compose(std::int32_t frame, std::int32_t total_frames,
                                  std::span<const std::uint8_t> bitmap, const Surface8& front,
                                  const Resources& resources, TextState& text, const TextTarget& target,
                                  bool separate_rgb_picture) {
    auto& back = *target.back_buffer;
    if (back.width != 640 || back.height != 480 || back.pixels.size() != 640 * 480 ||
        front.pixels.size() != back.pixels.size() || (!bitmap.empty() && bitmap.size() != 320 * 240))
        return {0, 0x411aec};

    // 0x412819..0x412861 checks the previous cue before advancing it.
    if (enabled_ && frame > current_.last) clears_ = 2;
    if (clears_) {
        std::fill(back.pixels.begin(), back.pixels.end(), 0);
        --clears_;
    }
    if (bitmap.empty() && !separate_rgb_picture) {
        // 0x412954: the full front surface overwrites even the cleared margins.
        back.pixels = front.pixels;
    } else if (!bitmap.empty()) {
        // 0x411aec, unscaled 8-bit path through 0x44a4a0.
        for (int y = 0; y < 240; ++y)
            std::copy_n(bitmap.data() + (239 - y) * 320, 320, back.pixels.data() + (120 + y) * 640 + 160);
    }
    if (auto message = advance(frame, total_frames))
        return draw_movie_caption(resources, text, target, *message);
    return {1, 0};
}

}  // namespace ww1
