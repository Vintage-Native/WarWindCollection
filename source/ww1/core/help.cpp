#include "core/main_menu.hpp"

#include <algorithm>

namespace ww1 {

// 0x47f240. The screen has no state outside the original globals,
// the 28-byte history nodes and their packed 101-byte links.
struct MainMenu::HelpScreen {
    MainMenu& menu;
    Memory& m;
    unsigned side;
    static constexpr unsigned first = 0x8000057d, last = 0x80000669;
    static constexpr unsigned current = 0x4ba440, root = 0x4ba444, buffer = 0x4ba448;
    static constexpr unsigned pressed = 0x4ba450, hover = 0x4ba454, held = 0x4ba458;
    static constexpr unsigned none = 0xffffffff;
    using Bytes = std::span<const std::uint8_t>;

    static void check(Passage result) {
        if (result.unported) throw Unmapped{result.unported};
    }

    unsigned allocate(unsigned size) {
        const auto block = calloc_41056c(m, menu.heap, size);
        check(block);
        return block.value;
    }

    void font(unsigned base) {
        set_font(menu.resources, menu.text, base + 4 * side);
        menu.store_menu_font();
    }

    void print(int x, int y, Bytes line) {
        move_to(menu.text, x, y);
        draw_text(menu.resources, menu.text, {menu.blitter, menu.draw, menu.frames, &menu.display.back}, line);
        m.w16(0x556980, menu.text.x, 0x43fe3d);
        m.w16(0x556982, menu.text.y, 0x43fd31);
    }

    // 0x41094c returns a pointer into the mapped RES.000. Store the
    // offset from that view in place of a host pointer.
    unsigned table(unsigned slot, unsigned index) const {
        const auto* archive = menu.resources.archive(0);
        if (!archive) throw Unmapped{0x41094c};
        const auto data = archive->bytes();
        const std::size_t at = m.u32(slot, 0x47e842) + 4ull * index;
        if (at + 4 > data.size()) throw Unmapped{0x41094c};
        return data[at] | data[at + 1] << 8 | data[at + 2] << 16 | unsigned(data[at + 3]) << 24;
    }

    static unsigned number(Bytes bytes) {
        unsigned value = 0;
        for (const auto c : bytes) {
            if (c < '0' || c > '9') break;
            value = value * 10 + (c - '0');
        }
        return value;
    }

    static std::size_t separator(Bytes bytes, std::size_t start, unsigned c) {
        while (start < bytes.size() && bytes[start] && bytes[start] != c) ++start;
        if (start == bytes.size() || bytes[start] != c) throw Unmapped{0x47e66c};
        return start;
    }

    // 0x47e3c0, EAX left, EDX top, returns node in EAX. 0x47e594
    // supplies its right edge after measuring the visible bytes.
    void append_link(int x, int y, int right, Bytes label, Bytes target) {
        if (label.size() > 80) throw Unmapped{0x47e57f};
        const auto topic = m.u32(current, 0x47e3d6);
        const auto previous = m.u32(topic + 16, 0x47e3db);
        const auto link = allocate(101);
        m.w32(link + 97, previous, 0x47e3e5);
        m.w16(link, y, 0x47e3eb);
        m.w16(link + 2, y + 16, 0x47e3f7);
        m.w16(link + 4, x, 0x47e3fc);
        m.w32(previous ? previous + 93 : topic + 12, link, 0x47e41a);
        m.w32(topic + 16, link, 0x47e427);
        std::copy(label.begin(), label.end(), menu.heap.block(link).begin() + 8);
        m.w16(link + 6, right, 0x47e59a);
        if (!target.empty() && (target.front() == 'p' || target.front() == 'P')) {
            m.w8(link + 92, 1, 0x47e5cb);
            m.w32(link + 88, number(target.subspan(1)), 0x47e5d4);
        } else if (!target.empty() && target.front() >= '0' && target.front() <= '9') {
            m.w32(link + 88, number(target), 0x47e5b7);
        } else m.w8(link + 92, 0xff, 0x47e5e6);
    }

    // 0x47e434, EAX link pass, EDX x, EBX y, ECX line height,
    // stacked width and string, RET 8. In the link pass a bracketed
    // phrase stays together. The print pass wraps the stripped text.
    void layout(Bytes bytes, bool links, int x, int y, int width) {
        if (bytes.empty() || !bytes.front()) return;
        const auto advance = [&](std::uint8_t c) { return glyph_advance(menu.resources, menu.text, c); };
        std::size_t start = 0;
        for (;;) {
            auto end = start;
            int used = 0;
            for (;;) {
                const auto word = end;
                while (end < bytes.size() && bytes[end] > 1 && bytes[end] != ' ') {
                    if (links && bytes[end] == '[') {
                        const auto mark = separator(bytes, end + 1, '^');
                        const auto close = separator(bytes, mark + 1, ']');
                        const auto label = bytes.subspan(end + 1, mark - end - 1);
                        const auto left = x + used;
                        for (auto c : label) used += advance(c);
                        append_link(left, y, x + used, label, bytes.subspan(mark + 1, close - mark - 1));
                        end = close + 1;
                    } else used += advance(bytes[end++]);
                }
                if (used > width) {
                    if (word == start) throw Unmapped{0x47e618};
                    end = word - 1;
                    break;
                }
                if (end == bytes.size() || bytes[end] != ' ') break;
                used += advance(bytes[end++]);
            }
            if (!links) print(x, y, bytes.subspan(start, end - start));
            if (end == bytes.size() || !bytes[end]) return;
            y += 16;
            start = end + 1;
            if (bytes[end] == ' ')
                while (start < bytes.size() && bytes[start] == ' ') ++start;
        }
    }

    // 0x47e66c. Returning to a prior topic reuses its links.
    void load(bool create_links) {
        menu.heap.free(m.u32(buffer, 0x47e678));
        m.w32(buffer, 0, 0x47e68b);
        const auto node = m.u32(current, 0x47e691);
        const auto data = menu.resources.entry(m.u32(node, 0x47e696));
        const auto length = separator(data, 0, 0);
        const auto address = allocate(length + 20);
        m.w32(buffer, address, 0x47e6b9);
        auto output = menu.heap.block(address).begin();
        std::size_t pos = 0;
        if (length >= 3 && data[0] == '[' && data[1] == '^' && (data[2] == 'p' || data[2] == 'P')) {
            const auto image = table(0x4ba43c, number(data.subspan(3)));
            m.w32(node + 8, 0, 0x47e709);
            m.w32(node + 12, 0, 0x47e710);
            m.w32(node + 16, 0, 0x47e717);
            m.w32(node + 4, image, 0x47e71e);
            pos = separator(data, 3, ']') + 1;
        } else m.w32(node + 8, 1, 0x47e732);
        while (pos < length) {
            if (data[pos] != '[') {
                *output++ = data[pos++];
                continue;
            }
            const auto mark = separator(data, pos + 1, '^');
            output = std::copy(data.begin() + pos + 1, data.begin() + mark, output);
            pos = separator(data, mark + 1, ']') + 1;
        }
        if (create_links) layout(data.first(length + 1), true, 40, 43, 560);
    }

    // 0x47e7ac appends a destination. 0x47e874 replaces the tip of
    // the same history chain when the player uses an arrow.
    void push(unsigned id, unsigned parent) {
        if (id < first || id > last) throw Unmapped{0x47e8bb};
        const auto node = allocate(28);
        m.w32(node, id, 0x47e865);
        m.w32(node + 24, parent, 0x47e834);
        m.w32(parent ? parent + 20 : root, node, 0x47e831);
        m.w32(current, node, 0x47e83d);
        load(true);
    }

    void free_node(unsigned node) {
        for (auto link = m.u32(node + 12, 0x47ea28); link;) {
            const auto next = m.u32(link + 93, 0x47ea2f);
            menu.heap.free(link);
            link = next;
        }
        menu.heap.free(node);
    }

    void back() {
        const auto node = m.u32(current, 0x47efd0);
        if (node != m.u32(root, 0x47efcb)) {
            const auto parent = m.u32(node + 24, 0x47efdf);
            free_node(node);
            m.w32(current, parent, 0x47effb);
            m.w32(parent + 20, 0, 0x47f003);
            load(false);
        } else if (m.u32(node, 0x47f014) != first) {
            free_node(node);
            push(first, 0);
        }
    }

    int coord(unsigned at) const {
        return static_cast<std::int16_t>(m.u16(at, 0x47eacf));
    }

    void underline(unsigned link, unsigned colour) {
        const auto clip = menu.draw.clip;
        const auto y = coord(link) + 14;
        menu.blitter.line_to(menu.display.back, {clip.x_min, clip.y_min, clip.x_max, clip.y_max},
                             coord(link + 4), y, coord(link + 6), y, colour);
    }

    // 0x47eaa8(1) underlines every link on each call. Reprint their
    // labels only when the first matching inclusive rectangle changes.
    bool highlight() {
        const auto x = coord(0x4c2c25), y = coord(0x4c2c27);
        const auto head = m.u32(m.u32(current, 0x47eabb) + 12, 0x47eac6);
        unsigned index = 0, pick = none;
        for (auto p = head; p; p = m.u32(p + 93, 0x47eb41), ++index) {
            if (pick == none && y >= coord(p) && y <= coord(p + 2) && x >= coord(p + 4) && x <= coord(p + 6))
                pick = index;
            underline(p, 15);
        }
        if (pick == m.u32(hover, 0x47eb46)) return false;
        m.w32(hover, pick, 0x47eb58);
        index = 0;
        for (auto p = head; p; p = m.u32(p + 93, 0x47ebe5), ++index) {
            if (index == pick) {
                font(0x800100e8);
                underline(p, 9);
            }
            print(coord(p + 4), coord(p), menu.heap.block(p).subspan(8, 80));
            if (index == pick) font(0x800100e7);
        }
        return true;
    }

    void flip() { check(present_screen(m, menu.display)); }

    // 0x47eedc. Reapply the prior hover index to repaint the second page.
    void refresh() {
        const auto before = m.u32(hover, 0x47eeec);
        if (highlight()) {
            flip();
            m.w32(hover, before, 0x47ef05);
            highlight();
            flip();
        }
    }

    // 0x47ec1c. The illustration replaces the panel, changing the
    // origin and wrap width for the visible text only.
    void draw() {
        check(blit_screen(m, menu.display, 0, 0, 480, 640, 0));
        const auto topic = m.u32(current, 0x47ec36);
        const bool panel = m.u32(topic + 8, 0x47ec3b) != 0;
        m.w32(0x4ba44c, !panel, 0x47ec52);
        if (panel) menu.panel_box(0x800100c5 + side, 16, 25, 25, 36, m.u32(0x4c29ec, 0x410988));
        else menu.sprite(m.u32(topic + 4, 0x47ec71), 0, 0, 0);
        layout(menu.heap.block(m.u32(buffer, 0x47ec8c)), false, panel ? 40 : 16,
               panel ? 43 : 28, panel ? 560 : 594);
        const auto buttons = 0x8004000a + side;
        menu.sprite(buttons, 6, 208, 363);
        menu.sprite(buttons, 9, 313, 374);
        if (panel) highlight();
        const auto choice = m.u32(pressed, 0x47ed23);
        if (choice < 2) menu.sprite(buttons, 7 + choice, 208, 363);
        else if (choice < 4) menu.sprite(buttons, 8 + choice, 313, 374);
    }

    void paint(bool focus) {
        for (int pass = 0; pass < 2; ++pass) {
            font(0x800100e9);
            menu.draw_paused_game();
            font(0x800100e7);
            draw();
            if (focus) refresh();
            else highlight();
            flip();
        }
    }

    void enter() {
        check(show_notice(m, menu.resources, 0x800100b9 + side, 0, 0, none, 0, &menu.display));
        m.w32(0x4b6e88, m.u32(0x4b6e84, 0x47e93c), 0x47e946);
        m.w32(0x4b6e84, 7, 0x47e94b);
        m.w32(hover, none - 1, 0x47e956);
        const auto* archive = menu.resources.archive(0);
        if (!archive) throw Unmapped{0x41094c};
        for (unsigned i = 0; i < 2; ++i) {
            const auto offset = archive->entry_offset(0x66b + i);
            if (!offset) throw Unmapped{0x41094c};
            m.w32(0x4ba438 + 4 * i, *offset, 0x47e961);
        }
        font(0x800100e7);
        push(first, 0);
        paint(false);
        m.w32(0x4ba45c, 1, 0x47ea1a);
        font(0x800100e7);
    }

    void leave() {
        m.w32(0x4ba438, 0, 0x47f33b);
        menu.heap.free(m.u32(buffer, 0x47f335));
        m.w32(buffer, 0, 0x47f34e);
        for (auto p = m.u32(root, 0x47f354); p;) {
            const auto next = m.u32(p + 20, 0x47f35d);
            free_node(p);
            p = next;
        }
        m.w32(0x4ba45c, 0, 0x47f37c);
        font(0x800100e9);
    }

    void idle() {
        const auto now = m.u32(0x4c29ec, 0x410988);
        if (m.u8(0x4ba434, 0x47f2f4)) {
            draw();
            refresh();
            flip();
            m.w8(0x4ba434, m.u8(0x4ba434, 0x47f30c) - 1, 0x47f30c);
        }
        if (now >= m.u32(0x4b2744, 0x47f312)) {
            refresh();
            m.w32(0x4b2744, now + 62, 0x47f322);
        }
    }

    void redraw() {
        m.w8(0x4ba434, 2, 0x47f1b4);
        idle();
        idle();
    }

    // 0x47ee84 checks in table order. The arrow rectangles share y=398.
    unsigned button(unsigned point) const {
        const auto x = static_cast<std::int16_t>(point), y = static_cast<std::int16_t>(point >> 16);
        for (unsigned p = 0x4ba460; p < 0x4ba488; p += 10)
            if (y >= coord(p + 4) && y <= coord(p + 8) && x >= coord(p + 2) && x <= coord(p + 6))
                return coord(p);
        return none;
    }

    void press(unsigned point) {
        const auto hit = button(point);
        const auto link = m.u32(hover, 0x47f196);
        m.w32(pressed, hit, 0x47f19c);
        m.w32(held, link, 0x47f1a1);
        if (hit != none || link != none) redraw();
    }

    void release(unsigned point) {
        const auto hit = button(point);
        if (hit == m.u32(pressed, 0x47ef75)) {
            if (hit == 0) {
                if (m.u32(0x4b66ec, 0x47ef94) == 1) throw Unmapped{0x488278};
                m.w32(0x4b2638, 1, 0x414059);
                leave();
                m.w32(0x4b25a4, 0x41fd58, 0x41406c);
                m.w8(0x4b264c, 0xff, 0x41ff6f);
                m.w32(0x4b2638, 0, 0x41407e);
                m.w32(0x4b6e84, 5, 0x47efbc);
            } else if (hit == 1) back();
            else if (hit == 2 || hit == 3) {
                const auto node = m.u32(current, 0x47f054);
                const auto id = m.u32(node, 0x47f059);
                if (hit == 2 ? id > first : id < last) {
                    const auto parent = m.u32(node + 24, 0x47e881);
                    free_node(node);
                    push(hit == 2 ? id - 1 : id + 1, parent);
                }
            }
        }
        const bool active = m.u32(0x4b6e84, 0x47f07f) == 7;
        const auto pick = m.u32(held, 0x47f08c);
        if (active && pick != none && pick == m.u32(hover, 0x47f091)) {
            const auto node = m.u32(current, 0x47f0a4);
            auto link = m.u32(node + 12, 0x47f0ae);
            for (unsigned i = 0; i < pick; ++i) link = m.u32(link + 93, 0x47f0b6);
            if (!m.u8(link + 92, 0x47f0bd)) push(table(0x4ba438, m.u32(link + 88, 0x47f0c3)), node);
        }
        m.w32(pressed, none, 0x47f166);
        m.w32(held, none, 0x47f16c);
        if (active) redraw();
    }
};

// EAX message, EDX wParam, EBX packed point. Plain RET. The original
// does not dismiss help in response to a key.
Passage MainMenu::help_screen(unsigned message, unsigned argument) {
    HelpScreen screen{*this, memory, memory.u8(0x4b342e, 0x47f2b8)};
    switch (message) {
    case 0x1402: screen.enter(); break;
    case 0x1403: screen.leave(); break;
    case 0x1401: screen.idle(); break;
    case 0x1c: screen.paint(true); break;
    case 0x201: screen.press(argument); break;
    case 0x202: screen.release(argument); break;
    default: return {};
    }
    return {1, 0};
}

}  // namespace ww1
