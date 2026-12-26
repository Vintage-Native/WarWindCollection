// Network match start: the multiplayer (0x4b3038 == 1, 0x4c6174 == 0) path of
// the game-start routine after the scenario load.
//
// Order in WARWIND2.EXE: 0x476041 srand(seed) and 0x479790 (seat copy and
// 0x474ea0(0)), then 0x476261 loads the scenario with 0x485d60, whose
// 0x484cc0 reloads all twelve player records. The seat values written by
// 0x479790 (P+0x2f2, +0x2f6, +0x326, +0x2a6) and the player flags written by
// 0x474ea0(0) are therefore replaced by the scenario's own records
// (verified order, inferred net effect). The port constructs the world from
// the scenario first and then applies what runs after the load:
//   0x476278  0x464cf0(1)        leaders and factions
//   0x476280  local side from the slot table
//   0x47691d  0x47bb70(0..11), 0x47bbc0(0, 1, 1, 0), 0x474ea0(1)
//   0x476955  "no leader" notice for computer seats without a leader
//   0x4773d8  local seat faction fan-out (P+0x32e |= 8)

#include "core/world.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

void MovementWorld::start_network_match(const NetworkMatchSetup& s) {
    leader_type_4c5588 = 0;
    campaign_faction = 0;
    mission_index = 0;
    campaign_mission = 0;
    tutorial_mode = false;
    live_mission_mode = true;
    custom_scenario_4c6174 = false;
    session_mode = 1;
    local_player = s.local_side;
    network_game_active = s.is_host;
    hud_random_seed_base = s.seed;
    if (auto recs = map.trigger_records(); recs.has_value()) compile_triggers(*recs);
    death_script = 0;
    movement_rng = CRand(s.seed);

    if (map.bytes().size() > 353 && map.bytes()[353] != 0xff) {
        rebuild_fresh_mission_lists();
        discover_leaders(1);
    }
    had_initial_leader = (players.int32(local_player, 0x37e) != 0);

    // 0x47691d
    for (int32_t side = 0; side < 12; ++side) reset_computer_player(side);
    init_computer_player(0, 1, 1, 0, true);

    // 0x474ea0
    static constexpr std::array<int32_t, 4> kProductionModes{4, 6, 5, 7};
    for (int32_t k = 0; k < 4; ++k) {
        int32_t side = k + 1;
        size_t i = static_cast<size_t>(k);
        int32_t flags = players.int32(side, 0x32e) & ~0x20;
        uint8_t kind = s.slot_kind[i];
        if (kind == 8 || kind == 0x10) {
            flags = (flags | 1) & ~2;
            if (local_player != side) flags |= 0x20;
            players.set_int32(side, 0x32e, flags);
        } else if (kind == 1) {
            flags = (flags | 2) & ~1;
            players.set_int32(side, 0x32e, flags);
            // The original indexes a 4-byte stack table without a bound;
            // scenario data only holds 0..3.
            uint8_t production = s.seat_production[i];
            int32_t mode = production < 4 ? kProductionModes[production] : kProductionModes[0];
            init_computer_player(side, mode, s.seat_stance[i], 1, true);
        } else {
            flags = (flags | 4) & ~1 & ~2;
            players.set_int32(side, 0x32e, flags);
        }
        for (size_t r = 0; r < 4; ++r) {  // 0x474f44 scans four roster records
            if (s.roster_ids[r] != s.slot_player[i]) continue;
            auto rec = players.record(side);
            char name[20] = {};
            std::strncpy(name, s.roster_names[r].c_str(), sizeof(name));  // 0x4a8460(P, name, 0x14)
            std::memcpy(rec.data(), name, sizeof(name));
            break;
        }
    }

    // 0x476955
    for (int32_t side = 1; side <= 4; ++side) {
        if ((players.int32(side, 0x32e) & 2) != 0 && players.int32(side, 0x37e) == 0) {
            diagnostics.emplace_back(static_cast<int32_t>(0x80000435u), side);
        }
    }

    // 0x4773d8: every seat's faction becomes the local seat's; when it is
    // nonzero the local player gets flag 8.
    int32_t leader = players.int32(local_player, 0x37e);
    if (leader != 0 && entity_faction(leader) != 0) {
        players.set_int32(local_player, 0x32e, players.int32(local_player, 0x32e) | 8);
    }

    // Turn state (0x43ad50) and the slot table copies the world consults.
    network_slot_count_8d1dc0 = s.roster_count;
    network_host_id_8d1db8 = s.host_id;
    network_min_tick_8ea6d4 = 0;
    network_slot_ticks_8ea665.fill(0);
    for (size_t i = 0; i < 4; ++i) {
        participant_ids[i + 1] = static_cast<int32_t>(s.slot_participant[i]);
        session_slot_flags_8ea652[i + 1] = s.slot_kind[i];
        network_player_ids_8d1dc1[i] = s.roster_ids[i];
    }
    NetworkOrderQueue q;
    q.tick = 0;
    q.local_slot = s.local_side - 1;
    q.slot_count = std::max<uint8_t>(s.roster_count, 1);
    network_orders = std::move(q);
    counter_4b303c = 0;
}

}  // namespace ww2
