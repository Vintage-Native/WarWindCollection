// Thing helpers the mission startup uses (TASKS 2.1d): footprint links 0x43b77c, 0x44b99c, 0x44a778,
// the race of a subtype 0x42b3c0, the script-table test 0x4562b0, the unit state 0x42b344, the flag
// operation 0x424204 and the event queue append 0x426ef8 (docs/ww1/memory-map.md, "Thing helpers").
// checks/ww1/check-things.py compares them with the original.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "core/passability.hpp"

namespace ww1 {
Passage transfer_house(Memory&, std::uint16_t id, int from, int to);
bool change_house_hp(Memory&, std::span<std::uint8_t> maps, unsigned h, unsigned slot, unsigned type, int change);


// 0x43b77c: AX thing, DL x, BL y: 0x425210 into the 2x2 cells (x outer, y inner).
Passage link_2x2(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing, std::uint8_t x, std::uint8_t y);
// 0x44b99c: AX thing, DX x, BX y (words): 0x425210 over the house type's footprint.
Passage link_house(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing, std::uint16_t x, std::uint16_t y);
// 0x44a778: AX thing: 0x4253ec over its house footprint from its own position (byte coordinates).
Passage unlink_house(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing);

// 0x42b3c0: AX thing: the race of its subtype (0..3), or -1. EDX is preserved.
Passage race_of(const Memory& memory, std::uint16_t thing);
Passage available_research(const Memory&, std::int16_t subtype, std::uint16_t category, std::uint32_t player);
Passage available_abilities(const Memory&, std::int16_t category, std::uint16_t id, std::uint32_t player);
// 0x4562b0: AX thing: 1 when one of the 14 entries at 0x4b6594 (10 bytes: word thing, ..., bytes +6, +7)
// names it with byte +6 or +7 set.
Passage scripted(const Memory& memory, std::uint32_t thing);
// 0x42b344: AX thing, DX state: T.+0x11 bit 7 = (state == 0x72); U[T.+2].+0x15 and +0x28 = state's low byte.
Passage set_unit_state(Memory& memory, std::uint16_t thing, std::uint16_t state);
// 0x42cf20, EAX thing address, plain RET.
Passage advance_unit_frame(Memory&, unsigned thing_address);
// 0x424204: EAX address, EDX bits, BL op: 1 or, 2 and-not, any other xor, on the dword.
Passage flag_op(Memory& memory, std::uint32_t address, std::uint32_t bits, std::uint8_t op);
// 0x41c100, AX id, RET. Only the list links and the head are changed here.
Passage unlink_selection(Memory&, std::uint16_t id);

// The error reporter 0x41051c with a RES.000 message (0x41094c): returns true to quit.
using MessageSink = std::function<bool(int level, std::uint32_t message)>;
// 0x426ef8: AX thing, DX delay, BL kind: appends {word thing, word delay at +3 and +5, byte kind at +7}
// as entry count+1 of the 9-byte queue at 0x5425b8 (count: dword 0x4b3ae4). At 0x2ee entries it reports
// 0x80000449 at level 1 instead. Returns 1 when the reporter asked to quit (0x4863d8, 0x49a37f follow).
Passage add_event(Memory& memory, std::uint16_t thing, std::uint16_t delay, std::uint8_t kind, const MessageSink& report);
Passage remove_unit_events(Memory&, unsigned id, bool aliases = true);
Passage cancel_action_event(Memory&, std::uint16_t id, std::uint16_t state);
Passage cancel_spell_events(Memory&, std::uint16_t id);
Passage cancel_events(Memory&, std::uint16_t id, std::uint8_t kind, unsigned* last_removed = nullptr);
// 0x426f58: update the HUD indicator and tick all active event timers.
Passage tick_events(Memory& memory);
// 0x4270d0: AX thing: removes every queue entry (1..[0x4b3ae4]) whose thing word % 0x800 is the thing
// and whose kind (+7) is 0xf, moving the later entries down (memmove 0x49a800); the count is written
// back as a dword.
Passage remove_release_events(Memory& memory, std::uint16_t thing);

// 0x421844, EAX cost, EDX secondary cost, EBX owner, plain RET.
Passage pay_cost(Memory& m, unsigned cost, unsigned secondary, unsigned owner,
                 const std::function<void(unsigned)>& notify = {});

}  // namespace ww1
