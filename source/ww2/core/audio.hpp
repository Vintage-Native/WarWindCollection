#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <variant>

namespace ww2 {

/// Audio & options settings matching WARWIND2.EXE globals:
/// 0x4bbd50 SFX enabled, 0x4bbd54 Music enabled, 0x4bbd58 SFX vol (0..64),
/// 0x4bbd5c Music vol (0..64), 0x4bbd64 Game speed, 0x4bbd6c Scroll speed.
struct AudioSettings {
    bool sfx_enabled = true;
    bool music_enabled = true;
    int32_t sfx_volume = 64;
    int32_t music_volume = 64;
    int32_t game_speed = 4;
    int32_t scroll_speed = 1;

    static int32_t direct_sound_hundredths_db(bool enabled, int32_t volume) {
        if (!enabled) return -10000;
        int32_t v = std::clamp(volume, 0, 64);
        return (4 * v - 256) * 5;
    }

    static float linear_gain(bool enabled, int32_t volume) {
        if (!enabled || volume <= 0) return 0.0f;
        int32_t db = direct_sound_hundredths_db(true, volume);
        return static_cast<float>(std::pow(10.0, static_cast<double>(db) / 2000.0));
    }

    float sfx_gain() const { return linear_gain(sfx_enabled, sfx_volume); }
    float music_gain() const { return linear_gain(music_enabled, music_volume); }
};

struct SoundPlayCue {
    int32_t res_id = 0;
    bool loop = false;
};

struct SoundAmbientMaskCue {
    uint32_t mask = 0;
};

using SoundCue = std::variant<SoundPlayCue, SoundAmbientMaskCue>;

struct MusicPlayCue {
    int32_t res_index = 0;
    bool loop = false;
};

struct MusicStopCue {};

using MusicCue = std::variant<MusicPlayCue, MusicStopCue>;

} // namespace ww2
