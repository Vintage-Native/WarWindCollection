// checks/ww1/check-scenario-world.py runs the same WinMain sequence as
// check-application.py, then closes tips and continues on the game clock.
struct ScenarioFrame {
    Uint64 seats;
    unsigned walk, rng, state, front, back, palette;
};
#include "scenario_world_refs.inc"

constexpr unsigned opening_frames = 165;  // Release, then 164 world timers.
constexpr unsigned scenario_controls = 4;
constexpr unsigned scenario_ends[]{0, 3, 6, 11, 16};
static_assert(std::size(scenario_frames) == std::size(scenarios) * opening_frames +
                                           scenario_ends[scenario_controls]);

int scenario_world(std::ostream& out, MainMenu& menu, unsigned index, unsigned control) {
    auto& m = menu.memory;
    const unsigned first = !control ? index * opening_frames :
        std::size(scenarios) * opening_frames + scenario_ends[control - 1];
    const unsigned count = !control ? opening_frames : scenario_ends[control] - scenario_ends[control - 1];
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    const auto sleep = [](unsigned) {};
    unsigned now = 266, saved = 0;
    menu.world_clock = [&] { return now; };
    menu.save_tips = [&](unsigned value) { ++saved; return value == 1; };
    constexpr unsigned point = 345 | (240 << 16);
    check(menu.pointer(point));
    check(menu.input(0x201, point, sleep));
    check(menu.input(0x202, point, sleep));
    if (control && control < 4) {
        const auto n = std::size(scenario_removals) - (control == 1);
        for (unsigned i = 0; i < n; ++i) menu.remove_unit(scenario_removals[i]);
        m.w32(0x542530, 158, 0);
        m.w8(0x4b2667, control == 2, 0);
    }
    std::vector<Uint8> bytes;
    int failures = 0;
    for (unsigned step = 0; step < count; ++step) {
        const auto& ref = scenario_frames[first + step];
        ObjectiveTrace objectives;
        MainMenu::AiTrace ai;
        menu.objective_trace = &objectives;
        if (index == 3) menu.ai_trace = &ai;
        if (control == 4 && step == 1) loss_command(m, 1);
        if (control && step == 3) {
            check(menu.input(0x202, 280 | (240 << 16), sleep));
        } else if (control || step) {
            now += control && step == 4 ? 62 : 80;
            check(menu.idle(now));
        }
        menu.objective_trace = nullptr;
        menu.ai_trace = nullptr;
        Uint64 seats = 0;
        for (const auto& poll : objectives.polls) seats = (seats << 4) | poll[0];
        unsigned walk = 255;
        for (const auto& call : ai.walks)
            if (call[1] == 1135) walk = call[2];

        constexpr unsigned fields[][2]{
            {0x542530,4}, {0x4b2744,4}, {0x4b2648,5}, {0x4b66e8,8},
            {0x4b274e,6}, {0x4b26ca,2}, {0x4b2667,1}, {0x4b266f,1}, {0x5440dd,1},
            {0x5440e2,4}, {0x4b3ae4,4}, {0x4b33ac,12}, {0x5425a8,4},
            {0x4c2de8,0x1400}, {0x4f1f28,0x12000}, {0x545190,0x480},
            {0x556410,0x480}, {0x545610,0xb400}, {0x57a990,0x4800},
            {0x4b25a4,4}, {0x4b6e84,8}, {0x4b2638,4}, {0x4c2c2d,4}, {0x4c2d57,1}
        };
        constexpr unsigned t = 0x5044a0 + 124 * 1135, u = 0x4ea7a0 + 120 * 222;
        constexpr unsigned unit_fields[][2]{{t,10}, {t+14,26}, {u,4}, {u+12,28}, {u+89,2}};
        bytes.clear();
        const auto append = [&](const auto& ranges) {
            for (const auto& [addr, length] : ranges)
                for (unsigned j = 0; j < length; ++j) bytes.push_back(m.u8(addr + j, 0));
        };
        append(fields);
        if (index == 3) append(unit_fields);
        const auto crc = [](const auto& b) { return SDL_crc32(0, b.data(), b.size()); };
        const auto state = crc(bytes), front = crc(menu.front().pixels), back = crc(menu.back().pixels);
        const bool match = saved == 1 && !menu.movie_pending() && seats == ref.seats && walk == ref.walk &&
                           state == ref.state && menu.rng.state() == ref.rng &&
                           front == ref.front && back == ref.back && crc(menu.palette().entries()) == ref.palette;
        out << (match ? "PASS" : "FAIL") << " scenario world " << index << " control " << control
            << " sample " << step << '\n';
        if (!match) {
            ++failures;
            out << "  seats " << std::hex << seats << " walk " << walk << " rng " << menu.rng.state()
                << " state " << state << " pages " << front << ' ' << back << std::dec << '\n';
        }
    }
    menu.world_clock = {};
    menu.save_tips = {};
    return failures;
}
