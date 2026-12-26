#include "core/main_menu.hpp"
#include "core/format.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace ww1 {
namespace {

void check(Passage result) {
    if (result.unported) throw Unmapped{result.unported};
}

std::string_view label(const Resources& resources, unsigned id) {
    const auto bytes = resources.entry(id);
    const auto end = std::find(bytes.begin(), bytes.end(), 0);
    if (end == bytes.end()) throw Unmapped{0x41094c};
    return {reinterpret_cast<const char*>(bytes.data()), static_cast<std::size_t>(end - bytes.begin())};
}

}  // namespace

// 0x471d44 from the main menu or 0x46fa6c from campaign options. The
// dispatcher sends 0x1403 to the previous screen and 0x1402 to Credits.
void MainMenu::enter_credits(unsigned previous) {
    memory.w32(0x5e1d80, previous, previous == 0x468bf0 ? 0x471d44 : 0x46fa76);
    memory.w32(0x4b2638, 1, 0x414059);
    if (previous == 0x468bf0) leave_main_screen();
    else leave_options();
    memory.w32(0x4b25a4, 0x471d54, 0x41406c);

    // 0x4718fc. Each visit allocates a new buffer. The original retains
    // the accumulated line count and leaves the previous allocation alone.
    if (!read_credits) throw Unmapped{0x4448f0};
    const auto file = read_credits();
    if (!file || file->size() > std::numeric_limits<std::uint32_t>::max() - 7)
        throw Unmapped{0x4448f0};
    const auto allocated = calloc_41056c(memory, heap, static_cast<unsigned>(file->size()));
    check(allocated);
    memory.w32(0x4b76bc, allocated.value, 0x471946);
    auto bytes = heap.block(allocated.value).first(file->size());
    std::copy(file->begin(), file->end(), bytes.begin());
    const auto stop = std::find(bytes.begin(), bytes.end(), 0x1b);
    if (stop == bytes.end()) throw Unmapped{0x471982};
    for (auto p = bytes.begin(); p != stop; ++p) {
        if (*p == '\n') {
            *p = 0;
            memory.w32(0x4b7740, memory.u32(0x4b7740, 0x471968) + 1, 0x471972);
        } else if (*p == '\r') {
            *p = ' ';
        }
    }
    memory.w32(0x5e1d90, 480, 0x471996);
    blank_pages();
    display.set_palette(memory, 0x8004005d);
    set_font(resources, text, 0x800100fd);
    check(show_notice(memory, resources, 0x8004005e, 0, 0, 0xffffffff, 0, &display));
    display.sound(memory, 0xffffffff);
    display.sound(memory, 12);
    check(hide_notice(memory, &display));
    memory.w8(0x4c2d57, 1, 0x414034);
    memory.w32(0x5e1d98, memory.u32(0x4c29ec, 0x410988), 0x471de6);
    memory.w32(0x4b2638, 0, 0x41407e);
}

// 0x471b81 and 0x471c7a use IDIV and a signed comparison. The threshold
// uses 12 even though 0x471c54 draws successive lines 13 pixels apart.
bool MainMenu::credits_at_end() const {
    const auto y = std::bit_cast<std::int32_t>(memory.u32(0x5e1d90, 0x471b72));
    const auto last = std::bit_cast<std::int32_t>(memory.u32(0x4b7740, 0x471b85) + 40);
    return -(y / 12) > last;
}

// 0x471a14 tests every rectangle, so two matching captions can both draw.
void MainMenu::draw_credit_caption() {
    const auto x = std::bit_cast<std::int16_t>(memory.u16(0x4c2c25, 0x413ea1));
    const auto y = std::bit_cast<std::int16_t>(memory.u16(0x4c2c27, 0x413eab));
    const TextTarget target{blitter, draw, frames, &display.back};
    bool matched = false;
    for (unsigned i = 0; i < 35; ++i) {
        const auto at = 0x4b7748 + i * 16;
        auto bound = [&](unsigned delta) { return std::bit_cast<std::int32_t>(memory.u32(at + delta, 0x471a40)); };
        if (x < bound(0) || x > bound(8) || y < bound(4) || y > bound(12)) continue;
        matched = true;
        move_to(text, 0, 3);
        const auto id = 0x8000044fu + 2 * i;
        auto message = format(label(resources, id), {});
        for (unsigned a = 0x4b15a4; const auto ch = memory.u8(a, 0x471ab6); ++a)
            message.push_back(static_cast<char>(ch));
        message += label(resources, id + 1);
        draw_centred(resources, text, target, 0, 3, 640,
                     {reinterpret_cast<const std::uint8_t*>(message.c_str()), message.size() + 1});
    }
    if (!matched) {
        move_to(text, 0, 3);
        draw_centred(resources, text, target, 0, 3, 640, resources.entry(0x80000495));
    }
}

void MainMenu::idle_credits(unsigned now) {
    if (std::bit_cast<std::int32_t>(now - memory.u32(0x5e1d98, 0x471df7)) <= 31) return;
    // 0x471b6c advances once even after a long clock interval.
    if (credits_at_end()) {
        memory.w8(0x4c2d57, 0, 0x41403e);
        check(resume_notice(memory, &display));
        constexpr auto id = 0x8004005cU;
        const auto frame = draw_frame(blitter, draw, frames, resources.entry(id), id,
                                      0, 0, 0, 0, &display.back, nullptr, 0);
        if (frame.unported) throw Unmapped{frame.unported};
        check(blit_screen(memory, display, 0, 0, 20, 640, 0));
        draw_credit_caption();
        check(present_screen(memory, display));
    } else if (const auto ptr = memory.u32(0x4b76bc, 0x471bce)) {
        auto y = memory.u32(0x5e1d90, 0x471bf6) - 2;
        memory.w32(0x5e1d90, y, 0x471c03);
        check(blit_screen(memory, display, 0, 0, 480, 640, 0));
        const TextTarget target{blitter, draw, frames, &display.back};
        std::span<const std::uint8_t> remaining = heap.block(ptr);
        while (!remaining.empty() && remaining.front() != 0x1b) {
            const auto end = std::find(remaining.begin(), remaining.end(), 0);
            if (end == remaining.end()) throw Unmapped{0x471c4a};
            const auto top = std::bit_cast<std::int32_t>(y);
            if (top >= -12 && top < 480)
                draw_centred(resources, text, target, 0, static_cast<std::int16_t>(top), 640, remaining);
            remaining = remaining.subspan(end - remaining.begin() + 1);
            y += 13;
        }
        if (remaining.empty()) throw Unmapped{0x471c52};
        check(present_screen(memory, display));
    } else {
        check(blit_screen(memory, display, 0, 0, 480, 640, 0));
    }
    memory.w32(0x5e1d98, now, 0x471e0b);
}

// 0x471c68. Any key or left press jumps during scrolling. The final
// page returns to its caller, which determines the music request.
void MainMenu::advance_credits() {
    if (!credits_at_end()) {
        memory.w32(0x5e1d90, 0u - (480 + 12 * memory.u32(0x4b7740, 0x471d18)), 0x471d38);
        return;
    }
    blank_pages();
    const auto previous = memory.u32(0x5e1d80, 0x471cc4);
    memory.w32(0x4b2638, 1, 0x414059);
    memory.w32(0x4b25a4, previous, 0x41406c);
    if (previous == 0x468bf0) enter_main_screen();
    else if (previous == 0x4713e8) enter_options();
    else throw Unmapped{0x471cc9};
    memory.w32(0x4b2638, 0, 0x41407e);
    display.sound(memory, 0xffffffff);
    display.sound(memory, previous == 0x468bf0 ? 10 : 11);
    display.set_palette(memory, 0x80010001);
    check(show_notice(memory, resources, 0x800100bd, 0, 0, 0xffffffff, 0, &display));
}

}  // namespace ww1
