// The computer player's blocks (TASKS 2.1k5): the read-only predicates and costs under 0x457920's
// action evaluator 0x47a32c (docs/ww1/ai-block-457920.md section 4.3).
//
// Layout: Q[k] = 0x5440f8 + 0x101 (k - 1) = P[k] - 0x2a; block B[k] = 0x580a80 + 0x7628 k; its
// 39 action records A[k][i] = 0x587b4b + 0x7628 k + 11 i (+0 byte available, +1 and +5 dwords,
// +9 word thing); ROW[i] = 0x4b7acc + 16 i ({a, b, c, d} dwords). Things T 0x5044a0 (0x7c), units
// U 0x4ea7a0 (0x78), unit types UT 0x4b3c38 (0x20), house types HT 0x4b5e4c (0x18).
// Every argument is the full register the original receives.
#pragma once

#include <cstdint>
#include <span>

#include "core/passability.hpp"

namespace ww1 {

// 0x478ed0: EAX a, EDX b, EBX side, ECX c - 1 -> cost (signed words, one unsigned table).
Passage action_cost(const Memory& memory, std::uint32_t a, std::uint32_t b, std::uint32_t side, std::uint32_t c1);
// 0x42b958: EAX Q, DX type, EBX flags -> requirement bits: ((~Q.+0x90) & UT.+0x1a) << 16 | flags and
// bits for each missing requirement, or -1 for the two human-campaign exceptions.
Passage type_requirements(const Memory& memory, std::uint32_t q, std::uint32_t type, std::uint32_t flags);
// 0x42bc5c: AX k, DX type -> 0x42b958 with bit 0 (cost above money, unsigned) and bit 3 (supply cap).
Passage type_blocked(const Memory& memory, std::uint32_t k, std::uint32_t type);
// 0x47945c: AX thing -> 1 when its unit is busy (state 0x19..0x1c, or a 0x6d / order-0x13 unit that
// an action record 11..17 of its owner names).
Passage thing_engaged(const Memory& memory, std::uint32_t thing);
// 0x47951c: AX thing -> 1 for a free worker (on the map, not engaged, not named by any record).
Passage free_worker(const Memory& memory, std::uint32_t thing);
// 0x4795f0 / 0x47966c: EAX k -> the count of class-2 things (P.+0x8f list) on the map, not in state
// 2 or 3, that are free workers / that are not engaged.
Passage count_free_workers(const Memory& memory, std::uint32_t k);
Passage count_unengaged(const Memory& memory, std::uint32_t k);
// 0x474ad8: EAX k, EDX c -> the first thing of class list c (P.+0x87 + 4c) not on the map, else 0.
Passage first_off_map(const Memory& memory, std::uint32_t k, std::uint32_t c);
// 0x474b70: EAX k, EDX (the caller's, used when the side is above 3) -> the first thing of the side's
// special class whose unit has U.+0x23 & 0x1f = 0x1f and state not 1 or 0x72, else 0.
Passage special_unit(const Memory& memory, std::uint32_t k, std::uint32_t edx);
// 0x4513bc: AX thing (signed), EDX Q -> 1 when the thing can use its special ability.
Passage special_ready(const Memory& memory, std::uint32_t thing, std::uint32_t q);
// 0x478b00: EAX j, EDX k -> 1 when player k already has what action j builds.
Passage action_done(const Memory& memory, std::uint32_t j, std::uint32_t k);
// 0x478cf0: EAX j, EDX k -> 1 if done, else 1 + the weights of the unavailable prerequisites.
Passage action_depth(const Memory& memory, std::uint32_t j, std::uint32_t k);
// 0x478d70: EAX j, EDX k -> -1 when action j is pointless now, else its score.
Passage action_score(const Memory& memory, std::uint32_t j, std::uint32_t k);
// 0x47917c, EAX player, plain RET. Optionally record the 0x490f88 result.
Passage needs_another_house(const Memory&, unsigned player, unsigned* count = nullptr);
// 0x479040: EAX k -> the cost of the actions in progress (records naming a state-0x6d unit).
Passage pending_cost(const Memory& memory, std::uint32_t k);

// The building-site search 0x479a0c (TASKS 2.1k5b) and its leaves.
// 0x44c208: AX house thing -> AL 4 when its house record's +2 word is 0, 2 when it is at most half of
// HT[T.+0].+1, else 0. 0x423520: AX thing -> 1 when an event names a unit of it at work (house: unit
// state 0xb..0x10, car: 0x46..0x48), else 0.
Passage house_health(const Memory& memory, std::uint32_t house);
Passage worker_on(const Memory& memory, std::uint32_t thing);
// 0x4796e8: EAX a (the worker), EDX s (house subtype), EBX x0, ECX y0 -> AL: 0x80 when the footprint
// (x0..x0+W-1, y0-2..y0+H+1) cannot take house s, else bit 8 (rough ground under it) | bit 1 (a
// stands in it).
Passage site_flags(const Memory& memory, std::uint32_t a, std::uint32_t s, std::uint32_t x0, std::uint32_t y0);
// 0x479a0c: AX a, DX s -> a 4-byte heap block {int16 x0, int16 y0} or 0. The original allocates it
// with 0x41056c (and its caller frees it); here `found` and the two words stand for it. Writes the
// build record G[T[a].+0x18][s] (+2, +6 dwords, +0xa byte) when it finds a site, except on the
// cached path.
struct Site {
    bool found = false;
    std::int16_t x = 0, y = 0;
    std::uint32_t unported = 0;
};
Site find_site(Memory& memory, std::uint32_t a, std::uint32_t s);

// The group pick (TASKS 2.1k5c).
// 0x47a0bc: EAX k, DX c -> EAX (callers use AX) the worker for build record G[k][c]: the stored
// thing if the record is live (+0xa != 0x80) and it is still a free worker; else the next free worker
// after it on the class-3 list (P.+0x93, from its head when none is stored), else the first on the
// class-2 list (P.+0x8f) that is on the map, else 0. Writes G[owner][c] = {x, 0xc0, 0xc0, 0x80} in the
// found thing's owner's block and clears the 35 slots of G[k][c] (bit 25 of each slot unit's +0x23).
Passage pick_worker(Memory& memory, std::uint32_t k, std::uint32_t c);
// 0x44b470: EAX category, DL k -> the subtype of player k's first house (P.+0x7f, next T.+0x3d) of
// that category that is not a foundation (0x44c208 != 4), else -1.
Passage house_of_category(const Memory& memory, std::uint32_t category, std::uint32_t k);
Passage edge_construction_available(Memory& memory, std::uint32_t player, bool entrance);
// 0x4508dc: reasons for blocking construction actions 6 through 16.
Passage build_extra_blocked(const Memory& memory, std::uint16_t owner, std::uint16_t action, std::uint16_t subtype);
// 0x44aacc: AX k, DX category, BX subtype -> -1 (campaign lock) or the reasons the worker of that
// subtype cannot build a house of that category now (0 = it can).
Passage build_blocked(const Memory& memory, std::uint32_t k, std::uint32_t category, std::uint32_t subtype);
// 0x44b4ec: AX category, DX x, BX y (words), CL k; stack force (ret 4). The house at (x, y) when its
// HT category matches; else the nearest (Chebyshev to the footprint centre, unsigned words, strict <
// from 65000) of k's houses (P.+0x7f, next T.+0x3d) of that category that are not at 0 HP (0x44c208),
// connect to (x, y) (0x48198c) and whose entrance (T.+4/+6 + HT.+3/+5) is open (0x425568(-1, 1)),
// once a walk from the entrance to a footprint cell (0x4820a8(-1)) has had a cost or force is set
// (the flag is never reset); else 0. The upper half of EAX is 0x7c times the house before the one
// returned (callers test AX).
Passage reachable_house(Memory& memory, std::uint16_t category, std::uint16_t x, std::uint16_t y, std::uint8_t k,
                        std::uint32_t force);

// The action evaluator (TASKS 2.1k5d; docs/ww1/ai-block-457920.md section 4).
// 0x47a32c: EAX k, EDX j -> 1 when action j (row ROW[j] = 0x4b7acc + 16j) is possible for player k
// now, else 0; k = 0 gives 0. j 0..5 pick a worker (0x47a0bc) and a site (0x479a0c) and, when they
// fail, reset the build record G[k][ROW[j].c] (and on a pointless score also clear B.+0x708a bits and
// G's 35 slots); j 6..17 test class lists, requirements, money and counts; j 32..36 test upgrades
// against a reachable house (0x44b4ec); j 37 the special unit; any other j gives 0.
Passage evaluate_action(Memory& memory, std::uint32_t k, std::uint32_t j);
// 0x4793c8: EAX k: for j = 0..38 in order, byte A[k][j].+0 = (0x47a32c(k, j) > 0, signed); EAX is that byte
// for j = 38.
Passage evaluate_actions(Memory& memory, std::uint32_t k);
Passage select_research_task(Memory& memory, std::uint32_t k, std::uint32_t& low, std::uint32_t& high);
Passage update_technology_requests(const Memory& memory, std::uint32_t k,
                                   std::uint32_t& low, std::uint32_t& high);

// The AI block setup (TASKS 2.1k5f; docs/ww1/ai-block-457920.md sections 1-3).
// 0x47846c: EAX k, EDX profile -> profile. For a profile other than 0 and 1 with P.+0x70 set:
// U[T[P.+0x70].+2].+0x61 = 0xf. Then A[k][j].+1 = dword 0x4b7d3c + 0x9c profile + 4j and A[k][j].+5 = 0
// for j 0..38, and for k 1..8 the evaluator 0x4793c8.
Passage set_ai_profile(Memory& memory, std::uint32_t k, std::uint32_t profile);
// 0x457920: EAX k, EDX profile, BL flags, CL c (EBX, ECX, EDX clobbered). In order:
// - the six groups: G[k][g].+2/+6 = 0xc0, +0xa = 0x80, and the 35 slots of G[k][ROW[g].c] cleared
//   (U[T[slot].+2].+0x23 loses bit 25, also for slot 0);
// - B.+4 = k, B.+0 = 0x47846c(k, profile);
// - B.+0x708a, +0x70c7, +0x7089 = 0, B.+8 = flags, B+9..B+0x7088 zeroed, B.+0x75f0 = 0, and
//   B.+0x708f + 4m, B.+0x75f0 + 4m = -1 for m 1..13;
// - k 1..8, 9, 11: P.+0x72 gets bit 3 and loses bit 2;
// - k 9 and 11 without P.+0x70 and side 0..3: a new unit (0x42c75c, subtype 0xc + 10 side, at 0,0,
//   owner k), unlinked from cell (0, 0) (0x4253ec), T.+0x10 bit 5 set, P.+0x70 = it;
// - with [0x4b66ec] = 1, each unit on P.+0x83 (next T.+0x3d): U.+0x23 bit 0x400 set when flags bit
//   0x10, else cleared; bit 0x100 cleared when flags bit 0, else set;
// - 0x4938c8: byte B.+0x75ef = c.
// Returns EAX from 0x4938c8 (0x7628 k).
Passage setup_ai_block(Memory& memory, std::span<std::uint8_t> maps, std::uint32_t k, std::uint32_t profile,
                       std::uint8_t flags, std::uint8_t c);

}  // namespace ww1
