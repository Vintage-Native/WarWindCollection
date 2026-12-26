#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#ifdef WW2_SMACKER
extern "C" {
#include <smacker.h>
}
#endif

namespace ww2 {

class SmackerPlayer {
public:
#ifdef WW2_SMACKER
    static constexpr bool kAvailable = true;
#else
    static constexpr bool kAvailable = false;
#endif

    static std::unique_ptr<SmackerPlayer> open(const std::filesystem::path& path, int32_t output_rate);
    ~SmackerPlayer();

    SmackerPlayer(const SmackerPlayer&) = delete;
    SmackerPlayer& operator=(const SmackerPlayer&) = delete;

    bool advance();
    std::vector<int16_t> take_audio();
    void write_rgba(std::vector<uint8_t>& rgba) const;

    int32_t frame_count() const { return frame_count_; }
    double micros_per_frame() const { return micros_per_frame_; }
    int32_t width() const { return width_; }
    int32_t height() const { return height_; }
    int32_t y_scale() const { return y_scale_; }
    int32_t frame_index() const { return frame_index_; }
    const std::filesystem::path& path() const { return path_; }

private:
    SmackerPlayer() = default;

    std::filesystem::path path_;
    int32_t frame_count_ = 0;
    double micros_per_frame_ = 66660.0;
    int32_t width_ = 0;
    int32_t height_ = 0;
    int32_t y_scale_ = 0;
    int32_t frame_index_ = -1;
    std::vector<uint8_t> indices_;
    std::vector<uint8_t> palette_rgb_ = std::vector<uint8_t>(768, 0);
#ifdef WW2_SMACKER
    int32_t output_rate_ = 22050;
    int32_t audio_rate_ = 0;
    int32_t audio_channels_ = 0;
    int32_t audio_bits_ = 0;
    double resample_phase_ = 0.0;
    smk handle_ = nullptr;
#endif
};

} // namespace ww2
