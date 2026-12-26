#include "smacker_player.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

std::unique_ptr<SmackerPlayer> SmackerPlayer::open(const std::filesystem::path& path, int32_t output_rate) {
#ifdef WW2_SMACKER
    smk h = smk_open_file(path.c_str(), SMK_MODE_DISK);
    if (!h) return nullptr;
    unsigned long frame = 0, count = 0;
    double usf = 0.0;
    unsigned long w = 0, ht = 0;
    unsigned char ys = 0, mask = 0;
    unsigned char channels[7]{}, bits[7]{};
    unsigned long rates[7]{};
    if (smk_info_all(h, &frame, &count, &usf) < 0 ||
        smk_info_video(h, &w, &ht, &ys) < 0 ||
        smk_info_audio(h, &mask, channels, bits, rates) < 0 ||
        count == 0 || w == 0 || ht == 0 || usf <= 0.0) {
        smk_close(h);
        return nullptr;
    }
    auto player = std::unique_ptr<SmackerPlayer>(new SmackerPlayer());
    player->path_ = path;
    player->output_rate_ = output_rate;
    player->handle_ = h;
    player->frame_count_ = static_cast<int32_t>(count);
    player->micros_per_frame_ = usf;
    player->width_ = static_cast<int32_t>(w);
    player->height_ = static_cast<int32_t>(ht);
    player->y_scale_ = static_cast<int32_t>(ys);
    unsigned char enable = SMK_VIDEO_TRACK;
    if ((mask & SMK_AUDIO_TRACK_0) != 0 && (bits[0] == 8 || bits[0] == 16) && rates[0] > 0) {
        enable |= SMK_AUDIO_TRACK_0;
        player->audio_rate_ = static_cast<int32_t>(rates[0]);
        player->audio_channels_ = std::max<int32_t>(1, channels[0]);
        player->audio_bits_ = static_cast<int32_t>(bits[0]);
    }
    smk_enable_all(h, enable);
    return player;
#else
    (void)path;
    (void)output_rate;
    return nullptr;
#endif
}

SmackerPlayer::~SmackerPlayer() {
#ifdef WW2_SMACKER
    if (handle_) smk_close(handle_);
#endif
}

bool SmackerPlayer::advance() {
#ifdef WW2_SMACKER
    if (!handle_ || frame_index_ + 1 >= frame_count_) return false;
    char r = (frame_index_ < 0) ? smk_first(handle_) : smk_next(handle_);
    if (r < 0) return false;
    frame_index_ += 1;
    if (const unsigned char* p = smk_get_palette(handle_)) {
        std::memcpy(palette_rgb_.data(), p, 768);
    }
    if (const unsigned char* v = smk_get_video(handle_)) {
        size_t n = static_cast<size_t>(width_ * height_);
        if (indices_.size() != n) indices_.resize(n);
        std::memcpy(indices_.data(), v, n);
    }
    return true;
#else
    return false;
#endif
}

std::vector<int16_t> SmackerPlayer::take_audio() {
#ifdef WW2_SMACKER
    if (!handle_ || audio_rate_ <= 0) return {};
    const unsigned char* p = smk_get_audio(handle_, 0);
    if (!p) return {};
    size_t size = static_cast<size_t>(smk_get_audio_size(handle_, 0));
    size_t bytes_per_sample = static_cast<size_t>(audio_bits_ / 8);
    size_t frame_bytes = bytes_per_sample * static_cast<size_t>(audio_channels_);
    if (frame_bytes == 0 || size < frame_bytes) return {};
    size_t frames = size / frame_bytes;
    std::vector<int16_t> mono(frames, 0);
    for (size_t f = 0; f < frames; ++f) {
        int32_t sum = 0;
        for (int32_t c = 0; c < audio_channels_; ++c) {
            size_t o = f * frame_bytes + static_cast<size_t>(c) * bytes_per_sample;
            if (audio_bits_ == 16) {
                uint16_t u = static_cast<uint16_t>(p[o]) | static_cast<uint16_t>(static_cast<uint16_t>(p[o + 1]) << 8);
                sum += static_cast<int16_t>(u);
            } else {
                sum += (static_cast<int32_t>(p[o]) - 128) << 8;
            }
        }
        mono[f] = static_cast<int16_t>(std::clamp<int32_t>(sum / audio_channels_, -32768, 32767));
    }
    if (audio_rate_ == output_rate_) return mono;
    double step = static_cast<double>(audio_rate_) / static_cast<double>(output_rate_);
    std::vector<int16_t> out;
    out.reserve(static_cast<size_t>(static_cast<double>(frames) / step) + 1);
    while (resample_phase_ < static_cast<double>(frames)) {
        out.push_back(mono[static_cast<size_t>(resample_phase_)]);
        resample_phase_ += step;
    }
    resample_phase_ -= static_cast<double>(frames);
    return out;
#else
    return {};
#endif
}

void SmackerPlayer::write_rgba(std::vector<uint8_t>& rgba) const {
    if (rgba.size() != 640u * 480u * 4u) rgba.assign(640u * 480u * 4u, 255);
    uint8_t* d = rgba.data();
    for (size_t i = 0; i < rgba.size(); i += 4) {
        d[i] = 0; d[i + 1] = 0; d[i + 2] = 0; d[i + 3] = 255;
    }
    if (indices_.size() != static_cast<size_t>(width_ * height_)) return;
    int32_t rows = (y_scale_ != 0) ? (height_ * 2) : height_;
    int32_t top = std::max<int32_t>(0, (480 - rows) / 2);
    int32_t left = std::max<int32_t>(0, (640 - width_) / 2);
    int32_t copy_w = std::min<int32_t>(width_, 640);
    int32_t max_rows = std::min<int32_t>(rows, 480 - top);
    for (int32_t row = 0; row < max_rows; ++row) {
        int32_t src = row;
        if (y_scale_ == 1) { if ((row & 1) != 0) continue; src = row >> 1; }
        else if (y_scale_ == 2) { src = row >> 1; }
        size_t s = static_cast<size_t>(src * width_);
        size_t o = static_cast<size_t>(((top + row) * 640 + left) * 4);
        for (int32_t x = 0; x < copy_w; ++x) {
            size_t c = static_cast<size_t>(indices_[s + static_cast<size_t>(x)]) * 3u;
            d[o] = palette_rgb_[c];
            d[o + 1] = palette_rgb_[c + 1];
            d[o + 2] = palette_rgb_[c + 2];
            o += 4;
        }
    }
}

} // namespace ww2
