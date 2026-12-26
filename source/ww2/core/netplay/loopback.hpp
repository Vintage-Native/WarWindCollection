#pragma once

// In-memory DirectPlay-like session for tests. Datagrams can be dropped or
// delayed (deterministically) to exercise the envelope's resend path.

#include "core/netplay/protocol.hpp"
#include "core/types.hpp"

#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace ww2::net {

class LoopbackHub {
public:
    struct Options {
        uint32_t drop_per_mille = 0;   // chance to drop a datagram
        uint32_t delay_per_mille = 0;  // chance to hold a datagram back one poll
        uint32_t rng_seed = 1;
    };
    explicit LoopbackHub(Options o);
    ~LoopbackHub();

    // Creates a player; the first one created is the host (long name "H").
    Transport& join(const std::string& name);
    void leave(PlayerId id);

private:
    class Endpoint;
    struct Packet { PlayerId from; std::vector<uint8_t> bytes; uint32_t hold; };
    friend class Endpoint;

    void deliver(PlayerId from, PlayerId to, std::span<const uint8_t> bytes);
    std::vector<PlayerInfo> players_for(PlayerId local) const;

    Options options_;
    CRand rng_;
    PlayerId next_id_ = 0x29b;
    std::vector<std::unique_ptr<Endpoint>> endpoints_;
};

// The wizard's "Single Player" pseudo provider: no DirectPlay object, a
// roster of one local host player with DPID 0x29a (0x43ad50 path for a
// count of 1).
class SoloTransport : public Transport {
public:
    explicit SoloTransport(std::string name) : name_(std::move(name)) {}
    PlayerId local_id() const override { return 0x29a; }
    bool hosting() const override { return true; }
    std::vector<PlayerInfo> players() const override { return {PlayerInfo{0x29a, name_, true}}; }
    void send(PlayerId, std::span<const uint8_t>) override {}
    std::optional<TransportEvent> poll() override { return std::nullopt; }

private:
    std::string name_;
};

}  // namespace ww2::net
