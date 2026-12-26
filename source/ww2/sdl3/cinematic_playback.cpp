#include "sdl3/cinematic_playback.hpp"

#include <iostream>

namespace ww2 {

bool play_cinematic(const std::filesystem::path& path, WarWindEngine& engine,
                    SDL_Texture* texture, SDL_Renderer* renderer, std::vector<uint8_t>& rgba,
                    AppFrontend* frontend) {
    auto player = SmackerPlayer::open(path, engine.audio.output_rate());
    if (!player || !player->advance()) {
        std::cerr << "cinematic: cannot play " << path.string() << "\n";
        return true;
    }
    if (frontend) SDL_SetRenderLogicalPresentation(renderer, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    auto previous_track = engine.audio.music_track();
    engine.audio.stop_music();
    engine.audio.start_stream();
    engine.audio.append_stream(player->take_audio());

    SmkSubtitles subtitles;
    if (engine.cinematic_subtitles) {
        auto cap_data = read_file_bytes(engine.data_dir / "VIDS.CAP");
        if (!cap_data) cap_data = read_file_bytes(engine.data_dir / "VIDS" / "VIDS.CAP");
        if (cap_data) subtitles = SmkSubtitles::parse(*cap_data, path.filename().string());
    }
    std::vector<uint8_t> sub_font = subtitles.entries.empty() ? std::vector<uint8_t>{}
                                                              : engine.screen_font(SmkSubtitles::kFontResID);
    Canvas8 sub_surface(640, 480);
    bool keep_running = true;
    bool playing = true;
    SDL_Event event{};
    uint64_t start = SDL_GetTicks();
    int32_t shown = -1;

    while (playing) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                keep_running = false;
                playing = false;
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                const bool dismiss = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT;
                if (frontend) frontend->cinematic_mouse(event.button, playing && dismiss);
                if (dismiss) playing = false;
            }
        }
        if (!playing) break;
        double elapsed_ms = static_cast<double>(SDL_GetTicks() - start);
        int32_t due = static_cast<int32_t>(elapsed_ms * 1000.0 / player->micros_per_frame());
        while (player->frame_index() < due) {
            if (!player->advance()) { playing = false; break; }
            engine.audio.append_stream(player->take_audio());
        }
        if (player->frame_index() != shown) {
            shown = player->frame_index();
            player->write_rgba(rgba);
            if (!sub_font.empty()) {
                if (auto str_id = subtitles.active_string_id(shown + 1)) {
                    auto bytes = engine.screen_string(*str_id);
                    sub_surface.clear(0);
                    bool hang = false;
                    std::pair<int32_t, int32_t> pen{SmkSubtitles::kWrapX, SmkSubtitles::kWrapY};
                    (void)ScreenLayout::wrap(
                        bytes, 0, 0x63, 1,
                        SmkSubtitles::kWrapX, SmkSubtitles::kWrapY,
                        SmkSubtitles::kWrapLineHeight, SmkSubtitles::kWrapWidth,
                        [&](uint8_t ch) { return Canvas8::glyph_advance(ch, sub_font); },
                        hang,
                        [&](const TextDraw& t) {
                            if (t.kind == TextDraw::Kind::Cursor) {
                                pen = {t.a, t.b};
                            } else {
                                std::vector<uint8_t> out;
                                int32_t i = t.a, n = t.b;
                                while (n != 0 && i >= 0 && static_cast<size_t>(i) < bytes.size() && bytes[static_cast<size_t>(i)] != 0) {
                                    out.push_back(bytes[static_cast<size_t>(i)]);
                                    ++i;
                                    n = wrap_sub(n, 1);
                                }
                                pen.first = sub_surface.draw_bytes(out, sub_font, pen.first, pen.second);
                            }
                        });
                    const auto& pal = engine.main_palette.rgb;
                    for (size_t px = 0; px < 640u * 480u; ++px) {
                        size_t idx = sub_surface.pixels[px];
                        if (idx != 0) {
                            rgba[px * 4 + 0] = pal[idx * 3 + 0];
                            rgba[px * 4 + 1] = pal[idx * 3 + 1];
                            rgba[px * 4 + 2] = pal[idx * 3 + 2];
                            rgba[px * 4 + 3] = 255;
                        }
                    }
                }
            }
            SDL_UpdateTexture(texture, nullptr, rgba.data(), 640 * 4);
            SDL_RenderClear(renderer);
            SDL_RenderTexture(renderer, texture, nullptr, nullptr);
            SDL_RenderPresent(renderer);
        }
        if (!playing) break;
        SDL_Delay(4);
    }
    engine.audio.stop_stream();
    engine.audio.play_music(previous_track ? *previous_track : MovementWorld::kMenuMusicTrack);
    return keep_running;
}

} // namespace ww2
