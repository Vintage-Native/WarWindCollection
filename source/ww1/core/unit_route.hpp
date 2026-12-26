#pragma once

#include "core/heap.hpp"
#include <array>
#include <cstdlib>
#include <span>
#include <vector>

namespace ww1 {
// 0x41cf94, EAX origin, EDX point pointer, BX limit, plain RET.
// Both components use the larger absolute displacement as denominator.
inline int clipped_delta(int delta, int distance, int limit) {
    if (distance <= limit) return delta;
    const int magnitude = (std::abs(delta) * limit + distance / 2) / distance;
    return delta < 0 ? -magnitude : magnitude;
}

// 0x48a837..0x48a84b. Test after the local command flag clears.
// 0x48a851 still dispatches a few commands, including deselection.
inline bool restricted_unit(const Memory& m, unsigned thing, unsigned state) {
    return state == 2 || state == 3 || (m.u8(thing + 18, 0x48a847) & 32);
}

// 0x48a684, local commands 1 and 0x72 with the destination cell on the stack.
Passage unit_target_order(Memory&, Heap&, std::span<std::uint8_t> maps,
                          unsigned id, unsigned target, unsigned cell, unsigned command = 1);
bool pursuit_eligible(const Memory&, unsigned actor, unsigned target);
bool house_in_range(const Memory&, unsigned target, int left, int top, int right, int bottom);
Passage target_needs_route(const Memory&, unsigned id, unsigned target);
void install_route(Memory&, Heap&, unsigned unit_address, unsigned head, unsigned callback);
// 0x47da64, AX id, plain RET. Remove only the first matching request.
bool cancel_route_request(Memory&, Heap&, unsigned id);
void replace_route(Memory&, Heap&, unsigned unit_address, unsigned head);
// 0x45cb6c checks the intervening tiles between packed positions.
bool clear_line(const Memory&, unsigned from, unsigned to, unsigned actor, unsigned target);
void move_to_house_exit(Memory&, std::span<std::uint8_t> maps, unsigned id);
unsigned house_entrance(const Memory&, unsigned house);
// 0x441ae8 through 0x441e82. The caller supplies the packed positions.
unsigned ring_point(Memory&, Heap&, unsigned id, unsigned from, unsigned to, unsigned direction);
unsigned search_destination(Memory&, unsigned id, unsigned from, unsigned to,
                            std::vector<unsigned>* visits = nullptr);
// 0x4818ac, packed source in EAX and pointer to the requested destination in EDX.
unsigned connected_destination(Memory&, unsigned from, unsigned to);
// 0x443b78, AX thing, EDX source, EBX goal, ECX waypoint callback, plain RET.
Passage unit_route(Memory&, Heap&, unsigned id, unsigned from, unsigned to,
                   unsigned callback = 0x42da38, std::span<std::uint8_t> maps = {});
struct RouteTrace {
    std::array<std::uint8_t, 26> request{};
    unsigned watch_id = 0;
    std::uint8_t flags_before_request = 0;
    unsigned solver_result = ~0u, vehicle_fallback = ~0u;
    std::array<unsigned, 4> args{};
    std::vector<std::array<unsigned, 2>> chains[2];
    std::vector<std::array<unsigned, 2>> merged[2];
    std::vector<std::array<unsigned, 2>> component_exits;
    std::array<unsigned, 2> costs{};
};
bool solve_detour(Memory&, Heap&, unsigned id, unsigned from, unsigned to, unsigned unit, unsigned callback, RouteTrace*);
Passage consume_route(Memory&, Heap&, std::span<std::uint8_t> maps, RouteTrace* solver = nullptr);
void delay_walk(Memory&, unsigned id, unsigned ticks);
unsigned moving_occupant(const Memory&, int x, int y);
Passage retry_unit_route(Memory&, Heap&, unsigned id, std::span<std::uint8_t> maps);
// Position update at 0x42e15b..0x42e177. MainMenu::step_unit then
// checks the destination for the tier-five spell effect.
void commit_step(Memory& m, std::span<std::uint8_t> maps, unsigned t, unsigned id,
                 unsigned here, int x, int y);
// 0x43a850, AX thing.
Passage start_unit_move(Memory&, std::span<std::uint8_t> maps, unsigned id);
}  // namespace ww1
