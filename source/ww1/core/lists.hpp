#pragma once

// The scenario script's list helpers (TASKS 2.1k6, part 1), over ww1::Heap blocks.
//
// Thing list node (8 bytes, 0x45ea50): {+0 value, +4 next}.
// Argument node (12 bytes, 0x45e500): {+0 value, +4 kind, +8 next}. Kinds (from the copy table
// 0x45e51c and the free table 0x45ebb8): 0 and 2 a plain value, 1 a thing list, 3 a pointer to 8
// bytes, 4 a pointer to a word pair, 5 a nested argument chain; above 5 nothing is copied.

#include <cstdint>

#include "core/heap.hpp"

namespace ww1 {

// 0x45e500: EAX value, EDX kind -> a new argument node {value, kind, 0}.
Passage new_arg(Memory& memory, Heap& heap, std::uint32_t value, std::uint32_t kind);
// 0x45ea50: EAX address of a list head, EDX value: pushes a node {value, old head} on the front.
Passage push_value(Memory& memory, Heap& heap, std::uint32_t head, std::uint32_t value);
// 0x45ea84: EAX value, EDX list -> the first node holding the value, else 0.
Passage find_value(const Memory& memory, std::uint32_t value, std::uint32_t list);
// 0x45eb10: EAX list -> a copy in reverse order. For an empty list the original returns ESI, which
// it sets only inside the loop: the caller's ESI (`esi`).
Passage copy_list(Memory& memory, Heap& heap, std::uint32_t list, std::uint32_t esi);
// 0x45eb40: EAX list a, EDX list b: links b after the last node of a and returns a. No null test:
// an empty a reads address 4.
Passage append_list(Memory& memory, std::uint32_t a, std::uint32_t b);
// 0x415dec: EAX list: frees every node.
Passage free_list(const Memory& memory, Heap& heap, std::uint32_t list);
// 0x45e534: EAX argument chain -> a deep copy, in the same order. A thing list (kind 1) is copied
// reversed; for an empty one the original stores EDI (into the first node) or EBP (into later ones),
// registers set only by an earlier non-empty kind-1 copy in the same branch: the caller's `edi` and
// `ebp` otherwise. A kind above 5 copies nothing and moves the tail to its next field.
Passage copy_args(Memory& memory, Heap& heap, std::uint32_t args, std::uint32_t edi, std::uint32_t ebp);
// 0x45ebd0: EAX argument chain: frees each node and what it owns (kinds 1, 3, 4, 5), zeroing the
// node's +0 first for those.
Passage free_args(Memory& memory, Heap& heap, std::uint32_t args);

// 0x45ec2c(AL type, EDX owner, EBX subtype, ECX x0; stack y0, x1, y1; ret 0xc): for y = y0..y1, x = x0..x1
// (signed, inclusive), the thing 0x423e58(type, low byte of x, low byte of y), when nonzero, whose owner
// byte T.+0x18 equals `owner` (-1: any) and subtype byte T.+0 equals `subtype` (-1: any), pushed with
// 0x45ea50 unless the list already holds it (0x45ea84). Returns the list: the reverse of first-seen order.
Passage scan_rect(Memory& memory, Heap& heap, std::uint8_t type, std::int32_t owner, std::int32_t subtype,
                  std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1);

// 0x42b314: EAX list: every thing on it gets T.+0x31 (dword) = a reversed copy of the whole list (0x45eb10;
// the old T.+0x31 is not freed), then the list is freed (0x415dec). The thing index is the node's full
// dword times 0x7c.
Passage group_things(Memory& memory, Heap& heap, std::uint32_t list);

Passage leave_group(Memory& memory, Heap& heap, unsigned id, unsigned group);

}  // namespace ww1
