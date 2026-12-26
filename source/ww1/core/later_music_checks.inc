// checks/ww1/check-campaign-music.py. The MIDI log contains 64 bytes per MCI call.
struct CampaignMusic {
    unsigned campaign, loss, track;
    struct { unsigned flags; const char* path; } movies[2];
    struct { unsigned commands, opened, crc; } stages[8];
};
constexpr CampaignMusic later_music[]{
#include "later_music_refs.inc"
};
static_assert(std::size(later_music) == 28);

void campaign_music_check(Suite& suite, MainMenu& screen, const CampaignMusic& test,
                          std::span<const std::uint8_t> log) {
    const auto level = campaign_results[test.campaign].level;
    const auto label = "Level " + std::to_string(level) + (test.loss ? " defeat music " : " victory music ");
    auto& m = screen.memory;
    const bool main = test.loss || test.campaign % 10 == 6;
    const auto sample = [&](unsigned index) {
        const auto& ref = test.stages[index];
        const auto calls = m.u32(0x38d110, 0), opened = m.u32(0x4b263c, 0);
        const auto hash = calls <= 72 ? crc32(log.subspan(4, calls * 64)) : 0;
        const bool ok = calls == ref.commands && opened == ref.opened && hash == ref.crc;
        suite.report(label + "stage " + std::to_string(index), ok);
        if (!ok) suite.out << "  commands " << calls << " open " << opened << " hash "
                           << std::hex << hash << '/' << ref.crc << std::dec << '\n';
    };
    sample(0);
    Passage result{};
    if (test.loss) {
        m.w32(0x4b2744, 0, 0);
        m.w32(0x4ba4b4, 1, 0);
        m.w16(0x544192, 0, 0);
        m.w32(0x542530, 159, 0);
        result = screen.idle(80);
        if (!result.unported) result = screen.idle(160);
    } else campaign_result_test(suite, screen, test.campaign);
    sample(1);
    suite.report(label + "statistics", !result.unported && m.u16(0x4b274e, 0) == !main &&
                 m.u16(0x4b2750, 0) == test.loss && m.u16(0x4b2752, 0) == (test.campaign % 10 == 6));
    screen.read_victories = [] { return 0xa5200020u; };
    screen.write_victories = [](unsigned) {};
    const auto sleep = [](unsigned) {};
    const auto press = [&](unsigned msg, unsigned point) {
        if (!result.unported) result = screen.input(msg, point, sleep);
    };
    const auto movie = [&](unsigned index) {
        unsigned calls = 0;
        bool ok = !result.unported && screen.movie_pending();
        if (ok) result = screen.play_mission_movie([&](std::string_view path, unsigned flags) {
            ++calls;
            sample(index ? 6 : 2);
            ok &= path == test.movies[index].path && flags == test.movies[index].flags;
            return MainMenu::MovieResult::finished;
        }, sleep);
        suite.report(label + (index ? "next movie" : "result movie"), ok && !result.unported && calls == 1);
    };
    constexpr auto point = 280 | (240 << 16);
    if (!result.unported) result = screen.pointer(point);
    press(0x100, 13);
    press(0x201, point);
    press(0x202, point);
    movie(0);
    sample(3);
    if (!result.unported) result = screen.idle(m.u32(0x4c29ec, 0) + 160);
    sample(4);
    suite.report(label + "destination", !result.unported && m.u32(0x4b25a4, 0) == (main ? 0x468bf0u : 0x46c06cu));
    if (!main) {
        constexpr unsigned positions[][2] = {{510,420},{510,420},{510,420},{510,420},
            {350,250},{374,270},{374,270},{510,420},{375,270},{265,250},{297,270}};
        for (unsigned i = 0; i < std::size(positions) && !result.unported; ++i) {
            const auto& [x, y] = positions[i];
            const auto xy = x | (y << 16);
            result = screen.pointer(xy);
            if (x == 510 || i == 6) {
                press(0x201, xy);
                press(0x202, xy);
            }
            if (!result.unported) result = screen.idle(400 + 80 * i);
        }
        sample(5);
        constexpr auto yes = 297 | (270 << 16);
        press(0x201, yes);
        press(0x202, yes);
        movie(1);
        if (!result.unported)
            result = screen.enter_game(read_file(suite.data_directory / "SCENARIO/LEVELS.DAT"), 1200, {}, {}, 0);
        sample(7);
        suite.report(label + "next mission", !result.unported && result.value == 1 &&
                     m.u32(0x4b25a4, 0) == 0x41fd58 && m.u32(0x4b66e8, 0) == test.campaign % 10 + 1);
    }
    if (result.unported) suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
    screen.read_victories = {};
    screen.write_victories = {};
}
