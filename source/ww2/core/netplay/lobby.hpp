#pragma once

// Multiplayer lobby state: the 0x3dc-byte block at 0x7434b0 and the slot
// table build at lobby close. The original lobby dialog (0x462a70 and its
// senders) is not ported; seat assignment here is a port-side policy and is
// marked as such.

#include "core/netplay/protocol.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ww2::net {

constexpr size_t kLobbyBlockBytes = 0x3dc;   // 0x7434b0 .. 0x74388c
constexpr size_t kLobbySeatBase = 0x40;      // 0x7434f0
constexpr size_t kLobbySeatStride = 0x33;
constexpr size_t kLobbySeatCount = 4;
constexpr size_t kLobbyTitleOffset = 0x1d8;  // 0x743688, 0x100 bytes from LVL offset 0x4a
constexpr size_t kLobbyFileOffset = 0x2d8;   // 0x743788, scenario basename

// Seat record fields (offset within a 0x33-byte seat).
enum SeatField : size_t {
    kSeatName = 0x00,        // "Player %d"
    kSeatType = 0x21,        // 0x4bb500: bit 0 human allowed, bit 1 computer allowed (inferred from data)
    kSeatFaction = 0x22,     // leader faction, 0x464d16
    kSeatAlliance = 0x23,    // 0x464e20
    kSeatWord24 = 0x24,      // -> P+0x2f2, P+0x2f6 in 0x479790
    kSeatWord26 = 0x26,      // -> P+0x326 in 0x479790
    kSeatProduction = 0x30,  // 0x4bb528, indexes {4,6,5,7}
    kSeatStance = 0x31,      // 0x4bb508, AI flags
    kSeatTeam = 0x32,        // 0x464fd0 presets
};

struct LobbyBlock {
    std::array<uint8_t, kLobbyBlockBytes> bytes{};

    uint8_t seat_u8(size_t seat, SeatField f) const { return bytes[kLobbySeatBase + seat * kLobbySeatStride + f]; }
    void set_seat_u8(size_t seat, SeatField f, uint8_t v) { bytes[kLobbySeatBase + seat * kLobbySeatStride + f] = v; }
    uint16_t seat_u16(size_t seat, SeatField f) const;
    std::string seat_name(size_t seat) const;
    std::string title() const;
    std::string file_name() const;
    uint32_t time_limit_7434b2() const;
};

// 0x464180..0x464446 for a new (not saved, 0x4c5b88 == 0) network game:
// header bytes, seat type/stance/production, "Player %d" names, faction
// cleared, then the team presets of 0x464fd0. Returns nullopt for a file
// too short to hold the header.
// Fields of 0x464120 that come from the file, written into the existing block
// (the original reuses the global at 0x7434b0): basename, description,
// category bytes, seats 0..3 (stance, production, type, "Player %d", race
// cleared) and, unless saved_game, the team presets. map_types receives the
// eight seat types (0x4bb500). Returns false for a file too short.
bool load_lobby_lvl(LobbyBlock& block, std::array<uint8_t, 8>& map_types_4bb500,
                    std::span<const uint8_t> lvl, const std::string& path, bool saved_game);

// 0x464fd0: team presets chosen by the upper-cased scenario basename.
void apply_team_presets(LobbyBlock& block, const std::string& basename);

// 0x464e20: alliance mask per seat from the team bytes.
void compute_alliance_masks(LobbyBlock& block);

// 0x464b28: slot table at lobby close from the participants at +10.
// Returns the local side (0x4b7a70) when the local player holds a seat.
std::optional<int32_t> build_slot_table(SlotTable& table, PlayerId local_id, std::vector<uint32_t>* error_slots = nullptr);

}  // namespace ww2::net
