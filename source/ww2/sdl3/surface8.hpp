#pragma once

#include "core/audio.hpp"
#include "core/graphics.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ww2 {

struct Canvas8;

/// Mode-neutral hook: told about every Canvas8 write before it happens.
/// Enhanced installs one; it is null in Classic, where the calls do nothing.
class CanvasObserver {
public:
    virtual ~CanvasObserver() = default;
    // Pixels in the rectangle are about to be overwritten (a new canvas: all of it).
    virtual void written(Canvas8& canvas, int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    // Canvas8::blit is about to draw `frame` at (dx, dy).
    virtual void sprite(Canvas8& canvas, const IndexedFrame& frame, int32_t dx, int32_t dy,
                        bool transparent_zero, bool mirror_x) = 0;
    // Canvas8::blit_surface is about to copy src (sx, sy) to (dx, dy), w x h, already clipped.
    virtual void copied(Canvas8& dst, const Canvas8& src, int32_t sx, int32_t sy,
                        int32_t dx, int32_t dy, int32_t w, int32_t h, bool transparent_zero) = 0;
    // Canvas8::draw_bytes is about to draw a glyph: `bitmap` (gw x gh, 0 = transparent)
    // at (pen + gx, top + gy); the pen then moves by `advance`.
    virtual void glyph(Canvas8& canvas, const std::vector<uint8_t>& font, uint8_t code, int32_t pen, int32_t top,
                       int32_t gx, int32_t gy, int32_t gw, int32_t gh, int32_t advance, const uint8_t* bitmap) = 0;
    // Canvas8::draw_bytes is about to draw `text` at (x, y); its glyph() calls follow.
    virtual void text(Canvas8& canvas, const std::vector<uint8_t>& font, const std::vector<uint8_t>& text,
                      int32_t x, int32_t y, int32_t max_width) = 0;
};
inline CanvasObserver* g_canvas_observer = nullptr;

/// Exact 8-bit palettized framebuffer mirroring WARWIND2.EXE's 640x480 DirectDraw surface.
struct Canvas8 {
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> pixels;
    int32_t clip_left = 0;
    int32_t clip_top = 0;
    int32_t clip_right = 0;
    int32_t clip_bottom = 0;

    Canvas8(int32_t w, int32_t h)
        : width(w), height(h), pixels(static_cast<size_t>(w * h), 0),
          clip_left(0), clip_top(0), clip_right(w), clip_bottom(h) {
        if (g_canvas_observer) g_canvas_observer->written(*this, 0, 0, w, h);
    }

    void set_clip(int32_t left, int32_t top, int32_t right, int32_t bottom);
    void reset_clip() { clip_left = 0; clip_top = 0; clip_right = width; clip_bottom = height; }
    void clear(uint8_t index = 0);
    void put_pixel(int32_t x, int32_t y, uint8_t color);
    void fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color);
    void draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color);
    void draw_gdi_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color);
    void stroke_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color);

    void blit(const IndexedFrame& frame, int32_t dx, int32_t dy,
              bool transparent_zero = true, bool mirror_x = false,
              const std::vector<uint8_t>* blend_table = nullptr);
    void blit_surface(const Canvas8& src, int32_t src_x, int32_t src_y,
                      int32_t dst_x, int32_t dst_y, int32_t w, int32_t h,
                      bool transparent_zero = false);

    static int32_t measure_text(const std::string& text, const std::vector<uint8_t>& font);
    static int32_t glyph_advance(uint8_t code, const std::vector<uint8_t>& font);
    void draw_text(const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t max_width = 640);
    int32_t draw_bytes(const std::vector<uint8_t>& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t max_width = 640);
    void draw_text_centered(const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t box_width);

    void convert_to_rgba(const Palette& palette, std::vector<uint8_t>& rgba) const;
};

// Front-end file/archive helpers
std::optional<std::vector<uint8_t>> read_file_bytes(const std::filesystem::path& path);
std::optional<std::vector<uint8_t>> load_resource_entry(
    const std::filesystem::path& data_dir, const std::string& archive_rel, int32_t index);
std::optional<D3GRBank> graphics_bank_entry(const std::vector<uint8_t>& archive, int32_t entry);

/// Multi-channel portable SDL3 audio mixer (0x4817d0..0x482340).
class SDLAudio {
public:
    explicit SDLAudio(const std::filesystem::path& data_dir);
    ~SDLAudio();

    SDLAudio(const SDLAudio&) = delete;
    SDLAudio& operator=(const SDLAudio&) = delete;

    AudioSettings settings;
    std::optional<int32_t> music_track() const { return current_track_; }
    int32_t output_rate() const { return stream_ ? spec_.freq : 22050; }
    int32_t cues_received() const { return cues_received_; }
    size_t active_voice_count() const;

    void start_stream();
    void append_stream(const std::vector<int16_t>& samples);
    void stop_stream() { start_stream(); }

    void handle(const SoundCue& cue);
    void stop_all_ambient();
    bool is_playing(int32_t res_id) const;
    void stop_music();
    void play_music(int32_t track, bool loop = true);

private:
    struct Voice {
        std::vector<int16_t> pcm;
        size_t cursor = 0;
        bool loop = false;
        bool is_music = false;
        std::optional<int32_t> ambient_bit;
        int32_t sfx = -1;
    };

    static void SDLCALL audio_callback(void* userdata, SDL_AudioStream* stream, int additional_amount, int total_amount);
    void mix_samples(int16_t* out, size_t sample_count);
    void sync_ambient(uint32_t mask);
    std::optional<std::vector<int16_t>> load_pcm(const std::string& archive, int32_t index, int32_t cache_key);

    std::filesystem::path data_dir_;
    SDL_AudioStream* stream_ = nullptr;
    SDL_AudioSpec spec_{};
    mutable std::mutex mutex_;
    std::vector<Voice> voices_;
    std::unordered_map<int32_t, std::vector<int16_t>> pcm_cache_;
    uint32_t ambient_mask_ = 0;
    std::optional<int32_t> current_track_;
    std::vector<int16_t> video_stream_;
    size_t stream_cursor_ = 0;
    int32_t cues_received_ = 0;
};

} // namespace ww2
