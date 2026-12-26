#include "core/netplay/loopback.hpp"

#include <algorithm>

namespace ww2::net {

class LoopbackHub::Endpoint : public Transport {
public:
    Endpoint(LoopbackHub& hub, PlayerId id, std::string name, bool host)
        : hub_(hub), info_{id, std::move(name), host} {}

    PlayerId local_id() const override { return info_.id; }
    bool hosting() const override { return info_.host; }
    std::vector<PlayerInfo> players() const override { return hub_.players_for(info_.id); }
    void send(PlayerId to, std::span<const uint8_t> bytes) override {
        if (!present_) return;
        if (to == kAllPlayers) {
            for (const auto& e : hub_.endpoints_) {
                if (e->present_ && e->info_.id != info_.id) hub_.deliver(info_.id, e->info_.id, bytes);
            }
        } else {
            hub_.deliver(info_.id, to, bytes);
        }
    }
    std::optional<TransportEvent> poll() override {
        if (!events_.empty()) {
            TransportEvent ev = std::move(events_.front());
            events_.pop_front();
            return ev;
        }
        for (auto it = inbox_.begin(); it != inbox_.end(); ++it) {
            if (it->hold > 0) { it->hold -= 1; continue; }
            TransportEvent ev{TransportEvent::Kind::Data, it->from, std::move(it->bytes)};
            inbox_.erase(it);
            return ev;
        }
        return std::nullopt;
    }
    void destroy_player(PlayerId id) override { hub_.leave(id); }

    LoopbackHub& hub_;
    PlayerInfo info_;
    bool present_ = true;
    std::deque<Packet> inbox_;
    std::deque<TransportEvent> events_;
};

LoopbackHub::LoopbackHub(Options o) : options_(o), rng_(o.rng_seed) {}
LoopbackHub::~LoopbackHub() = default;

Transport& LoopbackHub::join(const std::string& name) {
    bool host = endpoints_.empty();
    PlayerId id = next_id_++;
    endpoints_.push_back(std::make_unique<Endpoint>(*this, id, name, host));
    for (const auto& e : endpoints_) {
        if (e->info_.id != id && e->present_) e->events_.push_back({TransportEvent::Kind::PlayerJoined, id, {}});
    }
    return *endpoints_.back();
}

void LoopbackHub::leave(PlayerId id) {
    for (const auto& e : endpoints_) {
        if (e->info_.id == id) e->present_ = false;
    }
    for (const auto& e : endpoints_) {
        if (e->present_) e->events_.push_back({TransportEvent::Kind::PlayerLeft, id, {}});
    }
}

void LoopbackHub::deliver(PlayerId from, PlayerId to, std::span<const uint8_t> bytes) {
    for (const auto& e : endpoints_) {
        if (e->info_.id != to || !e->present_) continue;
        if (options_.drop_per_mille && static_cast<uint32_t>(rng_.next()) % 1000 < options_.drop_per_mille) return;
        uint32_t hold = (options_.delay_per_mille && static_cast<uint32_t>(rng_.next()) % 1000 < options_.delay_per_mille) ? 1 : 0;
        e->inbox_.push_back(Packet{from, std::vector<uint8_t>(bytes.begin(), bytes.end()), hold});
        return;
    }
}

std::vector<PlayerInfo> LoopbackHub::players_for(PlayerId local) const {
    std::vector<PlayerInfo> out;
    for (const auto& e : endpoints_) {
        if (e->present_ && e->info_.id == local) out.push_back(e->info_);
    }
    for (const auto& e : endpoints_) {
        if (e->present_ && e->info_.id != local) out.push_back(e->info_);
    }
    return out;
}

}  // namespace ww2::net
