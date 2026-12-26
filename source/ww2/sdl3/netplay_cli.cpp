#include "sdl3/netplay_cli.hpp"

#include "core/executable.hpp"
#include "core/level.hpp"
#include "core/netplay/lobby_dialog.hpp"
#include "core/netplay/loopback.hpp"
#include "core/netplay/session.hpp"
#include "core/options_screens.hpp"
#include "core/resources.hpp"
#include "core/world.hpp"
#include "sdl3/engine.hpp"
#include "sdl3/net_udp.hpp"
#include "sdl3/netplay_ui.hpp"
#include "sdl3/surface8.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace ww2 {

namespace {

uint32_t clock_ms() {
    using namespace std::chrono;
    return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

std::string upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 0x20);
    return s;
}

// One machine's match: the world and its frame counter.
struct NetMatch {
    std::unique_ptr<MovementWorld> world;
    std::unordered_set<int32_t> explored;
    int32_t frame = 0;
    int32_t move_frame = 0;
    std::vector<uint32_t> hashes;
    std::optional<std::array<int32_t, 3>> posted;  // leader, target x, target y

    void simulate() {
        auto& w = *world;
        ++frame;
        if (frame == move_frame) {
            // A move order for the local leader, posted like player input.
            int32_t leader = w.players.int32(w.local_player, 0x37e);
            if (leader != 0) {
                // The first free land cell from a fixed list of nearby offsets.
                static constexpr std::array<std::pair<int32_t, int32_t>, 8> kOffsets{
                    {{3, 2}, {-3, 2}, {3, -2}, {-3, -2}, {4, 0}, {-4, 0}, {0, 4}, {0, -4}}};
                int32_t x = w.entities.x(leader), y = w.entities.y(leader);
                for (auto [dx, dy] : kOffsets) {
                    int32_t tx = std::clamp(w.entities.x(leader) + dx, 0, 127);
                    int32_t ty = std::clamp(w.entities.y(leader) + dy, 0, 127);
                    if (w.terrain_class(tx, ty) == 1 && w.occupant(1, tx, ty) == 0 && w.occupant(2, tx, ty) == 0) {
                        x = tx;
                        y = ty;
                        break;
                    }
                }
                w.post(leader, 0, 0, y * 128 + x, !w.network_orders.has_value());
                posted = std::array<int32_t, 3>{leader, x, y};
            }
        }
        (void)w.update_sight_40cb50(explored, frame % 16 == 0);
        (void)w.live_game_frame(frame);
        hashes.push_back(net::sync_hash(w));
    }
};

std::unique_ptr<MovementWorld> build_world(const Executable& exe, const std::vector<uint8_t>& bytes,
                                           const net::OptionsBlock& options, int32_t subtitles) {
    auto map = WarMap::parse(bytes);
    if (!map) throw std::runtime_error("invalid network scenario");
    auto w = std::make_unique<MovementWorld>(*map, exe);
    w->visibility.build_high_ground(bytes);
    w->option_4bbd70 = subtitles;
    net::apply_options(*w, options);
    return w;
}

std::string describe(const MovementWorld& w) {
    char buf[160];
    int32_t leader = w.players.int32(w.local_player, 0x37e);
    std::snprintf(buf, sizeof(buf), "side=%d tick=%u hash=%08x leader=%d@(%d,%d)", w.local_player,
                  w.network_orders ? w.network_orders->tick : 0u, net::sync_hash(w), leader,
                  leader ? w.entities.x(leader) : -1, leader ? w.entities.y(leader) : -1);
    return buf;
}

void print_events(net::NetSession& s, const char* who) {
    for (const auto& e : s.take_events()) {
        if (e.kind == net::SessionEvent::Kind::LateOrder) continue;
        std::fprintf(stderr, "[%s] event kind=%d id=0x%x arg=%d\n", who, static_cast<int>(e.kind), e.id, e.argument);
    }
}

std::filesystem::path network_dir(const std::filesystem::path& app_dir) {
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(app_dir / "DATA", ec)) {
        if (upper(e.path().filename().string()) == "NETWORK") return e.path();
    }
    return app_dir / "DATA" / "NETWORK";
}

std::string lvl_title(const std::vector<uint8_t>& lvl) {
    std::string t;
    for (size_t i = 0x0a; i < 0x4a && i < lvl.size() && lvl[i] != 0; ++i) t.push_back(static_cast<char>(lvl[i]));
    return t.substr(0, 0x20);
}

// The lobby dialog (607) run without a window: a scripted host picks the
// map, seats the players and presses Play!, the way a person would.
struct ScriptedLobby {
    std::unique_ptr<net::LobbyDialog> proc;
    std::unique_ptr<ui::Dialog> dialog;
    std::string map_title;    // host
    int32_t players = 2;      // host: humans to wait for
    bool computers = false;   // host: fill computer-capable seats
    bool map_chosen = false;
    bool seated = false;

    ScriptedLobby(net::NetSession& session, net::LobbyServices services, const ui::DialogTemplate& tmpl) {
        proc = std::make_unique<net::LobbyDialog>(session, std::move(services));
        dialog = std::make_unique<ui::Dialog>(tmpl, *proc);
        dialog->create();
    }

    // One pass of the message loop; returns the dialog result once it ended.
    std::optional<int32_t> step(net::NetSession& session, uint32_t now) {
        dialog->run_timers(now);
        if (!dialog->ended() && session.transport().hosting()) script(session);
        return dialog->result();
    }

    void script(net::NetSession& session) {
        ui::Dialog& d = *dialog;
        if (session.messenger().roster_count() < players) return;
        if (!map_chosen) {
            int32_t n = d.count(0x2bc);
            for (int32_t i = 0; i < n; ++i) {
                if (d.item_text(0x2bc, i) == map_title) { d.choose_item(0x2bc, i); map_chosen = true; break; }
            }
            if (!map_chosen) throw std::runtime_error("map not in the lobby list: " + map_title);
            return;
        }
        if (!seated) {
            for (uint16_t id = 0x320; id <= 0x323; ++id) {
                const ui::Control* c = d.item(id);
                if (!c || !c->enabled) continue;
                int32_t pick = -1;
                for (int32_t i = 0; i < d.count(id); ++i) {
                    uint32_t data = d.item_data(id, i);
                    if (data != net::kParticipantClosed && data != net::kParticipantOpen && data != net::kParticipantComputer) { pick = i; break; }
                }
                if (pick < 0 && computers) {
                    for (int32_t i = 0; i < d.count(id); ++i) {
                        if (d.item_data(id, i) == net::kParticipantComputer) { pick = i; break; }
                    }
                }
                if (pick < 0) pick = 0;  // Closed
                if (d.cur_sel(id) != pick) d.choose_item(id, pick);
            }
            seated = true;
            return;
        }
        if (const ui::Control* play = d.item(8); play && play->enabled) d.click_button(8);
    }

    void finish(net::NetSession& session, int32_t result) {
        proc->after_dialog(result);
        if (result == 8) session.lobby_closed(proc->block(), proc->slots(), proc->local_side());
    }
};

net::LobbyServices lobby_services(const std::filesystem::path& app_dir, const Executable& exe, std::function<uint32_t()> clock) {
    net::LobbyServices s;
    auto data_dir = app_dir / "DATA";
    s.str = [data_dir](uint32_t id) { return load_res0_string(data_dir, id & 0xffffu); };
    s.message_box = [](int32_t level, const std::string& text) { std::fprintf(stderr, "[lobby] message %d: %s\n", level, text.c_str()); };
    s.clock = std::move(clock);
    s.network_dir = network_dir(app_dir);
    s.executable = &exe;
    return s;
}

ui::DialogTemplate lobby_template(const std::filesystem::path& app_dir) {
    auto pe = read_file_bytes(app_dir / "WARWIND2.EXE");
    auto t = pe ? ui::load_dialog_template(*pe, net::LobbyDialog::kDialogId) : std::nullopt;
    if (!t) throw std::runtime_error("dialog 607 not found in WARWIND2.EXE");
    return *t;
}

}  // namespace

std::optional<std::filesystem::path> find_network_map(const std::filesystem::path& app_dir, const std::string& name) {
    std::filesystem::path direct(name);
    std::error_code ec;
    if (std::filesystem::is_regular_file(direct, ec)) return direct;
    // The lobby stores Windows paths (".\DATA\network\NAME.LVL").
    size_t cut = name.find_last_of("\\/");
    std::string want = upper(cut == std::string::npos ? name : name.substr(cut + 1));
    for (const auto& dir : {app_dir / "DATA" / "NETWORK", app_dir / "NetSaves"}) {
        if (!std::filesystem::is_directory(dir, ec)) continue;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (upper(e.path().filename().string()) == want) return e.path();
        }
    }
    return std::nullopt;
}

std::filesystem::path find_network_dir(const std::filesystem::path& app_dir) { return network_dir(app_dir); }

void start_graphical_netplay(WarWindEngine& engine, const NetplayArgs& args, const std::filesystem::path& /*app_dir*/) {
    // The wizard is skipped: the transport is opened from the command line
    // and the lobby (dialog 607) opens on the multiplayer screen.
    if (!engine.net_ui) throw std::runtime_error("the multiplayer screen is not available");
    std::unique_ptr<net::Transport> transport;
    if (args.hosting) {
        transport = UdpTransport::host(args.port, args.name);
        std::fprintf(stderr, "[netplay] hosting on UDP %u\n", args.port);
    } else {
        transport = UdpTransport::join(args.address, args.port, args.name);
        std::fprintf(stderr, "[netplay] joining %s:%u\n", args.address.c_str(), args.port);
    }
    engine.net_ui->enter_lobby(std::move(transport));
}

void WarWindEngine::start_netplay(std::unique_ptr<net::Transport> transport, std::unique_ptr<net::NetSession> session) {
    net_transport = std::move(transport);
    net_session = std::move(session);
    net_match_loaded = false;
}

void WarWindEngine::stop_netplay() {
    net_session.reset();
    net_transport.reset();
    net_match_loaded = false;
}

void WarWindEngine::netplay_idle() {
    if (!net_session) return;
    auto& s = *net_session;
    uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
    if (net_match_loaded && world) s.attach_world(*world);
    s.pump(now);
    if (s.phase() == net::NetSession::Phase::LoadMap && !net_match_loaded) {
        auto path = find_network_map(app_dir, s.lobby().file_name());
        auto bytes = path ? read_file_bytes(*path) : std::nullopt;
        if (!bytes) throw std::runtime_error("network map not found: " + s.lobby().file_name());
        net_match_loaded = load_level_bytes(*bytes, 0, s.lobby().title(), true);
        if (!net_match_loaded) throw std::runtime_error("cannot load " + path->string());
        std::fprintf(stderr, "[netplay] match %s, side %d\n", s.lobby().file_name().c_str(), s.local_side());
    }
    if (net_match_loaded && world && screen == Screen::Mission &&
        mission_outcome == MovementWorld::MissionOutcome::Ongoing && !options_handler) {
        s.attach_world(*world);
        static bool reported_running = false;
        if (s.frame(*world, now, [this] { simulate_mission_frame(); }) && !reported_running) {
            reported_running = true;
            std::fprintf(stderr, "[netplay] running\n");
        }
    }
    for (const auto& e : s.take_events()) {
        if (e.kind == net::SessionEvent::Kind::LateOrder) continue;
        std::fprintf(stderr, "[netplay] event %d id 0x%x arg %d\n", static_cast<int>(e.kind), e.id, e.argument);
    }
}

std::optional<NetplayArgs> take_netplay_args(std::vector<std::string>& args) {
    NetplayArgs out;
    bool any = false;
    std::vector<std::string> rest;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= args.size()) throw std::runtime_error(a + " needs a value");
            return args[++i];
        };
        if (a == "--net-host") {
            any = true;
            out.hosting = true;
            out.port = static_cast<uint16_t>(std::stoi(next()));
        } else if (a == "--net-join") {
            any = true;
            std::string v = next();
            size_t colon = v.rfind(':');
            out.address = v.substr(0, colon);
            if (colon != std::string::npos) out.port = static_cast<uint16_t>(std::stoi(v.substr(colon + 1)));
        } else if (a == "--map") {
            out.map = next();
        } else if (a == "--net-name") {
            out.name = next();
        } else if (a == "--net-players") {
            out.players = std::stoi(next());
        } else if (a == "--net-computers") {
            out.computers = true;
        } else if (a == "--net-frames") {
            out.frames = std::stoi(next());
        } else if (a == "--net-move-frame") {
            out.move_frame = std::stoi(next());
        } else {
            rest.push_back(a);
        }
    }
    args = std::move(rest);
    if (!any) return std::nullopt;
    // The headless host picks the map itself; on screen the host picks it in the lobby.
    if (out.hosting && out.frames > 0 && out.map.empty()) throw std::runtime_error("--net-host --net-frames needs --map FILE.LVL");
    return out;
}

int run_netplay_headless(const NetplayArgs& args, const std::filesystem::path& app_dir) {
    auto exe = Executable::load(app_dir / "WARWIND2.EXE");
    if (!exe) throw std::runtime_error("Invalid WARWIND2.EXE");
    GameOptions game_options(*exe);

    std::unique_ptr<UdpTransport> transport = args.hosting ? UdpTransport::host(args.port, args.name)
                                                           : UdpTransport::join(args.address, args.port, args.name);
    std::random_device rd;
    net::NetSession session(*transport, rd());
    session.set_options(net::encode_options(game_options.values));

    auto deadline = clock_ms() + 60000;
    // The wizard's CreatePlayer finishes before the lobby opens.
    while (!transport->joined()) {
        (void)transport->poll();
        if (clock_ms() > deadline) throw std::runtime_error("timed out joining the session");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    ScriptedLobby lobby(session, lobby_services(app_dir, *exe, clock_ms), lobby_template(app_dir));
    if (args.hosting) {
        auto path = find_network_map(app_dir, args.map);
        auto bytes = path ? read_file_bytes(*path) : std::nullopt;
        if (!bytes) throw std::runtime_error("network map not found: " + args.map);
        lobby.map_title = lvl_title(*bytes);
        lobby.players = args.players;
        lobby.computers = args.computers;
        std::fprintf(stderr, "[host] lobby open on UDP %u: %s, waiting for %d players\n", args.port,
                     lobby.map_title.c_str(), args.players);
    }
    std::optional<int32_t> result;
    while (!(result = lobby.step(session, clock_ms()))) {
        if (clock_ms() > deadline) throw std::runtime_error("timed out in the lobby");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    lobby.finish(session, *result);
    if (*result != 8) throw std::runtime_error("the lobby was cancelled");
    while (session.phase() != net::NetSession::Phase::LoadMap) {
        session.pump(clock_ms());
        if (session.phase() == net::NetSession::Phase::Ended) throw std::runtime_error("session ended");
        if (clock_ms() > deadline) throw std::runtime_error("timed out in the start handshake");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    auto path = find_network_map(app_dir, session.lobby().file_name());
    if (!path) throw std::runtime_error("network map not found: " + session.lobby().file_name());
    auto bytes = read_file_bytes(*path);
    if (!bytes) throw std::runtime_error("cannot read " + path->string());

    NetMatch m;
    m.world = build_world(*exe, *bytes, session.options(), game_options.subtitles());
    m.move_frame = args.move_frame;
    session.begin_match(*m.world, clock_ms());
    std::fprintf(stderr, "[%s] match %s, side %d, seed %08x\n", args.name.c_str(), session.lobby().file_name().c_str(),
                 session.local_side(), session.seed());

    int32_t target = std::max(args.frames, 1);
    deadline = clock_ms() + 60000 + static_cast<uint32_t>(target) * 200u;
    while (m.frame < target) {
        uint32_t now = clock_ms();
        session.pump(now);
        session.frame(*m.world, now, [&] { m.simulate(); });
        print_events(session, args.name.c_str());
        if (session.phase() == net::NetSession::Phase::Ended) throw std::runtime_error("session ended");
        if (now > deadline) throw std::runtime_error("timed out at frame " + std::to_string(m.frame));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::printf("NETPLAY frames=%d %s\n", m.frame, describe(*m.world).c_str());
    std::fflush(stdout);
    // Keep answering resend requests so slower peers can finish.
    uint32_t linger = clock_ms() + 3000;
    while (clock_ms() < linger) {
        session.pump(clock_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return 0;
}

namespace {

// Two sessions on a lossy in-memory hub play one map. Passes when the start
// handshake completes, both machines simulate every frame with equal sync
// hashes, no 0xf7 mismatch is reported, and each side's scripted move order
// reaches its target on both machines.
bool selftest_map(const Executable& exe, const std::filesystem::path& app_dir, const std::string& map_name,
                  bool computers, net::LoopbackHub::Options hub_options, int32_t frames, std::ostream& log) {
    auto path = find_network_map(app_dir, map_name);
    auto bytes = path ? read_file_bytes(*path) : std::nullopt;
    if (!bytes) {
        log << "netplay selftest: " << map_name << " not found\n";
        return false;
    }
    GameOptions game_options(exe);

    net::LoopbackHub hub(hub_options);
    net::Transport& th = hub.join("Host");
    net::Transport& tc = hub.join("Guest");
    net::NetSession host(th, 0x1234), guest(tc, 0x5678);
    host.set_options(net::encode_options(game_options.values));

    uint32_t now = 1000;
    auto clock = [&now] { return now; };
    auto tmpl = lobby_template(app_dir);
    ScriptedLobby host_lobby(host, lobby_services(app_dir, exe, clock), tmpl);
    ScriptedLobby guest_lobby(guest, lobby_services(app_dir, exe, clock), tmpl);
    host_lobby.map_title = lvl_title(*bytes);
    host_lobby.computers = computers;
    std::optional<int32_t> hr, gr;
    for (int i = 0; i < 200000 && !(hr && gr); ++i) {
        // A machine whose lobby closed keeps its session pumped (the
        // multiplayer screen's tick), so it still answers resend requests.
        if (hr) host.pump(now);
        else if ((hr = host_lobby.step(host, now))) host_lobby.finish(host, *hr);
        if (gr) guest.pump(now);
        else if ((gr = guest_lobby.step(guest, now))) guest_lobby.finish(guest, *gr);
        now += 1;
    }
    if (hr != 8 || gr != 8) {
        log << "netplay selftest: lobby did not start (host " << hr.value_or(-1) << ", guest " << gr.value_or(-1) << ")\n";
        return false;
    }
    auto pump = [&] { host.pump(now); guest.pump(now); now += 2; };
    for (int i = 0; i < 20000 && (host.phase() != net::NetSession::Phase::LoadMap ||
                                  guest.phase() != net::NetSession::Phase::LoadMap); ++i) {
        pump();
    }
    if (host.phase() != net::NetSession::Phase::LoadMap || guest.phase() != net::NetSession::Phase::LoadMap) {
        log << "netplay selftest: start handshake did not finish (host state " << int(host.handshake_state())
            << ", guest state " << int(guest.handshake_state()) << ")\n";
        return false;
    }
    if (host.seed() != guest.seed() || host.local_side() == guest.local_side()) {
        log << "netplay selftest: seed or side mismatch\n";
        return false;
    }

    NetMatch a, b;
    a.world = build_world(exe, *bytes, host.options(), game_options.subtitles());
    b.world = build_world(exe, *bytes, guest.options(), game_options.subtitles());
    a.move_frame = 10;
    b.move_frame = 14;
    host.begin_match(*a.world, now);
    guest.begin_match(*b.world, now);

    for (int i = 0; i < 2000000 && (a.frame < frames || b.frame < frames); ++i) {
        host.pump(now);
        guest.pump(now);
        if (a.frame < frames) host.frame(*a.world, now, [&] { a.simulate(); });
        if (b.frame < frames) guest.frame(*b.world, now, [&] { b.simulate(); });
        now += 1;
    }
    bool ok = a.frame == frames && b.frame == frames;
    for (auto* s : {&host, &guest}) {
        for (const auto& e : s->take_events()) {
            if (e.kind == net::SessionEvent::Kind::Desync) ok = false;
        }
    }
    size_t first_diff = a.hashes.size() == b.hashes.size() ? a.hashes.size() : 0;
    for (size_t i = 0; i < a.hashes.size() && i < b.hashes.size(); ++i) {
        if (a.hashes[i] != b.hashes[i]) { first_diff = i; break; }
    }
    bool same = first_diff == static_cast<size_t>(frames);
    ok = ok && same;
    log << "netplay selftest " << map_name << (computers ? " +computers" : "") << ": " << a.frame << "/" << b.frame
        << " frames, host " << describe(*a.world) << ", guest " << describe(*b.world) << ", "
        << (same ? std::string("hashes equal on every frame") : "first differing frame " + std::to_string(first_diff + 1)) << "\n";
    for (auto* m : {&a, &b}) {
        if (!m->posted) {
            log << "  side " << m->world->local_player << " posted no order\n";
            ok = false;
            continue;
        }
        auto [l, x, y] = *m->posted;
        bool reached = a.world->entities.x(l) == x && a.world->entities.y(l) == y &&
                       b.world->entities.x(l) == x && b.world->entities.y(l) == y;
        log << "  side " << m->world->local_player << " moved entity " << l << " to (" << x << "," << y << "): "
            << (reached ? "reached on both machines" : "NOT reached") << "\n";
        ok = ok && reached;
    }
    return ok;
}

class MemoryRegistry : public net::Registry {
public:
    uint32_t get_dword(const std::string& n, uint32_t def) override { auto it = d_.find(n); return it != d_.end() ? it->second : def; }
    void set_dword(const std::string& n, uint32_t v) override { d_[n] = v; }
    std::string get_string(const std::string& n, size_t, const std::string& def) override { auto it = s_.find(n); return it != s_.end() ? it->second : def; }
    void set_string(const std::string& n, const std::string& v) override { s_[n] = v; }

private:
    std::map<std::string, uint32_t> d_;
    std::map<std::string, std::string> s_;
};

// The setup wizard (dialogs 500..505, the ported page procedures) driven the
// way a person clicks through it, over real UDP sockets on this machine:
// Single Player, a refused password, then a host and a guest that meet in
// the lobby and finish the start handshake.
bool selftest_wizard(const Executable& exe, const std::filesystem::path& app_dir, std::ostream& log) {
    auto pe = read_file_bytes(app_dir / "WARWIND2.EXE");
    if (!pe) return false;
    std::array<ui::DialogTemplate, 6> templates;
    for (uint16_t i = 0; i < 6; ++i) {
        auto t = ui::load_dialog_template(*pe, static_cast<uint16_t>(500 + i));
        if (!t) { log << "netplay wizard: dialog " << 500 + i << " missing\n"; return false; }
        templates[i] = *t;
    }
    const auto data_dir = app_dir / "DATA";
    std::vector<std::pair<int32_t, std::string>> boxes;
    auto make_services = [&](net::SessionService* dp, net::Registry* reg) {
        net::WizardServices s;
        s.str = [data_dir](uint32_t id) { return load_res0_string(data_dir, id & 0xffffu); };
        s.message_box = [&boxes](int32_t level, const std::string& text) { boxes.emplace_back(level, text); };
        s.dp = dp;
        s.registry = reg;
        return s;
    };
    auto pick = [](ui::Dialog& d, uint16_t id, const std::string& text) {
        for (int32_t i = 0; i < d.count(id); ++i) {
            if (d.item_text(id, i) == text) { d.choose_item(id, i); return true; }
        }
        return false;
    };
    auto page = [](net::NetWizard& w) { return w.sheet().current(); };
    bool ok = true;
    auto expect = [&](bool cond, const std::string& what) {
        if (!cond) { log << "netplay wizard: " << what << "\n"; ok = false; }
        return cond;
    };
    const std::string single = load_res0_string(data_dir, 0x2da);
    const uint16_t port = 47791;

    // Single Player: 500 -> 501 -> 505, no DirectPlay object.
    {
        UdpTransport dp(port);
        MemoryRegistry reg;
        net::NetWizard w(make_services(&dp, &reg));
        w.build(templates);
        w.sheet().start();
        w.sheet().press(net::SheetButton::Next);
        expect(page(w) == 1 && pick(*w.sheet().current_dialog(), 0x1f8, single), "provider page / Single Player entry");
        w.sheet().press(net::SheetButton::Next);
        expect(page(w) == 5, "Single Player goes straight to the player page");
        w.sheet().press(net::SheetButton::Finish);
        expect(page(w) == 5 && !boxes.empty() && boxes.back().first == 0, "empty player name is refused");
        w.sheet().current_dialog()->type_text(0x1fa, "Solo");
        w.sheet().press(net::SheetButton::Finish);
        expect(w.sheet().closed() && w.single_player() && w.session_ready() && !dp.created(), "Single Player finishes without a session");
        boxes.clear();
    }

    // Host and guest.
    UdpTransport host_dp(port), guest_dp(port);
    MemoryRegistry host_reg, guest_reg;
    net::NetWizard hw(make_services(&host_dp, &host_reg)), gw(make_services(&guest_dp, &guest_reg));
    const std::string provider = host_dp.providers().front();
    hw.build(templates);
    gw.build(templates);
    hw.sheet().start();
    gw.sheet().start();
    for (auto* w : {&hw, &gw}) {
        w->sheet().press(net::SheetButton::Next);
        expect(pick(*w->sheet().current_dialog(), 0x1f8, provider), "provider entry");
        w->sheet().press(net::SheetButton::Next);
        expect(page(*w) == 2, "host/join page");
    }
    hw.sheet().current_dialog()->click_button(0x3ec);           // Create a new game
    hw.sheet().current_dialog()->type_text(0x1fb, "pw");
    hw.sheet().press(net::SheetButton::Next);
    expect(page(hw) == 3, "game name page");
    hw.sheet().current_dialog()->type_text(0x1fc, "Selftest");
    hw.sheet().press(net::SheetButton::Next);
    expect(page(hw) == 5 && boxes.empty(), "host session created");
    hw.sheet().current_dialog()->type_text(0x1fa, "Host");
    hw.sheet().press(net::SheetButton::Finish);
    expect(hw.sheet().closed() && hw.hosting() && host_dp.joined(), "host player created");

    // Guest: connect with a wrong password first.
    gw.sheet().current_dialog()->type_text(0x1fb, "wrong");
    gw.sheet().press(net::SheetButton::Next);
    expect(page(gw) == 4, "session list page");
    auto wait_for_session = [&](net::NetWizard& w) {
        for (int i = 0; i < 400 && w.sheet().current_dialog()->count(0x1f7) == 0; ++i) {
            w.idle(clock_ms());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return w.sheet().current_dialog()->count(0x1f7) > 0;
    };
    // The host answers ENUM / OPEN from its socket while the guest waits.
    std::thread host_pump;
    std::atomic<bool> pumping{true};
    host_pump = std::thread([&] { while (pumping) { host_dp.wait(5); } });
    expect(wait_for_session(gw) && gw.sheet().current_dialog()->item_text(0x1f7, 0) == "Selftest", "session listed");
    gw.sheet().press(net::SheetButton::Next);
    expect(page(gw) == 4 && !boxes.empty() && boxes.back().first == 0 &&
           boxes.back().second == load_res0_string(data_dir, 0x2e0), "wrong password refused with message 0x2e0");
    gw.sheet().press(net::SheetButton::Back);
    expect(page(gw) == 2, "Back from the session list returns to host/join");
    gw.sheet().current_dialog()->type_text(0x1fb, "pw");
    gw.sheet().press(net::SheetButton::Next);
    expect(wait_for_session(gw), "session listed again");
    gw.sheet().press(net::SheetButton::Next);
    expect(page(gw) == 5, "session opened");
    gw.sheet().current_dialog()->type_text(0x1fa, "Guest");
    gw.sheet().press(net::SheetButton::Finish);
    pumping = false;
    host_pump.join();
    expect(gw.sheet().closed() && !gw.hosting() && guest_dp.joined(), "guest player created");
    if (!ok) return false;

    // Lobby and start handshake on the sessions the wizard opened.
    auto path = find_network_map(app_dir, "MELEE.LVL");
    auto bytes = path ? read_file_bytes(*path) : std::nullopt;
    if (!bytes) return false;
    GameOptions game_options(exe);
    net::NetSession host(host_dp, 0x1234), guest(guest_dp, 0x5678);
    host.set_options(net::encode_options(game_options.values));
    auto tmpl = lobby_template(app_dir);
    ScriptedLobby host_lobby(host, lobby_services(app_dir, exe, clock_ms), tmpl);
    ScriptedLobby guest_lobby(guest, lobby_services(app_dir, exe, clock_ms), tmpl);
    host_lobby.map_title = lvl_title(*bytes);
    std::optional<int32_t> hr, gr;
    uint32_t deadline = clock_ms() + 20000;
    while (!(hr && gr) && clock_ms() < deadline) {
        if (!hr && (hr = host_lobby.step(host, clock_ms()))) host_lobby.finish(host, *hr);
        if (!gr && (gr = guest_lobby.step(guest, clock_ms()))) guest_lobby.finish(guest, *gr);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    while ((host.phase() != net::NetSession::Phase::LoadMap || guest.phase() != net::NetSession::Phase::LoadMap) &&
           clock_ms() < deadline) {
        host.pump(clock_ms());
        guest.pump(clock_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ok = expect(hr == 8 && gr == 8, "lobby did not start") &&
         expect(host.phase() == net::NetSession::Phase::LoadMap && guest.phase() == net::NetSession::Phase::LoadMap &&
                host.seed() == guest.seed() && host.local_side() != guest.local_side(), "start handshake did not finish");
    log << "netplay wizard selftest: Single Player, wrong password, host and join over UDP " << port << ", lobby on "
        << host_lobby.map_title << ": " << (ok ? "ok" : "FAILED") << " (sides " << host.local_side() << "/"
        << guest.local_side() << ")\n";
    return ok;
}

}  // namespace

bool run_netplay_selftest(const std::filesystem::path& app_dir, std::ostream& log) {
    auto exe = Executable::load(app_dir / "WARWIND2.EXE");
    if (!exe) return false;
    if (!selftest_wizard(*exe, app_dir, log)) return false;
    bool ok = selftest_map(*exe, app_dir, "MELEE.LVL", true, {.drop_per_mille = 30, .delay_per_mille = 100, .rng_seed = 7}, 240, log);
    ok = selftest_map(*exe, app_dir, "3RIVERS.LVL", false, {.drop_per_mille = 150, .delay_per_mille = 300, .rng_seed = 11}, 160, log) && ok;
    return ok;
}

}  // namespace ww2
