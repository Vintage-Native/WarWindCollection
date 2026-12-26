// Offline SDL stream comparison against checks/ww1/check-movie-audio.py.
#include "verify_movies.hpp"
#include "avi.hpp"
#include "cinepak.hpp"
#include "movie_captions.hpp"
#include "movie_clock.hpp"
#include "movie_input.hpp"
#include "movie_audio.hpp"
#include "movie_player.hpp"
#include "core/text.hpp"
#include "core/graphics.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ww1 {
namespace {

using avi::Bytes;
using avi::find_list;
using avi::matches_format;
using avi::next_chunk;

struct Reference {
    const char* file;
    int decodes;
    int writes;
    int bytes;
    Uint32 crc;
};

constexpr Reference movies[] = {
#include "movie_audio_refs.inc"
};
static_assert(std::size(movies) == 63);

struct Dispatch {
    Bytes stem;
    int first, last, message;
};

constexpr Dispatch dispatches[] = {
#include "movie_caption_refs.inc"
};
static_assert(std::size(dispatches) == 67);

bool check_captions(std::ostream& out, const std::filesystem::path& profile,
                    const std::filesystem::path& path, int frames) {
    auto captions = MovieCaptions::load(profile, path);
    if (!captions) return false;
    const auto stem = path.stem().string();
    for (int frame = 0; frame < frames; ++frame) {
        std::optional<int> expected;
        for (const auto& d : dispatches) {
            if (d.stem == stem && frame >= d.first && frame <= d.last) expected = d.message;
        }
        if (captions->advance(frame, frames) != expected) {
            out << "Caption mismatch in " << stem << " at frame " << frame << '\n';
            return false;
        }
    }
    return true;
}

struct CodecReference {
    Bytes file;
    int frames;
    Uint32 crc;
};

constexpr CodecReference rgb_refs[] = {
#include "cinepak_refs.inc"
};
static_assert(std::size(rgb_refs) == std::size(movies));

struct DecodeTrace {
    Cinepak decoder;
    Uint32 crc = 0;
    int count = 0;
    bool valid = true;

    void submit(Bytes data) {
        if (!valid) return;
        valid = decoder.decode({reinterpret_cast<const Uint8*>(data.data()), data.size()});
        if (!valid) return;
        const auto pixels = decoder.rgb24();
        crc = SDL_crc32(crc, pixels.data(), pixels.size());
        ++count;
    }
};

struct InputReplay {
    const char* name;
    int after;
    std::span<const SDL_Event> events;
};

bool check_stream(Bytes records, Reference expected, InputReplay replay, std::vector<bool>& video,
                  DecodeTrace& trace) {
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 1, 22050};
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(
        SDL_CreateAudioStream(&spec, &spec), SDL_DestroyAudioStream);
    if (!stream) return false;
    int decodes = 0;
    int writes = 0;
    MovieInput input;
    std::size_t dispatched = 0;
    bool queued = false;
    while (!records.empty()) {
        // 0x412600 processes at most one pending message per active record.
        if (!queued && decodes >= replay.after && !replay.events.empty()) {
            for (auto event : replay.events)
                if (!SDL_PushEvent(&event)) return false;
            queued = true;
        }
        if (!replay.events.empty()) {
            const auto result = input.poll();
            if (result == MovieInput::Result::dispatched) ++dispatched;
            else if (result != MovieInput::Result::idle) return false;
        }
        Bytes tag, record;
        if (!next_chunk(records, tag, record) || tag != "LIST" || !record.starts_with("rec ")) return false;
        record.remove_prefix(4);
        while (!record.empty()) {
            Bytes data;
            if (!next_chunk(record, tag, data)) return false;
            if (tag == "00dc") {
                video.push_back(!data.empty());
                if (!data.empty()) {
                    ++decodes;
                    trace.submit(data);
                }
            }
            if (tag != "01wb") continue;
            if (data.size() > 88200 || data.size() % 2 ||
                !SDL_PutAudioStreamData(stream.get(), data.data(), static_cast<int>(data.size()))) return false;
            ++writes;
        }
        if (input.skip_requested()) break;
    }
    if (dispatched != replay.events.size() || input.skip_requested() != !replay.events.empty() ||
        !trace.valid || decodes != expected.decodes || writes != expected.writes ||
        SDL_GetAudioStreamQueued(stream.get()) != expected.bytes || !SDL_FlushAudioStream(stream.get())) return false;
    std::vector<std::uint8_t> pcm(expected.bytes);
    return SDL_GetAudioStreamData(stream.get(), pcm.data(), expected.bytes) == expected.bytes &&
           SDL_crc32(0, pcm.data(), pcm.size()) == expected.crc;
}

struct FrameCheck {
    Bytes stem;
    int frame;
    Uint32 crc;
};

// Hash the ordered LE triples (frame, decode count, indexed page CRC)
// emitted by checks/ww1/check-movie-presentation.py at 0x412bbf.
struct Presentation {
    Bytes file;
    int frames, decoded;
    Uint32 crc;
};
constexpr Presentation presentations[] = {
#include "movie_presentation_refs.inc"
};
static_assert(std::size(presentations) == std::size(movies));

constexpr FrameCheck checks[] = {
#include "movie_frame_refs.inc"
};

int check_composition(std::ostream& out, const Resources& resources, const std::filesystem::path& directory,
                      const std::filesystem::path& path, const std::vector<bool>& video);

// Diagnostic RGB24 transport only. The Windows codec's indexed output
// remains a separate comparison from this decoder-to-renderer check.
class MovieWindow {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{
        SDL_CreateWindow("Movie", 640, 480, SDL_WINDOW_HIDDEN), SDL_DestroyWindow};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer_{
        window_ ? SDL_CreateRenderer(window_.get(), "software") : nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{
        renderer_ ? SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING,
                                      320, 240) : nullptr, SDL_DestroyTexture};
    std::vector<Uint8> pixels_ = std::vector<Uint8>(640 * 480 * 3);
    std::vector<Uint8> picture_ = std::vector<Uint8>(320 * 240 * 3);
    Uint32 crc_ = 0;

public:
    bool valid() const { return texture_ != nullptr; }
    Uint32 crc() const { return crc_; }
    SDL_Renderer* renderer() const { return renderer_.get(); }
    const std::vector<Uint8>& picture() const { return picture_; }

    bool present(std::span<const Uint8> rgb) {
        const SDL_FRect box{160, 120, 320, 240};
        auto* renderer = renderer_.get();
        if (!SDL_UpdateTexture(texture_.get(), nullptr, rgb.data(), 320 * 3) ||
            !SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) || !SDL_RenderClear(renderer) ||
            !SDL_RenderTexture(renderer, texture_.get(), nullptr, &box)) return false;
        if (!read_back()) return false;
        crc_ = SDL_crc32(crc_, picture_.data(), picture_.size());
        return SDL_RenderPresent(renderer);
    }

    bool read_back(std::optional<Uint32> strip = {}) {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> shot(
            SDL_RenderReadPixels(renderer_.get(), nullptr), SDL_DestroySurface);
        if (!shot || shot->w != 640 || shot->h != 480 ||
            !SDL_ConvertPixels(640, 480, shot->format, shot->pixels, shot->pitch,
                               SDL_PIXELFORMAT_RGB24, pixels_.data(), 640 * 3)) return false;
        if (strip && SDL_crc32(0, pixels_.data() + 640 * 400 * 3, 640 * 80 * 3) != *strip) return false;
        const int rows = strip ? 400 : 480;
        for (int y = 0; y < rows; ++y) {
            const auto* row = pixels_.data() + y * 640 * 3;
            const bool inside = y >= 120 && y < 360;
            const auto* begin = row + (inside ? 160 * 3 : 0);
            const auto* end = begin + (inside ? 320 * 3 : 0);
            const auto nonzero = [](Uint8 b) { return b != 0; };
            if (std::any_of(row, begin, nonzero) || std::any_of(end, row + 640 * 3, nonzero)) return false;
            if (inside) std::copy(begin, end, picture_.data() + (y - 120) * 320 * 3);
        }
        return true;
    }
};

// Exercise the real SDL pull callback and clock on EA1CH. Compare only
// bytes through the start of the last frame: WW.EXE stops after that flip.
bool run_device(Bytes records, Reference ref, bool pause) {
    std::vector<Uint8> expected;
    std::vector<Uint8> captured(ref.bytes, 0xa5);
    MovieAudio audio;
    if (!audio.open(captured) || audio.cursor() != 0) return false;
    MovieWindow window;
    if (!window.valid()) return false;
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    MovieInput input;
    MovieClock clock(true);
    Cinepak decoder;
    int frames = 0, writes = 0;
    const auto timeout = SDL_GetTicks() + 30000;
    const auto wait_for_frame = [&] {
        while (clock.source() == MovieClock::Source::play_cursor) {
            const auto cursor = audio.cursor();
            if (!cursor || SDL_GetTicks() >= timeout) return false;
            if (!clock.waiting(*cursor)) break;
            SDL_Delay(1);
        }
        return true;
    };
    while (!records.empty()) {
        if (pause && frames == 30) {
            // Schedule focus loss at the cursor wrap. An earlier loss can
            // let the resumed frame skip a wait before its PCM has played.
            SDL_Event event{};
            event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            if (!wait_for_frame() || !SDL_PushEvent(&event) || input.poll() != MovieInput::Result::dispatched ||
                clock.poll(input.active(), 0) != MovieClock::Poll::stop_and_hold || !audio.stop()) return false;
            const auto paused = audio.cursor();
            SDL_Delay(60);
            event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
            if (!paused || paused != audio.cursor() || !SDL_PushEvent(&event)) return false;
        }
        const auto polled = input.poll();
        if (polled == MovieInput::Result::error || polled == MovieInput::Result::quit) return false;
        const auto action = clock.poll(input.active(), static_cast<Uint32>(SDL_GetTicks()));
        if (action != (pause && frames == 30 ? MovieClock::Poll::recover_display : MovieClock::Poll::proceed))
            return false;
        Bytes tag, record;
        if (!next_chunk(records, tag, record) || tag != "LIST" || !record.starts_with("rec ")) return false;
        record.remove_prefix(4);
        bool picture = false;
        while (!record.empty()) {
            Bytes data;
            if (!next_chunk(record, tag, data)) return false;
            const std::span<const Uint8> payload(reinterpret_cast<const Uint8*>(data.data()), data.size());
            if (tag == "01wb") {
                if (!audio.write(payload)) return false;
                expected.insert(expected.end(), payload.begin(), payload.end());
                ++writes;
            } else if (tag == "00dc") {
                if (!payload.empty() && !decoder.decode(payload)) return false;
                picture = true;
            }
        }
        if (!picture) continue;
        if (!wait_for_frame()) return false;
        if (clock.start_sound() && !audio.play()) return false;
        if (!window.present(decoder.rgb24())) return false;
        clock.presented(static_cast<Uint32>(SDL_GetTicks()));
        ++frames;
    }
    if (!audio.stop() || window.crc() != 0x895a993b || frames != ref.decodes || writes != ref.writes ||
        expected.size() != static_cast<std::size_t>(ref.bytes) ||
        SDL_crc32(0, expected.data(), expected.size()) != ref.crc) return false;
    const auto end = clock.audio_position();
    return end == 385140 && end <= captured.size() &&
           std::equal(expected.begin(), expected.begin() + end, captured.begin());
}

// Exercise the launcher path including repeated frames and display restoration.
bool mission_playback(const std::filesystem::path& directory) {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("EA1MS", 320, 240, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
    if (!window) return false;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), "software"), SDL_DestroyRenderer);
    if (!renderer || !SDL_SetRenderLogicalPresentation(renderer.get(), 640, 480,
                                                        SDL_LOGICAL_PRESENTATION_LETTERBOX)) return false;
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    std::vector<Uint8> pixels(320 * 240 * 3), previous;
    unsigned frames = 0, decodes = 0;
    Uint32 crc = 0;
    const auto check = [&](bool decoded) {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
            SDL_RenderReadPixels(renderer.get(), nullptr), SDL_DestroySurface);
        if (!image || image->w != 320 || image->h != 240 ||
            !SDL_ConvertPixels(320, 240, image->format, image->pixels, image->pitch,
                               SDL_PIXELFORMAT_RGB24, pixels.data(), 320 * 3)) return false;
        ++frames;
        if (decoded) {
            ++decodes;
            crc = SDL_crc32(crc, pixels.data(), pixels.size());
            previous = pixels;
        } else if (pixels != previous) return false;
        return true;
    };
    constexpr auto path = "VIDS\\EA\\EA1MS.AVI";
    const auto result = play_movie(renderer.get(), directory, path, 0x140, check);
    int w, h;
    SDL_RendererLogicalPresentation mode;
    if (result != MainMenu::MovieResult::finished || frames != 195 || decodes != 179 || crc != 0xb86f36e3 ||
        !SDL_GetRenderLogicalPresentation(renderer.get(), &w, &h, &mode) || w != 640 || h != 480 ||
        mode != SDL_LOGICAL_PRESENTATION_LETTERBOX) return false;
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_ESCAPE;
    return SDL_PushEvent(&event) &&
           play_movie(renderer.get(), directory, path, 0x140, check) == MainMenu::MovieResult::skipped &&
           frames == 195;
}

// Compare the native-size RGB picture with the same ffmpeg RGB24
// reference used by check-cinepak.py. Verify the indexed caption
// independently using the first cue from checks/ww1/check-intro.py.
bool intro_playback(const std::filesystem::path& directory, bool reset = false) {
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Intro", 640, 480, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
    if (!window) return false;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateRenderer(window.get(), "software"), SDL_DestroyRenderer);
    if (!renderer || !SDL_SetRenderLogicalPresentation(renderer.get(), 640, 480,
                                                        SDL_LOGICAL_PRESENTATION_LETTERBOX)) return false;
    const auto resources = Resources::open(directory);
    PaletteTable palette;
    if (!palette.apply(resources.entry(0x80010000), false)) return false;
    CaptionCanvas cue(resources);
    if (draw_movie_caption(resources, cue.text, cue.target(), 0).unported ||
        SDL_crc32(0, cue.screen.pixels.data() + 400 * 640, 80 * 640) != 0xe86cd4bc) return false;
    std::vector<Uint8> pixels(640 * 480 * 3), video(320 * 240 * 3);
    for (const unsigned flags : {0x140u, 0x2800u, 0x2940u, 0u}) {
        SDL_PumpEvents();
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        const bool opening = flags == 0x2800;
        const bool full = flags & 0x40;
        if (reset && flags != 0x140 && !opening) continue;
        const unsigned last = opening ? 21 : reset ? 2 : 1;
        unsigned frame = 0, invalidations = 0;
        const auto observe = [&](bool decoded) {
            if (frame > last || decoded != (opening || frame == 0)) return false;
            if (!opening || frame >= 19) {
                std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
                    SDL_RenderReadPixels(renderer.get(), nullptr), SDL_DestroySurface);
                if (!image || image->w != 640 || image->h != 480 ||
                    !SDL_ConvertPixels(640, 480, image->format, image->pixels, image->pitch,
                                       SDL_PIXELFORMAT_RGB24, pixels.data(), 640 * 3)) return false;
                const auto& rgb = palette.entries();
                for (int y = 0; y < 480; ++y) {
                    for (int x = 0; x < 640; ++x) {
                        const auto i = y * 640 + x;
                        const auto* src = pixels.data() + 3 * i;
                        if (full || (x >= 160 && x < 480 && y >= 120 && y < 360)) {
                            const int j = full ? y / 2 * 320 + x / 2 : (y - 120) * 320 + x - 160;
                            auto* dst = video.data() + 3 * j;
                            if (!full || (!(y & 1) && !(x & 1))) std::copy_n(src, 3, dst);
                            else if (!std::equal(src, src + 3, dst)) return false;
                        } else {
                            const int color = opening && frame >= 20 ? cue.screen.pixels[i] : 0;
                            if (!std::equal(src, src + 3, rgb.data() + 4 * color)) return false;
                        }
                    }
                }
                constexpr Uint32 opening_crc[] = {0xa7a9267b, 0x0bd3a5a4, 0x9553d296};
                if (SDL_crc32(0, video.data(), video.size()) != (opening ? opening_crc[frame - 19] : 0x2821156f))
                    return false;
            }
            if (reset && frame == (opening ? 19u : 0u)) {
                // Simulate a lost display mode while inactive. The next record
                // must restore it without losing a repeat or the caption cue.
                if (!SDL_SetRenderLogicalPresentation(renderer.get(), 240, 120,
                                                       SDL_LOGICAL_PRESENTATION_LETTERBOX)) return false;
                const auto window_id = SDL_GetWindowID(window.get());
                SDL_Event event{};
                event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
                event.window.windowID = window_id;
                if (!SDL_PushEvent(&event)) return false;
                event.type = SDL_EVENT_RENDER_DEVICE_RESET;
                event.render.windowID = window_id;
                if (!SDL_PushEvent(&event)) return false;
                event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
                event.window.windowID = window_id;
                if (!SDL_PushEvent(&event)) return false;
            }
            if (++frame != last) return true;
            SDL_Event event{};
            event.type = opening ? SDL_EVENT_KEY_DOWN : SDL_EVENT_MOUSE_BUTTON_DOWN;
            if (opening) event.key.key = SDLK_ESCAPE;
            else event.button.button = SDL_BUTTON_LEFT;
            return SDL_PushEvent(&event);
        };
        const auto path = opening ? "VIDS\\OPEN\\WWOPEN.AVI" : "VIDS\\OPEN\\LOGOS.AVI";
        const auto result = play_movie(renderer.get(), directory, path, flags, observe, &resources, &palette,
                                       [&] { ++invalidations; });
        int w, h;
        SDL_RendererLogicalPresentation mode;
        if (result != MainMenu::MovieResult::skipped || frame != last + 1 ||
            invalidations != unsigned(reset) ||
            !SDL_GetRenderLogicalPresentation(renderer.get(), &w, &h, &mode) || w != 640 || h != 480 ||
            mode != SDL_LOGICAL_PRESENTATION_LETTERBOX) return false;
    }
    return true;
}

bool verify_device(Bytes records, Reference ref, bool pause) {
    // Never play test audio through a user's speakers.
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    const char* driver = SDL_GetCurrentAudioDriver();
    const bool pass = driver && Bytes(driver) == "dummy" && run_device(records, ref, pause);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return pass;
}

int verify_clip(std::ostream& out, const Resources& resources, const std::filesystem::path& videos,
                Reference ref, InputReplay replay) {
    const auto path = videos / ref.file;
    std::size_t size = 0;
    std::unique_ptr<void, decltype(&SDL_free)> file(SDL_LoadFile(path.string().c_str(), &size), SDL_free);
    if (!file) {
        out << "FAIL movie audio: " << path << " " << SDL_GetError() << '\n';
        return 1;
    }
    Bytes avi(static_cast<const char*>(file.get()), size), tag, riff;
    if (!next_chunk(avi, tag, riff) || tag != "RIFF" || !riff.starts_with("AVI ")) {
        out << "FAIL movie audio: invalid RIFF header in " << path << "\n";
        return 1;
    }
    if (!matches_format(find_list(riff.substr(4), "hdrl"))) {
        out << "FAIL movie audio: unexpected PCM format in " << path << "\n";
        return 1;
    }
    const Bytes records = find_list(riff.substr(4), "movi");
    std::vector<bool> video;
    DecodeTrace trace;
    const bool pass = check_stream(records, ref, replay, video, trace);
    const int frames = static_cast<int>(video.size());
    out << (pass ? "PASS" : "FAIL") << " " << ref.file << " SDL PCM " << replay.name << '\n';
    if (!replay.events.empty()) return pass ? 0 : 1;
    // Each installed movie has one audio write per video frame overall.
    const bool matched = frames == ref.writes && check_captions(out, videos.parent_path() / "VIDS.CAP", path, frames);
    out << (matched ? "PASS" : "FAIL") << " " << ref.file << " caption dispatch\n";
    const auto rgb = std::find_if(std::begin(rgb_refs), std::end(rgb_refs),
                                  [&](auto r) { return r.file == ref.file; });
    const bool decoded = trace.valid && rgb != std::end(rgb_refs) && trace.count == rgb->frames &&
                         trace.count == ref.decodes && trace.crc == rgb->crc;
    out << (decoded ? "PASS" : "FAIL") << " Cinepak " << ref.file << " RGB24 frames " << trace.count << '\n';
    int failures = !pass + !matched + !decoded;
    if (Bytes(ref.file) == "EA/EA1CH.AVI") {
        for (bool pause : {false, true}) {
            const bool device = verify_device(records, ref, pause);
            out << (device ? "PASS" : "FAIL") << " EA1CH SDL window and device " << (pause ? "restart" : "playback") << '\n';
            failures += !device;
        }
    }
    if (matched) failures += check_composition(out, resources, videos.parent_path(), path, video);
    return failures;
}

// Optional real-time pass with captions and no audio device (0x2800).
// The indexed run supplies the subtitle rows. Check each decoded RGB
// picture against the independent decoder trace, and every repeat
// against the last picture read back from SDL.
bool live_movie(const std::filesystem::path& directory, const Resources& resources, const PaletteTable& palette,
                const std::string& name, const std::vector<bool>& video, const std::vector<Uint32>& strips,
                std::size_t& frame) {
    const auto rgb = std::find_if(std::begin(rgb_refs), std::end(rgb_refs), [&](auto r) { return r.file == name; });
    if (rgb == std::end(rgb_refs) || strips.size() != video.size()) return false;
    MovieWindow window;
    if (!window.valid() || !SDL_SetRenderLogicalPresentation(window.renderer(), 640, 480,
                                                            SDL_LOGICAL_PRESENTATION_LETTERBOX)) return false;
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    std::vector<Uint8> previous;
    Uint32 crc = 0;
    const auto sample = [&](bool decoded) {
        if (frame >= video.size() || video[frame] != decoded || !window.read_back(strips[frame]))
            return false;
        const auto& picture = window.picture();
        if (decoded) {
            crc = SDL_crc32(crc, picture.data(), picture.size());
            previous = picture;
        } else if (picture != previous) return false;
        ++frame;
        return true;
    };
    const auto result = play_movie(window.renderer(), directory, "VIDS/" + name, 0x2800, sample, &resources, &palette);
    return result == MainMenu::MovieResult::finished && frame == video.size() && crc == rgb->crc;
}

int check_composition(std::ostream& out, const Resources& resources, const std::filesystem::path& directory,
                      const std::filesystem::path& path, const std::vector<bool>& video) {
    const auto stem = path.stem().string();
    auto remaining = std::count_if(std::begin(checks), std::end(checks), [&](auto c) { return c.stem == stem; });
    const auto name = path.lexically_relative(directory / "VIDS").generic_string();
    const auto reference = std::find_if(std::begin(presentations), std::end(presentations),
                                        [&](const auto& p) { return p.file == name; });
    auto track = MovieCaptions::load(directory / "VIDS.CAP", path);
    if (!track || reference == std::end(presentations)) {
        out << "FAIL missing movie presentation inputs for " << name << '\n';
        return 1;
    }
    const char* option = std::getenv("WW1_LONG_MOVIES");
    const bool live = option && Bytes(option) == "1";
    PaletteTable palette;
    std::vector<Uint32> strips;
    std::vector<Uint8> strip;
    if (live) {
        if (!palette.apply(resources.entry(0x80010000), false)) return 1;
        strip.resize(640 * 80 * 3);
    }
    Uint32 trace = 0;
    CaptionCanvas fixture(resources);
    Surface8 front = fixture.screen;
    std::vector<Uint8> bitmap(320 * 240);
    int decoded = 0, failures = 0;
    const int frames = static_cast<int>(video.size());
    for (int frame = 0; frame < frames; ++frame) {
        std::span<const Uint8> image;
        if (video[frame]) {
            ++decoded;
            for (int y = 0; y < 240; ++y)
                std::fill_n(bitmap.data() + y * 320, 320, static_cast<Uint8>(decoded + y));
            image = bitmap;
        }
        const auto result = track->compose(frame, frames, image, front, fixture.resources, fixture.text, fixture.target());
        if (result.unported) {
            out << "FAIL unported movie composition at " << result.unported << '\n';
            return failures + 1;
        }
        // The fullscreen DirectDraw flip at 0x41460a exchanges the
        // two pages. A caption can remain on just one of them.
        front.pixels.swap(fixture.screen.pixels);
        if (live) {
            for (int i = 0; i < 640 * 80; ++i) {
                const auto index = front.pixels[640 * 400 + i];
                std::copy_n(palette.entries().data() + 4 * index, 3, strip.data() + 3 * i);
            }
            strips.push_back(SDL_crc32(0, strip.data(), strip.size()));
        }
        const auto crc = SDL_crc32(0, front.pixels.data(), front.pixels.size());
        const Uint32 sample[] = {SDL_Swap32LE(Uint32(frame)), SDL_Swap32LE(Uint32(decoded)), SDL_Swap32LE(crc)};
        trace = SDL_crc32(trace, sample, sizeof(sample));
        for (const auto& ref : checks) {
            if (ref.stem != stem || ref.frame != frame) continue;
            --remaining;
            const bool pass = crc == ref.crc;
            out << (pass ? "PASS" : "FAIL") << " composed " << stem << " frame " << frame << '\n';
            failures += !pass;
        }
    }
    const bool match = frames == reference->frames && decoded == reference->decoded && trace == reference->crc;
    out << (match ? "PASS" : "FAIL") << " indexed movie " << name << " frames " << frames
        << " decodes " << decoded << " trace " << trace << '\n';
    failures += !match;
    if (live && match) {
        std::size_t observed = 0;
        const bool pass = live_movie(directory, resources, palette, name, video, strips, observed);
        out << (pass ? "PASS" : "FAIL") << " SDL movie readback " << name << " frames " << observed
            << "/" << frames << std::endl;
        failures += !pass;
    }
    if (remaining) {
        out << "FAIL missing " << remaining << " composed frames for " << stem << '\n';
        ++failures;
    }
    return failures;
}

int verify_caption_pixels(std::ostream& out, const std::filesystem::path& directory) {
    struct Snapshot {
        int x, y;
        Uint32 crc;
    };
    constexpr Snapshot snapshots[] = {
#include "caption_pixels.inc"
    };
    static_assert(std::size(snapshots) == 66);
    const auto resources = Resources::open(directory);
    CaptionCanvas fixture(resources);
    auto& screen = fixture.screen;
    auto& text = fixture.text;
    int failures = 0;
    for (Uint32 i = 0; i < std::size(snapshots); ++i) {
        std::fill(screen.pixels.begin(), screen.pixels.end(), 0);
        const auto result = draw_movie_caption(fixture.resources, text, fixture.target(), i);
        if (result.unported) out << "Unported caption wrap at 0x440335\n";
        const auto crc = SDL_crc32(0, screen.pixels.data() + 640 * 400, 640 * 80);
        const auto ref = snapshots[i];
        const bool pass = !result.unported && text.x == ref.x && text.y == ref.y && crc == ref.crc;
        out << (pass ? "PASS" : "FAIL") << " caption pixels " << i << " cursor " << text.x << "," << text.y << '\n';
        failures += !pass;
    }

    return failures;
}

// checks/ww1/check-movie-clock.py samples all six dwords at 0x412c24.
int verify_clock(std::ostream& out) {
    struct Case {
        const char* name;
        bool sound;
        Uint32 start, flags, cursor, crc;
        bool focus = false;
        bool stalled = false;
    };
    constexpr Case cases[] = {
        {"timer", false, 0, 0, 0, 0x16da12b5},
        {"timer above 2^24", false, 16777217, 0, 0, 0x94c95e32},
        {"sound", true, 0, 0, 0, 0xd6adedaa},
        {"unpaced", false, 0, 0x400, 0, 0x0fc70038},
        {"cursor at zero", true, 0, 0, 87710, 0xd024a098},
        {"cursor ahead", true, 0, 0, 44100, 0x7647d7b8},
        {"focus timer", false, 0, 0, 0, 0x58d98d9d, true},
        {"focus sound", true, 0, 0, 0, 0x34279ee8, true},
        {"focus stalled cursor", true, 0, 0, 0, 0xefdda1bc, true, true},
    };
    int failures = 0;
    for (const auto& c : cases) {
        MovieClock clock(c.sound, c.flags);
        MovieInput input;
        Uint32 cursor = c.cursor, polls = 0, sleeps = 0, now = c.start, crc = 0;
        int plays = 0;
        bool actions = true;
        for (int frame = 0; frame < 132; ++frame) {
            const bool resume = c.focus && frame == 30;
            if (resume) {
                const auto hold = c.sound ? MovieClock::Poll::stop_and_hold : MovieClock::Poll::hold;
                SDL_Event event{};
                event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
                actions &= SDL_PushEvent(&event) && input.poll() == MovieInput::Result::dispatched;
                actions &= clock.poll(input.active(), now) == hold;
                now += 600;
                actions &= input.poll() == MovieInput::Result::idle;
                actions &= clock.poll(input.active(), now) == hold;
                event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
                actions &= SDL_PushEvent(&event) && input.poll() == MovieInput::Result::dispatched;
            }
            actions &= clock.poll(input.active(), now) == (resume ? MovieClock::Poll::recover_display
                                                      : MovieClock::Poll::proceed);
            for (;;) {
                if (clock.source() == MovieClock::Source::play_cursor) {
                    ++polls;
                    if (!(c.stalled && plays == 2 && polls <= 203)) cursor = (cursor + 490) % 88200;
                }
                if (!clock.waiting(c.sound ? cursor : now)) break;
                if (++sleeps > 10000) {
                    out << "FAIL movie clock stalled at " << frame << '\n';
                    return failures + 1;
                }
                now += 32;
            }
            if (clock.start_sound()) ++plays;
            clock.presented(now);
            Uint32 sample[] = {cursor, polls, sleeps, now, std::bit_cast<Uint32>(clock.deadline()),
                               clock.audio_position()};
            for (auto& value : sample) value = SDL_Swap32LE(value);
            crc = SDL_crc32(crc, sample, sizeof(sample));
        }
        const bool pass = actions && crc == c.crc && plays == (c.sound ? 1 + c.focus : 0);
        out << (pass ? "PASS" : "FAIL") << " EA1CH clock " << c.name << '\n';
        failures += !pass;
    }
    return failures;
}

}  // namespace

int verify_movies(std::ostream& out, const std::filesystem::path& directory) {
    const auto videos = directory / "VIDS";
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        out << "FAIL movie video initialization " << SDL_GetError() << '\n';
        return 1;
    }
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    int failures = verify_clock(out);
    // SDL equivalents of checks/ww1/check-movie-input.py, in delivery order.
    const auto key = [](SDL_Keycode code, bool down) {
        SDL_Event event{};
        event.key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.key = code;
        event.key.down = down;
        return event;
    };
    const auto mouse = [](Uint8 button, bool down) {
        SDL_Event event{};
        event.button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.button = button;
        event.button.down = down;
        return event;
    };
    const SDL_Event lead[] = {key(SDLK_SPACE, true)};
    const SDL_Event escape[] = {key(SDLK_ESCAPE, false), key(SDLK_ESCAPE, true)};
    const SDL_Event left[] = {mouse(SDL_BUTTON_LEFT, false), mouse(SDL_BUTTON_LEFT, true)};
    const SDL_Event other[] = {mouse(SDL_BUTTON_RIGHT, true), mouse(SDL_BUTTON_RIGHT, false),
                               mouse(SDL_BUTTON_MIDDLE, true), mouse(SDL_BUTTON_MIDDLE, false),
                               key(SDLK_LALT, true), key(SDLK_LALT, false), key(SDLK_A, true)};
    const auto resources = Resources::open(directory);
    const Reference skip{"EA/EA1CH.AVI", 3, 14, 41146, 0x61f5eedb};
    failures += verify_clip(out, resources, videos, {skip.file, 0, 1, 2954, 0x8b9c9df4}, {"audio lead", 0, lead});
    failures += verify_clip(out, resources, videos, skip, {"Escape", 1, escape});
    failures += verify_clip(out, resources, videos, skip, {"left click", 1, left});
    failures += verify_clip(out, resources, videos, {skip.file, 8, 19, 55874, 0x539026dc}, {"other inputs", 1, other});
    for (const auto& movie : movies) failures += verify_clip(out, resources, videos, movie, {"EOF", 0, {}});
    failures += verify_caption_pixels(out, directory);
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        out << "FAIL mission movie device initialization\n";
        ++failures;
    } else {
        const auto* driver = SDL_GetCurrentAudioDriver();
        const bool pass = driver && Bytes(driver) == "dummy" && mission_playback(directory);
        out << (pass ? "PASS" : "FAIL") << " EA1MS live presentation, restore and skip\n";
        failures += !pass;
        const bool intro = driver && Bytes(driver) == "dummy" && intro_playback(directory);
        out << (intro ? "PASS" : "FAIL") << " LOGOS and WWOPEN display modes, skip and caption onset\n";
        failures += !intro;
        const bool reset = driver && Bytes(driver) == "dummy" && intro_playback(directory, true);
        out << (reset ? "PASS" : "FAIL") << " LOGOS repeat and WWOPEN caption after SDL renderer reset\n";
        failures += !reset;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return failures;
}

}  // namespace ww1
