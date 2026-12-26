#include "core/netplay/session.hpp"

#include "core/world.hpp"

#include <algorithm>

namespace ww2::net {

OptionsBlock encode_options(const std::array<int32_t, 13>& values) {
    OptionsBlock out{};
    for (size_t i = 0; i < values.size(); ++i) {
        uint32_t v = static_cast<uint32_t>(values[i]);
        for (size_t b = 0; b < 4; ++b) out[i * 4 + b] = static_cast<uint8_t>(v >> (8 * b));
    }
    return out;
}

void apply_options(MovementWorld& world, const OptionsBlock& options) {
    auto word = [&](size_t off) { return static_cast<int32_t>(get_u32(options, off)); };
    world.game_speed_setting = word(0x14);
    world.difficulty = word(0x18);
    world.alternate_resource_rules = word(0x2c) != 0;
    world.friendly_fire_4bbd80 = word(0x30);
    world.speed_tables_465530 = world.game_speed_setting + 1;
    world.flags_579450 = (world.option_4bbd70 != 0) ? (world.flags_579450 | 0x2800) : (world.flags_579450 & ~0x2800);
}

uint32_t sync_hash(const MovementWorld& world) {
    uint32_t h = 2166136261u;
    auto mix = [&](uint8_t b) { h = (h ^ b) * 16777619u; };
    auto ent = world.entities.raw_bytes();
    for (size_t i = 0; i < ent.size(); ++i) {
        size_t off = i % 0x280;
        if (off >= 0x52 && off < 0x56) continue;  // sprite graphic
        mix(off == 0x59 ? static_cast<uint8_t>(ent[i] & 0x7f) : ent[i]);
    }
    for (int32_t occ : world.occupants) {
        for (int s = 0; s < 32; s += 8) mix(static_cast<uint8_t>(static_cast<uint32_t>(occ) >> s));
    }
    for (int32_t side = 1; side < PlayerTable::kCount; ++side) {
        auto rec = world.players.record(side);
        for (size_t i = 0; i < rec.size(); ++i) mix(i == 0x32e ? static_cast<uint8_t>(rec[i] & ~0x28) : rec[i]);
    }
    uint32_t seed = world.movement_rng ? world.movement_rng->seed : static_cast<uint32_t>(world.random_value);
    for (int s = 0; s < 32; s += 8) mix(static_cast<uint8_t>(seed >> s));
    return h;
}

NetSession::NetSession(Transport& transport, uint32_t rand_seed)
    : transport_(transport), messenger_(transport), rng_(rand_seed) {
    messenger_.refresh_roster();
}

// ---- Lobby -------------------------------------------------------------------
// The lobby itself is dialog 607 (lobby_dialog.cpp). It reads the network
// through pump() while the phase is Lobby.

void NetSession::lobby_closed(const LobbyBlock& block, const SlotTable& table, int32_t local_side) {
    lobby_ = block;
    slots_ = table;
    local_side_4b7a70_ = local_side;
    phase_ = Phase::Handshake;
    init_start_sync();
}

// 0x43ad50
void NetSession::init_start_sync() {
    flags_4c2730_.fill(0);
    got_slots_4dac78_ = got_options_4d4040_ = got_seed_4d403c_ = false;
    state_4c2728_ = 0;
    if (messenger_.local_is_host() && messenger_.roster_count() != 1) {
        state_4c2728_ = 1;
        seed_4c5e80_ = static_cast<uint32_t>(rng_.next());
        messenger_.send(kMsgLobbyExit, kAllPlayers, encode_slot_table(slots_));
        messenger_.send(kMsgHeartbeat, kAllPlayers);  // 0x462a30 follows every send with 0x16
        messenger_.refresh_roster();
        messenger_.capture_start_list();
        return;
    }
    messenger_.refresh_roster();
    messenger_.capture_start_list();
    if (messenger_.local_is_host()) {
        state_4c2728_ = 0xa;
        got_slots_4dac78_ = got_options_4d4040_ = got_seed_4d403c_ = true;
        enter_match();
    }
}

// ---- Message pump -------------------------------------------------------------

void NetSession::pump(uint32_t now_ms) {
    // 0x441220 delivers one batch to one window: the lobby dialog while it
    // is open, otherwise the multiplayer screen (0x43af00). A batch keeps
    // its target even when the lobby ends part way through it.
    LobbyListener* lobby = (phase_ == Phase::Lobby) ? lobby_listener_ : nullptr;
    while (auto ev = transport_.poll()) {
        switch (ev->kind) {
        case TransportEvent::Kind::PlayerJoined:
        case TransportEvent::Kind::PlayerLeft:
            if (lobby) {
                lobby->roster_changed();  // 0x1601 / 0x1602
            } else {
                messenger_.refresh_roster();
                if (world_) world_->network_slot_count_8d1dc0 = messenger_.roster_count();
            }
            break;
        case TransportEvent::Kind::SessionLost:
            if (lobby) lobby->session_lost();  // 0x1605
            phase_ = Phase::Ended;
            events_.push_back({SessionEvent::Kind::Notice, 0x1605, 0});
            break;
        case TransportEvent::Kind::Data:
            for (auto& m : messenger_.receive(ev->from, ev->bytes)) {
                if (lobby) lobby->network_message(m);  // 0x1600
                else handle(m, now_ms);
            }
            break;
        }
    }
    if (phase_ == Phase::Handshake) retransmit(now_ms);
}

void NetSession::send_handshake(uint8_t type, std::span<const uint8_t> payload) {
    messenger_.send(type, kAllPlayers, payload);
    messenger_.send(kMsgHeartbeat, kAllPlayers);
}

int32_t NetSession::slot_of(PlayerId id) const {
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].player == id) return static_cast<int32_t>(i);
    }
    return -1;
}

void NetSession::mark_acks(PlayerId from) {
    auto acks = flags_4c2730_.begin() + 4;
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].player == from) acks[i] = 1;
        if (slots_[i].player == transport_.local_id()) acks[i] = 1;
    }
    for (size_t i = 0; i < 4; ++i) {
        uint32_t p = slots_[i].participant;
        if (p == kParticipantClosed || p == kParticipantComputer) acks[i] = 1;
    }
}

bool NetSession::all_acked() const {
    return flags_4c2730_[4] && flags_4c2730_[5] && flags_4c2730_[6] && flags_4c2730_[7];
}

void NetSession::enter_match() {
    // 0x43b896 / 0x43bdfb: the local order slot comes from the slot table.
    int32_t slot = slot_of(transport_.local_id());
    if (slot >= 0) local_side_4b7a70_ = slot + 1;
    state_4c2728_ = 0xa;
    phase_ = Phase::LoadMap;
}

void NetSession::handle(const Delivered& m, uint32_t now_ms) {
    (void)now_ms;
    bool host = messenger_.local_is_host();
    std::span<const uint8_t> p = m.payload;
    switch (m.type) {
    case kMsgTerminate:
        events_.push_back({SessionEvent::Kind::Terminated, 0, 0});
        phase_ = Phase::Ended;
        return;
    case kMsgSlotTable:  // 0x43b48c
        if (phase_ != Phase::Handshake || state_4c2728_ >= 2 || host) return;
        if (!got_slots_4dac78_) {
            if (auto t = decode_slot_table(p)) slots_ = *t;
            for (size_t i = 0; i < 4; ++i) {
                if (slots_[i].player == transport_.local_id()) local_side_4b7a70_ = static_cast<int32_t>(i + 1);
            }
        }
        send_handshake(kMsgAckSlots);
        state_4c2728_ = 2;
        got_slots_4dac78_ = true;
        return;
    case kMsgSeed:  // 0x43b289
        if (phase_ != Phase::Handshake || state_4c2728_ >= 4) return;
        if (!host) {
            if (!got_seed_4d403c_) seed_4c5e80_ = get_u32(p, 0);
            send_handshake(kMsgAckSeed);
            got_seed_4d403c_ = true;
        }
        state_4c2728_ = 4;
        return;
    case kMsgOptions:  // 0x43b035
        if (phase_ != Phase::Handshake || state_4c2728_ >= 6 || host) return;
        if (!got_options_4d4040_ && p.size() >= kOptionsBytes) {
            // The client keeps its own values except speed (+0x14),
            // difficulty (+0x18), alternate resources (+0x2c) and friendly
            // fire (+0x30); the caller applies them with 0x419b10.
            for (size_t off : {size_t{0x14}, size_t{0x18}, size_t{0x2c}, size_t{0x30}}) {
                std::copy_n(p.begin() + static_cast<ptrdiff_t>(off), 4, options_.begin() + static_cast<ptrdiff_t>(off));
            }
        }
        send_handshake(kMsgAckOptions);
        state_4c2728_ = 6;
        got_options_4d4040_ = true;
        started_4c2750_ = false;
        return;
    case kMsgAckSlots:  // 0x43b521
        if (phase_ != Phase::Handshake || state_4c2728_ >= 3) return;
        mark_acks(m.from);
        if (host && state_4c2728_ < 3 && all_acked()) {
            std::vector<uint8_t> seed;
            put_u32(seed, seed_4c5e80_);
            send_handshake(kMsgSeed, seed);
            state_4c2728_ = 3;
            std::fill(flags_4c2730_.begin() + 4, flags_4c2730_.end(), 0u);
        }
        return;
    case kMsgAckSeed:  // 0x43b637
        if (phase_ != Phase::Handshake || state_4c2728_ >= 5) return;
        mark_acks(m.from);
        if (host && state_4c2728_ < 5 && all_acked()) {
            send_handshake(kMsgOptions, options_);
            state_4c2728_ = 5;
            std::fill(flags_4c2730_.begin() + 4, flags_4c2730_.end(), 0u);
        }
        return;
    case kMsgAckOptions:  // 0x43b74e
        if (phase_ != Phase::Handshake || state_4c2728_ >= 7 || !host) return;
        mark_acks(m.from);
        got_slots_4dac78_ = got_options_4d4040_ = got_seed_4d403c_ = true;
        if (all_acked()) {
            state_4c2728_ = 7;
            send_handshake(kMsgGo);
            std::fill(flags_4c2730_.begin() + 4, flags_4c2730_.end(), 0u);
        }
        return;
    case kMsgGo:  // 0x43b85a
        if (phase_ != Phase::Handshake || state_4c2728_ < 6 || started_4c2750_ || host) return;
        started_4c2750_ = true;
        enter_match();
        return;
    case kMsgLobbyExitAck:  // 0x43b8d1: only acted on in state 0
        if (phase_ != Phase::Handshake || state_4c2728_ >= 1) return;
        mark_acks(m.from);
        if (host && all_acked()) {
            std::vector<uint8_t> seed;
            put_u32(seed, seed_4c5e80_);
            send_handshake(kMsgSeed, seed);
            started_4c2750_ = false;
            std::fill(flags_4c2730_.begin() + 4, flags_4c2730_.end(), 0u);
            state_4c2728_ = 1;
        }
        return;
    case kMsgLoaded:
        if (phase_ == Phase::Barrier || phase_ == Phase::Running) receive_loaded(p);
        return;
    case kMsgAllLoaded:  // 0x43b9e9
        if (phase_ == Phase::Barrier || phase_ == Phase::Running) {
            std::fill(flags_4c2730_.begin(), flags_4c2730_.begin() + 4, 1u);
            all_loaded_4c2780_ = true;
            phase_ = Phase::Running;
        }
        return;
    case kMsgTurn:
        if (phase_ == Phase::Barrier || phase_ == Phase::Running) receive_turn(m.from, p);
        return;
    default:
        return;
    }
}

// 0x43bc21: resend the current state's message, at most every ~1.1 s.
void NetSession::retransmit(uint32_t now_ms) {
    if (state_4c2728_ <= 7 && now_ms > retransmit_4d7070_ + 0x64) {
        retransmit_4d7070_ = now_ms + 0x3e8;
        bool host = messenger_.local_is_host();
        std::vector<uint8_t> seed;
        put_u32(seed, seed_4c5e80_);
        switch (state_4c2728_) {
        case 0: if (host) send_handshake(kMsgLobbyExit, encode_slot_table(slots_)); break;
        case 1: if (host) send_handshake(kMsgSlotTable, encode_slot_table(slots_)); break;
        case 2: if (!host) send_handshake(kMsgAckSlots); break;
        case 3: if (host) send_handshake(kMsgSeed, seed); break;
        case 4: if (!host) send_handshake(kMsgAckSeed); break;
        case 5: if (host) send_handshake(kMsgOptions, options_); break;
        case 6: if (!host) send_handshake(kMsgAckOptions); break;
        case 7: if (host) send_handshake(kMsgGo); break;
        default: break;
        }
    }
    // 0x43bdd1: the host starts once every client acknowledged the options.
    if (messenger_.local_is_host() && got_slots_4dac78_ && got_options_4d4040_ && got_seed_4d403c_ &&
        state_4c2728_ == 7) {
        enter_match();
    }
}

// ---- Match -----------------------------------------------------------------------

void NetSession::begin_match(MovementWorld& world, uint32_t now_ms) {
    world_ = &world;
    messenger_.refresh_roster();
    NetworkMatchSetup s;
    s.local_side = local_side_4b7a70_;
    s.is_host = messenger_.local_is_host();
    s.roster_count = messenger_.roster_count();
    s.host_id = messenger_.host_id();
    s.seed = seed_4c5e80_;
    for (size_t i = 0; i < 4; ++i) {
        s.slot_kind[i] = slots_[i].kind;
        s.slot_player[i] = slots_[i].player;
        s.slot_participant[i] = slots_[i].participant;
        s.seat_production[i] = lobby_.seat_u8(i, kSeatProduction);
        s.seat_stance[i] = lobby_.seat_u8(i, kSeatStance);
    }
    const auto& roster = messenger_.roster_players();
    for (size_t i = 0; i < roster.size() && i < 8; ++i) {
        s.roster_ids[i] = roster[i].id;
        s.roster_names[i] = roster[i].name;
    }
    world.start_network_match(s);

    // 0x477431: loading barrier.
    phase_ = Phase::Barrier;
    barrier_4dc86c_ = now_ms;
    next_frame_4c6154_ = now_ms;
    stall_4c5e84_ = 0;
    simulated_7433a4_ = false;
    if (messenger_.roster_count() > 1) {
        std::fill(flags_4c2730_.begin(), flags_4c2730_.begin() + 4, 0u);
        for (size_t i = 0; i < 4; ++i) {
            uint32_t p = slots_[i].participant;
            if (p == kParticipantClosed || p == kParticipantComputer) flags_4c2730_[i] = 1;
        }
        if (local_side_4b7a70_ >= 1 && local_side_4b7a70_ <= 4) flags_4c2730_[static_cast<size_t>(local_side_4b7a70_ - 1)] = 1;
        uint8_t side = static_cast<uint8_t>(local_side_4b7a70_);
        messenger_.send(kMsgLoaded, kAllPlayers, std::span<const uint8_t>(&side, 1));
    } else {
        all_loaded_4c2780_ = true;
        phase_ = Phase::Running;
    }
}

// 0x43b3fb: only the host tallies; the side byte indexes 0x4c272c + 4 * side.
void NetSession::receive_loaded(std::span<const uint8_t> payload) {
    if (!messenger_.local_is_host() || payload.empty()) return;
    uint8_t side = payload[0];
    if (side >= 1 && side <= 8) flags_4c2730_[side - 1u] = 1;
    all_loaded_4c2780_ = flags_4c2730_[0] && flags_4c2730_[1] && flags_4c2730_[2] && flags_4c2730_[3];
    if (all_loaded_4c2780_) {
        messenger_.send(kMsgAllLoaded, kAllPlayers);
        phase_ = Phase::Running;
    }
}

bool NetSession::gate() const {
    if (world_->network_slot_count_8d1dc0 == 0) return true;
    return world_->network_min_tick_8ea6d4 >= world_->network_orders->tick;
}

void NetSession::heartbeat() {
    if (all_loaded_4c2780_) messenger_.send(kMsgHeartbeat, kAllPlayers);
}

void NetSession::accept_tick(int32_t slot, uint32_t tick, bool local) {
    auto& w = *world_;
    if (slot < 0 || slot >= 4) return;
    uint32_t& last = w.network_slot_ticks_8ea665[static_cast<size_t>(slot)];
    if (tick == 2 || local) {
        last = tick;
    } else if (last - tick == 0xffffffffu) {
        last = tick;
    } else {
        heartbeat();  // 0x43a620
    }
    // Minimum over the first roster_count active seats.
    int32_t seen = 0, count = w.network_slot_count_8d1dc0;
    for (size_t i = 0; i < 4 && seen < count; ++i) {
        if (participant_inactive(static_cast<uint32_t>(w.participant_ids[i + 1]))) continue;
        uint32_t t = w.network_slot_ticks_8ea665[i];
        if (seen == 0 || t < w.network_min_tick_8ea6d4) w.network_min_tick_8ea6d4 = t;
        ++seen;
    }
}

void NetSession::receive_turn(PlayerId from, std::span<const uint8_t> payload) {
    auto& w = *world_;
    if (w.mission_flag_6180 != 0) return;  // 0x4c6180: the local player is out
    auto packet = decode_turn(payload);
    if (!packet) return;
    int32_t slot = slot_of(from);
    if (slot < 0) {
        // The original enqueues at slot index -1 and corrupts the queue
        // arrays; the port drops the packet.
        events_.push_back({SessionEvent::Kind::Notice, 0x43afc1, -1});
        return;
    }
    for (const auto& r : packet->records) {
        NetworkOrder o{r.tick, r.entity, r.message, r.a, r.b};
        if (!w.network_orders->enqueue(o, slot)) {
            events_.push_back({SessionEvent::Kind::Notice, 0x8000042bu, slot});  // 0x43a710 pool exhausted
        }
    }
    accept_tick(slot, packet->tick, false);
}

void NetSession::dispatch_orders() {
    auto& w = *world_;
    auto& q = *w.network_orders;
    uint32_t cur = q.tick;
    for (size_t slot = 0; slot < 4; ++slot) {
        auto& pending = q.pending[slot];
        bool active = !participant_inactive(static_cast<uint32_t>(w.participant_ids[slot + 1]));
        for (size_t i = 0; i < pending.size();) {
            NetworkOrder o = pending[i];
            if (active && cur > o.tick && o.tick != 0) {
                events_.push_back({SessionEvent::Kind::LateOrder, o.tick, static_cast<int32_t>(slot)});
            }
            if (o.tick > cur) { ++i; continue; }
            pending.erase(pending.begin() + static_cast<ptrdiff_t>(i));
            if (o.message == 0xf7) {
                if (o.argument != kDesyncWord4c6110 || o.value != kDesyncWord4c6114) {
                    events_.push_back({SessionEvent::Kind::Desync, 0x8000047fu, static_cast<int32_t>(slot)});
                }
            } else {
                w.post(o.entity, o.message, o.argument, o.value, true);
            }
        }
    }
}

void NetSession::send_turn() {
    auto& w = *world_;
    auto& q = *w.network_orders;
    q.tick += 2;
    accept_tick(local_side_4b7a70_ - 1, q.tick, true);
    TurnPacket packet;
    packet.tick = q.tick;
    size_t n = std::min<size_t>(q.outgoing_count, q.outgoing.size());
    for (size_t i = 0; i < n; ++i) {
        const auto& o = q.outgoing[i];
        packet.records.push_back(TurnRecord{o.tick, o.entity, o.message, o.argument, o.value});
    }
    messenger_.send(kMsgTurn, kAllPlayers, encode_turn(packet));
    q.tick -= 1;
    q.outgoing.clear();
    q.outgoing_count = 0;
}

void NetSession::drop_slot(int32_t slot) {
    auto& w = *world_;
    if (w.local_player - slot != 1) {
        transport_.destroy_player(static_cast<PlayerId>(w.participant_ids[static_cast<size_t>(slot + 1)]));
        messenger_.refresh_roster();
        w.network_slot_count_8d1dc0 = messenger_.roster_count();
    }
    w.drop_network_slot(slot);
}

void NetSession::stall(int32_t arg) {
    auto& w = *world_;
    int32_t seen = 0;
    for (int32_t slot = 0; slot < 4; ++slot) {
        if (seen >= w.network_slot_count_8d1dc0) return;
        if (participant_inactive(static_cast<uint32_t>(w.participant_ids[static_cast<size_t>(slot + 1)]))) continue;
        ++seen;
        uint32_t min = w.network_min_tick_8ea6d4;
        if (w.network_slot_ticks_8ea665[static_cast<size_t>(slot)] != min) continue;
        int32_t limit = (min == 0) ? 40 : 10;
        if (limit == arg && messenger_.local_is_host()) {
            events_.push_back({SessionEvent::Kind::Notice, 0x8000042du, slot + 1});
            if (!all_loaded_4c2780_) flags_4c2730_[static_cast<size_t>(slot)] = 1;
            if (flags_4c2730_[0] && flags_4c2730_[1] && flags_4c2730_[2] && flags_4c2730_[3] && flags_4c2730_[4]) {
                messenger_.send(kMsgAllLoaded, kAllPlayers);  // 0x43ad04 also tests 0x4c2740
            }
            drop_slot(slot);
            stall_4c5e84_ = 1;
            return;
        }
        heartbeat();
    }
}

bool NetSession::frame(MovementWorld& world, uint32_t now_ms, const std::function<void()>& simulate) {
    world_ = &world;
    if (phase_ == Phase::Barrier && !all_loaded_4c2780_) {
        // 0x46fc26: announce the local side every 250 ms until 0x50.
        if (now_ms > barrier_4dc86c_ + 0xfa) {
            barrier_4dc86c_ = now_ms;
            uint8_t side = static_cast<uint8_t>(local_side_4b7a70_);
            messenger_.send(kMsgLoaded, kAllPlayers, std::span<const uint8_t>(&side, 1));
            messenger_.send(kMsgHeartbeat, kAllPlayers);
        }
        return false;
    }
    if (phase_ != Phase::Running) return false;

    bool simulated = false;
    if (!simulated_7433a4_) {
        if (gate()) {
            stall_4c5e84_ = 0;
            uint32_t tick = world.network_orders->tick;
            world.movement_rng = CRand(tick + seed_4c5e80_);  // 0x4a7960 srand
            dispatch_orders();
            if (tick == 1) {
                // 0x448a20 always returns 5 in 2.0.0.4, so tick 1 posts 0xa3.
                world.counter_4b303c = 0;
                world.post(0, 0xa3, 0, 0, false);
            }
            world.post(0, 0xf7, kDesyncWord4c6110, kDesyncWord4c6114, false);
            simulate();
            simulated_7433a4_ = true;
            simulated = true;
        }
    }
    if (next_frame_4c6154_ > now_ms) return simulated;
    if (gate()) {
        if (simulated_7433a4_) {
            send_turn();
            simulated_7433a4_ = false;
        }
    } else {
        int32_t c = static_cast<int32_t>(stall_4c5e84_);
        if (c >= 0x20) {
            if (!waiting_notice_) {
                waiting_notice_ = true;
                events_.push_back({SessionEvent::Kind::Notice, 0x8001025fu, 0});
            }
            if (c % 0x50 == 0) stall(c / 0x50);
        } else if (c >= 8) {
            stall(0);
        }
        stall_4c5e84_ += 1;
    }
    if (gate()) waiting_notice_ = false;
    next_frame_4c6154_ = now_ms + kFrameMs;
    return simulated;
}

}  // namespace ww2::net
