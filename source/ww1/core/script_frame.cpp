#include "core/script_frame.hpp"

#include "core/ai_block.hpp"
#include "core/lists.hpp"
#include "core/passability.hpp"

namespace ww1 {

std::uint32_t ScriptFrame::value(const Passage& p) {
    if (p.unported) throw Unmapped{p.unported};
    return p.value;
}

void ScriptFrame::ai(std::uint32_t k, std::uint32_t profile, std::uint8_t flags, std::uint8_t c) {
    value(setup_ai_block(m, maps, k, profile, flags, c));
}

std::uint32_t ScriptFrame::scan(std::uint8_t type, std::int32_t owner, std::int32_t subtype, std::int32_t x0,
                                std::int32_t y0, std::int32_t x1, std::int32_t y1) {
    return value(scan_rect(m, heap, type, owner, subtype, x0, y0, x1, y1));
}

void ScriptFrame::unit_flag(std::uint32_t node, std::uint32_t mask, std::uint32_t op) {
    const std::uint32_t unit = m.u16(0x5044a2 + 0x7c * m.u32(node, 0), 0);
    value(flag_op(m, 0x4ea7a0 + 0x78 * unit + 0x23, mask, static_cast<std::uint8_t>(op)));
}

void ScriptFrame::flag_and_free(std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops) {
    while (list != 0) {
        const std::uint32_t node = list;
        for (const auto& [mask, op] : ops) unit_flag(node, mask, op);
        list = m.u32(node + 4, 0);
        heap.free(node);
    }
}

void ScriptFrame::flag_and_group_free(std::uint32_t mask, std::uint32_t op, std::uint32_t offset,
                                       std::uint32_t at) {
    while (list != 0) {
        const std::uint32_t node = list;
        unit_flag(node, mask, op);
        const std::uint32_t thing = m.u32(node, 0);
        if (m.u32(0x5044d1 + 0x7c * thing, at) == 0) singleton_group(offset, thing);
        list = m.u32(node + 4, 0);
        heap.free(node);
    }
}

void ScriptFrame::flag_and_free_skip(std::uint8_t skip, std::uint32_t at,
                                      std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops) {
    while (list != 0) {
        const std::uint32_t node = list;
        if (m.u8(0x5044a0 + 0x7c * m.u32(node, 0), at) != skip) {
            for (const auto& [mask, op] : ops) unit_flag(node, mask, op);
        }
        list = m.u32(node + 4, 0);
        heap.free(node);
    }
}

void ScriptFrame::flag_and_free_next(std::uint32_t mask, std::uint32_t op, std::uint32_t at) {
    while (list != 0) {
        const std::uint32_t node = list;
        unit_flag(node, mask, op);
        list = m.u32(node + 4, 0);
        heap.free(list);
        if (list != 0) throw Unmapped{at};
    }
}

void ScriptFrame::flag_walk(std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops) {
    for (std::uint32_t node = list; node != 0; node = m.u32(node + 4, 0)) {
        for (const auto& [mask, op] : ops) unit_flag(node, mask, op);
    }
}

void ScriptFrame::copy_to(std::uint32_t offset, std::uint32_t source) {
    for (std::uint32_t previous = 0; source != 0; source = m.u32(source + 4, 0)) {
        const std::uint32_t n = value(calloc_41056c(m, heap, 8));
        m.w32(n, m.u32(source, 0), 0);
        m.w32(n + 4, previous, 0);
        locals.at((offset - 8) / 4) = n;
        previous = n;
    }
}

std::uint32_t ScriptFrame::local(std::uint32_t offset, std::uint32_t at) const {
    const auto& v = locals.at((offset - 8) / 4);
    if (!v) throw Unmapped{at};
    return *v;
}

void ScriptFrame::set_local(std::uint32_t offset, std::uint32_t v) {
    locals.at((offset - 8) / 4) = v;
}

std::uint32_t ScriptFrame::copy_list_esi(std::uint32_t list, std::optional<std::uint32_t> esi,
                                          std::uint32_t at) {
    if (list == 0) {
        if (!esi) throw Unmapped{at};
        return *esi;
    }
    return value(ww1::copy_list(m, heap, list, 0));
}

std::uint32_t ScriptFrame::copy_head(std::uint32_t source, std::uint32_t at) {
    if (source == 0) throw Unmapped{at};
    std::uint32_t head = 0;
    for (std::uint32_t previous = 0; source != 0; source = m.u32(source + 4, 0)) {
        const std::uint32_t n = value(calloc_41056c(m, heap, 8));
        m.w32(n, m.u32(source, 0), 0);
        m.w32(n + 4, previous, 0);
        previous = head = n;
    }
    return head;
}

void ScriptFrame::arg(std::uint32_t v, std::uint32_t kind) {
    const std::uint32_t n = value(new_arg(m, heap, v, kind));
    m.w32(n + 8, args, 0);
    args = n;
}

std::uint32_t ScriptFrame::pair(std::uint16_t x, std::uint16_t y) {
    const std::uint32_t p = value(calloc_41056c(m, heap, 4));
    m.w16(p, x, 0);
    m.w16(p + 2, y, 0);
    return p;
}

void ScriptFrame::trigger(std::uint32_t cond, std::uint32_t action, std::uint32_t things, std::uint8_t c0,
                          std::uint8_t c1) {
    value(create_trigger(m, heap, cond, action, args, things, c0, c1, report));
}

void ScriptFrame::each(std::uint32_t cond, std::uint32_t action, std::uint32_t things, std::uint8_t c) {
    value(create_thing_triggers(m, heap, cond, action, args, things, c, report));
    value(free_args(m, heap, args));
}

void ScriptFrame::group(std::uint32_t list_) { value(group_things(m, heap, list_)); }

std::uint32_t ScriptFrame::cell(std::uint8_t type, std::uint8_t x, std::uint8_t y) {
    return value(thing_at(m, type, x, y));
}

void ScriptFrame::push(std::uint32_t& head, std::uint32_t v) {
    const std::uint32_t n = value(calloc_41056c(m, heap, 8));
    m.w32(n, v, 0x45ea64);
    m.w32(n + 4, head, 0x45ea68);
    head = n;
}

void ScriptFrame::singleton_group(std::uint32_t offset, std::uint32_t thing) {
    auto& slot = locals.at((offset - 8) / 4);
    slot = 0;
    push(*slot, thing);
    group(*slot);
}

void ScriptFrame::link_after_last(std::uint32_t a, std::uint32_t b, std::uint32_t at_read,
                                   std::uint32_t at_walk, std::uint32_t at_write) {
    std::uint32_t last = a;
    while (m.u32(last + 4, at_read) != 0) last = m.u32(last + 4, at_walk);
    m.w32(last + 4, b, at_write);
}

std::uint32_t ScriptFrame::local_player(std::uint32_t at) const { return m.u8(0x4b342c, at); }

std::uint32_t ScriptFrame::player_thing(std::uint32_t at) const { return m.u16(0x544192, at); }

std::uint32_t ScriptFrame::thing_y(std::uint32_t index, std::uint32_t at) const {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(m.u32(0x5044a4 + 0x7c * index, at)) >> 16);
}

std::uint32_t ScriptFrame::thing_x(std::uint32_t index, std::uint32_t at) const {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(m.u32(0x5044a2 + 0x7c * index, at)) >> 16);
}

}  // namespace ww1
