#pragma once

// The scenario script 0x46060c and its triggers (TASKS 2.1k6).
//
// Trigger record (0x12 bytes, 0x4603dc): {+0 condition, +4 action, +8 argument chain, +0xc thing list,
// byte +0x10 c0, byte +0x11 c1}, held in the 50 slots at 0x5e0ae0. Each thing a trigger names gets the
// slot index pushed on its list T.+0x51, T.+0x29 = action, T.+0x2d = 0 and bit 0x800 of T.+0x10 cleared.

#include <array>
#include <cstdint>
#include <functional>
#include <span>

#include "core/lists.hpp"
#include "core/things.hpp"

namespace ww1 {

Passage script_unit_flags(Memory& memory, unsigned id, unsigned args);
Passage script_action4(Memory& memory, Heap& heap, unsigned id);

// 0x4601c8. Evaluate the 50 scenario slots in order and dispatch immediate or deferred actions.
using ScriptMove = std::function<void(unsigned, unsigned)>;
Passage tick_triggers(Memory& memory, Heap& heap, const ScriptMove& move = {},
                      std::array<unsigned, 3>* damage_selector = nullptr);

// 0x460174: frees every trigger: its arguments (0x45ebd0), the nodes of its thing list, the record;
// zeroes the slot. T.+0x51 lists are left alone.
Passage free_triggers(Memory& memory, Heap& heap);
// 0x460384: EAX record -> the first null slot of 50, which gets the record. With none, the warning
// "Too many triggers created!" (0x41051c level 1; `report` gets message 0x4b1268, the string's address)
// and 0x32, the record not stored. A quit there (the original leaves the process) is Unmapped{0x4603ca}.
Passage take_trigger_slot(Memory& memory, std::uint32_t record, const MessageSink& report);
// 0x4603dc(EAX condition, EDX action, EBX args, ECX things; stack c0, c1; ret 8): a new record, put in a
// slot, and the things marked (see above). With no things the record is freed and nothing else
// happens (the arguments stay allocated). Returns 0: the original's EAX is what 0x424204 or free left,
// and its callers do not read it.
Passage create_trigger(Memory& memory, Heap& heap, std::uint32_t condition, std::uint32_t action, std::uint32_t args,
                       std::uint32_t things, std::uint8_t c0, std::uint8_t c1, const MessageSink& report);
// 0x460484(EAX condition, EDX action, EBX args, ECX things; stack c; ret 4): one trigger per thing:
// 0x4603dc(condition, action, 0x45e534(args) with EDI = action and EBP = condition, a one-node list of the
// thing, c, 1); each node of `things` is freed. `args` itself stays the caller's. Returns 0 (EAX is free's).
Passage create_thing_triggers(Memory& memory, Heap& heap, std::uint32_t condition, std::uint32_t action,
                              std::uint32_t args, std::uint32_t things, std::uint8_t c, const MessageSink& report);

// 0x46060c, the scenario script (no arguments; EAX not read). Ph0: 0x460174. Ph1: every unit of owner 0 and
// subtype 5 on the map (0x45ec2c(2, 0, 5, 0, 0, 0xbf, 0xbf)) gets bit 0x100 of U.+0x23 set; the nodes are
// freed. Ph2: unless [0x4b66ec] is 0 or 2, done; id = dword [0x4b2774 + 0x2c * P[1].+0 + 4 * [0x4b66e8]]
// (no bounds check); id - 1 above 0x4a (unsigned), done; else the case at table 0x4604e0[id - 1]. The 35
// ids without a case go to the epilogue 0x4682d3; the 40 cases (TASKS 2.1k6 part 7) run from
// core/script_cases.cpp, and a case not ported yet reports its address as unported.
Passage run_scenario_script(Memory& memory, Heap& heap, std::span<std::uint8_t> maps, const MessageSink& report);
// Ph0-Ph2 of 0x46060c alone: the case address the table gives, or 0 where the original goes to the epilogue.
Passage script_dispatch(Memory& memory, Heap& heap);

}  // namespace ww1
