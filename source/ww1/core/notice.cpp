#include "core/notice.hpp"
#include "core/graphics.hpp"

namespace ww1 {
namespace {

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

}  // namespace

Passage notice_frame_size(Memory& memory, const Resources& resources, std::uint32_t id, std::uint32_t frame,
                          std::uint32_t at) {
    return guarded([&]() -> std::uint32_t {
        memory.w16(at, 0, 0x41195d);
        memory.w16(at + 2, 0, 0x411962);
        if (id == 0) return 0;  // 0x411968
        const std::span<const std::uint8_t> entry = resources.entry(id);  // 0x410934, 0x41094c
        if (entry.empty()) throw Unmapped{0x411995};
        const auto byte = [&](std::uint32_t offset, std::uint32_t pc) {
            if (offset >= entry.size()) throw Unmapped{pc};
            return entry[offset];
        };
        if ((byte(5, 0x411998) & 0x10) == 0) return 0;
        if (static_cast<std::int32_t>(frame) < 0) return 0;  // 0x41199e
        const std::uint32_t count = byte(0x18, 0x4119a4) | static_cast<std::uint32_t>(byte(0x19, 0x4119a4)) << 8;
        if (static_cast<std::int32_t>(frame) >= static_cast<std::int32_t>(count)) return 0;  // 0x4119a8
        const std::uint32_t table = byte(0x10, 0x4119ac) | static_cast<std::uint32_t>(byte(0x11, 0x4119ac)) << 8 |
                                    static_cast<std::uint32_t>(byte(0x12, 0x4119ac)) << 16 |
                                    static_cast<std::uint32_t>(byte(0x13, 0x4119ac)) << 24;
        const std::uint32_t first = table + 2 * frame;  // 0x4119af-0x4119b8, 32-bit
        const std::uint8_t width = byte(first, 0x4119ba);
        memory.w16(at, width, 0x4119be);
        const std::uint8_t height = byte(first + 1, 0x4119c1);
        memory.w16(at + 2, height, 0x4119c6);
        return height;
    });
}

Passage advance_notice(Memory& memory, const Resources& resources, const NoticeMessage& message) {
    return guarded([&]() -> std::uint32_t {
        if (static_cast<std::int8_t>(memory.u8(0x4c2c24, 0x413c9d)) <= 0 ||
            !memory.u8(0x4c2d65, 0x413caa) ||
            memory.u32(0x4c29ec, 0x413cb7) < memory.u32(0x4c2d66, 0x413cbc)) return 0;

        const auto mode = memory.u8(0x4c2d65, 0x413cc8);
        const auto step = [&](std::uint32_t pc) {
            return static_cast<std::int32_t>(memory.u32(0x4c2d61, pc)) >> 24;
        };
        if (mode == 1) {
            const auto frame = memory.u32(0x4c2c31, 0x413cdf);
            if (frame == memory.u32(0x4c2d60, 0x413ce4)) {
                memory.w32(0x4c2c31, memory.u32(0x4c2d5c, 0x413cec), 0x413cf1);
            } else {
                const auto delta = step(0x413cf8);
                memory.w32(0x4c2c31, memory.u32(0x4c2c31, 0x413cfd) + delta, 0x413d08);
            }
        } else if (mode == 2) {
            const auto delta = step(0x413d10);
            const auto frame = memory.u32(0x4c2c31, 0x413d15) + delta;
            const auto first = memory.u32(0x4c2d5c, 0x413d20);
            memory.w32(0x4c2c31, frame, 0x413d26);
            if (frame == first || frame == memory.u32(0x4c2d60, 0x413d30))
                memory.w8(0x4c2d64, static_cast<std::uint8_t>(-delta), 0x413d38);
        }

        bool finished = false;
        const auto current = memory.u32(0x4c2c31, 0x413d3e);
        if (current == memory.u32(0x4c2d5c, 0x413d43)) {
            const auto repeats = memory.u32(0x4c2d58, 0x413d4b);
            if (repeats != 0xffffffffu) {
                memory.w32(0x4c2d58, repeats - 1, 0x413d59);
                finished = repeats == 1;
                if (finished) memory.w8(0x4c2d65, 0, 0x413d6a);
            }
        }
        const auto now = memory.u32(0x4c29ec, 0x413d70);
        const auto delay = memory.u32(0x4c2d6a, 0x413d75);
        const auto frame = memory.u32(0x4c2c31, 0x413d82);
        memory.w32(0x4c2d66, now + delay, 0x413d88);
        value(notice_frame_size(memory, resources, memory.u32(0x4c2c2d, 0x413d8d), frame, 0x4c2c29));
        if (finished) {
            if (!message) throw Unmapped{0x413da4};
            value(message(0x1404, 0, 0));
        }
        return 1;
    });
}

namespace {
Rect read_rect(Memory& m, std::uint32_t at) {
    auto word = [&](unsigned offset) { return static_cast<std::int32_t>(m.u32(at + offset, 0x412fe0)); };
    return {word(0), word(4), word(8), word(12)};
}

void write_rect(Memory& m, std::uint32_t at, Rect r, std::uint32_t pc) {
    m.w32(at, r.left, pc);
    m.w32(at + 4, r.top, pc + 1);
    m.w32(at + 8, r.right, pc + 2);
    m.w32(at + 12, r.bottom, pc + 3);
}

void checked(DrawResult result) {
    if (result.unported) throw Unmapped{result.unported};
}
}  // namespace

Surface8& IndexedNoticeDevice::surface(std::uint32_t handle) {
    if (handle == 0x4c2c35) return layers[0];
    if (handle == 0x4c2cc5) return layers[1];
    throw Unmapped{0x412fe0};
}

void IndexedNoticeDevice::release(std::uint32_t handle) {
    surface(handle) = {};
}

std::int32_t IndexedNoticeDevice::create(Memory& m, std::uint32_t, std::uint32_t desc,
                                         std::uint32_t output, std::uint32_t outer) {
    const auto pc = output == 0x4c2c35 ? 0x413bebu : 0x413c2eu;
    if (outer || desc != output + 4 || m.u32(desc, pc) != 0x6c || m.u32(desc + 4, pc) != 6)
        throw Unmapped{pc};
    const auto height = m.u32(desc + 8, pc);
    const auto width = m.u32(desc + 12, pc);
    if (!width || !height || width > 0xffff || height > 0xffff) throw Unmapped{pc};
    auto& target = surface(output);
    target = {static_cast<int>(width), static_cast<int>(height), std::vector<std::uint8_t>(width * height)};
    m.w32(output, output, pc);
    return 0;
}

// 0x413ab4. Release is gated solely by the first handle.
void NoticeLayers::build_surfaces(Memory& m) {
    if (const auto first = m.u32(0x4c2c35, 0x413aba)) {
        if (!device) throw Unmapped{0x413ac9};
        device->release(first);
        const auto second = m.u32(0x4c2cc5, 0x413acc);
        if (!second) throw Unmapped{0x413ad2};
        device->release(second);
        m.w32(0x4c2c35, 0, 0x413ad9);
        m.w32(0x4c2cc5, 0, 0x413adf);
        m.w8(0x4c2d55, 0, 0x413ae9);
        m.w8(0x4c2d56, 0, 0x413aef);
    }
    const auto entry = resources.entry(m.u32(0x4c2c2d, 0x413af5));
    const auto first = static_cast<std::int32_t>(m.u32(0x4c2d5c, 0x413afa));
    if (first < 0) return;
    if (entry.empty()) throw Unmapped{0x413b0b};
    const auto last = static_cast<std::int32_t>(m.u32(0x4c2d60, 0x413b3c));
    std::uint32_t width = 0, height = 0;
    // The first frame is measured even for a reversed range.
    for (auto index = first;; ++index) {
        const auto frame = d3gr_frame(entry, index);
        if (!frame) return;
        if (frame->height > height) height = frame->height;
        if (frame->width > width) width = frame->width;
        if (index >= last) break;
    }

    for (unsigned layer = 0; layer < 2; ++layer) {
        const auto slot = 0x4c2c35u + layer * 0x90u;
        const auto desc = slot + 4;
        if (layer) m.w32(desc + 4, 6, 0x413bff);
        const auto caps = m.u32(0x4b25fc, layer ? 0x413c05 : 0x413bb7);
        if (!layer) m.w32(desc + 8, height, 0x413bc1);
        m.w32(desc + 0x68, caps, layer ? 0x413c0f : 0x413bc7);
        const auto dd = m.u32(0x4c2b28, layer ? 0x413c14 : 0x413bd1);
        if (layer) m.w32(desc + 8, height, 0x413c19);
        else m.w32(desc, 0x6c, 0x413bd6);
        if (!dd) throw Unmapped{layer ? 0x413c20u : 0x413bddu};
        m.w32(desc + 12, width, layer ? 0x413c22 : 0x413bdf);
        if (layer) m.w32(desc, 0x6c, 0x413c28);
        else m.w32(desc + 4, 6, 0x413be5);
        if (!device) throw Unmapped{layer ? 0x413c2eu : 0x413bebu};
        state.last_result = device->create(m, dd, desc, slot, 0);
        m.w32(0x4c2c1c, state.last_result, layer ? 0x413c31 : 0x413bf5);
    }
}

void NoticeLayers::erase_layer(Memory& m, std::uint32_t surface, std::uint32_t layer) {
    if (!m.u8(0x4c2d55 + layer, 0x413c48) || static_cast<std::int8_t>(m.u8(0x4c2c24, 0x413c51)) <= 0) return;
    const auto slot = 0x4c2c35u + 0x90u * layer;
    auto& saved = resolve(m.u32(slot, 0x413c7c));
    checked(blit(blitter, state, saved, read_rect(m, slot + 0x80), &resolve(surface),
                 read_rect(m, slot + 0x70), 0, false));
    m.w8(0x4c2d55 + layer, 0, 0x413c8b);
}

void NoticeLayers::draw(Memory& m, std::uint32_t surface, std::uint32_t layer) {
    if (static_cast<std::int8_t>(m.u8(0x4c2c24, 0x413e37)) <= 0) return;
    value(advance_notice(m, resources, message));
    const auto height = static_cast<std::int32_t>(m.u32(0x4c2c29, 0x413e53)) >> 16;
    const auto y = (static_cast<std::int32_t>(m.u32(0x4c2c25, 0x413e62)) >> 16) - height;
    const auto frame = static_cast<std::int32_t>(m.u32(0x4c2c31, 0x413e67));
    const auto left = static_cast<std::int32_t>(m.u32(0x4c2c23, 0x413e73)) >> 16;
    const auto x = left - (static_cast<std::int32_t>(m.u32(0x4c2c27, 0x413e7b)) >> 16);
    draw_saved(m, m.u32(0x4c2c2d, 0x413e8a), frame, x, y, surface, 0x4c2c35u + layer * 0x90u);
    m.w8(0x4c2d55 + layer, 1, 0x413e94);
}

// 0x413710 as called at 0x413e8f with flags and colour key zero and a save slot.
void NoticeLayers::draw_saved(Memory& m, std::uint32_t id, std::int32_t frame, int x, int y,
                              std::uint32_t surface, std::uint32_t slot) {
    const auto entry = resources.entry(id);
    if (entry.empty() && frame >= 0) throw Unmapped{0x41372b};
    const auto f = d3gr_frame(entry, frame);
    if (!f) return;
    Rect src{0, 0, f->width, f->height};
    Rect dst{x + f->x, y + f->y, x + f->x + f->width, y + f->y + f->height};
    clip_rects(src, dst, notice_clip, 0);
    if (src.bottom <= src.top || src.right <= src.left) return;
    auto* sprite = frames(id, frame, state);
    if (!sprite) return;
    const auto keyed = set_source_key(blitter, state, *sprite, 0);
    m.w32(0x4c2c1c, state.last_result, 0x412e72);
    checked(keyed);
    write_rect(m, slot + 0x70, dst, 0x413848);
    write_rect(m, slot + 0x80, src, 0x413862);
    auto& target = resolve(surface);
    const auto saved = m.u32(slot, 0x413868);
    checked(blit(blitter, state, target, dst, saved ? &resolve(saved) : nullptr, src, 0, false));
    checked(blit(blitter, state, *sprite, src, &target, dst, 0, true));
}

// 0x410b5d through 0x410b6b, including the conditional redraw at 0x413dc0.
Passage tick_notice(Memory& memory, const Resources& resources, const NoticeMessage& message, NoticeScreen* screen) {
    const auto advanced = advance_notice(memory, resources, message);
    if (advanced.unported || !advanced.value) return advanced;
    return redraw_notice(memory, screen);
}

Passage redraw_notice(Memory& memory, NoticeScreen* screen) {
    return guarded([&]() -> std::uint32_t {
        if (memory.u32(0x4c2c10, 0x413dc3) || memory.u32(0x4c2b2c, 0x413dcd) ||
            memory.u32(0x4c2bf4, 0x413dd7) || memory.u32(0x4c2c14, 0x413de0) ||
            memory.u32(0x4c2b34, 0x413de9)) return 0;

        const auto layer = memory.u8(0x4c2dae, 0x413df7) ^ 1u;
        const auto surface = memory.u32(0x4c2c04, 0x413dfd);
        memory.w32(0x4c2b34, 1, 0x413e05);
        if (!screen) throw Unmapped{0x413c40};
        screen->erase_layer(memory, surface, layer);
        const auto next = memory.u8(0x4c2dae, 0x413e10) ^ 1u;
        screen->draw(memory, memory.u32(0x4c2c04, 0x413e1b), next);
        memory.w32(0x4c2b34, 0, 0x413e25);
        return 0;
    });
}

Passage show_notice(Memory& memory, const Resources& resources, std::uint32_t id, std::uint32_t first,
                    std::uint32_t last, std::uint32_t repeat, std::uint8_t mode, NoticeScreen* screen) {
    return guarded([&]() -> std::uint32_t {
        const std::uint8_t counter = memory.u8(0x4c2c24, 0x413ebe);
        if (counter == 1 && memory.u32(0x4c2bf4, 0x413ec9) == 0) {  // 0x413ec4-0x413ed1
            if (!screen) throw Unmapped{0x413c40};
            screen->erase_layer(memory, memory.u32(0x4c2c04, 0x413edb), memory.u8(0x4c2dae, 0x413ed3) ^ counter);
        }
        memory.w32(0x4c2c2d, id, 0x413eeb);
        memory.w32(0x4c2d5c, first, 0x413ef1);
        memory.w32(0x4c2c31, first, 0x413ef7);
        memory.w32(0x4c2d60, last, 0x413efd);
        memory.w8(0x4c2d64, 1, 0x413f08);
        memory.w8(0x4c2d65, mode, 0x413f14);
        memory.w32(0x4c2d6a, 0x64, 0x413f1b);
        memory.w8(0x4c2c24, static_cast<std::uint8_t>(counter - 1), 0x413f21);
        memory.w32(0x4c2d58, repeat, 0x413f2e);
        memory.w32(0x4c2d66, memory.u32(0x4c29ec, 0x413f27) + 0x64, 0x413f34);
        if (first == last) memory.w8(0x4c2d65, 0, 0x413f3f);  // 0x413f39
        if (memory.u8(0x4c2d65, 0x413f45) == 0) memory.w32(0x4c2d60, memory.u32(0x4c2d5c, 0x413f4e), 0x413f53);
        value(notice_frame_size(memory, resources, memory.u32(0x4c2c2d, 0x413f63), memory.u32(0x4c2c31, 0x413f5d),
                                0x4c2c29));
        if (!screen) throw Unmapped{0x413ab4};
        screen->build_surfaces(memory);
        const std::uint8_t now = memory.u8(0x4c2c24, 0x413f72);
        if (static_cast<std::int8_t>(now) <= 0) {  // 0x413f78
            const std::uint8_t back = static_cast<std::uint8_t>(now + 1);
            memory.w8(0x4c2c24, back, 0x413f80);
            if (back == 1 && memory.u32(0x4c2bf4, 0x413f8b) == 0) {
                if (!screen) throw Unmapped{0x413e30};
                screen->draw(memory, memory.u32(0x4c2c04, 0x413f9f), memory.u8(0x4c2dae, 0x413f94) ^ back);
            }
        }
        return 0;
    });
}

Passage hide_notice(Memory& memory, NoticeScreen* screen) {
    return guarded([&]() -> std::uint32_t {
        const std::uint8_t counter = memory.u8(0x4c2c24, 0x413fc9);
        if (counter == 1 && memory.u32(0x4c2bf4, 0x413fda) == 0) {  // 0x413fd2-0x413fdc
            if (!screen) throw Unmapped{0x413c40};
            screen->erase_layer(memory, memory.u32(0x4c2c04, 0x413fe6), memory.u8(0x4c2dae, 0x413fde) ^ counter);
        }
        memory.w8(0x4c2c24, static_cast<std::uint8_t>(counter - 1), 0x413ff0);
        return 0;
    });
}

Passage resume_notice(Memory& memory, NoticeScreen* screen) {
    return guarded([&]() -> std::uint32_t {
        const std::uint8_t counter = memory.u8(0x4c2c24, 0x413ff9);
        if (static_cast<std::int8_t>(counter) > 0) return 0;  // 0x413fff-0x414001
        const std::uint8_t next = static_cast<std::uint8_t>(counter + 1);
        memory.w8(0x4c2c24, next, 0x414007);
        if (next == 1 && memory.u32(0x4c2bf4, 0x414012) == 0) {  // 0x41400d-0x41401a
            if (!screen) throw Unmapped{0x413e30};
            screen->draw(memory, memory.u32(0x4c2c04, 0x414022), memory.u8(0x4c2dae, 0x41401c) ^ 1);
        }
        return 0;
    });
}

Passage start_closing_notice(Memory& memory, const Resources& resources, NoticeScreen* screen) {
    return guarded([&]() -> std::uint32_t {
        const std::uint32_t id = memory.u8(0x4b342e, 0x41fc98) - 0x7ffeff47u;  // 0x41fc94-0x41fc9f
        value(show_notice(memory, resources, id, 0, 0, 0xffffffffu, 0, screen));  // 0x41fca4
        return 0;
    });
}

}  // namespace ww1
