#include "surface8.hpp"
#include "core/resources.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace ww2 {

// ===== Canvas8 =====

void Canvas8::set_clip(int32_t left, int32_t top, int32_t right, int32_t bottom) {
    clip_left = std::clamp<int32_t>(left, 0, width);
    clip_top = std::clamp<int32_t>(top, 0, height);
    clip_right = std::clamp<int32_t>(right, clip_left, width);
    clip_bottom = std::clamp<int32_t>(bottom, clip_top, height);
}

void Canvas8::clear(uint8_t index) {
    if (g_canvas_observer) g_canvas_observer->written(*this, 0, 0, width, height);
    std::memset(pixels.data(), index, pixels.size());
}

void Canvas8::put_pixel(int32_t x, int32_t y, uint8_t color) {
    if (x < 0 || x >= width || y < 0 || y >= height) return;
    if (g_canvas_observer) g_canvas_observer->written(*this, x, y, 1, 1);
    pixels[static_cast<size_t>(y * width + x)] = color;
}

void Canvas8::fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint8_t color) {
    int32_t x0 = std::max(clip_left, x), y0 = std::max(clip_top, y);
    int32_t x1 = std::min(clip_right, x + w), y1 = std::min(clip_bottom, y + h);
    if (x0 >= x1 || y0 >= y1) return;
    if (g_canvas_observer) g_canvas_observer->written(*this, x0, y0, x1 - x0, y1 - y0);
    size_t span = static_cast<size_t>(x1 - x0);
    for (int32_t row = y0; row < y1; ++row) {
        std::memset(pixels.data() + static_cast<size_t>(row * width + x0), color, span);
    }
}

void Canvas8::draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color) {
    int32_t x = x0, y = y0;
    int32_t dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    while (true) {
        if (x >= clip_left && x < clip_right && y >= clip_top && y < clip_bottom) {
            if (g_canvas_observer) g_canvas_observer->written(*this, x, y, 1, 1);
            pixels[static_cast<size_t>(y * width + x)] = color;
        }
        if (x == x1 && y == y1) break;
        int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
}

void Canvas8::draw_gdi_line(int32_t x0_in, int32_t y0_in, int32_t x1_in, int32_t y1_in, uint8_t color) {
    int32_t x0 = static_cast<int16_t>(x0_in), y0 = static_cast<int16_t>(y0_in);
    int32_t x1 = static_cast<int16_t>(x1_in), y1 = static_cast<int16_t>(y1_in);
    int32_t dx = x1 - x0, dy = y1 - y0;
    int32_t major = std::max(std::abs(dx), std::abs(dy));
    if (major == 0) return;
    auto minor_fn = [&](int32_t delta, int32_t step) -> int32_t {
        int64_t n = 2LL * step * delta + major - 1;
        int64_t d = 2LL * major;
        int64_t q = n / d - ((n < 0 && n % d != 0) ? 1 : 0);
        return static_cast<int32_t>(q);
    };
    for (int32_t step = 0; step < major; ++step) {
        int32_t x = 0, y = 0;
        if (std::abs(dx) >= std::abs(dy)) {
            x = x0 + (dx > 0 ? step : -step);
            y = y0 + minor_fn(dy, step);
        } else {
            x = x0 + minor_fn(dx, step);
            y = y0 + (dy > 0 ? step : -step);
        }
        if (x >= clip_left && x < clip_right && y >= clip_top && y < clip_bottom) {
            if (g_canvas_observer) g_canvas_observer->written(*this, x, y, 1, 1);
            pixels[static_cast<size_t>(y * width + x)] = color;
        }
    }
}

void Canvas8::stroke_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t color) {
    int32_t l = std::min(x0, x1), r = std::max(x0, x1);
    int32_t t = std::min(y0, y1), b = std::max(y0, y1);
    if (l > r || t > b) return;
    fill_rect(l, t, r - l + 1, 1, color);
    fill_rect(l, b, r - l + 1, 1, color);
    fill_rect(l, t, 1, b - t + 1, color);
    fill_rect(r, t, 1, b - t + 1, color);
}

void Canvas8::blit(const IndexedFrame& frame, int32_t dx, int32_t dy,
                    bool transparent_zero, bool mirror_x,
                    const std::vector<uint8_t>* blend_table) {
    int32_t x0 = std::max(clip_left, dx), y0 = std::max(clip_top, dy);
    int32_t x1 = std::min(clip_right, dx + frame.width), y1 = std::min(clip_bottom, dy + frame.height);
    if (x0 >= x1 || y0 >= y1) return;
    if (g_canvas_observer) {
        const bool blended = blend_table != nullptr && blend_table->size() == 65536;
        g_canvas_observer->sprite(*this, frame, dx, dy, transparent_zero || blended, mirror_x);
    }
    int32_t fw = frame.width;
    const uint8_t* src = frame.pixels.data();
    uint8_t* dst_base = pixels.data();
    bool use_blend = (blend_table != nullptr && blend_table->size() == 65536);

    if (use_blend) {
        const uint8_t* tbl = blend_table->data();
        for (int32_t row = y0; row < y1; ++row) {
            int32_t row_off = (row - dy) * fw;
            int32_t dst = row * width + x0;
            if (!mirror_x) {
                int32_t sx = x0 - dx;
                for (int32_t x = x0; x < x1; ++x, ++sx, ++dst) {
                    uint8_t idx = src[row_off + sx];
                    if (idx != 0) dst_base[dst] = tbl[(static_cast<size_t>(idx) << 8) | dst_base[dst]];
                }
            } else {
                int32_t sx = fw - 1 - (x0 - dx);
                for (int32_t x = x0; x < x1; ++x, --sx, ++dst) {
                    uint8_t idx = src[row_off + sx];
                    if (idx != 0) dst_base[dst] = tbl[(static_cast<size_t>(idx) << 8) | dst_base[dst]];
                }
            }
        }
    } else if (!transparent_zero && !mirror_x) {
        size_t span = static_cast<size_t>(x1 - x0);
        int32_t sx0 = x0 - dx;
        for (int32_t row = y0; row < y1; ++row) {
            std::memcpy(dst_base + row * width + x0, src + (row - dy) * fw + sx0, span);
        }
    } else {
        for (int32_t row = y0; row < y1; ++row) {
            int32_t row_off = (row - dy) * fw;
            int32_t dst = row * width + x0;
            if (!mirror_x) {
                int32_t sx = x0 - dx;
                for (int32_t x = x0; x < x1; ++x, ++sx, ++dst) {
                    uint8_t idx = src[row_off + sx];
                    if (!transparent_zero || idx != 0) dst_base[dst] = idx;
                }
            } else {
                int32_t sx = fw - 1 - (x0 - dx);
                for (int32_t x = x0; x < x1; ++x, --sx, ++dst) {
                    uint8_t idx = src[row_off + sx];
                    if (!transparent_zero || idx != 0) dst_base[dst] = idx;
                }
            }
        }
    }
}

void Canvas8::blit_surface(const Canvas8& src, int32_t src_x, int32_t src_y,
                            int32_t dst_x, int32_t dst_y, int32_t w, int32_t h,
                            bool transparent_zero) {
    int32_t x0 = std::max(clip_left, dst_x), y0 = std::max(clip_top, dst_y);
    int32_t x1 = std::min(clip_right, std::min(dst_x + w, dst_x + src.width - src_x));
    int32_t y1 = std::min(clip_bottom, std::min(dst_y + h, dst_y + src.height - src_y));
    if (x0 >= x1 || y0 >= y1) return;
    int32_t span = x1 - x0;
    int32_t sx_start = src_x + (x0 - dst_x);
    int32_t sy_start = src_y + (y0 - dst_y);
    if (g_canvas_observer) g_canvas_observer->copied(*this, src, sx_start, sy_start, x0, y0, span, y1 - y0, transparent_zero);
    uint8_t* d_base = pixels.data();
    const uint8_t* s_base = src.pixels.data();
    if (!transparent_zero) {
        for (int32_t i = 0; i < y1 - y0; ++i) {
            int32_t sy = sy_start + i, dy = y0 + i;
            if (sy < 0 || sy >= src.height) continue;
            std::memcpy(d_base + dy * width + x0, s_base + sy * src.width + sx_start, static_cast<size_t>(span));
        }
    } else {
        for (int32_t i = 0; i < y1 - y0; ++i) {
            int32_t sy = sy_start + i, dy = y0 + i;
            if (sy < 0 || sy >= src.height) continue;
            int32_t d = dy * width + x0;
            int32_t s = sy * src.width + sx_start;
            for (int32_t k = 0; k < span; ++k, ++d, ++s) {
                uint8_t v = s_base[s];
                if (v != 0) d_base[d] = v;
            }
        }
    }
}

int32_t Canvas8::measure_text(const std::string& text, const std::vector<uint8_t>& font) {
    if (font.size() < 32) return 0;
    int32_t frames = read_i32(font, 8);
    int32_t spacing = static_cast<int32_t>(font[4] >> 4);
    int32_t pen = 0;
    for (char ch : text) {
        uint8_t code = static_cast<uint8_t>(ch);
        size_t off = 28u + 4u * code;
        if (off + 4 > font.size()) continue;
        int32_t rel = read_i32(font, off);
        int32_t f = frames + rel;
        if (f < 0 || static_cast<size_t>(f + 16) > font.size()) continue;
        int32_t offsets = read_i32(font, static_cast<size_t>(f + 8));
        int32_t size = read_i32(font, static_cast<size_t>(f + 12));
        int32_t gx = offsets & 0xffff;
        int32_t gw = (size >> 16) & 0xffff;
        pen += gx + gw - spacing;
    }
    return std::max<int32_t>(0, pen);
}

int32_t Canvas8::glyph_advance(uint8_t code, const std::vector<uint8_t>& font) {
    if (font.size() < 32) return 0;
    int32_t frames = read_i32(font, 8);
    size_t off = 28u + 4u * code;
    if (off + 4 > font.size()) return 0;
    int32_t rel = read_i32(font, off);
    int32_t f = frames + rel;
    if (f < 0 || static_cast<size_t>(f + 16) > font.size()) return 0;
    int32_t offsets = read_i32(font, static_cast<size_t>(f + 8));
    int32_t size = read_i32(font, static_cast<size_t>(f + 12));
    return (offsets & 0xffff) + ((size >> 16) & 0xffff) - static_cast<int32_t>(font[4] >> 4);
}

void Canvas8::draw_text(const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t max_width) {
    std::vector<uint8_t> bytes(text.begin(), text.end());
    (void)draw_bytes(bytes, font, x, y, max_width);
}

int32_t Canvas8::draw_bytes(const std::vector<uint8_t>& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t max_width) {
    if (font.size() < 32) return x;
    if (g_canvas_observer) g_canvas_observer->text(*this, font, text, x, y, max_width);
    int32_t frames = read_i32(font, 8);
    int32_t spacing = static_cast<int32_t>(font[4] >> 4);
    int32_t pen = x;
    for (uint8_t code : text) {
        size_t off = 28u + 4u * code;
        if (off + 4 > font.size()) continue;
        int32_t rel = read_i32(font, off);
        int32_t f = frames + rel;
        if (f < 0 || static_cast<size_t>(f + 16) > font.size()) continue;
        int32_t offsets = read_i32(font, static_cast<size_t>(f + 8));
        int32_t size = read_i32(font, static_cast<size_t>(f + 12));
        int32_t gx = offsets & 0xffff, gy = (offsets >> 16) & 0xffff;
        int32_t gw = (size >> 16) & 0xffff, gh = size & 0xffff;
        if (static_cast<size_t>(f + 16 + gw * gh) > font.size()) continue;
        if (pen - x + gx + gw > max_width) break;
        if (g_canvas_observer)
            g_canvas_observer->glyph(*this, font, code, pen, y, gx, gy, gw, gh, gx + gw - spacing, font.data() + f + 16);
        for (int32_t row = 0; row < gh; ++row) {
            int32_t dy = y + gy + row;
            if (dy < clip_top || dy >= clip_bottom) continue;
            for (int32_t col = 0; col < gw; ++col) {
                int32_t dx = pen + gx + col;
                if (dx < clip_left || dx >= clip_right) continue;
                uint8_t idx = font[static_cast<size_t>(f + 16 + row * gw + col)];
                if (idx != 0) pixels[static_cast<size_t>(dy * width + dx)] = idx;
            }
        }
        pen += gx + gw - spacing;
    }
    return pen;
}

void Canvas8::draw_text_centered(const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t box_width) {
    int32_t w = std::min(box_width, measure_text(text, font));
    draw_text(text, font, x + (box_width - w) / 2, y, box_width);
}

void Canvas8::convert_to_rgba(const Palette& palette, std::vector<uint8_t>& rgba) const {
    size_t count = static_cast<size_t>(width * height);
    if (rgba.size() != count * 4) rgba.assign(count * 4, 255);
    const uint8_t* s = pixels.data();
    uint8_t* d = rgba.data();
    const uint8_t* p = palette.rgb.data();
    for (size_t i = 0; i < count; ++i) {
        size_t c = static_cast<size_t>(s[i]) * 3u;
        size_t o = i * 4u;
        d[o] = p[c];
        d[o + 1] = p[c + 1];
        d[o + 2] = p[c + 2];
        d[o + 3] = 255;
    }
}

// ===== SDLAudio (SDL3 AudioStream pull callback) =====

SDLAudio::SDLAudio(const std::filesystem::path& data_dir) : data_dir_(data_dir) {
    spec_.format = SDL_AUDIO_S16LE;
    spec_.channels = 1;
    spec_.freq = 22050;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec_, &SDLAudio::audio_callback, this);
    if (stream_) {
        SDL_ResumeAudioStreamDevice(stream_);
    }
}

SDLAudio::~SDLAudio() {
    if (stream_) {
        SDL_PauseAudioStreamDevice(stream_);
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
}

size_t SDLAudio::active_voice_count() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return voices_.size();
}

void SDLCALL SDLAudio::audio_callback(void* userdata, SDL_AudioStream* stream, int additional_amount, int /*total_amount*/) {
    if (!userdata || !stream || additional_amount <= 0) return;
    auto* self = static_cast<SDLAudio*>(userdata);
    size_t sample_count = static_cast<size_t>(additional_amount) / sizeof(int16_t);
    if (sample_count == 0) return;
    std::vector<int16_t> buf(sample_count, 0);
    self->mix_samples(buf.data(), sample_count);
    SDL_PutAudioStreamData(stream, buf.data(), static_cast<int>(sample_count * sizeof(int16_t)));
}

void SDLAudio::mix_samples(int16_t* out, size_t sample_count) {
    std::lock_guard<std::mutex> lk(mutex_);
    if (voices_.empty() && stream_cursor_ >= video_stream_.size()) return;

    double sfx_gain = settings.sfx_enabled ? static_cast<double>(settings.sfx_gain()) : 0.0;
    double mus_gain = settings.music_enabled ? static_cast<double>(settings.music_gain()) : 0.0;
    std::vector<int32_t> accum(sample_count, 0);

    size_t i = 0;
    while (i < voices_.size()) {
        double gain = voices_[i].is_music ? mus_gain : sfx_gain;
        const auto& pcm = voices_[i].pcm;
        size_t total = pcm.size();
        if (total == 0) {
            voices_.erase(voices_.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        if (gain <= 0.001) {
            if (!voices_[i].loop) {
                voices_[i].cursor += sample_count;
                if (voices_[i].cursor >= total) {
                    voices_.erase(voices_.begin() + static_cast<ptrdiff_t>(i));
                    continue;
                }
            }
            ++i;
            continue;
        }
        int32_t gain_q = static_cast<int32_t>(std::llround(gain * 256.0));
        size_t pos = voices_[i].cursor;
        bool finished = false;
        for (size_t s = 0; s < sample_count; ++s) {
            if (pos >= total) {
                if (voices_[i].loop) pos = 0;
                else { finished = true; break; }
            }
            accum[s] += (static_cast<int32_t>(pcm[pos]) * gain_q) >> 8;
            ++pos;
        }
        if (finished) {
            voices_.erase(voices_.begin() + static_cast<ptrdiff_t>(i));
        } else {
            voices_[i].cursor = pos;
            ++i;
        }
    }
    if (stream_cursor_ < video_stream_.size()) {
        size_t n = std::min(sample_count, video_stream_.size() - stream_cursor_);
        for (size_t s = 0; s < n; ++s) accum[s] += static_cast<int32_t>(video_stream_[stream_cursor_ + s]);
        stream_cursor_ += n;
    }
    for (size_t s = 0; s < sample_count; ++s) {
        out[s] = static_cast<int16_t>(std::clamp<int32_t>(accum[s], -32768, 32767));
    }
}

void SDLAudio::start_stream() {
    std::lock_guard<std::mutex> lk(mutex_);
    video_stream_.clear();
    stream_cursor_ = 0;
}

void SDLAudio::append_stream(const std::vector<int16_t>& samples) {
    if (samples.empty()) return;
    std::lock_guard<std::mutex> lk(mutex_);
    if (stream_cursor_ >= (1u << 16)) {
        video_stream_.erase(video_stream_.begin(), video_stream_.begin() + static_cast<ptrdiff_t>(stream_cursor_));
        stream_cursor_ = 0;
    }
    video_stream_.insert(video_stream_.end(), samples.begin(), samples.end());
}

void SDLAudio::handle(const SoundCue& cue) {
    cues_received_ += 1;
    if (const auto* p = std::get_if<SoundPlayCue>(&cue)) {
        if (!settings.sfx_enabled || settings.sfx_gain() <= 0.0f) return;
        int32_t idx = p->res_id & 0xffff;
        auto pcm = load_pcm("RES.002", idx, idx);
        if (!pcm.has_value()) return;
        std::lock_guard<std::mutex> lk(mutex_);
        size_t sfx_count = 0;
        size_t first_sfx = voices_.size();
        for (size_t i = 0; i < voices_.size(); ++i) {
            if (!voices_[i].is_music && !voices_[i].ambient_bit.has_value()) {
                if (first_sfx == voices_.size()) first_sfx = i;
                ++sfx_count;
            }
        }
        if (sfx_count >= 16 && first_sfx < voices_.size()) {
            voices_.erase(voices_.begin() + static_cast<ptrdiff_t>(first_sfx));
        }
        voices_.push_back(Voice{std::move(*pcm), 0, p->loop, false, std::nullopt, idx});
    } else if (const auto* a = std::get_if<SoundAmbientMaskCue>(&cue)) {
        sync_ambient(a->mask);
    }
}

void SDLAudio::sync_ambient(uint32_t mask) {
    if (mask == ambient_mask_) return;
    for (int32_t bit = 0; bit < 24; ++bit) {
        uint32_t bit_mask = 1u << static_cast<uint32_t>(bit);
        bool active = (mask & bit_mask) != 0;
        bool was_active = (ambient_mask_ & bit_mask) != 0;
        if (active && !was_active) {
            int32_t idx = 0x00d2 + bit;
            if (auto pcm = load_pcm("RES.002", idx, idx); pcm.has_value()) {
                std::lock_guard<std::mutex> lk(mutex_);
                voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                    [bit](const Voice& v) { return v.ambient_bit == bit; }), voices_.end());
                voices_.push_back(Voice{std::move(*pcm), 0, true, false, bit, -1});
            }
        } else if (!active && was_active) {
            std::lock_guard<std::mutex> lk(mutex_);
            voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                [bit](const Voice& v) { return v.ambient_bit == bit; }), voices_.end());
        }
    }
    ambient_mask_ = mask;
}

void SDLAudio::stop_all_ambient() {
    std::lock_guard<std::mutex> lk(mutex_);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
        [](const Voice& v) { return v.ambient_bit.has_value(); }), voices_.end());
    ambient_mask_ = 0;
}

bool SDLAudio::is_playing(int32_t res_id) const {
    std::lock_guard<std::mutex> lk(mutex_);
    int32_t target = res_id & 0xffff;
    for (const auto& v : voices_) {
        if (v.sfx == target) return true;
    }
    return false;
}

void SDLAudio::stop_music() {
    current_track_.reset();
    std::lock_guard<std::mutex> lk(mutex_);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
        [](const Voice& v) { return v.is_music; }), voices_.end());
}

void SDLAudio::play_music(int32_t track, bool loop) {
    if (current_track_.has_value() && *current_track_ == track) return;
    current_track_ = track;
    auto pcm = load_pcm("RES.003", track, 0x10000 | track);
    std::lock_guard<std::mutex> lk(mutex_);
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
        [](const Voice& v) { return v.is_music; }), voices_.end());
    if (pcm.has_value()) {
        voices_.push_back(Voice{std::move(*pcm), 0, loop, true, std::nullopt, -1});
    }
}

std::optional<std::vector<int16_t>> SDLAudio::load_pcm(const std::string& archive, int32_t index, int32_t cache_key) {
    if (auto it = pcm_cache_.find(cache_key); it != pcm_cache_.end()) return it->second;
    auto wav_opt = load_resource_entry(data_dir_, archive, index);
    if (!wav_opt.has_value() || wav_opt->size() < 4 || std::memcmp(wav_opt->data(), "RIFF", 4) != 0) {
        return std::nullopt;
    }
    SDL_IOStream* io = SDL_IOFromConstMem(wav_opt->data(), wav_opt->size());
    if (!io) return std::nullopt;
    SDL_AudioSpec wav_spec{};
    uint8_t* wav_buf = nullptr;
    uint32_t wav_len = 0;
    if (!SDL_LoadWAV_IO(io, true, &wav_spec, &wav_buf, &wav_len) || !wav_buf) {
        return std::nullopt;
    }
    SDL_AudioSpec dst_spec{};
    dst_spec.format = SDL_AUDIO_S16LE;
    dst_spec.channels = 1;
    dst_spec.freq = output_rate();

    uint8_t* converted = nullptr;
    int converted_len = 0;
    std::vector<int16_t> samples;
    if (SDL_ConvertAudioSamples(&wav_spec, wav_buf, static_cast<int>(wav_len), &dst_spec, &converted, &converted_len) && converted) {
        size_t count = static_cast<size_t>(converted_len) / sizeof(int16_t);
        samples.resize(count);
        if (count > 0) std::memcpy(samples.data(), converted, count * sizeof(int16_t));
        SDL_free(converted);
    }
    SDL_free(wav_buf);
    if (samples.empty()) return std::nullopt;
    if (pcm_cache_.size() > 128) pcm_cache_.clear();
    pcm_cache_[cache_key] = samples;
    return samples;
}

std::optional<std::vector<uint8_t>> read_file_bytes(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return std::nullopt;
    auto size = static_cast<size_t>(f.tellg());
    f.seekg(0);
    std::vector<uint8_t> out(size);
    if (size > 0) f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size));
    return f.good() || size == 0 ? std::optional<std::vector<uint8_t>>(std::move(out)) : std::nullopt;
}

std::optional<std::vector<uint8_t>> load_resource_entry(
    const std::filesystem::path& data_dir, const std::string& archive_rel, int32_t index) {
    if (index < 0) return std::nullopt;
    return load_archive_entry(data_dir / archive_rel, static_cast<uint32_t>(index));
}

std::optional<D3GRBank> graphics_bank_entry(const std::vector<uint8_t>& archive, int32_t entry) {
    if (entry < 0 || archive.size() < 8) return std::nullopt;
    uint32_t count = read_u32(archive, 0);
    uint32_t idx = static_cast<uint32_t>(entry);
    if (idx >= count) return std::nullopt;
    size_t table_off = 4u + static_cast<size_t>(idx) * 4u;
    if (table_off + 8 > archive.size()) return std::nullopt;
    uint32_t start = read_u32(archive, table_off);
    uint32_t end = read_u32(archive, table_off + 4);
    if (end < start || end > archive.size()) return std::nullopt;
    return D3GRBank::parse(std::span<const uint8_t>(archive.data() + start, end - start));
}

} // namespace ww2
