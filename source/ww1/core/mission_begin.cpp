#include "core/mission_begin.hpp"

#include "core/ai_block.hpp"
#include "core/mission_start.hpp"
#include "core/mission_startup.hpp"
#include "core/pass_maps.hpp"
#include "core/script.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kNetwork = 0x4b66ec;

template <typename F>
Passage guarded(F&& body) {
    try {
        return {body(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace

// The level tables, at the addresses the original's routines read.
void map_level_storage(Memory& memory, LevelTables& t) {
    memory.map(0x4da4e0, std::span<std::uint8_t>(t.base_set));
    memory.map(0x4da4f0, std::span<std::uint8_t>(t.border_set));
    memory.map(0x4d5b78, std::span<std::uint8_t>(t.terrain_map));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x5440f4, std::span<std::uint8_t>(t.end_marker));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
}

Passage blit_screen(Memory& memory, MissionScreen& screen, std::uint32_t left, std::uint32_t top,
                    std::uint32_t height, std::uint32_t width, std::uint32_t arg) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t result = screen.blit_fast(memory, left, top, width, height, arg);  // 0x4146ce
        memory.w32(0x4c2c1c, result, 0x4146d1);
        return result == 0 ? 1 : 0;  // 0x4146d6-0x4146db
    });
}

Passage present_screen(Memory& memory, MissionScreen& screen) {
    return guarded([&]() -> std::uint32_t {
        if (memory.u8(0x4b2672, 0x41458d) != 0 && (memory.u8(0x542530, 0x414596) & 1) != 0) return 1;  // 0x41459f
        memory.w32(0x4c2c10, 1, 0x4145a9);
        screen.draw(memory, memory.u32(0x4c2b30, 0x4145b5), memory.u8(0x4c2dae, 0x4145ba));  // 0x413e30
        std::uint32_t result = 0;
        if (memory.u32(0x4c2bf4, 0x4145c5) != 0) {  // 0x4145cd: the windowed Blt
            result = screen.blt_view(memory);
        } else {  // 0x4145f1: the two flips
            screen.flip_back(memory);
            result = screen.flip_front(memory);
        }
        memory.w32(0x4c2c1c, result, 0x41460d);
        if (result == 0) {  // 0x414612
            std::uint32_t layer = memory.u8(0x4c2dae, 0x41461d);
            if (memory.u8(0x4c2d55 + layer, 0x414623) != 0) {
                const std::uint32_t divisor = memory.u8(0x4c2dad, 0x41462f);
                if (divisor == 0) throw Unmapped{0x41463a};  // idiv by zero
                layer = (layer + 1) % divisor;               // 0x414635-0x41463c
                memory.w8(0x4c2dae, static_cast<std::uint8_t>(layer), 0x41463c);
                if (memory.u8(0x4c2d55 + layer, 0x41464a) != 0) {  // 0x414651
                    screen.erase_layer(memory, memory.u32(0x4c2b30, 0x414653), layer);  // 0x413c40
                    memory.w8(0x4c2d55 + layer, 1, 0x414664);
                }
            }
        }
        memory.w32(0x4c2c10, 0, 0x414673);
        return result == 0 ? 1 : 0;  // 0x41467b-0x41467e
    });
}

Passage view_redraw(Memory& memory, MissionScreen& screen, std::uint32_t flag) {
    return guarded([&]() -> std::uint32_t {
        const std::uint8_t saved = memory.u8(0x4b2672, 0x419149);
        memory.w8(0x4b2672, 0, 0x419158);
        screen.draw_view(memory, flag);
        memory.w16(0x4b272a, memory.u8(0x5440e5, 0x419389), 0x41938e);
        memory.w16(0x4b272c, memory.u8(0x5440e4, 0x419396), 0x41939f);
        memory.w8(0x4b2672, saved, 0x4193c5);
        return 0;
    });
}

void reset_options(Memory& memory) {
    for (std::uint32_t address = 0x4b2660; address <= 0x4b267a; ++address)  // 0x421fed-0x42208b
        memory.w8(address, (address == 0x4b2663 || address == 0x4b2666 || address == 0x4b266f) ? 1 : 0,
                  0x421fed);
    memory.w8(0x4b267c, 0, 0x42208f);  // [0x4b267b] is left as it was
    memory.w8(0x4b267d, 0, 0x422095);
}

Passage network_prelude(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        memory.w32(0x4b6e84, 5, 0x42209b);
        reset_options(memory);  // 0x421fe8
        for (std::uint32_t i = 0; i < 8; ++i) {  // 0x4220ae-0x4220ec
            const std::uint32_t record = 0x2a * i;
            const std::uint32_t words = memory.u16(0x6127c8 + record, 0x4220b0);
            memory.w32(0x544124 + 0x101 * i, words, 0x4220b7);
            memory.w32(0x544128 + 0x101 * i, words, 0x4220bd);
            memory.w32(0x54402b + 0x101 * (i + 1), memory.u16(0x6127ca + record, 0x4220cb), 0x4220d2);
            memory.w8(0x544097 + 0x101 * (i + 1), memory.u8(0x6127c7 + record, 0x4220d8), 0x4220e1);
        }
        const Passage players = start_network_players(memory, maps, report);  // 0x41f4e8(0)
        if (players.unported) throw Unmapped{players.unported};
        memory.w32(0x4b26cc, 0, 0x4220fd);
        const std::uint32_t count = memory.u32(0x612766, 0x4220f7);
        if (count != 0) {  // 0x422107-0x422120, as the original computes it
            std::uint32_t eax = (count << 5) - count;
            eax <<= 2;
            eax += count;
            eax <<= 5;
            const std::uint32_t edx = eax;
            eax <<= 4;
            eax -= edx;
            memory.w32(0x4b26cc, eax >> 4, 0x422120);
        }
        return 0;
    });
}

Passage network_map_tail(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        memory.w32(0x4ba4b4, 0, 0x489ab7);
        memory.w32(0x61a1c0, 0, 0x489abd);
        if (memory.u32(0x4ba490, 0x484cd1) == 0) return 0;  // 0x484cc8 returns at 0x484d99
        throw Unmapped{0x484cde};                            // the DirectPlay object exists (TASKS 6.5)
    });
}

MissionStartResult start_mission(MissionStart& mission, bool map_level_tables) {
    Memory& memory = mission.memory;
    MissionScreen* screen = mission.screen;
    std::uint32_t at = 0;
    const auto step = [&](const Passage& p) {
        if (p.unported) at = p.unported;
        return p.unported == 0;
    };
    const auto stop = [](std::uint32_t address) { return MissionStartResult{false, address}; };
    try {
        if (map_level_tables) map_level_storage(memory, mission.tables);
        const std::uint32_t mode = memory.u32(kNetwork, 0x41f658);
        if (mode == 1) {  // 0x41f661-0x41f670
            mission.rand.seed(memory.u32(0x4b2650, 0x41f661));
            if (!step(network_prelude(memory, mission.maps, mission.report))) return stop(at);
        } else {  // 0x41f672: srand(0x410988()), which returns the dword at 0x4c29ec
            mission.rand.seed(memory.u32(0x4c29ec, 0x410988));
        }
        if (mode == 1 || mode == 2) {  // 0x41f67c-0x41f69d
            if (!screen) return stop(0x47c854);
            screen->sound(memory, 0xffffffffu);
            screen->sound(memory, memory.u8(0x4b76b4, 0x41f698));
        }
        if (!step(clear_player_tallies(memory))) return stop(at);  // 0x41f6a2-0x41f7ae
        if (!screen) return stop(0x41f7bb);                       // SetCursor
        screen->set_cursor(memory, 0);
        if (!step(hide_notice(memory, screen))) return stop(at);   // 0x41f7c2
        for (int k = 0; k < 2; ++k) {                              // 0x41f7c7-0x41f7f1
            if (!screen) return stop(0x41468c);
            if (!step(blit_screen(memory, *screen, 0, 0, 0x1e0, 0x280, 0))) return stop(at);
            if (!screen) return stop(0x414588);
            if (!step(present_screen(memory, *screen))) return stop(at);
        }
        if (!screen) return stop(0x41191c);  // 0x41f7f6
        screen->set_palette(memory, 0x80010000);
        // 0x41f80a-0x41f817: ECX is still -1 from 0x41f7fb (0x41191c restores it) and EBX is 3
        // (0x41191c saves it); the pushed mode byte is 1.
        if (!step(show_notice(memory, mission.resources, 0x800100bf, 0, 3, 0xffffffffu, 1, screen)))
            return stop(at);
        if (!step(resume_notice(memory, screen))) return stop(at);  // 0x41f818

        // 0x41f81d-0x41f836: the loader 0x446a20, with EDX = 0 (or 0x6129f4 in a network game).
        const ErrorSink sink = mission.level_error
                                   ? mission.level_error
                                   : [](int, const std::string&) { return false; };
        const LevelResult loaded = mode == 1
                                       ? read_network_level(mission.level_file, mission.level, mission.tables, sink)
                                       : read_campaign_level(mission.level_file, mission.level, mission.tables, sink);
        if (loaded.status == LevelStatus::quit) return {true, 0};
        if (loaded.status == LevelStatus::unported) return stop(loaded.next_address);
        memory.w8(0x4b3ae4, mission.tables.byte_4b3ae4, 0x446bbb);
        if (mode == 1) memory.w32(0x4b2768, mission.tables.dword_4b2768, 0x446bcf);
        MissionStartup startup(memory, mission.maps, mission.rand, mission.pump);
        if (!step(startup.phases_0_to_7())) return stop(at);  // 0x446c04
        if (!step(list_kinds(memory))) return stop(at);        // 0x446c09
        if (mode == 1 && !step(network_map_tail(memory))) return stop(at);  // 0x446c23

        if (!step(reset_after_load(memory, mission.resources, mission.report))) return stop(at);  // 0x41f83b
        if (!step(rebuild_pass_maps(memory, mission.maps))) return stop(at);  // 0x41f9b3
        if (!step(clear_556410(memory))) return stop(at);                     // 0x41f9b8
        if (!step(pick_level_resource(memory))) return stop(at);              // 0x41f9bd
        if (!step(clear_4b274c(memory))) return stop(at);                     // 0x41fa43
        if (!mission.minimap) return stop(0x4216fc);                          // 0x41fa5b
        if (!step(draw_minimap(memory, *mission.minimap))) return stop(at);
        if (!screen) return stop(0x41913c);  // 0x41fa60
        if (!step(view_redraw(memory, *screen, 1))) return stop(at);

        if (mode == 1) {  // 0x41fa73: the network tail 0x41fbf1
            const Passage network = start_network_ai(memory, mission.maps, mission.report, mission.missing);
            if (network.unported) return stop(network.unported);
            if (network.value == 1) return {true, 0};
            return stop(0x48977c);  // 0x41fc83, the DirectPlay handshake (TASKS 6.5)
        }
        if (!step(player_start_values(memory, mission.report))) return stop(at);  // 0x41fa6a-0x41fb65
        if (memory.u8(0x4b2663, 0x41fb55) != 0) {  // 0x41fb69-0x41fb95
            for (std::uint32_t k = 0; k < 13; ++k)
                if (!step(setup_ai_block(memory, mission.maps, k, 0, 1, 0))) return stop(at);
            if (!step(setup_ai_block(memory, mission.maps, 0, 1, 1, 0))) return stop(at);
        }
        if (memory.u8(0x4b2666, 0x41fb95) != 0)  // 0x41fb9e: the scenario script
            if (!step(run_scenario_script(memory, mission.heap, mission.maps, mission.report))) return stop(at);
        if (!step(release_flagged_players(memory, mission.report))) return stop(at);  // 0x41fba3
        if (!step(clear_4b99e0(memory))) return stop(at);                             // 0x41fc88
        if (!step(start_closing_notice(memory, mission.resources, screen))) return stop(at);  // 0x41fc8d
        return {};
    } catch (const Unmapped& u) {
        return stop(u.address);
    }
}

}  // namespace ww1
