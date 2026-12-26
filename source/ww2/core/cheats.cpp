#include "world.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

// ===== Cheats =====

static std::vector<uint8_t> c_string_bytes(const std::vector<uint8_t>& text) {
    auto it = std::find(text.begin(), text.end(), 0);
    return std::vector<uint8_t>(text.begin(), it);
}

int32_t MovementWorld::cheat_hash(const std::vector<uint8_t>& text, int32_t limit) {
    auto s = c_string_bytes(text);
    if (s.empty() || s[0] != 0x21) return 0;
    int32_t h = 0, i = 1, left = limit;
    for (size_t idx = 1; idx < s.size(); ++idx) {
        if (limit != -1) {
            if (left == 0) break;
            left -= 1;
        }
        int32_t u = static_cast<int8_t>(s[idx]);
        if (u >= 0x61 && u <= 0x7a) u -= 0x20;
        h = (wrap_add(h, wrap_mul(u, i)) ^ u) | i;
        i = wrap_add(i, 1);
    }
    return h;
}

ChatEvaluation MovementWorld::evaluate_chat_line(const std::vector<uint8_t>& text, int32_t sender) {
    bool multiplayer = (session_mode == 1);
    int32_t shown = 0;
    std::vector<std::vector<int32_t>> calls;
    std::vector<int32_t> target_players = multiplayer ? std::vector<int32_t>{1, 2, 3} : std::vector<int32_t>{local_player};
    auto add_pf = [&](int32_t p, int32_t off, int32_t delta) {
        players.set_int32(p, off, wrap_add(players.int32(p, off), delta));
    };
    switch (cheat_hash(text)) {
    case 0xf7e:
        for (int32_t p : target_players) {
            add_pf(p, 0x2f2, 5000); add_pf(p, 0x2f6, 5000);
            add_pf(p, 0x30a, 500);  add_pf(p, 0x30e, 500);
            add_pf(p, 0x31e, 500);  add_pf(p, 0x322, 500);
            if (!multiplayer) players.set_int32(p, 0x326, 5000);
        }
        selection.refresh_flags |= 5;
        shown = 1;
        break;
    case 0xbab:
        for (int32_t p : target_players) {
            players.set_int32(p, 0x2f2, 0);
            players.set_int32(p, 0x30a, 0);
            players.set_int32(p, 0x31e, 0);
        }
        selection.refresh_flags |= 5;
        shown = 1;
        break;
    case 0x145d:
        for (int32_t p : target_players) players.set_int32(p, 0x326, 5000);
        selection.refresh_flags |= 1;
        shown = 1;
        break;
    case 0x2f3a:
        cheat_byte_4c5fa4 ^= 1;
        shown = 2 - cheat_byte_4c5fa4;
        if (cheat_byte_4c5fa4 != 0) calls = {{0x483090}};
        else calls = {{0x483070}, {0x483660}, {0x482ee0}};
        break;
    case 0x44f7:
        fast_repair = !fast_repair;
        shown = fast_repair ? 1 : 2;
        break;
    case 0x205f:
        cheat_byte_4c5fac ^= 1;
        shown = 2 - cheat_byte_4c5fac;
        break;
    case 0x549d:
        if (!multiplayer) {
            if (mission_index == 0xb) {
                mission_flag_6184 = 1;
            } else {
                int32_t index = wrap_add(wrap_mul(13, players.int32(1, 0x2a)), mission_index);
                int32_t d = tables.executable.int32(0x4c617c + 4 * index);
                if (d == 0xb || d == 0x16 || d == 0x17 || d == 0x23 || (d == 0x2c && mission_flag_4b3044 != 0)) {
                    mission_flag_6184 = 1;
                } else {
                    mission_flag_617c = 1;
                }
            }
            shown = 1;
        }
        break;
    case 0x2cdb:
        if (!multiplayer) {
            shown = 1;
            mission_flag_6184 = 1;
        }
        break;
    case 0xe4d:
        cheat_byte_4c5fb4 ^= 1;
        shown = static_cast<int32_t>(cheat_byte_4c5fb4) + 1;
        calls = {{0x47bbc0, 0, static_cast<int32_t>(cheat_byte_4c5fb4), 1, 0}};
        break;
    default: break;
    }

    ChatLine line;
    if (sender != local_player && multiplayer) {
        line.sender = sender;
        if (shown == 1) { line.body_kind = ChatBodyKind::Resource; line.resource_id = 0x800003c1; }
        else if (shown == 2) { line.body_kind = ChatBodyKind::Resource; line.resource_id = 0x800003c2; }
        else if (shown == 3) { line.body_kind = ChatBodyKind::Piggy; }
        else { line.body_kind = ChatBodyKind::Text; line.text = c_string_bytes(text); }
    } else {
        if (shown == 1) { line.body_kind = ChatBodyKind::Resource; line.resource_id = 0x800003ea; }
        else if (shown == 2) { line.body_kind = ChatBodyKind::Resource; line.resource_id = 0x800003eb; }
        else { line.body_kind = ChatBodyKind::Text; line.text = c_string_bytes(text); }
    }
    return ChatEvaluation{std::move(line), std::move(calls)};
}

std::pair<std::optional<ChatEvaluation>, std::vector<ChatPacket>> MovementWorld::submit_chat_line(const std::vector<uint8_t>& text) {
    auto s = c_string_bytes(text);
    if (s.empty()) return {std::nullopt, {}};
    auto shown = evaluate_chat_line(s, local_player);
    if (session_mode != 1) return {std::move(shown), {}};
    std::vector<uint8_t> bytes;
    bytes.reserve(s.size() + 2);
    bytes.push_back(static_cast<uint8_t>(local_player));
    bytes.insert(bytes.end(), s.begin(), s.end());
    bytes.push_back(0);
    if (s[0] == 0x21) return {std::move(shown), {ChatPacket{std::nullopt, std::move(bytes)}}};
    std::vector<ChatPacket> packets;
    for (int32_t side = 1; side <= 4; ++side) {
        if (side == local_player) continue;
        int32_t flags = players.int32(side, 0x32e);
        if ((flags & 1) != 0 && (flags & 0x20) != 0) packets.push_back(ChatPacket{side, bytes});
    }
    return {std::move(shown), std::move(packets)};
}

// ===== Multiplayer =====

std::vector<uint8_t> LockstepTurnPacket::encode() const {
    std::vector<uint8_t> out;
    out.reserve(15 + orders.size() * 12);
    out.insert(out.end(), {'W', 'W', '2', 'N'});
    out.push_back(slot);
    auto push_u16 = [&](uint16_t v) { out.push_back(static_cast<uint8_t>(v)); out.push_back(static_cast<uint8_t>(v >> 8)); };
    auto push_u32 = [&](uint32_t v) {
        for (int s = 0; s < 32; s += 8) out.push_back(static_cast<uint8_t>(v >> s));
    };
    push_u32(tick);
    push_u32(checksum);
    push_u16(static_cast<uint16_t>(std::min<size_t>(orders.size(), 0xffffu)));
    for (const auto& o : orders) {
        push_u32(o.tick);
        push_u16(o.entity);
        push_u16(o.message);
        push_u16(o.argument);
        push_u16(o.value);
    }
    return out;
}

std::optional<LockstepTurnPacket> LockstepTurnPacket::decode(const std::vector<uint8_t>& b) {
    if (b.size() < 15 || b[0] != 'W' || b[1] != 'W' || b[2] != '2' || b[3] != 'N') return std::nullopt;
    LockstepTurnPacket p;
    p.slot = b[4];
    p.tick = read_u32_le(b.data() + 5);
    p.checksum = read_u32_le(b.data() + 9);
    size_t count = read_u16_le(b.data() + 13);
    if (b.size() != 15 + count * 12) return std::nullopt;
    p.orders.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        size_t o = 15 + i * 12;
        p.orders.push_back(NetworkOrder{
            read_u32_le(b.data() + o), read_u16_le(b.data() + o + 4), read_u16_le(b.data() + o + 6),
            read_u16_le(b.data() + o + 8), read_u16_le(b.data() + o + 10)
        });
    }
    return p;
}

uint32_t MovementWorld::world_checksum() const {
    uint32_t h = 2166136261u;
    for (uint8_t byte : entities.raw_bytes()) {
        h ^= byte;
        h *= 16777619u;
    }
    for (int32_t occ : occupants) {
        h ^= static_cast<uint32_t>(occ);
        h *= 16777619u;
    }
    uint32_t rng_seed = movement_rng ? movement_rng->seed : static_cast<uint32_t>(random_value);
    h ^= rng_seed;
    h *= 16777619u;
    return h;
}

void MovementWorld::enable_multiplayer(int32_t local_slot, uint32_t seed, uint8_t slot_count, std::optional<bool> is_host) {
    session_mode = 1;
    network_game_active = is_host.value_or(local_slot == 0);
    local_player = local_slot + 1;
    movement_rng = CRand(seed);
    NetworkOrderQueue q;
    q.tick = 0;
    q.local_slot = local_slot;
    q.slot_count = slot_count;
    network_orders = std::move(q);
    network_slot_count_8d1dc0 = slot_count;
}

LockstepTurnPacket MovementWorld::flush_outgoing_turn(LockstepSession& session) {
    int32_t slot = network_orders ? network_orders->local_slot : session.local_slot;
    uint32_t tick = network_orders ? network_orders->tick : 0;
    size_t count = network_orders ? network_orders->outgoing_count : 0;
    std::vector<NetworkOrder> orders;
    if (network_orders) {
        size_t n = std::min(count, network_orders->outgoing.size());
        orders.assign(network_orders->outgoing.begin(), network_orders->outgoing.begin() + static_cast<ptrdiff_t>(n));
        network_orders->outgoing.clear();
        network_orders->outgoing_count = 0;
    }
    uint32_t sum = world_checksum();
    session.record_turn(slot, tick, sum);
    return LockstepTurnPacket{static_cast<uint8_t>(std::clamp(slot, 0, 255)), tick, sum, std::move(orders)};
}

bool MovementWorld::receive_turn_packet(const LockstepTurnPacket& packet, LockstepSession& session) {
    int32_t slot = packet.slot;
    if (slot < 0 || slot >= 8) return false;
    int32_t local_slot = network_orders ? network_orders->local_slot : session.local_slot;
    if (slot != local_slot && network_orders) {
        for (const auto& o : packet.orders) (void)network_orders->enqueue(o, slot);
    }
    session.record_turn(slot, packet.tick, packet.checksum);
    return true;
}

std::pair<bool, bool> MovementWorld::step_lockstep_frame(LockstepSession& session) {
    if (!network_orders || !session.is_ready(network_orders->tick)) return {false, false};
    uint32_t tick = network_orders->tick;
    bool desync = session.has_desync(tick);
    session.consume(tick);
    process_network_orders();
    movement_frame(static_cast<int32_t>(tick) + 1);
    network_orders->tick = tick + 1;
    return {true, desync};
}

} // namespace ww2
