// checks/ww1/check-level22-campaign.py. All orders use client coordinates
// after the indicated timer. No campaign records are edited.
#include "campaign_input_checks.inc"
struct CampaignFrame {
    unsigned step, state, seed, pass, cells, pixels, palette;
};
struct Briefing22 {
    unsigned x, y, state, pixels, palette;
};
#include "level22_campaign_refs.inc"

void level23_entry_check(Suite& suite, MainMenu& screen, bool idle_opening) {
    auto& m = screen.memory;
    const auto sleep = [](unsigned) {};
    const auto confirm = 297 | (270 << 16);
    const auto press = screen.input(0x201, confirm, sleep);
    const auto release = screen.input(0x202, confirm, sleep);
    unsigned requests = 0;
    const auto movie = screen.play_mission_movie([&](std::string_view name, unsigned flags) {
        if (name == R"(VIDS\SH\SH2MS.AVI)" && flags == 320) ++requests;
        return MainMenu::MovieResult::finished;
    }, sleep);
    const bool confirmed = !press.unported && !release.unported && !movie.unported && requests == 1 &&
                           m.u32(0x4b25a4, 0) == 0x41fd58;
    suite.report("Level 23 mission movie request", confirmed);
    if (!confirmed) return;
    auto result = screen.enter_game(read_file(suite.data_directory / "SCENARIO/LEVELS.DAT"), 321040, {}, {}, 0);
    const auto start = result.value && !result.unported && m.u32(0x4b6e84, 0) == 5 && !m.u32(0x542530, 0);
    suite.report("Level 23 from restored briefing", start);
    if (!start) return;
    std::vector<std::uint8_t> things, groups;
    const auto append = [&](auto& bytes, unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    const auto hash = [&](unsigned address, unsigned size) {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(size);
        append(bytes, address, size);
        return crc32(bytes);
    };
    // Compare group membership in order, independent of the two heaps.
    append(things, 0x5044a0, 124 * 2048);
    for (unsigned at = 0; at < things.size(); at += 124) {
        if (things[at + 1] != 2) continue;
        std::fill_n(things.begin() + at + 49, 4, 0);
        unsigned count = 0;
        for (auto node = m.u32(0x5044a0 + at + 49, 0); node; node = m.u32(node + 4, 0)) {
            if (++count > 2048) {
                suite.report("Level 23 group list terminates", false);
                return;
            }
            append(groups, node, 4);
        }
        groups.insert(groups.end(), 4, 0xff);
    }
    const auto& [ground, cells, objects, units, lists] = level23_start;
    suite.report("Level 23 terrain and cells", hash(0x4d5b78, 0x4800) == ground && hash(0x4f1f28, 0x12000) == cells);
    suite.report("Level 23 object table", crc32(things) == objects);
    suite.report("Level 23 unit records", hash(0x4ea7a0, 120 * 255) == units);
    suite.report("Level 23 group members", crc32(groups) == lists);
    constexpr auto worker = 0x5044a0 + 124 * 3;
    suite.report("Level 23 restored worker", m.u8(worker, 0) == 43 && m.u16(worker + 2, 0) == 3 &&
                 m.u16(worker + 4, 0) == 6 && m.u16(worker + 6, 0) == 7 && m.u8(0x4ea7a0 + 120 * 3 + 83, 0) == 1);
    if (!idle_opening) return;
    unsigned step = 0;
    for (const auto& f : level23_world) {
        while (!result.unported && step < f[0]) result = screen.idle(321040 + 80 * ++step);
        const auto label = "Level 23 restored timer " + std::to_string(f[0]);
        if (result.unported) {
            suite.out << "  stop " << std::hex << result.unported << std::dec << " at " << step << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        suite.report(label + " clock and RNG", m.u32(0x542530, 0) == f[0] && screen.rng.state() == f[1]);
        suite.report(label + " leader and workers", hash(0x5044a0 + 124, 124 * 3) == f[2] &&
                     hash(0x4ea7a0 + 120, 120 * 3) == f[3]);
        suite.report(label + " maps", hash(kPassMaps, kPassMapsSize) == f[4] && hash(0x4f1f28, 0x12000) == f[5]);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f[6]);
        suite.report(label + " palette", crc32(screen.palette().entries()) == f[7]);
        suite.report(label + " events", hash(0x5425b8, 0x1a5e) == f[8] && hash(0x544098, 8) == f[9] &&
                     hash(0x4b3ae4, 4) == f[10] && hash(0x54403d, 1) == f[11]);
    }
}

void level22_briefing_check(Suite& suite, MainMenu& screen, bool idle_opening) {
    auto& m = screen.memory;
    const auto sleep = [](unsigned) {};
    unsigned requests = 0, record = 0;
    screen.read_victories = [] { return 0xa5200020u; };
    screen.write_victories = [&](unsigned value) { record = value; };
    constexpr unsigned press = 280 | (240 << 16);
    auto result = screen.pointer(press);
    const auto send = [&](unsigned msg, unsigned value) {
        if (!result.unported) result = screen.input(msg, value, sleep);
    };
    send(0x100, 13);
    send(0x201, press);
    suite.report("Level 22 waits for result release", !result.unported && !screen.movie_pending() &&
                 !record && m.u16(0x4b26ca, 0) == 1);
    send(0x202, press);
    if (!result.unported) result = screen.play_mission_movie([&](std::string_view name, unsigned flags) {
        if (name == R"(VIDS\SH\SH1CH.AVI)" && flags == 320) ++requests;
        return MainMenu::MovieResult::finished;
    }, sleep);
    screen.read_victories = {};
    screen.write_victories = {};
    const bool entered = !result.unported && requests == 1 && record == 0xa5200020u &&
                         m.u32(0x4b25a4, 0) == 0x46c06c;
    suite.report("Level 22 victory movie and briefing", entered);
    if (!entered) {
        suite.out << "  stop " << std::hex << result.unported << " handler " << m.u32(0x4b25a4, 0)
                  << " record " << record << std::dec << " movies " << requests << '\n';
        return;
    }
    std::vector<std::uint8_t> file;
    unsigned saves = 0, loads = 0;
    screen.choose_file = [](const MainMenu::FileDialog&) { return std::string("SURVIVOR.SAV"); };
    screen.open_save = [&](const std::string&) -> MainMenu::SaveSink {
        ++saves;
        return [&](std::span<const std::uint8_t> chunk) {
            file.insert(file.end(), chunk.begin(), chunk.end());
            return chunk.size();
        };
    };
    screen.read_game = [&](const std::string&) {
        ++loads;
        return std::optional(file);
    };
    for (unsigned i = 0; i < std::size(level22_briefing); ++i) {
        const auto& f = level22_briefing[i];
        if (i) {
            const unsigned pos = f.x | (f.y << 16);
            result = screen.pointer(pos);
            if (i + 1 < std::size(level22_briefing)) {
                send(0x201, pos);
                send(0x202, pos);
            }
        }
        if (!result.unported) result = screen.idle(320160 + 80 * i);
        const auto label = "Level 22 survivor briefing " + std::to_string(i);
        if (result.unported) {
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " dispatch", false);
            break;
        }
        constexpr unsigned fields[][2] = {
            {0x4b6f1c,1},{0x4b74cc,4},{0x5e1d00,2},{0x4b6f14,8},{0x4b6f20,68},
            {0x5e18a0,248},{0x5e14e0,240},{0x5440f8,42},{0x4b66e8,4},{0x4b6e84,4}
        };
        std::vector<std::uint8_t> bytes;
        for (const auto& [at, size] : fields)
            for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(at + j, 0));
        suite.report(label + " roster and prompt", !screen.movie_pending() && crc32(bytes) == f.state);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        suite.report(label + " palette", crc32(screen.palette().entries()) == f.palette);
        if (i == 3) suite.report("Level 22 second survivor before Load", m.u32(0x4b6f24, 0) == 1 &&
                                 !m.u32(0x4b6f14, 0));
        if (i == 4) suite.report("Level 22 one survivor restored", m.u32(0x4b6f20, 0) == 1 &&
                                 !m.u32(0x4b6f24, 0) && m.u32(0x4b6f14, 0) == 4);
    }
    screen.choose_file = {};
    screen.open_save = {};
    screen.read_game = {};
    suite.report("Level 22 briefing save stream", saves == 1 && loads == 1 &&
                 file.size() == level22_save_size && crc32(file) == level22_save_crc);
    if (!result.unported) level23_entry_check(suite, screen, idle_opening);
}


void level22_campaign_check(Suite& suite, MainMenu& screen, bool idle_opening = true) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    CampaignReplay replay{screen, level22_inputs, screen.pointer(156 | (132 << 16))};
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    constexpr unsigned actors[][2] = {
        {2,1},{3,2},{4,3},{5,4},{84,81},{6,5},{8,6},{10,7},{11,8},{12,9},{13,10},{80,77}
    };
    for (const auto& f : level22_frames) {
        replay.advance(f.step);
        const auto label = "Level 22 campaign timer " + std::to_string(f.step);
        if (replay.result.unported) {
            suite.out << label << " stop " << std::hex << replay.result.unported << std::dec << " at " << replay.timer << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        append(0x542530,4); append(0x4b274e,6); append(0x4b26ca,2); append(0x544192,2);
        append(0x4b66e8,4); append(0x4b3ae4,4); append(0x4b76b5,2);
        append(0x544124,24); append(0x54418e,8); append(0x5441e1,2); append(0x5440e2,4);
        append(0x4b2640,2); append(0x4b274c,2); append(0x4b60ec,6);
        for (const auto& [id,slot] : actors) {
            const unsigned t = 0x5044a0 + 124*id, u = 0x4ea7a0 + 120*slot;
            append(t,41); append(t+65,6); append(u,4); append(u+12,32); append(u+84,5); append(u+97,9);
        }
        const auto state = crc32(bytes);
        bytes.clear(); append(kPassMaps,kPassMapsSize);
        const auto pass = crc32(bytes);
        bytes.clear(); append(0x4f1f28,0x12000);
        const auto cells = crc32(bytes);
        suite.report(label + " state", state == f.state);
        suite.report(label + " RNG", screen.rng.state() == f.seed);
        suite.report(label + " maps", pass == f.pass && cells == f.cells);
        suite.report(label + " pixels", crc32(screen.front().pixels) == f.pixels);
        suite.report(label + " palette", crc32(screen.palette().entries()) == f.palette);
        if (state != f.state)
            suite.out << "  state " << std::hex << state << '/' << f.state << std::dec << '\n';
    }
    suite.report("Level 22 victory from player input", replay.inputs.empty() &&
                 m.u16(0x4b274e,0) == 1 && !m.u16(0x4b2750,0) && !m.u16(0x4b2752,0) &&
                 m.u16(0x4b26ca,0) == 1 && m.u32(0x542530,0) == 4000);
    if (m.u16(0x4b274e, 0) == 1) level22_briefing_check(suite, screen, idle_opening);
}
