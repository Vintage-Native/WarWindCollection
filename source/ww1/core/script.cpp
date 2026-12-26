#include "core/script.hpp"

#include "core/script_frame.hpp"

namespace ww1 {
namespace {

constexpr std::uint32_t kSlots = 0x5e0ae0;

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

std::uint32_t slot_for(Memory& m, std::uint32_t record, const MessageSink& report) {
    for (std::uint32_t i = 0; i < 0x32; ++i)
        if (m.u32(kSlots + 4 * i, i == 0 ? 0x460389 : 0x4603ae) == 0) {
            m.w32(kSlots + 4 * i, record, i == 0 ? 0x460397 : 0x4603b7);
            return i;
        }
    if (report(1, 0x4b1268)) throw Unmapped{0x4603ca};  // "Too many triggers created!"
    return 0x32;
}

std::uint32_t make_trigger(Memory& m, Heap& heap, std::uint32_t condition, std::uint32_t action, std::uint32_t args,
                           std::uint32_t things, std::uint8_t c0, std::uint8_t c1, const MessageSink& report) {
    const std::uint32_t record = value(calloc_41056c(m, heap, 0x12));  // 0x4603ec
    if (things == 0) {
        heap.free(record);  // 0x4603f5
        return 0;
    }
    m.w32(record, condition, 0x4603ff);
    m.w32(record + 4, action, 0x460401);
    m.w32(record + 8, args, 0x460404);
    m.w32(record + 0xc, things, 0x460407);
    m.w8(record + 0x11, c1, 0x46040e);
    m.w8(record + 0x10, c0, 0x460415);
    const std::uint32_t slot = slot_for(m, record, report);  // 0x460418
    for (std::uint32_t n = things; n != 0; n = m.u32(n + 4, 0x460472)) {
        const std::uint32_t t = 0x5044a0 + 0x7c * m.u32(n, 0x460423);
        value(push_value(m, heap, t + 0x51, slot));  // 0x460433, on a local copy of T.+0x51 written back
        m.w32(t + 0x29, action, 0x460447);
        m.w32(t + 0x2d, 0, 0x460452);
        value(flag_op(m, t + 0x10, 0x800, 2));  // 0x46046d
    }
    return 0;
}

}  // namespace

Passage run_scenario_script(Memory& memory, Heap& heap, std::span<std::uint8_t> maps, const MessageSink& report) {
    return guarded([&] {
        const std::uint32_t target = value(script_dispatch(memory, heap));
        if (target == 0) return 0U;
        ScriptFrame frame{memory, heap, maps, report};
        if (!run_script_case(frame, target)) throw Unmapped{target};  // not ported yet (TASKS 2.1k6 part 7)
        return 0U;
    });
}

Passage script_dispatch(Memory& memory, Heap& heap) {
    return guarded([&] {
        value(free_triggers(memory, heap));  // 0x46061e
        for (std::uint32_t n = value(scan_rect(memory, heap, 2, 0, 5, 0, 0, 0xbf, 0xbf)); n != 0;) {  // 0x46063a
            const std::uint32_t unit = memory.u16(0x5044a0 + 0x7c * memory.u32(n, 0x460649) + 2, 0x46064c);
            value(flag_op(memory, 0x4ea7a0 + 0x78 * unit + 0x23, 0x100, 1));  // 0x46066d
            const std::uint32_t next = memory.u32(n + 4, 0x460675);
            heap.free(n);  // 0x46067d
            n = next;
        }
        const std::uint32_t mode = memory.u32(0x4b66ec, 0x46068a);
        if (mode != 0 && mode != 2) return 0U;  // 0x460699
        const std::uint32_t side = memory.u8(0x544122, 0x4606a1);
        const std::uint32_t id =
            memory.u32(0x4b2774 + 0x2c * side + 4 * memory.u32(0x4b66e8, 0x4606bc), 0x4606c1);
        if (id - 1 > 0x4a) return 0U;  // 0x4606cc
        const std::uint32_t target = memory.u32(0x4604e0 + 4 * (id - 1), 0x4606d2);
        return target == 0x4682d3 ? 0U : target;
    });
}

Passage free_triggers(Memory& memory, Heap& heap) {
    return guarded([&] {
        for (std::uint32_t i = 0; i < 0x32; ++i) {
            const std::uint32_t record = memory.u32(kSlots + 4 * i, 0x46017c);
            if (record == 0) continue;
            value(free_args(memory, heap, memory.u32(record + 8, 0x460186)));  // 0x460189
            const std::uint32_t things = memory.u32(record + 0xc, 0x46018e);
            memory.w32(record + 8, 0, 0x460191);
            for (std::uint32_t n = things; n != 0;) {
                const std::uint32_t next = memory.u32(n + 4, 0x46019a);
                heap.free(n);  // 0x46019d
                n = next;
            }
            memory.w32(record + 0xc, 0, 0x4601a8);
            heap.free(record);  // 0x4601ab
            memory.w32(kSlots + 4 * i, 0, 0x4601b0);
        }
        return 0U;
    });
}

Passage take_trigger_slot(Memory& memory, std::uint32_t record, const MessageSink& report) {
    return guarded([&] { return slot_for(memory, record, report); });
}

Passage create_trigger(Memory& memory, Heap& heap, std::uint32_t condition, std::uint32_t action, std::uint32_t args,
                       std::uint32_t things, std::uint8_t c0, std::uint8_t c1, const MessageSink& report) {
    return guarded([&] { return make_trigger(memory, heap, condition, action, args, things, c0, c1, report); });
}

Passage create_thing_triggers(Memory& memory, Heap& heap, std::uint32_t condition, std::uint32_t action,
                              std::uint32_t args, std::uint32_t things, std::uint8_t c, const MessageSink& report) {
    return guarded([&] {
        for (std::uint32_t n = things; n != 0;) {
            std::uint32_t one = 0;  // [esp]
            const std::uint32_t node = value(calloc_41056c(memory, heap, 8));  // 0x45ea50 on the local
            memory.w32(node, memory.u32(n, 0x46049f), 0x45ea64);
            memory.w32(node + 4, one, 0x45ea7c);
            one = node;
            const std::uint32_t copy = value(copy_args(memory, heap, args, action, condition));  // 0x4604b9
            make_trigger(memory, heap, condition, action, copy, one, c, 1, report);  // 0x4604c2
            const std::uint32_t next = memory.u32(n + 4, 0x4604c9);
            heap.free(n);  // 0x4604cc
            n = next;
        }
        return 0U;
    });
}

}  // namespace ww1
