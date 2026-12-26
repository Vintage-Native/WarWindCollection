// The mission start 0x41f64c around the level loader 0x446a20 (TASKS 2.1k): the game-state steps.
// Ported so far (2.1k1): the per-player clears before the loader (0x41f6a2-0x41f7ae) and the resets
// after it (0x41f83b-0x41f9ad) with 0x440160, 0x43fcfc, 0x42a324, 0x42a2c4 and 0x424e4c. The screen,
// cursor and sound calls between them (0x413fc8, 0x41468c, 0x414588, 0x41191c, 0x413ff8, 0x47c854)
// touch no game table and are not here; 0x413eb8, the notice at the end, is ww1::start_closing_notice
// in core/notice.hpp (its screen calls go through NoticeScreen). checks/ww1/check-mission-start.py compares
// these with the original.
#pragma once

#include <cstdint>
#include <span>

#include "core/draw.hpp"
#include "core/passability.hpp"
#include "core/resources.hpp"
#include "core/things.hpp"

namespace ww1 {

// 0x41f6a2-0x41f7ae: for players 1-12, zeroes the tallies and list heads: words +0xe, +0x10, +0x6c,
// +0x6e, +0x70, +0x77 to +0x85, +0xbf, +0xc1, +0xc3 and the 14 class lists +0x87 + 4c (head, tail);
// dword +0x66; +0x72 &= 0xdc; bytes +0x12..+0x65.
Passage clear_player_tallies(Memory& memory);

// 0x424e4c: AX x, DX y (words): 1 when the thing-map word's ground code (& 0xf800) is 0 or 0x800.
Passage open_ground(const Memory& memory, std::uint16_t x, std::uint16_t y);

// 0x42a2c4: AX x, DX y of the 96x96 grid: 1 when any of the four cells (2x, 2y), (2x+1, 2y),
// (2x+1, 2y+1), (2x, 2y+1) is open ground (0x424e4c).
Passage coarse_open(const Memory& memory, std::uint16_t x, std::uint16_t y);

// 0x42a324: zeroes the 0x480-byte bitmap 0x544d10, then for y, x in 0..95 sets dword x/32 + 3y with
// the mask at 0x4b3bac[x & 31] where 0x42a2c4 answers 1.
Passage build_coarse_map(Memory& memory);

// 0x440160: word [0x4b2720] = 0, dword [0x4b271c] = 0, dword [0x4b2724] = 1, 0x5a bytes at 0x544016
// zeroed, [0x4b264c] |= 8.
Passage reset_44_globals(Memory& memory);

// 0x43fcfc: EAX resource id: [0x556984] = id; unless 0, [0x556988] = the high nibble of the entry's
// byte +4 (0x41094c). Returns the previous [0x556984].
Passage select_side_resource(Memory& memory, const Resources& resources, std::uint32_t id);

// 0x41f83b-0x41f9ad, right after the loader: the 0x8000044c report (level 2) when [0x4b342e] is
// 0xff; words 0x4b2640, 0x4b274e, 0x4b2750, 0x4b2752 = 0; 0x440160; 0x168 bytes at 0x4da378 and 8
// at 0x4da4e8 zeroed; 0x43fcfc(0x800100e9 + 4 * [0x4b342e]); 0x42a324; then every thing-map word,
// column by column: ground codes 3..5 and 9..0xb lose 3, then codes 2, 3, 8 and 9 gain 2 (a cell
// can move twice).
Passage reset_after_load(Memory& memory, const Resources& resources, const MessageSink& report);

// 0x41fa43-0x41fa5b: word [0x4b274c] = 0; when the reveal-map cheat byte [0x4b266d] (command 0x2f3a)
// is set, 0x42a450 (explore every coarse cell, which draws into the minimap surface) is reached and
// reported unported at 0x41fa56.
Passage clear_4b274c(Memory& memory);

// 0x455f38: AL player k: the thing c = P[k].+0x70 (word); unless 0, clears bit 0x8000 of T[c].+0x14
// (0x424204), queues event kind 0xf for c + 0x800 with delay 0x1e when [0x4b2661] is set, else 0x180
// (0x426ef8), and zeroes dword 0x57f1ec + 4 * T[c].+0x18.
Passage release_player_thing(Memory& memory, std::uint8_t player, const MessageSink& report);

// 0x41fa6a-0x41fb65, the player starting values; [0x4b66ec] == 1 leaves at once (to 0x41fbf1).
//   [0x4b66ec] 0 and mission 0, or [0x4b66ec] 2: P[1].+0xa = [0x4b28c4 + 0x28 * side + 4 * mission]
//     (side [0x4b342e]; 0 with another mission: unchanged);
//   0x455f38(local player [0x4b342c]);
//   the list 0x4b2964 (16-byte entries {level, player, v, w} up to level 0; read only when the first
//     level is not 0): where level is the mission level [0x4b2774 + 0x2c * P[1].+0 + 4 * mission],
//     P[player].+2 = +6 = v and +0xa = w;
//   P[1].+2 = +6 = [0x4b2824 + 0x28 * side + 4 * mission].
Passage player_start_values(Memory& memory, const MessageSink& report);

// 0x4578bc: EAX k: for k 1..8 clears bit 8 of P[k].+0x72; zeroes the 0x7628-byte AI block
// 0x580a80 + 0x7628 k, then its dword +4 = 0xff.
Passage reset_ai_block(Memory& memory, std::uint32_t k);

// 0x41f64c's instructions 0x41fba3-0x41fc88 (after the AI blocks and 0x46060c, outside network
// mode 1): P[1].+0x72 gets bit 4 and loses bit 8; with [0x4b2663] set, 0x455f38 for each player 1..12
// whose +0x72 has bit 8.
Passage release_flagged_players(Memory& memory, const MessageSink& report);

// 0x41f4e8 (network mission start; EAX is not read): for players k = 1..8 (i = k - 1), P[k].+0x72 loses
// bit 0x80, then by the seat kind byte 0x61a150 + 14 i:
// - 8 or 0x10: +0x72 gets 4 and loses 8, and gets 0x80 unless k is the local player [0x4b342c];
//   then 0x455f38(k);
// - 1: +0x72 gets 8 and loses 4; 0x457920(k, profile, flags byte 0x6127cd + 42 i, 1), where profile is
//   byte d = 0x6127cc + 42 i of the frame: the dword [0x415958] for d 0..3, then the locals
//   0x5440f8 + 0x101 i and 42 i (d 12 and above read saved registers: reported unported at 0x41f59e);
//   then 0x455f38(k);
// - otherwise +0x72 gets 0x10 and loses 0xc.
// Then the first of the 8 records at 0x612565 (stride 0x3c) whose dword equals the dword at
// 0x61a151 + 14 i gives its 0x14 bytes at +4 to Q[k] = 0x5440f8 + 0x101 i (strncpy 0x49a84d).
Passage start_network_players(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report);

// 0x41051c called with a player argument: (level, RES.000 message, player); returns true to quit.
using PlayerMessageSink = std::function<bool(int level, std::uint32_t message, std::uint32_t player)>;

// 0x41f64c's instructions 0x41fbf1-0x41fc83 (network games, [0x4b66ec] == 1): with [0x4b2663] set,
// 0x4578bc(k) for k 0..12, 0x4270d0(P[k].+0x70) for k 1..12, 0x457920(0, 1, 1, 0) and 0x41f4e8(1); then
// for players 1..8 whose +0x72 has bit 8 and whose +0x70 is 0, the error 0x41051c(2, 0x8000044c, player).
// Returns 1 when `missing` chose to quit (the original leaves the process there), else 0.
Passage start_network_ai(Memory& memory, std::span<std::uint8_t> maps, const MessageSink& report,
                         const PlayerMessageSink& missing);

// 0x47ad88: zeroes the 0x168 bytes at 0x4b99e0.
Passage clear_4b99e0(Memory& memory);

// 0x4216fc: redraws the 96 x 96 minimap into the surface it locks (0x54252c; the port draws into
// `minimap`, pitch = its width): pixel (x, y) is 0 when any of the thing-map cells (2x..2x+1, 2y..2y+1)
// has ground 0xe000 or the explored bit 0x42a0d8(x, y) (0x556410) is clear, else
// [0x4b3420 + [0x4da4e0 + ((terrain word (x, y) at 0x4d5b78 >> 2) & 0xf)]]. The index runs past the
// 8-byte base set into 0x4da4e8 (kept). The Lock and Unlock results it stores at 0x5425b4 are not
// modelled.
Passage draw_minimap(const Memory& memory, Surface8& minimap);

// 0x42a1bc: zeroes the 0x480 bytes at 0x556410.
Passage clear_556410(Memory& memory);

// 0x41f9bd-0x41fa43: unless [0x4b66ec] is 1, [0x4b2768] = a resource id by the mission level
// [0x4b2774 + 0x2c * P[1].+0 + 4 * [0x4b66e8]] (dword): 3, 0x1a, 0x1b -> 0x800100b3; 4, 6, 0xe, 0x15,
// 0x19 -> 0x800100b4; any other -> 0x800100b2.
Passage pick_level_resource(Memory& memory);

}  // namespace ww1
