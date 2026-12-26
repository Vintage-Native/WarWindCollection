#pragma once

// UDP session transport for port-to-port LAN play.
//
// This is NOT the DirectPlay wire format (that lives in DPLAYX.dll and is
// not implemented here). It gives the War Wind II envelope the same session
// model: a host, DPIDs, short names, the host marked like the long name "H",
// Send(to = 0) to every other player, and no delivery guarantee. Traffic is
// relayed through the host. It also serves the setup wizard's DirectPlay
// calls (net::SessionService): EnumSessions, Open and CreatePlayer.
//
// Datagram: "W2NP" | u8 kind | body
//   1 JOIN    name                         client -> host, repeated until WELCOME
//   2 WELCOME u32 id                       host -> client
//   3 ROSTER  u8 n, n x {u32 id, u8 host, u8 len, name}   host -> clients, every second
//   4 DATA    u32 to (client -> host) / u32 from (host -> client), payload
//   5 PING                                 client -> host, every second
//   6 BYE
//   7 ENUM                                 broadcast to the session port
//   8 SESSION u32 instance, u8 password, name           host -> enumerator
//   9 OPEN    u32 instance, password       client -> host
//  10 OPENED  u32 instance, u8 status (0 ok, 1 refused)  host -> client

#include "core/netplay/protocol.hpp"
#include "core/netplay/wizard.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace ww2 {

class UdpTransport : public net::Transport, public net::SessionService {
public:
    static constexpr uint16_t kSessionPort = 47700;

    // Wizard use: nothing is open until create() and Open().
    explicit UdpTransport(uint16_t session_port = kSessionPort) : session_port_(session_port) {}
    // Command-line use: host or join at once.
    static std::unique_ptr<UdpTransport> host(uint16_t port, const std::string& name);
    static std::unique_ptr<UdpTransport> join(const std::string& address, uint16_t port, const std::string& name);
    ~UdpTransport() override;

    // net::Transport
    net::PlayerId local_id() const override { return local_id_; }
    bool hosting() const override { return hosting_; }
    std::vector<net::PlayerInfo> players() const override;
    void send(net::PlayerId to, std::span<const uint8_t> bytes) override;
    std::optional<net::TransportEvent> poll() override;
    void destroy_player(net::PlayerId id) override;
    void wait(uint32_t ms) override;

    // net::SessionService
    std::vector<std::string> providers() override;
    int32_t create(size_t provider) override;
    int32_t query_interface() override { return 0; }
    bool get_caps() override { return true; }
    bool created() const override { return socket_ >= 0; }
    void release() override;
    void shutdown() override;
    int32_t open_create(const std::string& name, const std::string& password) override;
    void enum_sessions(const std::string& password, const std::function<void(const SessionInfo&)>& cb) override;
    int32_t open_join(uint32_t instance, const std::string& password) override;
    int32_t create_player(const std::string& short_name, bool host) override;
    void close() override;

    bool joined() const { return local_id_ != 0; }

private:
    struct Peer {
        net::PlayerId id = 0;
        std::string name;
        std::vector<uint8_t> address;  // sockaddr bytes
        uint64_t last_seen = 0;
    };
    struct FoundSession {
        uint32_t instance = 0;
        std::string name;
        std::vector<uint8_t> address;
    };

    void service();
    void receive_datagrams();
    bool handle_session_kinds(const std::vector<uint8_t>& addr, std::span<const uint8_t> d);
    void handle_host(const std::vector<uint8_t>& addr, std::span<const uint8_t> d);
    void handle_client(std::span<const uint8_t> d);
    void send_to(const std::vector<uint8_t>& addr, uint8_t kind, std::span<const uint8_t> body);
    void broadcast_roster();
    Peer* peer_by_address(const std::vector<uint8_t>& addr);
    Peer* peer_by_id(net::PlayerId id);
    void set_roster(std::vector<net::PlayerInfo> roster);
    void reset_session();

    uint16_t session_port_ = kSessionPort;
    int socket_ = -1;
    bool hosting_ = false;
    bool session_open_ = false;       // host: answers ENUM / OPEN
    bool joining_ = false;            // client: JOIN until WELCOME, then PING
    uint32_t instance_ = 0;
    std::string session_name_;
    std::string password_;
    net::PlayerId local_id_ = 0;
    std::string name_;
    std::vector<uint8_t> host_address_;
    std::vector<Peer> peers_;               // host: connected clients
    std::vector<net::PlayerInfo> roster_;   // everyone, host first
    net::PlayerId next_id_ = 0x29b;
    uint64_t last_keepalive_ = 0;
    uint64_t last_from_host_ = 0;
    bool lost_ = false;
    std::deque<net::TransportEvent> events_;
    std::vector<FoundSession> found_;       // enumerator: SESSION replies since the last EnumSessions
    std::vector<FoundSession> known_sessions_;  // every session seen, for Open(JOIN)
    std::optional<std::pair<uint32_t, uint8_t>> opened_;  // OPENED reply
};

}  // namespace ww2
