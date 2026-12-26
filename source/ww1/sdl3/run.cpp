#include "run.hpp"
#include "data_path.hpp"
// WarWind-SDL3: the SDL3 front end. No game rules here; they live in ww1_core.
//
//   WarWind-SDL3                     open the game window
//   WarWind-SDL3 --verify-diff       run the in-binary regression suite and exit (0 = passed)
//   WarWind-SDL3 --midi-slot N       preview MIDI selection 0 through 11 until quit
//   WarWind-SDL3 --music-track N     preview RES.003 track 0 through 16 until quit
//   WarWind-SDL3 --screenshot FILE   render one frame, save it as a BMP and exit
//
// The installation is read from $WW1_DATA or gamedata near the working directory or executable.
//
#include "core/main_menu.hpp"
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

#include "core/graphics.hpp"
#include "core/resources.hpp"
#include "core/verify.hpp"
#include "verify_movies.hpp"
#include "setup_files.hpp"
#include "setup_dialog.hpp"
#include "movie_player.hpp"
#include "streaming_texture.hpp"
#include "music_stream.hpp"
#include "effects_mixer.hpp"
#include "midi.hpp"
#include <charconv>

namespace {

constexpr int kWidth = 640;  // WW.EXE draws 640x480 (0x41a82c: 0x280 x 0x1e0)
constexpr int kHeight = 480;

// The 8-bit picture and its palette, converted to ARGB8888 for presentation.
std::vector<std::uint32_t> compose(const ww1::MainMenu& menu) {
    const auto& indexed = menu.front().pixels;
    const auto& e = menu.palette().entries();
    std::vector<std::uint32_t> argb(indexed.size());
    for (std::size_t i = 0; i < indexed.size(); ++i) {
        const std::size_t c = 4 * indexed[i];
        argb[i] = 0xff000000U | std::uint32_t{e[c]} << 16 | std::uint32_t{e[c + 1]} << 8 | e[c + 2];
    }
    return argb;
}

// The original registry value is a four-byte DWORD. Keep it outside the installation.
std::filesystem::path setting_path(const char* name) {
    char* base = SDL_GetPrefPath("Strategic Simulations", "War Wind");
    if (!base) return {};
    const auto path = std::filesystem::path(base) / name;
    SDL_free(base);
    return path;
}

std::optional<unsigned> load_setting(const char* name) {
    std::ifstream input(setting_path(name), std::ios::binary);
    Uint32 word;
    if (!input.read(reinterpret_cast<char*>(&word), sizeof word)) return std::nullopt;
    return SDL_Swap32LE(word);
}

bool save_setting(const char* name, unsigned value) {
    const Uint32 word = SDL_Swap32LE(value);
    std::ofstream output(setting_path(name), std::ios::binary);
    output.write(reinterpret_cast<const char*>(&word), sizeof word);
    output.close();
    return output.good();
}

// Map the DOS capture root to the game's writable per-user directory.
struct CaptureFiles final : ww1::CaptureIO {
    std::FILE* file = nullptr;
    bool exists(const char* name) override {
        std::error_code error;
        return std::filesystem::exists(setting_path(name), error);
    }
    bool open(const char* name) override {
        const auto path = setting_path(name);
#ifdef _WIN32
        file = _wfopen(path.c_str(), L"wbx");
#else
        file = std::fopen(path.c_str(), "wbx");
#endif
        if (!file) SDL_Log("Cannot create %s", name);
        return file != nullptr;
    }
    void write(std::span<const std::uint8_t> bytes) override {
        if (std::fwrite(bytes.data(), 1, bytes.size(), file) != bytes.size())
            SDL_Log("Cannot write screen capture");
    }
    void close() override {
        if (std::fclose(file)) SDL_Log("Cannot close screen capture");
        file = nullptr;
    }
};

unsigned virtual_key(SDL_Keycode key) {
    if (key >= SDLK_F1 && key <= SDLK_F12) return 0x70 + key - SDLK_F1;
    if (key >= SDLK_A && key <= SDLK_Z) return 'A' + key - SDLK_A;
    if (key >= SDLK_0 && key <= SDLK_9) return key;
    switch (key) {
    case SDLK_LEFT: return 0x25;
    case SDLK_UP: return 0x26;
    case SDLK_RIGHT: return 0x27;
    case SDLK_DOWN: return 0x28;
    case SDLK_HOME: return 0x24;
    case SDLK_END: return 0x23;
    case SDLK_ESCAPE: return 0x1b;
    case SDLK_BACKSPACE: return 8;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return 0x10;
    case SDLK_LCTRL: case SDLK_RCTRL: return 0x11;
    case SDLK_LALT: case SDLK_RALT: return 0x12;
    case SDLK_RETURN: case SDLK_KP_ENTER: return 13;
    case SDLK_TAB: return 9;
    case SDLK_SPACE: return 32;
    case ';': return 0xba;
    case '=': return 0xbb;
    case ',': return 0xbc;
    case '-': return 0xbd;
    case '.': return 0xbe;
    case '/': return 0xbf;
    case '`': return 0xc0;
    case '[': return 0xdb;
    case '\\': return 0xdc;
    case ']': return 0xdd;
    case 39: return 0xde;
    default: return 0;
    }
}

// SDL can deliver the native dialog result on a different thread. Keep its
// properties and filters alive while the original modal handler is suspended.
std::string choose_game_file(SDL_Window* window, const std::filesystem::path& root,
                             const ww1::MainMenu::FileDialog& dialog, ww1::GameMusic& music) {
    struct Result {
        std::atomic<bool> ready{false};
        std::string path;
    } result;
    const auto callback = [](void* userdata, const char* const* files, int) {
        auto& output = *static_cast<Result*>(userdata);
        if (!files) SDL_Log("Game file dialog failed: %s", SDL_GetError());
        else if (*files) output.path = *files;
        output.ready.store(true);
    };
    std::vector<SDL_DialogFileFilter> filters;
    for (std::size_t i = 0; i < dialog.filters.size() && dialog.filters[i];) {
        const auto label = dialog.filters.c_str() + i;
        i += std::strlen(label) + 1;
        if (i >= dialog.filters.size()) break;
        const auto pattern = dialog.filters.c_str() + i;
        i += std::strlen(pattern) + 1;
        if (std::strncmp(pattern, "*.", 2) == 0) filters.push_back({label, pattern + 2});
    }
    auto folder = dialog.directory;
    std::replace(folder.begin(), folder.end(), '\\', '/');
    const auto location = (root / folder).string();
    const auto props = SDL_CreateProperties();
    if (!props) return {};
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window);
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, dialog.title.c_str());
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, location.c_str());
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, filters.data());
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, filters.size());
    SDL_ShowCursor();
    SDL_ShowFileDialogWithProperties(dialog.save ? SDL_FILEDIALOG_SAVEFILE : SDL_FILEDIALOG_OPENFILE,
                                     callback, &result, props);
    ww1::Passage playback{};
    while (!result.ready.load()) {
        SDL_PumpEvents();
        if (!playback.unported) playback = music.poll();
        SDL_Delay(10);
    }
    SDL_HideCursor();
    SDL_DestroyProperties(props);
    if (playback.unported) throw ww1::Unmapped{playback.unported};
    if (dialog.save && !result.path.empty() && !std::filesystem::path(result.path).has_extension()) {
        result.path += "." + dialog.extension;
        // The native overwrite prompt only covered the unsuffixed name.
        std::error_code error;
        if (std::filesystem::exists(result.path, error)) {
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"}, {0, 1, "Replace"}
            };
            const auto message = "Replace " + result.path + "?";
            const SDL_MessageBoxData question{SDL_MESSAGEBOX_WARNING, window, dialog.title.c_str(),
                                               message.c_str(), 2, buttons, nullptr};
            int choice = 0;
            if (!SDL_ShowMessageBox(&question, &choice) || choice != 1) return {};
        }
        if (error) return {};
    }
    return result.path;
}

int run_menu(SDL_Renderer* renderer, ww1::StreamingTexture texture, const char* screenshot,
             const std::filesystem::path& directory) {
    const auto exe = ww1::ExeImage::load(directory.parent_path() / "WW.EXE");
    const auto resources = ww1::Resources::open(directory);
    if (!exe || resources.entry(0x80040005).empty() || resources.entry(0x80010001).empty() ||
        resources.entry(0x8000025e).empty()) {
        std::cerr << "Missing menu data or WW.EXE. Set WW1_DATA to the installation directory.\n";
        return 1;
    }
    ww1::GameMusic music(directory);
    ww1::EffectsMixer effects;
    CaptureFiles captures;
    ww1::MainMenu menu(resources, *exe, nullptr, &music.midi);
    if (const auto mounted = music.attach(menu, resources); mounted.unported) {
        SDL_Log("Music archive setup stopped at 0x%x", mounted.unported);
        return 1;
    }
    if (effects.device() && resources.is_open(2)) {
        menu.effects = &effects;
        menu.primary = &effects;
        menu.memory.w32(0x4b2600, effects.device(), 0x415586);
    }
    menu.capture_io = &captures;
    menu.choose_file = [&](const ww1::MainMenu::FileDialog& dialog) {
        return choose_game_file(SDL_GetRenderWindow(renderer), directory.parent_path(), dialog, music);
    };
    menu.open_save = [](const std::string& path) -> ww1::MainMenu::SaveSink {
        auto* io = SDL_IOFromFile(path.c_str(), "wb");
        if (!io) return {};
        return [file = std::shared_ptr<SDL_IOStream>(io, SDL_CloseIO)](std::span<const std::uint8_t> bytes) {
            return SDL_WriteIO(file.get(), bytes.data(), bytes.size());
        };
    };
    menu.read_game = [](const std::string& path) -> std::optional<std::vector<std::uint8_t>> {
        std::size_t size = 0;
        auto* data = static_cast<std::uint8_t*>(SDL_LoadFile(path.c_str(), &size));
        if (!data) return std::nullopt;
        std::vector<std::uint8_t> bytes(data, data + size);
        SDL_free(data);
        return bytes;
    };
    menu.read_credits = [&] { return menu.read_game((directory / "CREDITS.TXT").string()); };
    menu.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 6, "Yes"}, {0, 7, "No"}
        };
        SDL_MessageBoxData box{};
        box.flags = style == 0x14 ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION;
        box.window = SDL_GetRenderWindow(renderer);
        box.title = title.c_str();
        box.message = body.c_str();
        box.numbuttons = 2;
        box.buttons = buttons;
        int answer = 0;
        SDL_ShowCursor();
        const bool shown = SDL_ShowMessageBox(&box, &answer);
        SDL_HideCursor();
        if (!shown) throw ww1::Unmapped{0x41040c};
        return static_cast<unsigned>(answer);
    };
    menu.load_pump = SDL_PumpEvents;
    bool close_pending = false;
    menu.post_close = [&] { close_pending = true; };
    menu.save_tips = [](unsigned value) { return save_setting("tips", value); };
    menu.read_setting = [](const char* name, unsigned fallback) {
        return load_setting(name).value_or(fallback);
    };
    menu.write_setting = [](const char* name, unsigned value) {
        if (!save_setting(name, value)) SDL_Log("Cannot save %s", name);
    };
    menu.read_tips = [] { return load_setting("tips").value_or(1); };
    if (screenshot) menu.load_settings();
    menu.read_victories = [] { return load_setting("Scenario Victories").value_or(0); };
    menu.write_victories = [](unsigned value) {
        if (!save_setting("Scenario Victories", value)) SDL_Log("Cannot save Scenario Victories");
    };
    SDL_HideCursor();
    const auto invalidate = [&] { texture.reset(); };
    const auto play = [&](std::string_view path, unsigned flags) {
        return ww1::play_movie(renderer, directory, path, flags, {}, &resources, &menu.palette(), invalidate);
    };
    // --screenshot always captures the first still menu frame.
    auto result = screenshot ? menu.enter() : menu.launch();
    if (!result.unported && menu.movie_pending()) {
        result = menu.play_mission_movie(play, SDL_Delay);
        if (!result.unported && !result.value) return 0;
    }
    int status = 0;
    auto start = SDL_GetTicks();
    menu.restore_clock = [&](unsigned now) { start = SDL_GetTicks() - now; };
    menu.world_clock = [&start] { return static_cast<Uint32>(SDL_GetTicks() - start); };
    const auto restore_display = [&] {
        if (!SDL_SetRenderLogicalPresentation(renderer, kWidth, kHeight,
                                              SDL_LOGICAL_PRESENTATION_LETTERBOX)) return false;
        texture = ww1::streaming_texture(renderer, SDL_PIXELFORMAT_ARGB8888, kWidth, kHeight);
        return bool(texture);
    };
    const auto render_menu = [&](bool reset = false) {
        if (reset) invalidate();
        if (!texture && !restore_display()) return false;
        const auto pixels = compose(menu);
        if (!SDL_UpdateTexture(texture.get(), nullptr, pixels.data(), kWidth * 4)) {
            SDL_Log("Menu texture update failed %s", SDL_GetError());
            return false;
        }
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (!SDL_RenderTexture(renderer, texture.get(), nullptr, nullptr)) {
            std::cerr << "Startup picture: " << SDL_GetError() << '\n';
            return false;
        }
        return true;
    };
    menu.run_setup = [&](ww1::Heap& heap) {
        return ww1::run_setup_dialog(renderer, render_menu, menu, heap, resources, *exe, music, directory,
                                     setting_path("NetSetup Player Name").parent_path());
    };
    menu.sequence_present = [&] {
        SDL_PumpEvents();
        if (!render_menu() || !SDL_RenderPresent(renderer)) status = 1;
    };
    const auto game_keys = []() -> std::array<bool, 4> {
        const auto* keys = SDL_GetKeyboardState(nullptr);
        return {keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL],
                keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT],
                keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT], keys[SDL_SCANCODE_SPACE]};
    };
    const auto main_window = SDL_GetWindowID(SDL_GetRenderWindow(renderer));
    bool first = true;
    while (!result.unported) {
        SDL_Event event;
        while (!first && !result.unported && SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) return 0;
            if (event.type == SDL_EVENT_RENDER_DEVICE_RESET || event.type == SDL_EVENT_RENDER_DEVICE_LOST) {
                if (event.render.windowID && event.render.windowID != main_window) continue;
                if (event.type == SDL_EVENT_RENDER_DEVICE_LOST || !restore_display()) return 1;
                continue;
            }
            if ((event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) &&
                event.window.windowID == main_window) {
                const auto now = static_cast<Uint32>((SDL_GetTicks() - start) / 20 * 20);
                result = menu.window_focus(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED, now);
            } else if (event.type == SDL_EVENT_MOUSE_MOTION && SDL_ConvertEventToRenderCoordinates(renderer, &event)) {
                const auto x = static_cast<Uint16>(static_cast<int>(event.motion.x));
                const auto y = static_cast<Uint16>(static_cast<int>(event.motion.y));
                result = menu.pointer(x | Uint32{y} << 16);
            } else if (music.accepts(event)) {
                result = music.notify(menu.memory, event);
            } else if (event.type == SDL_EVENT_KEY_DOWN) {
                const auto key = event.key.key;
                const auto vk = virtual_key(key);
                result = menu.input(0x100, vk, SDL_Delay, game_keys());
            } else if (event.type == SDL_EVENT_KEY_UP && menu.in_game() &&
                       (event.key.key == '[' || event.key.key == ']')) {
                result = menu.input(0x101, virtual_key(event.key.key), SDL_Delay, game_keys());
            } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                       (event.button.button == SDL_BUTTON_LEFT ||
                        (event.button.button == SDL_BUTTON_RIGHT && (menu.in_briefing() || menu.in_game()))) &&
                       SDL_ConvertEventToRenderCoordinates(renderer, &event)) {
                const auto x = static_cast<Uint16>(static_cast<int>(event.button.x));
                const auto y = static_cast<Uint16>(static_cast<int>(event.button.y));
                const unsigned down = event.button.button == SDL_BUTTON_RIGHT ? 0x204 : 0x201;
                result = menu.input(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? down : down + 1,
                                    x | Uint32{y} << 16, SDL_Delay, game_keys());
            }
            if (close_pending && !result.value && !result.unported) return 0;
            if (close_pending) break;
            if (menu.movie_pending() || menu.restart_pending() || menu.scenario_pending()) {
                if (menu.movie_pending()) {
                    const bool starts_game = menu.movie_starts_game();
                    result = menu.play_mission_movie(play, SDL_Delay);
                    if (!result.unported && !result.value) return 0;
                    if (!result.unported && !starts_game) break;
                }
                if (!result.unported) {
                    std::ifstream file(directory / "SCENARIO/LEVELS.DAT", std::ios::binary);
                    if (!file) {
                        SDL_Log("Cannot open SCENARIO/LEVELS.DAT");
                        return 1;
                    }
                    std::vector<std::uint8_t> levels(std::istreambuf_iterator<char>{file}, {});
                    SDL_PumpEvents();
                    result = menu.enter_game(levels, static_cast<Uint32>((SDL_GetTicks() - start) / 20 * 20),
                                             game_keys(), SDL_PumpEvents, load_setting("tips"));
                    if (!result.unported && !result.value) return 0;
                    break;
                }
            }
        }
        if (result.unported) break;
        if (!close_pending) {
            if (!menu.window_active()) {
                // 0x415780 leaves the next message in the queue. The clock keeps running.
                if (!SDL_WaitEvent(nullptr)) {
                    SDL_Log("Window event wait failed: %s", SDL_GetError());
                    return 1;
                }
                continue;
            }
            result = music.poll();
            if (result.unported) break;
            const auto elapsed = SDL_GetTicks() - start;
            result = menu.idle(first ? 0 : static_cast<Uint32>(elapsed / 20 * 20), game_keys());
            if (close_pending && !result.value && !result.unported) return 0;
            if (!result.unported && menu.in_movie_replay() && menu.movie_pending()) {
                result = menu.play_mission_movie(play, SDL_Delay);
                if (!result.unported && !result.value) return 0;
            }
        }
        first = false;
        if (result.unported) break;
        if (status || !render_menu()) return 1;
        if (screenshot) {
            SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
            if (!shot || !SDL_SaveBMP(shot, screenshot)) {
                std::cerr << "screenshot: " << SDL_GetError() << '\n';
                status = 1;
            }
            SDL_DestroySurface(shot);
            break;
        }
        SDL_RenderPresent(renderer);
        if (close_pending) return 0;
        SDL_Delay(20);
    }
    if (result.unported) {
        SDL_Log("Unported game call at 0x%x", result.unported);
        return 1;
    }
    return status;
}

int run_window(const char* screenshot, const std::filesystem::path& directory) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "SDL_Init: " << SDL_GetError() << '\n';
        return 1;
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("War Wind", kWidth, kHeight, SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        std::cerr << "SDL_CreateWindowAndRenderer: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }
    auto texture = ww1::streaming_texture(renderer, SDL_PIXELFORMAT_ARGB8888, kWidth, kHeight);
    if (!texture || !SDL_SetRenderLogicalPresentation(renderer, kWidth, kHeight,
                                                        SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        std::cerr << "Startup texture: " << SDL_GetError() << '\n';
        texture.reset();
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) SDL_Log("Audio unavailable %s", SDL_GetError());
    const int status = run_menu(renderer, std::move(texture), screenshot, directory);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}

}  // namespace

int ww1::run(int argc, char** argv) {
    const auto root = find_game_data_path(argc, argv);
    if (!root || !is_valid_game_data_dir(*root)) {
        std::cerr << "War Wind installation missing. Pass --data <folder> or set WW1_DATA.\n";
        return 1;
    }
    const auto directory = *root / "Data";
    const char* screenshot = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0) { ++i; continue; }
        if (std::strcmp(argv[i], "--verify-diff") == 0) {
            int failures = ww1::run_verify_diff(std::cout, directory);
            failures += ww1::verify_setup_files(std::cout, directory);
            failures += ww1::verify_setup_dialog(std::cout, directory);
            failures += ww1::verify_application(std::cout, directory);
            failures += ww1::verify_midi(std::cout, directory);
            failures += ww1::verify_music(std::cout, directory);
            failures += ww1::verify_effects(std::cout, directory);
            failures += ww1::verify_movies(std::cout, directory);
            std::cout << (failures ? "verify-diff: FAILED (" : "verify-diff: passed (") << failures
                      << " failures)\n";
            return failures == 0 ? 0 : 1;
        }
        const bool midi = std::strcmp(argv[i], "--midi-slot") == 0;
        if (midi || std::strcmp(argv[i], "--music-track") == 0) {
            if (++i == argc) return 1;
            unsigned track = 0;
            const auto end = argv[i] + std::strlen(argv[i]);
            const auto parsed = std::from_chars(argv[i], end, track);
            if (parsed.ec != std::errc{} || parsed.ptr != end) return 1;
            if (midi) return ww1::preview_midi(directory, track);
            return ww1::preview_music(directory, track);
        }
        if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) screenshot = argv[++i];
    }
    return run_window(screenshot, directory);
}
