#include "net_udp.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>
#include <stdexcept>
#include <thread>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ww2 {

namespace {

constexpr uint8_t kJoin = 1, kWelcome = 2, kRoster = 3, kData = 4, kPing = 5, kBye = 6;
constexpr uint8_t kEnum = 7, kSession = 8, kOpen = 9, kOpened = 10;
constexpr uint64_t kKeepaliveMs = 1000;
constexpr uint64_t kTimeoutMs = 10000;
constexpr uint64_t kOpenWaitMs = 3000;
constexpr uint64_t kJoinWaitMs = 5000;

uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

int open_socket(uint16_t bind_port) {
    int s = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    int yes = 1;
    ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    ::setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(bind_port);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        ::close(s);
        return -1;
    }
    ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    return s;
}

std::vector<uint8_t> address_bytes(const sockaddr_in& a) {
    const auto* p = reinterpret_cast<const uint8_t*>(&a);
    return std::vector<uint8_t>(p, p + sizeof(a));
}

std::vector<uint8_t> address_of(uint32_t ipv4_host_order, uint16_t port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(ipv4_host_order);
    a.sin_port = htons(port);
    return address_bytes(a);
}

std::span<const uint8_t> bytes_of(const std::string& s) {
    return std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

void sleep_ms(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

}  // namespace

std::unique_ptr<UdpTransport> UdpTransport::host(uint16_t port, const std::string& name) {
    auto t = std::make_unique<UdpTransport>(port);
    if (t->create(0) < 0) throw std::runtime_error("socket() failed");
    if (t->open_create(name, "") < 0) throw std::runtime_error("bind() failed on UDP port " + std::to_string(port));
    t->create_player(name, true);
    return t;
}

std::unique_ptr<UdpTransport> UdpTransport::join(const std::string& address, uint16_t port, const std::string& name) {
    auto t = std::make_unique<UdpTransport>(port);
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* res = nullptr;
    if (::getaddrinfo(address.c_str(), nullptr, &hints, &res) != 0 || !res) {
        throw std::runtime_error("cannot resolve host " + address);
    }
    sockaddr_in a = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
    ::freeaddrinfo(res);
    a.sin_port = htons(port);
    if (t->create(0) < 0) throw std::runtime_error("socket() failed");
    t->name_ = name;
    t->host_address_ = address_bytes(a);
    t->joining_ = true;
    t->last_from_host_ = now_ms();
    return t;
}

UdpTransport::~UdpTransport() { shutdown(); }

// ---- SessionService ----

std::vector<std::string> UdpTransport::providers() {
    // The port's only service provider (the original lists the DirectPlay
    // providers installed on the machine).
    return {"LAN (UDP) Connection"};
}

int32_t UdpTransport::create(size_t /*provider*/) {
    release();
    socket_ = open_socket(0);
    return socket_ >= 0 ? 0 : net::kDpErrGeneric;
}

void UdpTransport::reset_session() {
    hosting_ = false;
    session_open_ = false;
    joining_ = false;
    instance_ = 0;
    session_name_.clear();
    password_.clear();
    local_id_ = 0;
    host_address_.clear();
    peers_.clear();
    roster_.clear();
    next_id_ = 0x29b;
    lost_ = false;
    events_.clear();
    opened_.reset();
}

void UdpTransport::close() {
    if (socket_ >= 0) {
        if (hosting_) {
            for (const auto& p : peers_) send_to(p.address, kBye, {});
        } else if (!host_address_.empty() && (joining_ || joined())) {
            send_to(host_address_, kBye, {});
        }
    }
    reset_session();
}

void UdpTransport::release() {
    if (socket_ >= 0) ::close(socket_);
    socket_ = -1;
    reset_session();
    found_.clear();
    known_sessions_.clear();
}

void UdpTransport::shutdown() {
    close();
    release();
}

int32_t UdpTransport::open_create(const std::string& name, const std::string& password) {
    // The session listens on the known port so enumerators can find it.
    int s = open_socket(session_port_);
    if (s < 0) return net::kDpErrGeneric;
    if (socket_ >= 0) ::close(socket_);
    socket_ = s;
    reset_session();
    hosting_ = true;
    session_open_ = true;
    session_name_ = name;
    password_ = password;
    std::random_device rd;
    instance_ = rd() | 1u;
    return 0;
}

void UdpTransport::enum_sessions(const std::string& /*password*/, const std::function<void(const SessionInfo&)>& cb) {
    if (socket_ < 0) return;
    send_to(address_of(INADDR_BROADCAST, session_port_), kEnum, {});
    send_to(address_of(INADDR_LOOPBACK, session_port_), kEnum, {});
    receive_datagrams();
    // The replies that arrived since the previous round, one callback each.
    std::vector<FoundSession> found = std::move(found_);
    found_.clear();
    for (const auto& f : found) cb(SessionInfo{f.name, f.instance});
}

int32_t UdpTransport::open_join(uint32_t instance, const std::string& password) {
    if (socket_ < 0) return net::kDpErrGeneric;
    // The address is the one the SESSION reply came from (kept below).
    std::vector<uint8_t> addr;
    for (const auto& s : known_sessions_) if (s.instance == instance) addr = s.address;
    if (addr.empty()) return net::kDpErrUnavailable;
    std::vector<uint8_t> body;
    net::put_u32(body, instance);
    body.insert(body.end(), password.begin(), password.end());
    opened_.reset();
    uint64_t deadline = now_ms() + kOpenWaitMs, resend = 0;
    while (!opened_ && now_ms() < deadline) {
        if (now_ms() >= resend) {
            send_to(addr, kOpen, body);
            resend = now_ms() + 250;
        }
        receive_datagrams();
        if (!opened_) sleep_ms(2);
    }
    if (!opened_) return net::kDpErrTimeout;
    if (opened_->second != 0) return net::kDpErrUnavailable;
    host_address_ = addr;
    hosting_ = false;
    return 0;
}

int32_t UdpTransport::create_player(const std::string& short_name, bool host) {
    name_ = short_name.substr(0, 0x33);
    if (host || hosting_) {
        local_id_ = next_id_++;
        roster_.clear();
        roster_.push_back({local_id_, name_, true});
        return 0;
    }
    if (host_address_.empty()) return net::kDpErrGeneric;
    joining_ = true;
    last_from_host_ = now_ms();
    last_keepalive_ = 0;
    uint64_t deadline = now_ms() + kJoinWaitMs;
    while (!joined() && now_ms() < deadline) {
        receive_datagrams();
        service();
        if (!joined()) sleep_ms(2);
    }
    if (!joined()) {
        joining_ = false;
        return net::kDpErrTimeout;
    }
    return 0;
}

// ---- Transport ----

void UdpTransport::send_to(const std::vector<uint8_t>& addr, uint8_t kind, std::span<const uint8_t> body) {
    if (socket_ < 0 || addr.empty()) return;
    std::vector<uint8_t> d{'W', '2', 'N', 'P', kind};
    d.insert(d.end(), body.begin(), body.end());
    ::sendto(socket_, d.data(), d.size(), 0, reinterpret_cast<const sockaddr*>(addr.data()),
             static_cast<socklen_t>(addr.size()));
}

UdpTransport::Peer* UdpTransport::peer_by_address(const std::vector<uint8_t>& addr) {
    for (auto& p : peers_) if (p.address == addr) return &p;
    return nullptr;
}

UdpTransport::Peer* UdpTransport::peer_by_id(net::PlayerId id) {
    for (auto& p : peers_) if (p.id == id) return &p;
    return nullptr;
}

std::vector<net::PlayerInfo> UdpTransport::players() const {
    std::vector<net::PlayerInfo> out;
    for (const auto& p : roster_) if (p.id == local_id_) out.push_back(p);
    for (const auto& p : roster_) if (p.id != local_id_) out.push_back(p);
    return out;
}

void UdpTransport::broadcast_roster() {
    std::vector<uint8_t> body{static_cast<uint8_t>(roster_.size())};
    for (const auto& p : roster_) {
        net::put_u32(body, p.id);
        body.push_back(p.host ? 1 : 0);
        std::string n = p.name.substr(0, 0x33);
        body.push_back(static_cast<uint8_t>(n.size()));
        body.insert(body.end(), n.begin(), n.end());
    }
    for (const auto& p : peers_) send_to(p.address, kRoster, body);
}

void UdpTransport::set_roster(std::vector<net::PlayerInfo> roster) {
    for (const auto& p : roster) {
        bool known = std::any_of(roster_.begin(), roster_.end(), [&](const net::PlayerInfo& q) { return q.id == p.id; });
        if (!known && p.id != local_id_) events_.push_back({net::TransportEvent::Kind::PlayerJoined, p.id, {}});
    }
    for (const auto& q : roster_) {
        bool still = std::any_of(roster.begin(), roster.end(), [&](const net::PlayerInfo& p) { return q.id == p.id; });
        if (!still && q.id != local_id_) events_.push_back({net::TransportEvent::Kind::PlayerLeft, q.id, {}});
    }
    roster_ = std::move(roster);
}

void UdpTransport::send(net::PlayerId to, std::span<const uint8_t> bytes) {
    if (hosting_) {
        std::vector<uint8_t> body;
        net::put_u32(body, local_id_);
        body.insert(body.end(), bytes.begin(), bytes.end());
        for (const auto& p : peers_) {
            if (to == net::kAllPlayers || to == p.id) send_to(p.address, kData, body);
        }
        return;
    }
    if (!joined()) return;
    std::vector<uint8_t> body;
    net::put_u32(body, to);
    body.insert(body.end(), bytes.begin(), bytes.end());
    send_to(host_address_, kData, body);
}

void UdpTransport::destroy_player(net::PlayerId id) {
    if (!hosting_) return;
    if (Peer* p = peer_by_id(id)) send_to(p->address, kBye, {});
    peers_.erase(std::remove_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.id == id; }), peers_.end());
    auto r = roster_;
    r.erase(std::remove_if(r.begin(), r.end(), [&](const net::PlayerInfo& p) { return p.id == id; }), r.end());
    set_roster(std::move(r));
    broadcast_roster();
}

bool UdpTransport::handle_session_kinds(const std::vector<uint8_t>& addr, std::span<const uint8_t> d) {
    uint8_t kind = d[4];
    auto body = d.subspan(5);
    switch (kind) {
    case kEnum:
        if (hosting_ && session_open_) {
            std::vector<uint8_t> r;
            net::put_u32(r, instance_);
            r.push_back(password_.empty() ? 0 : 1);
            r.insert(r.end(), session_name_.begin(), session_name_.end());
            send_to(addr, kSession, r);
        }
        return true;
    case kSession:
        if (!hosting_ && body.size() >= 5) {
            FoundSession f;
            f.instance = net::get_u32(body, 0);
            f.name.assign(body.begin() + 5, body.end());
            f.address = addr;
            bool dup = std::any_of(found_.begin(), found_.end(), [&](const FoundSession& s) { return s.instance == f.instance; });
            if (!dup) found_.push_back(f);
            auto it = std::find_if(known_sessions_.begin(), known_sessions_.end(), [&](const FoundSession& s) { return s.instance == f.instance; });
            if (it == known_sessions_.end()) known_sessions_.push_back(f);
            else it->address = addr;
        }
        return true;
    case kOpen:
        if (hosting_ && session_open_ && body.size() >= 4 && net::get_u32(body, 0) == instance_) {
            std::string pw(body.begin() + 4, body.end());
            std::vector<uint8_t> r;
            net::put_u32(r, instance_);
            r.push_back(pw == password_ ? 0 : 1);
            send_to(addr, kOpened, r);
        }
        return true;
    case kOpened:
        if (!hosting_ && body.size() >= 5) opened_ = std::make_pair(net::get_u32(body, 0), body[4]);
        return true;
    default:
        return false;
    }
}

void UdpTransport::handle_host(const std::vector<uint8_t>& addr, std::span<const uint8_t> d) {
    uint8_t kind = d[4];
    auto body = d.subspan(5);
    Peer* peer = peer_by_address(addr);
    if (kind == kJoin) {
        if (local_id_ == 0) return;  // no host player yet
        if (!peer) {
            Peer p;
            p.id = next_id_++;
            p.name = std::string(body.begin(), body.end()).substr(0, 0x33);
            p.address = addr;
            peers_.push_back(p);
            peer = &peers_.back();
            auto r = roster_;
            r.push_back({p.id, p.name, false});
            set_roster(std::move(r));
        }
        peer->last_seen = now_ms();
        std::vector<uint8_t> w;
        net::put_u32(w, peer->id);
        send_to(addr, kWelcome, w);
        broadcast_roster();
        return;
    }
    if (!peer) return;
    peer->last_seen = now_ms();
    if (kind == kData && body.size() >= 4) {
        net::PlayerId to = net::get_u32(body, 0);
        auto payload = body.subspan(4);
        if (to == net::kAllPlayers || to == local_id_) {
            events_.push_back({net::TransportEvent::Kind::Data, peer->id, std::vector<uint8_t>(payload.begin(), payload.end())});
        }
        std::vector<uint8_t> fwd;
        net::put_u32(fwd, peer->id);
        fwd.insert(fwd.end(), payload.begin(), payload.end());
        for (const auto& p : peers_) {
            if (p.id == peer->id) continue;
            if (to == net::kAllPlayers || to == p.id) send_to(p.address, kData, fwd);
        }
    } else if (kind == kBye) {
        destroy_player(peer->id);
    }
}

void UdpTransport::handle_client(std::span<const uint8_t> d) {
    uint8_t kind = d[4];
    auto body = d.subspan(5);
    last_from_host_ = now_ms();
    switch (kind) {
    case kWelcome:
        if (local_id_ == 0 && body.size() >= 4) local_id_ = net::get_u32(body, 0);
        break;
    case kRoster: {
        if (body.empty()) break;
        std::vector<net::PlayerInfo> r;
        size_t off = 1;
        for (size_t i = 0; i < body[0] && off + 6 <= body.size(); ++i) {
            net::PlayerInfo p;
            p.id = net::get_u32(body, off);
            p.host = body[off + 4] != 0;
            size_t len = body[off + 5];
            off += 6;
            if (off + len > body.size()) break;
            p.name.assign(body.begin() + static_cast<ptrdiff_t>(off), body.begin() + static_cast<ptrdiff_t>(off + len));
            off += len;
            r.push_back(std::move(p));
        }
        if (local_id_ != 0) set_roster(std::move(r));
        break;
    }
    case kData:
        if (local_id_ != 0 && body.size() >= 4) {
            auto payload = body.subspan(4);
            events_.push_back({net::TransportEvent::Kind::Data, net::get_u32(body, 0),
                               std::vector<uint8_t>(payload.begin(), payload.end())});
        }
        break;
    case kBye:
        if (!lost_) {
            lost_ = true;
            events_.push_back({net::TransportEvent::Kind::SessionLost, 0, {}});
        }
        break;
    default:
        break;
    }
}

void UdpTransport::receive_datagrams() {
    if (socket_ < 0) return;
    uint8_t buf[0x10000];
    for (;;) {
        sockaddr_in from{};
        socklen_t len = sizeof(from);
        ssize_t n = ::recvfrom(socket_, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n < 5) {
            if (n < 0) return;
            continue;
        }
        if (std::memcmp(buf, "W2NP", 4) != 0) continue;
        std::span<const uint8_t> d(buf, static_cast<size_t>(n));
        std::vector<uint8_t> addr = address_bytes(from);
        if (handle_session_kinds(addr, d)) continue;
        if (hosting_) handle_host(addr, d);
        else if ((joining_ || joined()) && addr == host_address_) handle_client(d);
    }
}

void UdpTransport::service() {
    uint64_t now = now_ms();
    if (now - last_keepalive_ >= (joined() || hosting_ ? kKeepaliveMs : 250)) {
        last_keepalive_ = now;
        if (hosting_) {
            broadcast_roster();
        } else if (joining_ && !joined()) {
            send_to(host_address_, kJoin, bytes_of(name_));
        } else if (joined()) {
            send_to(host_address_, kPing, {});
        }
    }
    if (hosting_) {
        std::vector<net::PlayerId> gone;
        for (const auto& p : peers_) if (now - p.last_seen > kTimeoutMs) gone.push_back(p.id);
        for (auto id : gone) destroy_player(id);
    } else if ((joining_ || joined()) && !lost_ && now - last_from_host_ > kTimeoutMs) {
        lost_ = true;
        events_.push_back({net::TransportEvent::Kind::SessionLost, 0, {}});
    }
}

std::optional<net::TransportEvent> UdpTransport::poll() {
    if (events_.empty()) {
        receive_datagrams();
        service();
    }
    if (events_.empty()) return std::nullopt;
    auto ev = std::move(events_.front());
    events_.pop_front();
    return ev;
}

void UdpTransport::wait(uint32_t ms) {
    // Sleep(ms) while DirectPlay keeps the session current; game messages
    // stay queued for the next receive.
    uint64_t until = now_ms() + ms;
    do {
        receive_datagrams();
        service();
        sleep_ms(1);
    } while (now_ms() < until);
}

}  // namespace ww2
