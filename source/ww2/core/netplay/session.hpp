#pragma once

// Multiplayer session driver: lobby close, the start handshake (state
// 0x4c2728), the loading barrier, and the lockstep frame of 0x46fc10.
// The caller owns the clock (milliseconds, like GetTickCount) and the world.

#include "core/netplay/lobby.hpp"
#include "core/netplay/protocol.hpp"
#include "core/types.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ww2 {
struct MovementWorld;
}

namespace ww2::net {

constexpr size_t kOptionsBytes = 0x34;  // 0x4bbd50
using OptionsBlock = std::array<uint8_t, kOptionsBytes>;

// Words compared by the per-frame 0xf7 order. No writer exists in
// WARWIND2.EXE 2.0.0.4; these are their .data values.
constexpr uint16_t kDesyncWord4c6110 = 1;
constexpr uint16_t kDesyncWord4c6114 = 0;
constexpr uint32_t kFrameMs = 0x3e;  // 0x46ff49

// The 13 option dwords at 0x4bbd50 as sent in message 0x27.
OptionsBlock encode_options(const std::array<int32_t, 13>& values);
// Applies the received options to a world the way the client sees them:
// speed 0x4bbd64, difficulty 0x4bbd68, alternate resources 0x4bbd7c and
// friendly fire 0x4bbd80, then 0x419b10 (speed table, 0x579450 bits from the
// local 0x4bbd70).
void apply_options(MovementWorld& world, const OptionsBlock& options);

// Port-only synchronisation hash for comparing machines (nothing like it is
// on the original wire). It skips per-machine state: entity +0x56 bit 31
// (entities this machine issues orders for: its own side, plus computer
// sides on the host), entity +0x52 (sprite graphic, which create_unit
// re-picks when the owner has player flag 8), and player +0x32e bits 0x20
// (remote human, 0x474f31) and 0x08 (local seat faction, 0x477417).
uint32_t sync_hash(const MovementWorld& world);

struct SessionEvent {
    enum class Kind {
        Notice,        // message id (+ argument) the original shows
        Desync,        // 0x8000047f from the 0xf7 compare
        LateOrder,     // "Something weird with the ToDo list" (0x43a7bc)
        Terminated,    // 0x13 received
    };
    Kind kind = Kind::Notice;
    uint32_t id = 0;
    int32_t argument = 0;
};

// Receives the network while the lobby dialog is open: the window messages
// 0x1600 (game message), 0x1601/0x1602 (player created or destroyed) and
// 0x1605 (session lost) that 0x441220 sends to dialog 607.
class LobbyListener {
public:
    virtual ~LobbyListener() = default;
    virtual void network_message(const Delivered& m) = 0;
    virtual void roster_changed() = 0;
    virtual void session_lost() = 0;
};

class NetSession {
public:
    enum class Phase { Lobby, Handshake, LoadMap, Barrier, Running, Ended };

    NetSession(Transport& transport, uint32_t rand_seed);

    // ---- Lobby (dialog 607, lobby_dialog.cpp) ----
    void set_lobby_listener(LobbyListener* l) { lobby_listener_ = l; }
    // The lobby returned 8 (0x464ab0) and 0x464af0 built the slot table: run
    // 0x43ad50, which starts the start synchronisation.
    void lobby_closed(const LobbyBlock& block, const SlotTable& table, int32_t local_side);
    void set_options(const OptionsBlock& o) { options_ = o; }
    Transport& transport() { return transport_; }
    Messenger& messenger_mut() { return messenger_; }

    // Poll the transport, handle messages, and run the 1000 ms handshake
    // retransmit (0x43bae0 on window message 0x1401).
    void pump(uint32_t now_ms);

    // After phase() reaches LoadMap the caller loads lobby().file_name(),
    // builds the world, applies options() and calls begin_match. This
    // performs the post-load multiplayer setup and starts the loading
    // barrier (0x477431).
    void begin_match(MovementWorld& world, uint32_t now_ms);

    // One pass of the 0x46fc10 multiplayer branch. simulate runs one
    // simulation frame (0x46ccd0 and the computer-player ticks); it is
    // called at most once. Returns true when a frame was simulated.
    bool frame(MovementWorld& world, uint32_t now_ms, const std::function<void()>& simulate);

    // The world may move (the engine stores it in an optional); call this
    // before pump() once the match has begun.
    void attach_world(MovementWorld& world) { world_ = &world; }

    Phase phase() const { return phase_; }
    uint8_t handshake_state() const { return state_4c2728_; }
    const LobbyBlock& lobby() const { return lobby_; }
    const SlotTable& slots() const { return slots_; }
    const OptionsBlock& options() const { return options_; }
    uint32_t seed() const { return seed_4c5e80_; }
    int32_t local_side() const { return local_side_4b7a70_; }
    bool is_host() const { return messenger_.local_is_host(); }
    const Messenger& messenger() const { return messenger_; }
    uint32_t stall_counter() const { return stall_4c5e84_; }
    std::vector<SessionEvent> take_events() { return std::exchange(events_, {}); }

private:
    void handle(const Delivered& m, uint32_t now_ms);
    void init_start_sync();                                   // 0x43ad50
    void retransmit(uint32_t now_ms);                         // 0x43bc21
    void mark_acks(PlayerId from);                            // 0x43b52e..0x43b58e
    bool all_acked() const;
    void send_handshake(uint8_t type, std::span<const uint8_t> payload = {});  // 0x462a30
    void enter_match();                                       // 0x479790 call sites
    int32_t slot_of(PlayerId id) const;                       // 0x43bab0

    // Lockstep, valid once begin_match ran.
    bool gate() const;                                        // 0x43ab20
    void accept_tick(int32_t slot, uint32_t tick, bool local);  // 0x43aa00
    void dispatch_orders();                                   // 0x43a760
    void send_turn();                                         // 0x43a950
    void stall(int32_t arg);                                  // 0x43ac10
    void drop_slot(int32_t slot);                             // 0x43ab50
    void heartbeat();                                         // 0x43a620
    void receive_turn(PlayerId from, std::span<const uint8_t> payload);
    void receive_loaded(std::span<const uint8_t> payload);

    Transport& transport_;
    Messenger messenger_;
    CRand rng_;  // the host's CRT rand() state, for the 0x2e seed
    Phase phase_ = Phase::Lobby;
    MovementWorld* world_ = nullptr;

    LobbyListener* lobby_listener_ = nullptr;
    LobbyBlock lobby_{};
    SlotTable slots_{};
    OptionsBlock options_{};

    uint8_t state_4c2728_ = 0;
    uint32_t seed_4c5e80_ = 0;
    int32_t local_side_4b7a70_ = 0;
    bool got_slots_4dac78_ = false;
    bool got_options_4d4040_ = false;
    bool got_seed_4d403c_ = false;
    bool started_4c2750_ = false;
    std::array<uint32_t, 8> flags_4c2730_{};  // [0..3] loaded per side, [4..7] acks (0x4c2740)
    bool all_loaded_4c2780_ = false;
    uint32_t retransmit_4d7070_ = 0;
    uint32_t barrier_4dc86c_ = 0;
    uint32_t next_frame_4c6154_ = 0;
    bool simulated_7433a4_ = false;
    uint32_t stall_4c5e84_ = 0;
    bool waiting_notice_ = false;

    std::vector<SessionEvent> events_;
};

}  // namespace ww2::net
