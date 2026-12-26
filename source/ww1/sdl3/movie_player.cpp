#include "movie_player.hpp"

#include "avi.hpp"
#include "cinepak.hpp"
#include "movie_audio.hpp"
#include "movie_captions.hpp"
#include "movie_clock.hpp"
#include "movie_input.hpp"
#include "streaming_texture.hpp"

#include <algorithm>
#include <memory>
#include <string>

namespace ww1 {
namespace {
using Result = MainMenu::MovieResult;

bool clear_buffers(SDL_Renderer* renderer) {
    for (int i = 0; i < 2; ++i)
        if (!SDL_RenderClear(renderer) || !SDL_RenderPresent(renderer)) return false;
    return true;
}

struct CaptionLayer {
    CaptionCanvas canvas;
    Surface8 front;
    MovieCaptions track;
    const PaletteTable& palette;
    StreamingTexture texture;
    std::vector<Uint32> pixels;
    const int total;
    int frame = 0;

    CaptionLayer(SDL_Renderer* renderer, const Resources& resources, const PaletteTable& colors,
                 MovieCaptions captions, int frames)
        : canvas(resources), front(canvas.screen), track(std::move(captions)), palette(colors),
          texture(streaming_texture(renderer, SDL_PIXELFORMAT_ARGB8888, 640, 80)),
          pixels(640 * 80), total(frames) {}

    bool present(SDL_Renderer* renderer, bool decoded) {
        const auto result = track.compose(frame++, total, {}, front, canvas.resources, canvas.text,
                                          canvas.target(), decoded);
        if (result.unported) return false;
        // SDL decodes the picture to RGB24 and does not supply an indexed
        // codec palette. Present the original glyph indices in the active
        // game palette. Only rows 400..479 contain caption pixels.
        const auto& entries = palette.entries();
        const auto* indices = canvas.screen.pixels.data() + 400 * 640;
        for (unsigned i = 0; i < pixels.size(); ++i) {
            const auto c = 4 * indices[i];
            pixels[i] = 0xff000000u | Uint32{entries[c]} << 16 | Uint32{entries[c + 1]} << 8 | entries[c + 2];
        }
        front.pixels.swap(canvas.screen.pixels);
        const SDL_FRect area{0, 400, 640, 80};
        return SDL_UpdateTexture(texture.get(), nullptr, pixels.data(), 640 * 4) &&
               SDL_RenderTexture(renderer, texture.get(), nullptr, &area);
    }
};

// 0x411d38 active record loop. A zero-length 00dc repeats the previous picture.
Result play_records(SDL_Renderer* renderer, avi::Bytes records, unsigned flags,
                    CaptionLayer* captions, const MovieFrameObserver& observe,
                    const std::function<void()>& invalidate) {
    const SDL_FRect centered{160, 120, 320, 240};
    const auto* area = flags & 0x40 ? nullptr : &centered;
    auto* window = SDL_GetRenderWindow(renderer);
    const SDL_WindowID window_id = window ? SDL_GetWindowID(window) : 0;
    int width, height;
    SDL_RendererLogicalPresentation mode;
    if (!SDL_GetRenderLogicalPresentation(renderer, &width, &height, &mode)) return Result::failed;
    auto texture = streaming_texture(renderer, SDL_PIXELFORMAT_RGB24, 320, 240);
    if (!texture) return Result::failed;
    MovieAudio audio;
    const bool sound = !(flags & 0xc00) && audio.open();
    MovieClock clock(sound, flags);
    MovieInput input;
    Cinepak decoder;
    const auto ticks = [] { return static_cast<Uint32>(SDL_GetTicks()); };
    while (!records.empty()) {
        const auto event = input.poll(window_id);
        if (event == MovieInput::Result::quit) return Result::quit;
        if (event == MovieInput::Result::error) return Result::failed;
        if (event == MovieInput::Result::device_reset) {
            if (invalidate) invalidate();
            texture.reset();
            if (captions) captions->texture.reset();
        }
        const auto action = clock.poll(input.active(), ticks());
        if (action == MovieClock::Poll::stop_and_hold && !audio.stop()) return Result::failed;
        if (action == MovieClock::Poll::stop_and_hold || action == MovieClock::Poll::hold) {
            SDL_Delay(1);
            continue;
        }
        // 0x4126bd restores the display before reading the held record.
        // Retain the decoder and caption canvas even on an empty 00dc.
        if (!texture) {
            if (!SDL_SetRenderLogicalPresentation(renderer, width, height, mode)) return Result::failed;
            texture = streaming_texture(renderer, SDL_PIXELFORMAT_RGB24, 320, 240);
            if (!texture) return Result::failed;
            if (captions) {
                captions->texture = streaming_texture(renderer, SDL_PIXELFORMAT_ARGB8888, 640, 80);
                if (!captions->texture) return Result::failed;
            }
        }
        avi::Bytes tag, record;
        if (!avi::next_chunk(records, tag, record) || tag != "LIST" || !record.starts_with("rec "))
            return Result::failed;
        record.remove_prefix(4);
        bool picture = false, decoded = false;
        while (!record.empty()) {
            avi::Bytes data;
            if (!avi::next_chunk(record, tag, data)) return Result::failed;
            const std::span<const Uint8> payload(reinterpret_cast<const Uint8*>(data.data()), data.size());
            if (tag == "01wb" && sound && !audio.write(payload)) return Result::failed;
            if (tag == "00dc") {
                if (!payload.empty() && !decoder.decode(payload)) return Result::failed;
                decoded = !payload.empty();
                picture = true;
            }
        }
        if (picture) {
            while (clock.source() != MovieClock::Source::immediate) {
                const auto sample = clock.source() == MovieClock::Source::play_cursor
                    ? audio.cursor() : std::optional<Uint32>(ticks());
                if (!sample) return Result::failed;
                if (!clock.waiting(*sample)) break;
                SDL_Delay(0);
            }
            if (clock.start_sound() && !audio.play()) return Result::failed;
            if (!SDL_UpdateTexture(texture.get(), nullptr, decoder.rgb24().data(), 320 * 3) ||
                !SDL_RenderClear(renderer) || !SDL_RenderTexture(renderer, texture.get(), nullptr, area) ||
                (captions && !captions->present(renderer, decoded)) ||
                (observe && !observe(decoded)) || !SDL_RenderPresent(renderer)) return Result::failed;
            clock.presented(ticks());
        }
        if (input.skip_requested()) break;
    }
    if (sound && !audio.stop()) return Result::failed;
    return input.skip_requested() ? Result::skipped : Result::finished;
}
}  // namespace

MainMenu::MovieResult play_movie(SDL_Renderer* renderer, const std::filesystem::path& directory,
                                std::string_view name, unsigned flags, const MovieFrameObserver& observe,
                                const Resources* resources, const PaletteTable* palette,
                                const std::function<void()>& invalidate) {
    if (flags != 0 && flags != 0x140 && flags != 0x2800 && flags != 0x2940) return Result::failed;
    flags = MainMenu::movie_options(flags);
    std::string relative(name);
    std::replace(relative.begin(), relative.end(), '\\', '/');
    const auto file = directory / relative;
    std::size_t size = 0;
    std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_LoadFile(file.string().c_str(), &size), SDL_free);
    if (!bytes) {
        SDL_Log("Could not read %s (%s)", relative.c_str(), SDL_GetError());
        return Result::failed;
    }
    avi::Bytes data(static_cast<const char*>(bytes.get()), size), tag, riff;
    if (!avi::next_chunk(data, tag, riff) || tag != "RIFF" || !riff.starts_with("AVI ")) return Result::failed;
    const auto headers = avi::find_list(riff.substr(4), "hdrl");
    if (!avi::matches_format(headers)) return Result::failed;
    std::optional<CaptionLayer> captions;
    if (flags & 0x2000) {
        // 0x4124c5 continues without captions if the profile is absent.
        if (auto track = MovieCaptions::load(directory / "VIDS.CAP", file)) {
            const int frames = avi::frame_count(headers);
            if (!resources || !palette || frames <= 0) return Result::failed;
            captions.emplace(renderer, *resources, *palette, std::move(*track), frames);
            if (!captions->texture) return Result::failed;
        }
    }
    const auto records = avi::find_list(riff.substr(4), "movi");
    int width, height;
    SDL_RendererLogicalPresentation mode;
    const bool native = flags & 0x40;
    if (records.empty() || !SDL_GetRenderLogicalPresentation(renderer, &width, &height, &mode))
        return Result::failed;
    if (native && !SDL_SetRenderLogicalPresentation(renderer, 320, 240, SDL_LOGICAL_PRESENTATION_LETTERBOX))
        return Result::failed;
    const auto result = clear_buffers(renderer)
        ? play_records(renderer, records, flags, captions ? &*captions : nullptr, observe, invalidate) : Result::failed;
    if (native && !SDL_SetRenderLogicalPresentation(renderer, width, height, mode)) return Result::failed;
    if (!clear_buffers(renderer)) return Result::failed;
    return result;
}

}  // namespace ww1
