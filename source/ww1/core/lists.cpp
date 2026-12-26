#include "core/lists.hpp"

#include "core/passability.hpp"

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

std::uint32_t alloc(Memory& m, Heap& heap, std::uint32_t size) { return value(calloc_41056c(m, heap, size)); }

std::uint32_t copy_things(Memory& m, Heap& heap, std::uint32_t from, std::uint32_t copy) {
    for (std::uint32_t previous = 0; from != 0; from = m.u32(from + 4, 0x45eb2f)) {
        const std::uint32_t n = alloc(m, heap, 8);
        m.w32(n, m.u32(from, 0x45eb26), 0x45eb28);
        m.w32(n + 4, previous, 0x45eb2a);
        copy = previous = n;
    }
    return copy;
}

std::uint32_t deep_copy(Memory& m, Heap& heap, std::uint32_t src, std::uint32_t& edi, std::uint32_t& ebp) {
    std::uint32_t head = 0, tail = 0;  // [esp], [esp+4]
    for (; src != 0; src = m.u32(src + 8, 0x45e76e)) {
        const std::uint32_t kind = m.u32(src + 4, 0x45e558);
        std::uint32_t data = 0;
        bool made = true;
        switch (kind) {
        case 0:
        case 2: data = m.u32(src, 0x45e577); break;
        case 3: {
            data = alloc(m, heap, 8);
            m.w32(data, m.u32(m.u32(src, 0x45e5c2), 0x45e5c4), 0x45e5c6);
            m.w32(data + 4, m.u32(m.u32(src, 0x45e5c8) + 4, 0x45e5ca), 0x45e5d0);
            break;
        }
        case 4: {
            data = alloc(m, heap, 4);
            m.w16(data, m.u16(m.u32(src, 0x45e62a), 0x45e62c), 0x45e62f);
            m.w16(data + 2, m.u16(m.u32(src, 0x45e632) + 2, 0x45e634), 0x45e638);
            break;
        }
        case 5: {  // 0x45e670: the callee saves EDI and EBP, so the nested copy sees ours but keeps its own
            std::uint32_t inner_edi = edi, inner_ebp = ebp;
            data = deep_copy(m, heap, m.u32(src, 0x45e66e), inner_edi, inner_ebp);
            break;
        }
        case 1: {
            std::uint32_t& reg = head != 0 ? edi : ebp;
            reg = copy_things(m, heap, m.u32(src, 0x45e6c9), reg);
            data = reg;
            break;
        }
        default: made = false;
        }
        if (made) {
            const std::uint32_t n = alloc(m, heap, 0xc);
            m.w32(n, data, 0x45e588);
            m.w32(n + 4, kind, 0x45e58e);
            if (head != 0) m.w32(tail + 8, n, 0x45e591);
            else tail = n;
        }
        if (head != 0) tail = m.u32(tail + 8, 0x45e75e);  // 0x45e754
        else head = tail;
    }
    return head;
}

}  // namespace

Passage new_arg(Memory& memory, Heap& heap, std::uint32_t v, std::uint32_t kind) {
    return guarded([&] {
        const std::uint32_t n = alloc(memory, heap, 0xc);
        memory.w32(n + 8, 0, 0x45e50d);
        memory.w32(n, v, 0x45e514);
        memory.w32(n + 4, kind, 0x45e516);
        return n;
    });
}

Passage push_value(Memory& memory, Heap& heap, std::uint32_t head, std::uint32_t v) {
    return guarded([&] {
        const std::uint32_t old = memory.u32(head, 0x45ea54);
        const std::uint32_t n = alloc(memory, heap, 8);
        memory.w32(n, v, 0x45ea64);
        memory.w32(n + 4, old, 0x45ea68);
        memory.w32(head, n, 0x45ea6b);
        return n;
    });
}

Passage find_value(const Memory& memory, std::uint32_t v, std::uint32_t list) {
    return guarded([&] {
        for (; list != 0; list = memory.u32(list + 4, 0x45ea91))
            if (memory.u32(list, 0x45ea8d) == v) break;
        return list;
    });
}

Passage copy_list(Memory& memory, Heap& heap, std::uint32_t list, std::uint32_t esi) {
    return guarded([&] { return copy_things(memory, heap, list, esi); });
}

Passage append_list(Memory& memory, std::uint32_t a, std::uint32_t b) {
    return guarded([&] {
        std::uint32_t last = a;
        while (memory.u32(last + 4, 0x45eb43) != 0) last = memory.u32(last + 4, 0x45eb49);
        memory.w32(last + 4, b, 0x45eb52);
        return a;
    });
}

Passage free_list(const Memory& memory, Heap& heap, std::uint32_t list) {
    return guarded([&] {
        while (list != 0) {
            const std::uint32_t next = memory.u32(list + 4, 0x415df1);
            heap.free(list);
            list = next;
        }
        return 0U;
    });
}

Passage copy_args(Memory& memory, Heap& heap, std::uint32_t args, std::uint32_t edi, std::uint32_t ebp) {
    return guarded([&] { return deep_copy(memory, heap, args, edi, ebp); });
}

Passage free_args(Memory& memory, Heap& heap, std::uint32_t args) {
    return guarded([&] {
        for (std::uint32_t node = args; node != 0;) {
            const std::uint32_t kind = memory.u32(node + 4, 0x45ebdb);
            const std::uint32_t next = memory.u32(node + 8, 0x45ebde);
            if (kind <= 5 && kind != 0 && kind != 2) {
                const std::uint32_t data = memory.u32(node, 0x45ebee);
                if (kind == 3 || kind == 4) heap.free(data);
                else if (kind == 5) value(free_args(memory, heap, data));
                else value(free_list(memory, heap, data));
                memory.w32(node, 0, 0x45ec14);
            }
            heap.free(node);
            node = next;
        }
        return 0U;
    });
}

Passage scan_rect(Memory& memory, Heap& heap, std::uint8_t type, std::int32_t owner, std::int32_t subtype,
                  std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) {
    return guarded([&] {
        std::uint32_t list = 0;  // [esp]
        for (std::int32_t y = y0; y <= y1; ++y)
            for (std::int32_t x = x0; x <= x1; ++x) {
                const std::uint32_t t = value(thing_at(memory, type, static_cast<std::uint8_t>(x),
                                                       static_cast<std::uint8_t>(y))) & 0xffff;  // 0x45ec77
                if (t == 0) continue;
                const std::uint32_t at = 0x5044a0 + 0x7c * t;
                if (owner != -1 && static_cast<std::uint32_t>(owner) != memory.u8(at + 0x18, 0x45ec8d)) continue;
                if (subtype != -1 && static_cast<std::uint32_t>(subtype) != memory.u8(at, 0x45eca4)) continue;
                if (value(find_value(memory, t, list)) != 0) continue;
                // 0x45ea50 on a local list head: kept here as a host variable, written as the original does
                const std::uint32_t n = alloc(memory, heap, 8);
                memory.w32(n, t, 0x45ea64);
                memory.w32(n + 4, list, 0x45ea68);
                list = n;
            }
        return list;
    });
}

Passage group_things(Memory& memory, Heap& heap, std::uint32_t list) {
    return guarded([&] {
        for (std::uint32_t n = list; n != 0; n = memory.u32(n + 4, 0x42b32f)) {
            const std::uint32_t copy = copy_things(memory, heap, list, 0);  // 0x42b321
            memory.w32(0x5044d1 + 0x7c * memory.u32(n, 0x42b326), copy, 0x42b329);
        }
        value(free_list(memory, heap, list));  // 0x42b338
        return 0U;
    });
}

// Shared by 0x45fce2 and 0x499f4e.
Passage leave_group(Memory& m, Heap& heap, unsigned id, unsigned group) {
    return guarded([&] {
        // 0x45ea9c, EAX peer list, EDX member, RET. Remove one matching
        // node from every other member's list before freeing our own.
        const bool multiple = group && m.u32(group + 4, 0x45fce2);
        while (group) {
            const auto member = m.u32(group, 0x45fcf1);
            if (multiple && member != id) {
                auto link = 0x5044d1 + 124 * member;
                while (const auto n = m.u32(link, 0x45fcf8)) {
                    if (m.u32(n, 0x45eaa2) == id) {
                        m.w32(link, m.u32(n + 4, 0x45eac9), 0x45eacc);
                        value(free_4105a8(heap, n));
                        break;
                    }
                    link = n + 4;
                }
            }
            const auto next = m.u32(group + 4, 0x45fd12);
            value(free_4105a8(heap, group));
            group = next;
        }
        m.w32(0x5044d1 + 124 * id, 0, 0x45fd1c);
        return 0U;
    });
}

}  // namespace ww1
