#include "core/exe.hpp"
#include "core/main_menu.hpp"
#include "effects_mixer.hpp"
#include "music_stream.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>

namespace ww1 {
namespace {

struct LaunchSample {
    unsigned index, stage, state, front, back, palette, audio;
};

constexpr LaunchSample samples[]{
#include "application_refs.inc"
};

// Sound mode, campaign and requested mission track in check-application.py.
constexpr struct { unsigned mode, side, track; } launches[]{
    {0,0,5}, {1,0,5}, {2,0,5}, {3,0,5}, {4,0,5}, {5,0,5},
    {0,1,6}, {4,1,6}, {0,2,7}, {4,2,7}, {0,3,8}, {4,3,8}
};
static_assert(std::size(samples) == 6 * std::size(launches));

constexpr LaunchSample scenario_samples[]{
#include "scenario_start_refs.inc"
};

constexpr struct { unsigned side, mask, saved; } scenarios[]{
    {0,0,1}, {1,0,1}, {2,0,1}, {3,0,1}, {0,1,3}, {0,3,7}
};
static_assert(std::size(scenario_samples) == 7 * std::size(scenarios));

#include "scenario_world_checks.inc"

constexpr struct { unsigned length, played, crc; } menu_loop{
#include "menu_loop_refs.inc"
};

// Start observing time after SDL first accepts samples, as in the
// standalone PCM check. The original posts one event on the last read
// and seeks back while samples from the preceding play are still queued.
bool complete_menu_song(std::ostream& out, Memory& m, GameMusic& music, std::span<Uint8> capture) {
    const auto deadline = SDL_GetTicks() + 120000;
    const auto handle = m.u32(0x4c2d74, 0);
    if (!handle || m.u32(0x4c2d8c, 0) != menu_loop.length) return false;
    while (!music.digital->play_cursor(handle)) {
        if (SDL_GetTicks() >= deadline) return false;
        SDL_Delay(1);
    }
    unsigned loops = 0;
    while (!music.digital->captured()) {
        if (SDL_GetTicks() >= deadline) return false;
        if (const auto result = music.poll(); result.unported) throw Unmapped{result.unported};
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (!music.accepts(event)) continue;
            if (event.user.code != 0x1500 || event.type != music.digital->event_type() ||
                reinterpret_cast<std::uintptr_t>(event.user.data2) != 0x8003000a ||
                m.u32(0x4c2d9c, 0) != menu_loop.played - 8192) return false;
            if (const auto result = music.notify(m, event); result.unported) throw Unmapped{result.unported};
            if (m.u32(0x4c2d9c, 0) || m.u32(0x4c2d74, 0) != handle) return false;
            ++loops;
        }
        SDL_Delay(5);
    }
    const auto crc = SDL_crc32(0, capture.data(), capture.size());
    if (crc != menu_loop.crc || loops != 1)
        out << "  Menu PCM " << std::hex << crc << std::dec << " completions " << loops << '\n';
    return crc == menu_loop.crc && loops == 1;
}

// Record the song-open flag and the command before each MCI call returns.
struct CommandLog final : MidiIO {
    const Memory* memory = nullptr;
    std::vector<Uint8> records;
    std::string data_directory() override { return "C:\\Data"; }
    unsigned send(const std::string& command, unsigned) override {
        const auto open = memory->u32(0x4b263c, 0);
        for (unsigned i = 0; i < 4; ++i) records.push_back(open >> (8*i));
        const auto offset = records.size();
        records.resize(offset + 48);
        std::copy_n(command.begin(), std::min<std::size_t>(command.size(), 48), records.begin() + offset);
        return 0;
    }
};

struct LaunchDevice final : PrimaryAudio {
    EffectsMixer output;
    unsigned mode = 0;
    std::vector<unsigned> calls;
    int level(unsigned priority) override {
        calls.push_back(0x1800 + priority);
        return mode == 2 ? -1 : output.level(priority);
    }
    int create_primary(unsigned& handle) override {
        calls.push_back(12);
        return output.create_primary(handle);
    }
    int format(unsigned rate, unsigned bits, unsigned channels) override {
        calls.insert(calls.end(), {0x38,rate,bits,channels});
        return mode == 5 ? -1 : output.format(rate,bits,channels);
    }
    int start_primary() override { calls.push_back(0x30); return output.start_primary(); }
    void stop_primary() override { calls.push_back(0x48); output.stop_primary(); }
    void close_device() override { calls.push_back(8); output.close_device(); }
};

int launch_case(std::ostream& out, const std::filesystem::path& directory, const ExeImage& exe,
                const Resources& resources, std::span<const Uint8> levels, unsigned index, bool scenario,
                unsigned control) {
    const auto& launch = launches[scenario ? 0 : index];
    const auto& route = scenarios[scenario ? index : 0];
    const unsigned mode = scenario ? 3 : launch.mode;
    const unsigned side = scenario ? route.side : launch.side;
    const bool loop_menu = !scenario && index == 0;
    CommandLog midi;
    LaunchDevice device;
    device.mode = mode;
    MainMenu menu(resources, exe, nullptr, &midi);
    // The SDL callback retains its span until playback ends, including
    // on an early return from a failed comparison.
    std::vector<Uint8> capture;
    GameMusic music(directory);
    auto& m = menu.memory;
    midi.memory = &m;
    bool ok = true;
    const auto check = [&](Passage p) {
        if (p.unported) throw Unmapped{p.unported};
        return p.value;
    };
    if (mode == 4) check(music.attach(menu, Resources{}));
    else check(music.attach(menu, resources));
    if (loop_menu && music.digital) {
        capture.resize(menu_loop.played);
        music.digital->capture(capture);
    }
    if (mode != 1) {
        menu.primary = &device;
        menu.effects = &device.output;
        m.w32(0x4b2600, device.output.device(), 0x415586);
    }
    menu.read_setting = [&](std::string_view key, unsigned fallback) {
        if (scenario && key == "Built In Scenarios") return route.mask;
        return mode == 3 && key == "Music Status" ? 0u : fallback;
    };
    unsigned writes = 0, waits = 0, movies = 0;
    menu.write_setting = [&](std::string_view key, unsigned value) {
        if (scenario) ok &= key == "Built In Scenarios" && value == route.saved;
        else ok &= key == "Cinematic Subtitles" && value == 1;
        ++writes;
    };
    const auto sleep = [&](unsigned delay) { ok &= delay == 20; ++waits; };
    const auto play = [&](std::string_view name, unsigned) {
        constexpr std::string_view missions[]{"VIDS\\TH\\TH1MS.AVI", "VIDS\\OB\\OB1MS.AVI",
                                              "VIDS\\EA\\EA1MS.AVI", "VIDS\\SH\\SH1MS.AVI"};
        const std::string_view clips[]{"VIDS\\OPEN\\LOGOS.AVI","VIDS\\OPEN\\WWOPEN.AVI",missions[side]};
        ok &= movies < std::size(clips) && clips[movies] == name && !m.u32(0x4c2d74, 0);
        ++movies;
        return movies < 3 ? MainMenu::MovieResult::skipped : MainMenu::MovieResult::finished;
    };
    const auto click = [&](unsigned x, unsigned y) {
        const auto point = x | (y << 16);
        check(menu.pointer(point));
        check(menu.input(0x201, point, sleep));
        check(menu.input(0x202, point, sleep));
    };
    int failures = 0;
    MainMenu::AiTrace first_tick;
    const auto compare = [&](unsigned stage) {
        const auto& wanted = scenario ? scenario_samples[7 * index + stage] : samples[6 * index + stage];
        constexpr unsigned fields[][2] = {
            {0x4b25a4,4}, {0x4b6e84,8}, {0x4b6e98,8}, {0x4c2950,4}, {0x4c2c24,1}, {0x4c2d57,1},
            {0x4b2638,4}, {0x4b76b8,1}, {0x4b76ba,1}, {0x5e1da0,8}, {0x4b2728,1},
            {0x4b76b0,11}, {0x4b26a0,40}, {0x4b6e90,8}, {0x4c2bec,8}, {0x4c2bfc,4},
            {0x4b2744,4}, {0x4b6ea4,1}, {0x4b263c,4}, {0x4c2d8c,33}
        };
        constexpr unsigned scenario_fields[][2] = {
            {0x4b66e8,8}, {0x4b7704,4}, {0x4b6f18,4}, {0x4b74b8,24}, {0x4b342c,3},
            {0x544122,1}, {0x4b2648,4}, {0x4b6f1c,1}
        };
        std::vector<Uint8> bytes;
        const auto append = [&](const auto& ranges) {
            for (const auto& [address, size] : ranges)
                for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(fields);
        if (scenario) append(scenario_fields);
        else bytes.insert(bytes.end(), midi.records.begin(), midi.records.end());
        if (scenario && stage == 6) {
            // Player 3's construction requests, worker assignment and the
            // profile 2 eligibility calls are visible on the first tips frame.
            constexpr unsigned tick_fields[][2] = {
                {0x542530,4}, {0x5440dd,1}, {0x556980,9}, {0x4b2744,4},
                {0x59dd82,8}, {0x59de03,11}, {0x521d60,32}
            };
            append(tick_fields);
            for (const auto& call : first_tick.tier5_tests)
                for (const unsigned word : call)
                    for (unsigned i = 0; i < 4; ++i) bytes.push_back(word >> (8*i));
        }
        const auto crc = [](const auto& data) { return SDL_crc32(0, data.data(), data.size()); };
        const auto state = crc(bytes), front = crc(menu.front().pixels), back = crc(menu.back().pixels);
        const auto palette = crc(menu.palette().entries());
        // An unmounted archive leaves the probe's 96 KiB buffer untouched.
        static constexpr std::array<Uint8, 0x18000> silence{};
        const auto audio = music.digital ? crc(music.digital->staging()) : crc(silence);
        const bool match = ok && wanted.index == index && wanted.stage == stage && wanted.state == state &&
                           wanted.front == front && wanted.back == back && wanted.palette == palette &&
                           wanted.audio == audio;
        if (!match) {
            ++failures;
            out << "  sequence " << ok << " clips " << movies << " waits " << waits << " state "
                << std::hex << state << " pages " << front << ' ' << back << " palette " << palette
                << " audio " << audio << std::dec << '\n';
        }
        if (!control || !match) {
            out << (match ? "PASS" : "FAIL") << (scenario ? " scenario start " : " application ")
                << index << " stage " << stage;
            if (control) out << " control " << control;
            out << '\n';
        }
    };
    check(menu.launch());
    check(menu.play_mission_movie(play, sleep));
    std::vector<unsigned> expected;
    if (mode != 1) expected.push_back(0x1801);
    if (mode == 2) expected.push_back(8);
    else if (mode != 1) {
        expected.insert(expected.end(), {0x1802,12,0x38,22050,16,1});
        if (mode == 5) expected.insert(expected.end(), {0x48,0x1801});
        expected.push_back(0x30);
    }
    ok &= movies == 2 && waits == 2 && device.calls == expected && writes == (mode == 1 || mode == 2);
    compare(0);
    check(menu.idle(0));
    compare(1);
    if (loop_menu) {
        const bool looped = music.digital && complete_menu_song(out, m, music, capture);
        out << (looped ? "PASS" : "FAIL") << " application menu song through first repeated block\n";
        failures += !looped;
    }
    check(menu.input(0x100, 0x70 + side, sleep));
    check(menu.idle(62));
    compare(2);
    if (scenario) click(501,126);
    else click(375,420);
    check(menu.idle(124));
    compare(3);
    if (!scenario) click(530,420);
    check(menu.idle(186));
    compare(4);
    if (!scenario) m.w8(0x4b76b4, launch.track, 0);
    click(530,420);
    if (scenario) ok &= menu.scenario_pending() && !menu.movie_pending() && writes == 1;
    else check(menu.play_mission_movie(play, sleep));
    check(menu.enter_game(levels, 186, {}, {}));
    ok &= !menu.scenario_pending() && movies == (scenario ? 2u : 3u) && waits == (scenario ? 3u : 5u) &&
          midi.records.size() == (mode == 4 ? 10u * 52 : 0u);
    compare(5);
    if (scenario) {
        menu.ai_trace = &first_tick;
        check(menu.idle(266));
        menu.ai_trace = nullptr;
        compare(6);
        failures += scenario_world(out, menu, index, control);
    }
    return failures;
}
}  // namespace

int verify_application(std::ostream& out, const std::filesystem::path& directory) {
    const auto exe = ExeImage::load(directory.parent_path() / "WW.EXE");
    std::ifstream file(directory / "SCENARIO/LEVELS.DAT", std::ios::binary);
    const auto resources = Resources::open(directory);
    if (!exe || !file || !resources.is_open(0) || !resources.is_open(1) || !resources.is_open(2) ||
        !resources.is_open(4)) {
        out << "SKIP application, missing installation\n";
        return 0;
    }
    std::vector<Uint8> levels(std::istreambuf_iterator<char>{file}, {});
    if (!SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE) ||
        !SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        out << "FAIL application audio " << SDL_GetError() << '\n';
        return 1;
    }
    int failures = 0;
    const auto run = [&](unsigned index, bool scenario, unsigned control = 0) {
        if ((scenario || launches[index].mode != 4) && !resources.is_open(3)) {
            out << "SKIP application " << index << ", missing RES.003\n";
            return;
        }
        try {
            failures += launch_case(out, directory, *exe, resources, levels, index, scenario, control);
        } catch (const Unmapped& u) {
            out << (scenario ? "FAIL scenario start " : "FAIL application ") << index
                << " stopped at 0x" << std::hex << u.address << std::dec << '\n';
            ++failures;
        }
    };
    for (unsigned i = 0; i < std::size(launches); ++i) run(i, false);
    for (unsigned i = 0; i < std::size(scenarios); ++i) run(i, true);
    for (unsigned control = 1; control <= scenario_controls; ++control) run(0, true, control);
    SDL_QuitSubSystem(SDL_INIT_AUDIO | SDL_INIT_EVENTS);
    return failures;
}

}  // namespace ww1
