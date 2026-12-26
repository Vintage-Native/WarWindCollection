// Record allocators and cars the mission startup uses (TASKS 2.1e): free car slot 0x43c664, free unit
// slot 0x42d9d4, make a thing a car 0x446dcc, park a car 0x43c590, mark a thing placed 0x43fb08, a
// thing's position 0x42421c (docs/ww1/memory-map.md, "Cars and allocators").
// checks/ww1/check-cars.py compares them with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/crt.hpp"
#include "core/passability.hpp"

namespace ww1 {

unsigned vehicle_goal(const Memory& m, unsigned origin);

void stop_vehicle_motion(Memory&, std::span<std::uint8_t> maps, unsigned id);
void set_vehicle_action(Memory&, unsigned thing_address, unsigned car_address, unsigned action);

// 0x43c664 (EAX ignored): the first car 1..100 whose word +0 is 0, then car 101 tested last; 0 when
// that is taken too. Cars 100 and 101 lie past the 100-car table at 0x4e9800 (stride 0x28): they are
// the first 0x50 bytes of the unit table (unit 0 and the start of unit 1).
Passage free_car(const Memory& memory);
// 0x42d9d4: the first unit 1..255 whose word +0 is 0, then unit 256 tested last; that unit's 0x78
// bytes are zeroed and its number returned, or 0 when unit 256 is taken. Units 255 and 256 lie in
// the thing map (0x4f1f28).
Passage free_unit(Memory& memory);
// 0x42421c: AX thing: {word x, word y} of T.+4, T.+6 (x in the low half).
Passage thing_position(const Memory& memory, std::uint16_t thing);
// 0x43fb08: AX thing: unless T.+0x10 has bit 1, sets it (0x424204) and clears T.+9; then the four
// pass-map refreshes of (x,y), (x+1,y), (x+1,y+1), (x,y+1) (word coordinates).
Passage settle(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing);
// 0x43c590: AX thing: car C[T.+2].+0x17 = 2 when its +0x15 is 1, else 0; T.+8 = 0; then 0x43fb08.
Passage park_car(Memory& memory, std::span<std::uint8_t> maps, std::uint16_t thing);
// 0x446dcc: EAX thing, DX car: T.+2 = car. Car >= 100 zeroes the thing and returns 0. Otherwise the
// thing is unlinked from and linked into its 2x2 cells (byte coordinates), its car fields are set
// from car type T.+0 (0x4b4804, stride 0x1c), subtype 3 parks (0x43c590), the car record header is
// written, and subtypes other than 3 draw rand() % 7 into C.+0x17. Returns 1.
Passage make_car(Memory& memory, std::span<std::uint8_t> maps, WatcomRand& rand, std::uint32_t thing,
                 std::uint16_t car);

int nearest_effect_distance(const Memory& m, unsigned t);
bool change_vehicle_hp(Memory& m, unsigned t, unsigned c, unsigned type, int change);

}  // namespace ww1
