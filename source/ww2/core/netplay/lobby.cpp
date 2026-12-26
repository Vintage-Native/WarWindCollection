#include "core/netplay/lobby.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ww2::net {

namespace {

std::string c_string(const uint8_t* p, size_t max) {
    size_t n = 0;
    while (n < max && p[n] != 0) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

// WARSAV framed array (0x47e2e0): u32 element size, u32 count, data.
std::optional<std::vector<uint8_t>> framed_bytes(std::span<const uint8_t> b, size_t& off) {
    if (off + 8 > b.size()) return std::nullopt;
    uint32_t elem = get_u32(b, off), count = get_u32(b, off + 4);
    off += 8;
    uint64_t n = uint64_t{elem} * count;
    if (n > b.size() - off) return std::nullopt;
    std::vector<uint8_t> out(b.begin() + static_cast<ptrdiff_t>(off), b.begin() + static_cast<ptrdiff_t>(off + n));
    off += static_cast<size_t>(n);
    return out;
}

}  // namespace

uint16_t LobbyBlock::seat_u16(size_t seat, SeatField f) const {
    size_t o = kLobbySeatBase + seat * kLobbySeatStride + f;
    return static_cast<uint16_t>(bytes[o] | (bytes[o + 1] << 8));
}

std::string LobbyBlock::seat_name(size_t seat) const {
    return c_string(bytes.data() + kLobbySeatBase + seat * kLobbySeatStride, 0x21);
}

std::string LobbyBlock::title() const { return c_string(bytes.data() + kLobbyTitleOffset, 0x100); }
std::string LobbyBlock::file_name() const { return c_string(bytes.data() + kLobbyFileOffset, 0x100); }
uint32_t LobbyBlock::time_limit_7434b2() const { return get_u32(bytes, 2); }

bool load_lobby_lvl(LobbyBlock& block, std::array<uint8_t, 8>& map_types_4bb500,
                    std::span<const uint8_t> lvl, const std::string& path, bool saved_game) {
    // 0x4641fa: basename after the last backslash (the port also accepts '/').
    size_t cut = path.find_last_of("\\/");
    std::string base = (cut == std::string::npos) ? path : path.substr(cut + 1);
    if (base.size() > 0xff) return false;
    size_t off = 0x4a;
    if (off + 0x100 + 8 > lvl.size()) return false;
    std::fill(block.bytes.begin() + kLobbyFileOffset, block.bytes.begin() + kLobbyFileOffset + 0x100, 0);
    std::copy(base.begin(), base.end(), block.bytes.begin() + kLobbyFileOffset);

    std::copy_n(lvl.begin() + static_cast<ptrdiff_t>(off), 0x100, block.bytes.begin() + kLobbyTitleOffset);
    off += 0x100;
    block.bytes[0] = lvl[off];       // low byte of the first header dword (map category)
    block.bytes[1] = lvl[off + 4];   // low byte of the second
    off += 8;

    auto stance = framed_bytes(lvl, off);
    auto production = stance ? framed_bytes(lvl, off) : std::nullopt;
    auto type = production ? framed_bytes(lvl, off) : std::nullopt;
    if (!type) return false;
    auto at = [](const std::vector<uint8_t>& v, size_t i) -> uint8_t { return i < v.size() ? v[i] : 0; };
    for (size_t s = 0; s < 8; ++s) map_types_4bb500[s] = at(*type, s);
    for (size_t s = 0; s < kLobbySeatCount; ++s) {
        block.set_seat_u8(s, kSeatStance, at(*stance, s));
        block.set_seat_u8(s, kSeatProduction, at(*production, s));
        block.set_seat_u8(s, kSeatType, at(*type, s));
        char name[0x21] = {};
        std::snprintf(name, sizeof(name), "Player %d", static_cast<int>(s + 1));
        // sprintf writes the name and its terminator only.
        for (size_t i = 0; i <= std::strlen(name); ++i)
            block.set_seat_u8(s, static_cast<SeatField>(kSeatName + i), static_cast<uint8_t>(name[i]));
        block.set_seat_u8(s, kSeatFaction, 0);  // 0x464401
    }
    if (!saved_game) apply_team_presets(block, base);
    return true;
}

void apply_team_presets(LobbyBlock& block, const std::string& basename) {
    // 0x464fd0: bytes >= 'a' lose 0x20 (a signed compare, so bytes >= 0x80
    // are left alone), then an exact compare including the terminator.
    std::string up = basename;
    for (char& c : up) {
        if (static_cast<signed char>(c) >= 0x61) c = static_cast<char>(c - 0x20);
    }
    struct Preset { const char* name; std::array<uint8_t, 4> teams; };
    static constexpr Preset kPresets[] = {
        {"CHAOSBLD.LVL", {1, 2, 1, 2}},  // 0x4c5c64
        {"KINGMNTN.LVL", {1, 2, 2, 2}},  // 0x4c5c54
        {"ANCHLAKE.LVL", {1, 1, 2, 2}},  // 0x4c5c44
        {"3RIVTEAM.LVL", {1, 2, 2, 1}},  // 0x4c5c34
        {"MINLET.LVL", {1, 1, 2, 2}},    // 0x4c5c28
        {"ROUNDUP.LVL", {1, 1, 2, 2}},   // 0x4c5c1c
        {"INLT3ON1.LVL", {1, 1, 1, 2}},  // 0x4c5c0c
        {"1OFEACH.LVL", {1, 2, 2, 1}},   // 0x4c5c00
        {"BORDWAR.LVL", {1, 1, 2, 2}},   // 0x4c5bf4
        {"BORDOUT.LVL", {1, 1, 2, 0}},   // 0x4c5be8
    };
    std::array<uint8_t, 4> teams{0, 0, 0, 0};  // 0x465271
    for (const auto& p : kPresets) {
        if (up == p.name) { teams = p.teams; break; }
    }
    for (size_t s = 0; s < kLobbySeatCount; ++s) block.set_seat_u8(s, kSeatTeam, teams[s]);
}

void compute_alliance_masks(LobbyBlock& block) {
    for (size_t i = 0; i < kLobbySeatCount; ++i) {
        uint8_t mask = 0;
        uint8_t team_i = block.seat_u8(i, kSeatTeam);
        for (size_t j = 0; j < kLobbySeatCount; ++j) {
            if (i == j || (block.seat_u8(j, kSeatTeam) == team_i && team_i != 0)) {
                mask = static_cast<uint8_t>(mask | (1u << j));
            }
        }
        block.set_seat_u8(i, kSeatAlliance, mask);
    }
}

std::optional<int32_t> build_slot_table(SlotTable& table, PlayerId local_id, std::vector<uint32_t>* error_slots) {
    std::optional<int32_t> local_side;
    for (size_t i = 0; i < table.size(); ++i) {
        auto& r = table[i];
        switch (r.participant) {
        case kParticipantComputer:
            r.player = 0xffffffffu;
            r.kind = kSlotComputer;
            break;
        case kParticipantOpen:
            if (error_slots) error_slots->push_back(static_cast<uint32_t>(i));  // message 0x80000427
            [[fallthrough]];
        case kParticipantClosed:
            r.player = 0xffffffffu;
            r.kind = kSlotOpen;
            break;
        default:
            r.player = r.participant;
            if (r.participant == local_id) {
                r.kind = kSlotLocalHuman;
                local_side = static_cast<int32_t>(i + 1);
            } else {
                r.kind = kSlotRemoteHuman;
            }
            break;
        }
    }
    return local_side;
}

}  // namespace ww2::net
