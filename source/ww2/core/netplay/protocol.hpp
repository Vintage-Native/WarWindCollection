#pragma once

// War Wind II multiplayer wire protocol (WARWIND2.EXE 2.0.0.4).
//
// This layer sits above a DirectPlay-like transport and below the game.
// It covers the application envelope (u32 seq | u8 type | payload), the
// per-sender in-order delivery with resend requests, and the codecs for the
// match messages. Addresses name the original routines; see
// docs/ww2/netplay-compatibility.md for the evidence.

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ww2::net {

using PlayerId = uint32_t;
constexpr PlayerId kAllPlayers = 0;  // DirectPlay DPID_ALLPLAYERS

// Message types (envelope offset 4).
enum MsgType : uint8_t {
    kMsgLobbyExit = 0x10,      // host -> all: slot table, leave the lobby (0x462aaf)
    kMsgTurn = 0x12,           // turn packet (0x43a950 / 0x43afc1)
    kMsgTerminate = 0x13,      // envelope: application terminate
    kMsgResend = 0x14,         // envelope: {u32 seq} resend request
    kMsgGone = 0x15,           // envelope: {u32 seq} history entry gone
    kMsgHeartbeat = 0x16,      // envelope: {u32 last sent seq}, unsequenced
    kMsgOptions = 0x27,        // host -> all: 0x34 bytes from 0x4bbd50
    kMsgSeed = 0x2e,           // host -> all: u32 seed 0x4c5e80
    kMsgLeft = 0x30,           // leaver -> all: u16 side (non-host)
    kMsgHostLeft = 0x31,       // leaver -> all: u16 side (host)
    kMsgLoaded = 0x32,         // all -> all: u8 side, loading barrier
    kMsgLobbyBlock = 0x34,     // host -> all: 0x3dc bytes from 0x7434b0
    kMsgLobbySlots = 0x37,     // host -> all: slot table 0x70 bytes
    kMsgSlotTable = 0x40,      // host -> all: start handshake, slot table
    kMsgAckSlots = 0x41,
    kMsgAckSeed = 0x42,
    kMsgAckOptions = 0x43,
    kMsgGo = 0x44,
    kMsgLobbyExitAck = 0x45,
    kMsgAllLoaded = 0x50,
};

// Little-endian helpers.
void put_u16(std::vector<uint8_t>& out, uint16_t v);
void put_u32(std::vector<uint8_t>& out, uint32_t v);
uint16_t get_u16(std::span<const uint8_t> b, size_t off);
uint32_t get_u32(std::span<const uint8_t> b, size_t off);

// ---- Slot table 0x8ea660: 8 records x 14 bytes ----------------------------
// Seat-combo item data in the lobby (0x462fb8): "Computer", "Open" (no one
// yet; rejected with 0x80000427 at close) and "Closed".
constexpr uint32_t kParticipantComputer = 0xfd;
constexpr uint32_t kParticipantOpen = 0xfe;
constexpr uint32_t kParticipantClosed = 0xff;

enum SlotKind : uint8_t {
    kSlotComputer = 1,
    kSlotOpen = 2,
    kSlotLocalHuman = 8,   // the host's own seat when the host built the table
    kSlotRemoteHuman = 0x10,
};

struct SlotRecord {
    uint8_t kind = 0;           // +0
    uint32_t player = 0;        // +1  in-match DPID, 0xffffffff when not human
    uint32_t last_tick = 0;     // +5
    uint8_t faction = 0;        // +9
    uint32_t participant = 0;   // +10 lobby participant DPID / 0xfd / 0xfe / 0xff
    bool operator==(const SlotRecord&) const = default;
};
using SlotTable = std::array<SlotRecord, 8>;
constexpr size_t kSlotTableBytes = 0x70;

std::vector<uint8_t> encode_slot_table(const SlotTable& t);
std::optional<SlotTable> decode_slot_table(std::span<const uint8_t> b);
bool participant_inactive(uint32_t participant);  // 0xff, 0xfe or 0xfd

// ---- Turn packet type 0x12 ---------------------------------------------------
struct TurnRecord {
    uint32_t tick = 0;
    uint16_t entity = 0;
    uint16_t message = 0;
    uint16_t a = 0;
    uint16_t b = 0;
    bool operator==(const TurnRecord&) const = default;
};
struct TurnPacket {
    uint32_t tick = 0;
    std::vector<TurnRecord> records;  // count is a u8 on the wire
};
std::vector<uint8_t> encode_turn(const TurnPacket& p);
std::optional<TurnPacket> decode_turn(std::span<const uint8_t> b);

// ---- Transport -------------------------------------------------------------
// A DirectPlay-like session: every player has a DPID, the host is marked by
// the long name "H" (others "P"), and Send(to = 0) reaches every other player.
// Game messages are sent without DPSEND_GUARANTEED (0x441850), so a transport
// may drop or reorder them; the envelope below recovers order.
struct PlayerInfo {
    PlayerId id = 0;
    std::string name;   // short name (roster +8, 0x34 bytes)
    bool host = false;  // long name starts with 'H'
};

struct TransportEvent {
    enum class Kind { Data, PlayerJoined, PlayerLeft, SessionLost };
    Kind kind = Kind::Data;
    PlayerId from = 0;
    std::vector<uint8_t> bytes;
};

class Transport {
public:
    virtual ~Transport() = default;
    virtual PlayerId local_id() const = 0;
    virtual bool hosting() const = 0;
    // EnumPlayers order: local player first (0x443250 enumerates flag 8, then 0x10).
    virtual std::vector<PlayerInfo> players() const = 0;
    virtual void send(PlayerId to, std::span<const uint8_t> bytes) = 0;
    virtual std::optional<TransportEvent> poll() = 0;
    // 0x443be0: the host removes a stalled player from the session.
    virtual void destroy_player(PlayerId) {}
    // Sleep(ms) in the original, while DirectPlay's own threads keep the
    // session (joins, leaves) up to date. Game messages stay queued.
    virtual void wait(uint32_t /*ms*/) {}
};

// ---- Envelope (0x443c10, 0x443d60, 0x441550, 0x4416f0, 0x4417f0) -----------
struct Delivered {
    PlayerId from = 0;
    uint8_t type = 0;
    std::vector<uint8_t> payload;
};

class Messenger {
public:
    explicit Messenger(Transport& t) : transport_(t) {}

    // 0x443250: rebuild the roster from the transport, keeping per-sender
    // sequence state for players already listed.
    void refresh_roster();
    // 0x43ae3e: DPIDs present at match start; messages from them are dropped
    // once they leave the roster.
    void capture_start_list();

    // 0x443c10: sequenced send (type 0x16 becomes an unsequenced heartbeat
    // carrying the last sent sequence number). Nothing is sent when the
    // roster holds only the local player.
    void send(uint8_t type, PlayerId to, std::span<const uint8_t> payload = {});
    // 0x443d60: unsequenced send through the scratch history entry.
    void send_unsequenced(uint8_t type, PlayerId to, std::span<const uint8_t> payload = {});

    // 0x441550: receive one datagram, returning the game messages it releases.
    std::vector<Delivered> receive(PlayerId from, std::span<const uint8_t> bytes);

    const std::vector<PlayerInfo>& roster_players() const { return roster_info_; }
    uint8_t roster_count() const { return static_cast<uint8_t>(roster_.size()); }
    int32_t roster_index(PlayerId id) const;  // 0x441140, -1 if absent
    PlayerId host_id() const { return host_id_; }   // 0x8d1db8
    bool local_is_host() const { return local_is_host_; }  // 0x8d1da0
    uint32_t next_sequence() const { return next_seq_; }

    uint64_t bytes_sent = 0;  // like 0x4d4018, a statistic only

private:
    struct Buffered { uint32_t seq; std::vector<uint8_t> bytes; };
    struct RosterEntry {
        PlayerId id = 0;
        uint32_t expected = 0;            // +4
        std::deque<Buffered> buffered;    // +0x40, newest first
    };
    struct HistoryEntry { uint32_t seq = 0; std::vector<uint8_t> bytes; };

    void raw_send(PlayerId to, const std::vector<uint8_t>& bytes);
    void store_and_send(uint8_t type, PlayerId to, std::span<const uint8_t> payload, uint32_t seq, size_t slot);
    void dispatch(PlayerId from, std::span<const uint8_t> bytes, std::vector<Delivered>& out);

    Transport& transport_;
    std::vector<RosterEntry> roster_;
    std::vector<PlayerInfo> roster_info_;
    std::vector<PlayerId> start_list_;
    std::array<HistoryEntry, 201> history_{};  // 0x4db6b0, entry 200 is scratch
    size_t history_index_ = 0;                 // 0x4dc030
    uint32_t next_seq_ = 1;                    // 0x8d1dbc
    PlayerId host_id_ = 0;
    bool local_is_host_ = false;
};

}  // namespace ww2::net
