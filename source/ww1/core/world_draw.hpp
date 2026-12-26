#pragma once

#include "core/passability.hpp"

namespace ww1 {
unsigned unit_status(const Memory&, unsigned thing, bool check);
unsigned spell_mask(const Memory&, int player, unsigned tier, unsigned x, unsigned y);
unsigned unit_frame(const Memory&, unsigned t);
int unit_pixel(const Memory&, unsigned t, bool y);
bool fog_at(const Memory&, unsigned x, unsigned y);
unsigned ground_frame(unsigned frame, bool fog);
unsigned sprite_at(const Memory&, int x, int y, unsigned exclude = 0);
struct OrderTarget { unsigned id, command; };
OrderTarget order_target(const Memory&, unsigned x, unsigned y, unsigned pixels);
unsigned house_type(const Memory&, int x, int y);
unsigned house_cover(const Memory&, std::uint8_t x, std::uint8_t y);
void queue_sprite(Memory&, unsigned resource, unsigned frame, int x, int y, unsigned flags,
                  int priority, unsigned id, unsigned kind, unsigned key, unsigned owner);
class Heap;
void forget_house(Memory&, Heap&, unsigned x, unsigned y);
void queue_remembered_houses(Memory&, Heap&);
void queue_marker(Memory&, unsigned t);
void queue_thing(Memory&, unsigned kind, unsigned t, unsigned id);
}  // namespace ww1
