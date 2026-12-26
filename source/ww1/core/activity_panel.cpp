// The active unit and inn lists drawn over the minimap at 0x4571f8.
#include "core/main_menu.hpp"
#include "core/format.hpp"
#include "core/passability.hpp"
#include "core/things.hpp"
#include "core/world_draw.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace ww1 {
namespace {
unsigned take(Passage p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

constexpr unsigned count_addr = 0x4b6560;
constexpr unsigned active_rows = 0x57f220;
constexpr unsigned inn_rows = 0x580a08;
constexpr unsigned stride = 204;

// 0x456eb4, EAX player, plain RET. The caller ignores the found flag.
void list_inn(Memory& m, unsigned player) {
    unsigned count = 0;
    m.w32(count_addr, 0, 0x456ec7);
    for (auto n = m.u16(0x4b26d0, 0x456ec0); n; n = m.u16(0x5044ed + 124 * n, 0x456f60)) {
        const auto t = 0x5044a0 + 124 * n;
        if (m.u8(t + 1, 0x456ed8) != 2 || m.u8(t + 24, 0x456ee7) != player) continue;
        const auto type = house_type(m, m.u8(t + 4, 0x456efb), m.u8(t + 6, 0x456ef5));
        if (!type || m.u8(0x4b5e4c + 24 * (type - 1), 0x456f13) != 1) continue;
        if ((m.u8(t + 16, 0x456f1c) & 128) || count >= 30) continue;
        const auto category = m.u8(0x4b3c38 + 32 * m.u8(t, 0x456f37), 0x456f42);
        m.w32(count_addr, count + 1, 0x456f51);
        m.w32(inn_rows + 4 * count++, 0x800001eb + category, 0x456f56);
    }
}

std::string resource_string(const Resources& resources, unsigned id) {
    const auto bytes = resources.entry(id);
    const auto end = std::find(bytes.begin(), bytes.end(), 0);
    if (end == bytes.end()) throw Unmapped{0x41094c};
    return {bytes.begin(), end};
}

// 0x456f7c, EAX player, plain RET. Unlike 0x426f58 the event owner
// check subtracts 2048 only for words strictly greater than 2048.
void list_active(Memory& m, const Resources& resources, unsigned player) {
    unsigned count = 0;
    m.w32(count_addr, 0, 0x456f99);
    const auto events = static_cast<std::int32_t>(m.u32(0x4b3ae4, 0x456f8f));
    for (int i = 1; i <= events; ++i) {
        const auto e = 0x5425b8 + 9 * i;
        const int remaining = m.u16(e + 3, 0x456fb0);
        if (!remaining) continue;
        unsigned id = m.u16(e, 0x456fc0);
        if (id > 2048) id -= 2048;
        const auto t = 0x5044a0 + 124 * id;
        if (m.u8(t + 24, 0x456fdd) != player) continue;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0x456feb);
        const auto kind = m.u8(e + 7, 0x456fff);
        if ((kind != 5 && (kind < 11 || kind > 14)) || count >= 29) continue;
        if (kind == 5) {
            const auto h = take(thing_at(m, 1, m.u8(t + 4, 0x457042), m.u8(t + 6, 0x45703c)));
            const auto index = m.u16(0x5044a2 + 124 * h, 0x457061);
            if (m.u16(0x503f2a + 7 * index, 0x457070)) continue;
        }
        const int duration = m.u16(e + 5, 0x457082);
        if (!duration) throw Unmapped{0x4570a2};
        const int progress = ((duration - remaining) * 47 + duration / 2) / duration;
        const auto row = active_rows + stride * count;
        m.w32(row + 200, progress ? progress : 1, 0x4570ae);

        std::string name;
        if (m.u8(u + 43, 0x4570eb)) {
            for (unsigned a = u + 43; auto c = m.u8(a, 0x4571c2); ++a) name.push_back(static_cast<char>(c));
        } else name = resource_string(resources, 0x8000015a + m.u8(t, 0x4570f1));
        const unsigned base = kind == 5 ? 0x80000123 + 6 * take(race_of(m, id)) : 0x800001ba;
        const auto pattern = resource_string(resources, base + m.u8(u + 21, 0x457116));
        const FormatArg args[] = {{0, name.c_str()}};
        const auto line = ww1::format(pattern, args);
        // 0x49a559 writes through the terminator only. Preserve the rest of the row.
        for (unsigned j = 0; j <= line.size(); ++j) m.w8(row + j, line[j], 0x4571c2);
        m.w32(count_addr, ++count, 0x4571ca);
    }
}
}  // namespace

// 0x4571f8, EAX 1 for active units, 0 for the inn, -1 to refresh, plain RET.
void MainMenu::activity_panel(int request) {
    auto& m = memory;
    if (request != -1) m.w32(0x4b66a0, request, 0x45720a);
    const bool active = m.u32(0x4b66a0, 0x457210) != 0;
    const auto player = m.u8(0x4b342c, active ? 0x457231 : 0x45721b);
    if (active) list_active(m, resources, player);
    else list_inn(m, player);

    // 0x457248 and 0x4574e8, no arguments, plain RET.
    const auto base = 0x800100c1 + m.u8(0x4b342e, 0x4572a1);
    const auto count = static_cast<int>(m.u32(count_addr, active ? 0x45725b : 0x4574fb));
    text.font = m.u32(0x556984, 0x43fe50);
    text.spacing = m.u8(0x556988, 0x43fe50);
    const TextTarget target{blitter, draw, frames, &display.back};
    const auto label = [&](int x, int y, std::span<const std::uint8_t> bytes) {
        move_to(text, x, y);
        draw_text(resources, text, target, bytes);
        m.w16(0x556980, text.x, 0x43fe3d);
        m.w16(0x556982, text.y, 0x43fd2c);
    };
    if (!count) {
        sprite(base, active ? 7 : 8, 0, 0);
        sprite(base, 9, 0, 0);
        label(533, 139, resources.entry(0x800001eb));
    } else {
        // The widest entry determines the extension, including entries
        // outside the five rows currently on screen.
        std::array<std::uint8_t, stride> buffer{};
        const auto row_text = [&](unsigned i) -> std::span<const std::uint8_t> {
            if (!active) return resources.entry(m.u32(inn_rows + 4 * i, 0x457516));
            for (unsigned j = 0; j < buffer.size(); ++j) {
                buffer[j] = m.u8(active_rows + stride * i + j, 0x43ff7c);
                if (!buffer[j]) return std::span(buffer).first(j);
            }
            throw Unmapped{0x43ff7c};
        };
        int width = 0;
        for (int i = 0; i < count; ++i) width = std::max(width, text_width(resources, text, row_text(i)));
        sprite(base, active ? 2 : 9, 0, 0);
        int extension = 0;
        if (width > (active ? 39 : 96)) {
            sprite(base, 3, 0, 0);
            sprite(base, 5, 0, 0);
            // The inn comparison uses 96, but 0x457592 subtracts 0x3c4.
            extension = (width - (active ? 39 : 0x3c4)) / 32;
            if (active || extension > 0) {
                for (int j = 0; j <= extension; ++j) sprite(base, 3, -32 * j, 0);
                sprite(base, 4, -32 * std::max(1, extension), 0);
            }
        }
        const int y = static_cast<std::int16_t>(m.u16(0x4c2c27, 0x413eab));
        const int first = count > 5 ? std::min(count - 1, y / (479 / (count - 5))) : 0;
        if (!active) sprite(base, 20, 0, 0);
        const int x = extension > 0 ? 470 - 32 * extension : 530;
        for (int row = 0; row < 5 && first + row < count; ++row) {
            const int line = 139 + 20 * row;
            label(x, line, row_text(first + row));
            if (active) {
                const auto width = m.u32(active_rows + stride * (first + row) + 200, 0x457426);
                take(blit_screen(m, display, 574, line, 9, width, 15));
            }
        }
        if (active) sprite(base, 18, 0, 0);
    }
    if (active && m.u32(0x5568a0, 0x4574b9)) sprite(base, 19, 0, 0);
    if (!active && m.u32(0x5440f0, 0x457714)) sprite(base, 17, 0, 0);
}

void MainMenu::show_activity_panel(bool active) {
    activity_panel(active);
    memory.w32(0x4b2644, 1, active ? 0x41eba1 : 0x41ec20);
    play_one_shot(0x80020091);
}
}  // namespace ww1
