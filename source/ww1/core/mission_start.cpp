#include "core/mission_start.hpp"

#include "core/ai_block.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kPlayers = 0x544122, kThingMap = 0x4f1f28, kCoarse = 0x544d10, kLocalSide = 0x4b342e,
                        kCoarseExplored = 0x556410;

template <typename F>
Passage guarded(F&& body) {
    try {
        return {body(), 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

std::uint32_t value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

void fill(Memory& memory, std::uint32_t address, std::uint32_t size, std::uint32_t at) {
    for (std::uint32_t k = 0; k < size; ++k) memory.w8(address + k, 0, at);
}

}  // namespace

Passage clear_player_tallies(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        for (std::uint32_t k = 0; k < 12; ++k) {  // 0x41f6a9
            const std::uint32_t P = kPlayers + k * 0x101;
            memory.w16(P + 0xe, 0, 0x41f6b1);
            memory.w16(P + 0x10, 0, 0x41f6ba);
            memory.w32(P + 0x66, 0, 0x41f6c1);
            for (const std::uint32_t f : {0x6cu, 0x6eu, 0xbfu, 0xc1u, 0xc3u, 0x70u, 0x79u, 0x77u, 0x85u, 0x83u,
                                          0x7du, 0x7bu, 0x81u, 0x7fu})
                memory.w16(P + f, 0, 0x41f6c7);
            memory.w8(P + 0x72, static_cast<std::uint8_t>(memory.u8(P + 0x72, 0x41f72b) & 0xdc), 0x41f738);
            for (std::uint32_t m = 1; m <= 14; ++m) {  // 0x41f740: the class lists +0x87 + 4c
                memory.w16(P + 0x85 + 4 * m, 0, 0x41f743);
                memory.w16(P + 0x83 + 4 * m, 0, 0x41f74a);
            }
            fill(memory, P + 0x12, 7, 0x41f76b);
            fill(memory, P + 0x19, 6, 0x41f789);
            fill(memory, P + 0x1f, 0x47, 0x41f7a2);
        }
        return 0;
    });
}

Passage open_ground(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t cell = kThingMap + 2u * x + 0x180u * y;
        if ((memory.u8(cell + 1, 0x424e6c) & 0xf8) == 0) return 1;
        return (memory.u16(cell, 0x424e75) & 0xf800) == 0x800 ? 1 : 0;
    });
}

Passage coarse_open(const Memory& memory, std::uint16_t x, std::uint16_t y) {
    return guarded([&]() -> std::uint32_t {
        const auto x0 = static_cast<std::uint16_t>(2 * x), y0 = static_cast<std::uint16_t>(2 * y);
        const auto x1 = static_cast<std::uint16_t>(x0 + 1), y1 = static_cast<std::uint16_t>(y0 + 1);
        std::uint32_t sum = value(open_ground(memory, x0, y0));  // 0x42a2dc
        sum += value(open_ground(memory, x1, y0));               // 0x42a2ee
        sum += value(open_ground(memory, x1, y1));               // 0x42a301
        sum += value(open_ground(memory, x0, y1));               // 0x42a30c
        return sum >= 1 ? 1 : 0;
    });
}

Passage build_coarse_map(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        fill(memory, kCoarse, 0x480, 0x42a33a);
        for (std::uint16_t y = 0; y < 0x60; ++y)
            for (std::uint16_t x = 0; x < 0x60; ++x) {
                if (value(coarse_open(memory, x, y)) == 0) continue;  // 0x42a355
                const std::uint32_t word = kCoarse + 4u * (x / 32u + 3u * y);
                const std::uint32_t mask = memory.u32(0x4b3bac + 4u * (x & 0x1fu), 0x42a384);
                memory.w32(word, memory.u32(word, 0x42a37d) | mask, 0x42a38d);
            }
        return 0;
    });
}

Passage reset_44_globals(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        memory.w16(0x4b2720, 0, 0x440175);
        memory.w32(0x4b271c, 0, 0x440181);
        memory.w32(0x4b2724, 1, 0x440187);
        fill(memory, 0x544016, 0x5a, 0x440192);
        memory.w8(0x4b264c, static_cast<std::uint8_t>(memory.u8(0x4b264c, 0x44019b) | 8), 0x44019b);
        return 0;
    });
}

Passage select_side_resource(Memory& memory, const Resources& resources, std::uint32_t id) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t previous = memory.u32(0x556984, 0x43fcfd);
        memory.w32(0x556984, id, 0x43fd03);
        if (id != 0) {
            const auto entry = resources.entry(id);  // 0x43fd0c
            if (entry.size() < 5) throw Unmapped{0x43fd11};
            memory.w8(0x556988, static_cast<std::uint8_t>(entry[4] >> 4), 0x43fd1a);
        }
        return previous;
    });
}

Passage reset_after_load(Memory& memory, const Resources& resources, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        if (memory.u8(kLocalSide, 0x41f83b) == 0xff && report) report(2, 0x8000044c);  // 0x41f859
        for (const std::uint32_t a : {0x4b2752u, 0x4b2750u, 0x4b274eu, 0x4b2640u}) memory.w16(a, 0, 0x41f86d);
        value(reset_44_globals(memory));  // 0x41f885
        fill(memory, 0x4da378, 0x168, 0x41f891);
        fill(memory, 0x4da4e8, 8, 0x41f8ab);
        value(select_side_resource(memory, resources, 0x800100e9u + 4u * memory.u8(kLocalSide, 0x41f8b6)));  // 0x41f8c5
        value(build_coarse_map(memory));  // 0x41f8ca
        for (std::uint32_t x = 0; x < 0xc0; ++x)  // 0x41f8cf
            for (std::uint32_t y = 0; y < 0xc0; ++y) {
                const std::uint32_t cell = kThingMap + 2 * x + 0x180 * y;
                const auto recode = [&](int by, std::uint32_t at) {
                    const std::uint16_t w = memory.u16(cell, at);
                    const auto code = static_cast<std::uint16_t>(((w >> 11) + by) & 0x1f);
                    memory.w16(cell, static_cast<std::uint16_t>((w & 0x7ff) | code << 11), at + 0x18);
                };
                const std::uint16_t g = memory.u16(cell, 0x41f8de) & 0xf800;
                if ((g >= 0x1800 && g <= 0x2800) || (g >= 0x4800 && g <= 0x5800)) recode(-3, 0x41f912);
                const std::uint16_t h = memory.u16(cell, 0x41f946) & 0xf800;
                if (h == 0x1000 || h == 0x1800 || h == 0x4000 || h == 0x4800) recode(2, 0x41f96e);
            }
        return 0;
    });
}

Passage clear_556410(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        fill(memory, 0x556410, 0x480, 0x42a1d0);
        return 0;
    });
}

Passage pick_level_resource(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        if (memory.u32(0x4b66ec, 0x41f9bd) == 1) return 0;
        const std::uint32_t side = memory.u8(kPlayers, 0x41f9cc);
        const std::uint32_t mission = memory.u32(0x4b66e8, 0x41f9e0);
        const std::uint32_t level = memory.u32(0x4b2774 + 4 * mission + 0x2c * side, 0x41f9e9);
        std::uint32_t id = 0x800100b2;  // 0x41fa39
        if (level == 3 || level == 0x1a || level == 0x1b) id = 0x800100b3;
        else if (level == 4 || level == 6 || level == 0xe || level == 0x15 || level == 0x19) id = 0x800100b4;
        memory.w32(0x4b2768, id, 0x41fa21);
        return 0;
    });
}

Passage clear_4b274c(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        memory.w16(0x4b274c, 0, 0x41fa4b);
        if (memory.u8(0x4b266d, 0x41fa45) != 0) throw Unmapped{0x41fa56};  // 0x42a450, not ported
        return 0;
    });
}

Passage release_player_thing(Memory& memory, std::uint8_t player, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t P = kPlayers + 0x101u * (static_cast<std::uint32_t>(player) - 1);
        const std::uint16_t c = memory.u16(P + 0x70, 0x455f45);
        if (c == 0) return 0;
        const std::uint32_t T = 0x5044a0 + 0x7cu * c;
        value(flag_op(memory, T + 0x14, 0x8000, 2));  // 0x455f6d
        const std::uint16_t delay = memory.u8(0x4b2661, 0x455f74) ? 0x1e : 0x180;
        value(add_event(memory, static_cast<std::uint16_t>(c + 0x800), delay, 0xf, report));  // 0x455f9c
        memory.w32(0x57f1ec + 4u * memory.u8(T + 0x18, 0x455fa8), 0, 0x455fb6);
        return 0;
    });
}

Passage player_start_values(Memory& memory, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t network = memory.u32(0x4b66ec, 0x41fa6a);
        if (network == 1) return 0;  // 0x41fbf1, TASKS 2.1k5
        const std::uint32_t mission = memory.u32(0x4b66e8, 0x41fa7d);
        const std::uint32_t side = memory.u8(kLocalSide, 0x41fa88);
        if (network != 0 || mission == 0)
            memory.w32(kPlayers + 0xa, memory.u32(0x4b28c4 + 0x28 * side + 4 * mission, 0x41faba), 0x41fac1);
        value(release_player_thing(memory, memory.u8(0x4b342c, 0x41fac8), report));  // 0x41facd
        if (memory.u32(0x4b2964, 0x41fad8) != 0) {
            std::uint32_t e = 0;
            std::uint32_t next = 0;
            do {
                const std::uint32_t level =
                    memory.u32(0x4b2774 + 0x2c * memory.u8(kPlayers, 0x41fae9) + 4 * mission, 0x41faf8);
                if (memory.u32(0x4b2964 + e, 0x41faf2) == level) {
                    const std::uint32_t P = kPlayers + 0x101 * (memory.u32(0x4b2968 + e, 0x41fb01) - 1);
                    const std::uint32_t v = memory.u32(0x4b296c + e, 0x41fb0e);
                    memory.w32(P + 2, v, 0x41fb14);
                    memory.w32(P + 6, v, 0x41fb1a);
                    memory.w32(P + 0xa, memory.u32(0x4b2970 + e, 0x41fb20), 0x41fb26);
                }
                next = memory.u32(0x4b2974 + e, 0x41fb2c);
                e += 0x10;
            } while (next != 0);
        }
        const std::uint32_t start = memory.u32(0x4b2824 + 0x28 * side + 4 * mission, 0x41fb4f);
        memory.w32(kPlayers + 2, start, 0x41fb5b);
        memory.w32(kPlayers + 6, start, 0x41fb60);
        return 0;
    });
}

Passage reset_ai_block(Memory& memory, std::uint32_t k) {
    return guarded([&]() -> std::uint32_t {
        if (static_cast<std::int32_t>(k) >= 1 && static_cast<std::int32_t>(k) <= 8) {
            const std::uint32_t at = kPlayers + 0x101 * (k - 1) + 0x72;
            memory.w8(at, static_cast<std::uint8_t>(memory.u8(at, 0x4578d3) & 0xf7), 0x4578d3);
        }
        const std::uint32_t block = 0x580a80 + 0x7628 * k;
        fill(memory, block, 0x7628, 0x4578f9);
        memory.w32(block + 4, 0xff, 0x457902);
        return 0;
    });
}

Passage release_flagged_players(Memory& memory, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        const std::uint8_t flags = static_cast<std::uint8_t>(memory.u8(kPlayers + 0x72, 0x41fba3) | 4);
        memory.w8(kPlayers + 0x72, static_cast<std::uint8_t>(flags & 0xf7), 0x41fbba);
        if (memory.u8(0x4b2663, 0x41fbb4) == 0) return 0;
        for (std::uint8_t player = 1; player < 0xd; ++player)
            if (memory.u8(kPlayers + 0x101u * (player - 1) + 0x72, 0x41fbcf) & 8)
                value(release_player_thing(memory, player, report));
        return 0;
    });
}

Passage start_network_players(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report) {
    return guarded([&]() -> std::uint32_t {
        Memory& m = memory;
        const std::uint32_t table = m.u32(0x415958, 0x41f4f6);  // [esp]
        for (std::uint32_t i = 0; i < 8; ++i) {
            const std::uint32_t flags = kPlayers + 0x101u * i + 0x72;
            const auto dl = static_cast<std::uint8_t>(m.u8(flags, 0x41f510) & 0x7f);
            m.w8(flags, dl, 0x41f519);
            const std::uint8_t kind = m.u8(0x61a150 + 14 * i, 0x41f51f);
            if (kind == 8 || kind == 0x10) {
                const auto bl = static_cast<std::uint8_t>(m.u8(flags, 0x41f535) | 4);
                m.w8(flags, bl, 0x41f540);
                const auto bh = static_cast<std::uint8_t>(bl & 0xf7);
                m.w8(flags, bh, 0x41f552);
                if (i != static_cast<std::uint32_t>(m.u8(0x4b342c, 0x41f548)) - 1)
                    m.w8(flags, static_cast<std::uint8_t>(bh | 0x80), 0x41f561);
                value(release_player_thing(m, static_cast<std::uint8_t>(i + 1), report));  // 0x41f56a
            } else if (kind == 1) {
                const auto on = static_cast<std::uint8_t>(dl | 8);
                m.w8(flags, on, 0x41f579);
                m.w8(flags, static_cast<std::uint8_t>(on & 0xfb), 0x41f584);
                const std::uint8_t d = m.u8(0x6127cc + 0x2a * i, 0x41f592);
                const std::uint8_t ai_flags = m.u8(0x6127cd + 0x2a * i, 0x41f598);
                const std::uint32_t frame[3] = {table, 0x5440f8 + 0x101u * i, 0x2a * i};  // [esp], [esp+4], [esp+8]
                if (d >= 12) throw Unmapped{0x41f59e};
                const std::uint32_t profile = frame[d / 4] >> (8 * (d % 4)) & 0xff;
                value(setup_ai_block(m, maps, i + 1, profile, ai_flags, 1));  // 0x41f5b1
                value(release_player_thing(m, static_cast<std::uint8_t>(i + 1), report));  // 0x41f5b8
            } else {
                const auto cl = static_cast<std::uint8_t>(dl | 0x10);
                m.w8(flags, cl, 0x41f5c4);
                m.w8(flags, static_cast<std::uint8_t>(cl & 0xf3), 0x41f5cf);
            }
            for (std::uint32_t at = 0; at < 0x1e0; at += 0x3c) {  // 0x41f5d5
                if (m.u32(0x61a151 + 14 * i, 0x41f5dd) != m.u32(0x612565 + at, 0x41f5e5)) continue;
                std::uint32_t src = 0x612565 + at + 4, dst = 0x5440f8 + 0x101u * i, n = 0x14;  // 0x49a84d
                for (; n != 0; --n) {
                    const std::uint8_t c = m.u8(src++, 0x49a853);
                    if (c == 0) break;
                    m.w8(dst++, c, 0x49a85b);
                }
                for (; n != 0; --n) m.w8(dst++, 0, 0x49a867);
                break;
            }
        }
        return 0;
    });
}

Passage start_network_ai(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report,
                         const PlayerMessageSink& missing) {
    return guarded([&]() -> std::uint32_t {
        if (memory.u8(0x4b2663, 0x41fbf1) != 0) {
            for (std::uint32_t k = 0; k < 0xd; ++k) value(reset_ai_block(memory, k));  // 0x41fbff
            for (std::uint32_t at = 0; at != 0xc0c; at += 0x101)                       // 0x41fc1a
                value(remove_release_events(memory, memory.u16(0x544192 + at, 0x41fc0d)));
            value(setup_ai_block(memory, maps, 0, 1, 1, 0));  // 0x41fc32
            value(start_network_players(memory, maps, report));  // 0x41fc3c
        }
        for (std::uint32_t player = 1, at = 0; player <= 8; ++player, at += 0x101)
            if ((memory.u32(0x544194 + at, 0x41fc52) & 8) != 0 && memory.u16(0x544192 + at, 0x41fc5a) == 0 &&
                missing(2, 0x8000044c, player))  // 0x41fc6f
                return 1;
        return 0;
    });
}

Passage clear_4b99e0(Memory& memory) {
    return guarded([&]() -> std::uint32_t {
        fill(memory, 0x4b99e0, 0x168, 0x47ad9c);
        return 0;
    });
}

Passage draw_minimap(const Memory& memory, Surface8& minimap) {
    try {
        if (minimap.width < 0x60 || minimap.height < 0x60 ||
            minimap.pixels.size() < static_cast<std::size_t>(minimap.width) * 0x60)
            throw Unmapped{0x4217f3};
        for (std::uint32_t x = 0; x < 0x60; ++x)  // 0x421738: columns outside, rows inside
            for (std::uint32_t y = 0; y < 0x60; ++y) {
                const std::uint32_t cell = kThingMap + 4 * x + 0x300 * y;
                const auto rock = [&](std::uint32_t at, std::uint32_t pc) {
                    return (memory.u16(at, pc) & 0xf800) == 0xe000;
                };
                std::uint8_t colour = 0;
                if (!rock(cell, 0x421748) && !rock(cell + 0x180, 0x42175e) && !rock(cell + 2, 0x421770) &&
                    !rock(cell + 0x182, 0x421782)) {
                    const std::uint32_t word = kCoarseExplored + 4 * (x / 32 + 3 * y);  // 0x42a0d8
                    if (memory.u32(word, 0x42a110) & memory.u32(0x4b3bac + 4 * (x & 0x1f), 0x42a117)) {
                        const std::uint32_t terrain = memory.u16(0x4d5b78 + 2 * x + 0xc0 * y, 0x4217a8);
                        const std::uint8_t base = memory.u8(0x4da4e0 + ((terrain >> 2) & 0xf), 0x4217bb);
                        colour = memory.u8(0x4b3420 + base, 0x4217c6);
                    }
                }
                minimap.pixels[static_cast<std::size_t>(minimap.width) * y + x] = colour;  // 0x4217f3
            }
        return {0, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
