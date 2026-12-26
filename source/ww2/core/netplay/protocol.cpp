#include "core/netplay/protocol.hpp"

#include <algorithm>

namespace ww2::net {

void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (int s = 0; s < 32; s += 8) out.push_back(static_cast<uint8_t>(v >> s));
}

uint16_t get_u16(std::span<const uint8_t> b, size_t off) {
    if (off + 2 > b.size()) return 0;
    return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
}

uint32_t get_u32(std::span<const uint8_t> b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
}

// ---- Slot table ------------------------------------------------------------

bool participant_inactive(uint32_t participant) {
    return participant == kParticipantClosed || participant == kParticipantOpen ||
           participant == kParticipantComputer;
}

std::vector<uint8_t> encode_slot_table(const SlotTable& t) {
    std::vector<uint8_t> out;
    out.reserve(kSlotTableBytes);
    for (const auto& r : t) {
        out.push_back(r.kind);
        put_u32(out, r.player);
        put_u32(out, r.last_tick);
        out.push_back(r.faction);
        put_u32(out, r.participant);
    }
    return out;
}

std::optional<SlotTable> decode_slot_table(std::span<const uint8_t> b) {
    if (b.size() < kSlotTableBytes) return std::nullopt;
    SlotTable t{};
    for (size_t i = 0; i < t.size(); ++i) {
        size_t o = i * 14;
        t[i].kind = b[o];
        t[i].player = get_u32(b, o + 1);
        t[i].last_tick = get_u32(b, o + 5);
        t[i].faction = b[o + 9];
        t[i].participant = get_u32(b, o + 10);
    }
    return t;
}

// ---- Turn packet -------------------------------------------------------------

std::vector<uint8_t> encode_turn(const TurnPacket& p) {
    // 0x43a950: {u32 tick, u8 count, count x 12-byte record}. The count byte
    // wraps like the original u8 at 0x8ea6e4; only that many records are sent.
    uint8_t count = static_cast<uint8_t>(p.records.size());
    std::vector<uint8_t> out;
    out.reserve(5 + size_t{count} * 12);
    put_u32(out, p.tick);
    out.push_back(count);
    for (size_t i = 0; i < count; ++i) {
        const auto& r = p.records[i];
        put_u32(out, r.tick);
        put_u16(out, r.entity);
        put_u16(out, r.message);
        put_u16(out, r.a);
        put_u16(out, r.b);
    }
    return out;
}

std::optional<TurnPacket> decode_turn(std::span<const uint8_t> b) {
    if (b.size() < 5) return std::nullopt;
    TurnPacket p;
    p.tick = get_u32(b, 0);
    size_t count = b[4];
    if (b.size() < 5 + count * 12) return std::nullopt;
    p.records.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        size_t o = 5 + i * 12;
        p.records.push_back(TurnRecord{get_u32(b, o), get_u16(b, o + 4), get_u16(b, o + 6),
                                       get_u16(b, o + 8), get_u16(b, o + 10)});
    }
    return p;
}

// ---- Envelope ----------------------------------------------------------------

void Messenger::refresh_roster() {
    std::vector<RosterEntry> next;
    roster_info_ = transport_.players();
    if (roster_info_.size() > 8) roster_info_.resize(8);
    host_id_ = 0;
    for (const auto& p : roster_info_) {
        RosterEntry e;
        e.id = p.id;
        auto it = std::find_if(roster_.begin(), roster_.end(), [&](const RosterEntry& r) { return r.id == p.id; });
        if (it != roster_.end()) e = std::move(*it);
        next.push_back(std::move(e));
        if (host_id_ == 0 && p.host) host_id_ = p.id;
    }
    roster_ = std::move(next);
    local_is_host_ = (host_id_ != 0 && host_id_ == transport_.local_id());
}

void Messenger::capture_start_list() {
    start_list_.clear();
    for (const auto& e : roster_) start_list_.push_back(e.id);
}

int32_t Messenger::roster_index(PlayerId id) const {
    for (size_t i = 0; i < roster_.size(); ++i) {
        if (roster_[i].id == id) return static_cast<int32_t>(i);
    }
    return -1;
}

void Messenger::raw_send(PlayerId to, const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return;
    bytes_sent += bytes.size();
    transport_.send(to, bytes);
}

void Messenger::store_and_send(uint8_t type, PlayerId to, std::span<const uint8_t> payload, uint32_t seq, size_t slot) {
    // 0x443cb0: the history entry keeps the whole message for 0x14 resends.
    auto& h = history_[slot];
    h.seq = seq;
    h.bytes.clear();
    put_u32(h.bytes, seq);
    h.bytes.push_back(type);
    h.bytes.insert(h.bytes.end(), payload.begin(), payload.end());
    raw_send(to, h.bytes);
}

void Messenger::send(uint8_t type, PlayerId to, std::span<const uint8_t> payload) {
    if (roster_.size() == 1) return;
    if (type == kMsgHeartbeat) {
        std::vector<uint8_t> last;
        put_u32(last, next_seq_ - 1);
        store_and_send(type, to, last, 0, 200);
        return;
    }
    store_and_send(type, to, payload, next_seq_, history_index_);
    next_seq_ += 1;  // 0x4416e0
    history_index_ = (history_index_ + 1) % 200;
}

void Messenger::send_unsequenced(uint8_t type, PlayerId to, std::span<const uint8_t> payload) {
    if (roster_.size() == 1) return;
    store_and_send(type, to, payload, 0, 200);
}

std::vector<Delivered> Messenger::receive(PlayerId from, std::span<const uint8_t> bytes) {
    std::vector<Delivered> out;
    if (bytes.size() < 5) return out;
    uint32_t seq = get_u32(bytes, 0);
    if (seq == 0) {
        dispatch(from, bytes, out);
        return out;
    }
    int32_t idx = roster_index(from);
    if (idx < 0) {
        // Players gone since the match started are ignored; strangers are
        // delivered as if unsequenced.
        if (std::find(start_list_.begin(), start_list_.end(), from) != start_list_.end()) return out;
        dispatch(from, bytes, out);
        return out;
    }
    auto& e = roster_[static_cast<size_t>(idx)];
    if (e.expected == 0) e.expected = seq;
    if (seq == e.expected) {
        e.expected += 1;
        dispatch(from, bytes, out);
        for (;;) {
            // 0x4411b0: take the buffered message that is now expected.
            auto it = std::find_if(e.buffered.begin(), e.buffered.end(),
                                   [&](const Buffered& b) { return b.seq == e.expected; });
            if (it == e.buffered.end()) break;
            std::vector<uint8_t> next = std::move(it->bytes);
            e.buffered.erase(it);
            dispatch(from, next, out);
            e.expected += 1;
        }
        return out;
    }
    std::vector<uint8_t> want;
    put_u32(want, e.expected);
    send_unsequenced(kMsgResend, from, want);
    if (e.expected < seq) {
        e.buffered.push_front(Buffered{seq, std::vector<uint8_t>(bytes.begin(), bytes.end())});
    }
    return out;
}

void Messenger::dispatch(PlayerId from, std::span<const uint8_t> bytes, std::vector<Delivered>& out) {
    uint8_t type = bytes[4];
    std::span<const uint8_t> payload = bytes.subspan(5);
    switch (type) {
    case kMsgResend: {
        // 0x4417f0: entries 0..199 only; the scratch entry is never resent.
        uint32_t seq = get_u32(payload, 0);
        for (size_t i = 0; i < 200; ++i) {
            if (history_[i].seq == seq) {
                raw_send(from, history_[i].bytes);
                return;
            }
        }
        std::vector<uint8_t> gone;
        put_u32(gone, seq);
        send_unsequenced(kMsgGone, from, gone);
        return;
    }
    case kMsgHeartbeat: {
        // 0x4417af. The original does not check for an unknown sender and
        // reads roster index -1; the port ignores such heartbeats.
        int32_t idx = roster_index(from);
        if (idx < 0) return;
        uint32_t expected = roster_[static_cast<size_t>(idx)].expected;
        if (get_u32(payload, 0) >= expected) {
            std::vector<uint8_t> want;
            put_u32(want, expected);
            send_unsequenced(kMsgResend, from, want);
        }
        return;
    }
    default:
        out.push_back(Delivered{from, type, std::vector<uint8_t>(payload.begin(), payload.end())});
        return;
    }
}

}  // namespace ww2::net
