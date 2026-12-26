#include "core/netplay/lobby_dialog.hpp"

#include "core/level.hpp"
#include "core/world.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace ww2::net {

namespace {

// Dialog 607 controls.
constexpr uint16_t kMapCombo = 0x2bc;
constexpr uint16_t kDescription = 0x3e8;
constexpr uint16_t kChatEdit = 0x3e9;
constexpr uint16_t kSeatCombo = 0x320;   // 0x320..0x327 (0x320..0x323 exist)
constexpr uint16_t kRaceCombo = 0x32a;   // 0x32a..0x331 (0x32a..0x32d exist)
constexpr uint16_t kChatLine = 0x334;    // 0x334..0x33b (0x334..0x337 exist)
constexpr uint16_t kPlayerLabel = 0x33e; // 0x33e..0x345 (0x33e..0x341 exist)
constexpr uint16_t kTeamCombo = 0x840;   // 0x840..0x843
constexpr uint16_t kFilter = 0x258;      // 0x258..0x25e (0x258..0x25c exist)
constexpr uint16_t kPlay = 8;
constexpr uint16_t kCancel = 2;

// RES.000 strings.
constexpr uint32_t kStrCaption = 0x2cd;      // "War Wind Player Setup"
constexpr uint32_t kStrClosed = 0x2fb;
constexpr uint32_t kStrOpen = 0x2fc;
constexpr uint32_t kStrComputer = 0x2fd;
constexpr uint32_t kStrTeamNone = 0x302;     // "None", "Team A", "Team B"
constexpr uint32_t kStrRace = 0x1cb;         // None, S.U.N., Overlord, Marine, Descendant
constexpr uint32_t kStrMapDefault = 0x2cf;
constexpr uint32_t kStrInvalidOpen = 0x427;  // "Invalid OPEN player slot detected, slot %d will be closed"

std::string c_string(std::span<const uint8_t> b) {
    size_t n = 0;
    while (n < b.size() && b[n] != 0) ++n;
    return std::string(b.begin(), b.begin() + static_cast<ptrdiff_t>(n));
}

std::string basename_of(const std::string& path) {
    size_t cut = path.find_last_of('\\');
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

// printf with one integer argument, the way the RES.000 format strings use it.
std::string format_int(const std::string& fmt, int32_t v) {
    char buf[512];
    std::snprintf(buf, sizeof(buf), fmt.c_str(), v);
    return buf;
}

}  // namespace

std::array<int32_t, 5> scenario_leader_races(std::span<const uint8_t> lvl, const Executable& exe, int32_t min_side) {
    std::array<int32_t, 5> races{-1, -1, -1, -1, -1};
    auto map = WarMap::parse(lvl);
    if (!map) return races;
    MovementWorld w(*map, exe);
    // 0x464cf0: the first leader of each owner in [min, 4], entities 0..2047.
    for (int32_t k = 0; k < 2048; ++k) {
        if (w.entities.category(k) != 1) continue;
        int32_t owner = w.entities.int32(k, 0x4a);
        if (owner < min_side || owner > 4 || races[static_cast<size_t>(owner)] >= 0) continue;
        if (!w.is_leader_unit_type(w.entities.type(k))) continue;
        races[static_cast<size_t>(owner)] = static_cast<uint8_t>(w.entity_faction(k));  // 0x465460
    }
    return races;
}

LobbyDialog::LobbyDialog(NetSession& session, LobbyServices services)
    : session_(session), services_(std::move(services)) {
    session_.set_lobby_listener(this);
}

LobbyDialog::~LobbyDialog() { session_.set_lobby_listener(nullptr); }

bool LobbyDialog::host() const { return session_.transport().hosting(); }  // 0x8d1da0
PlayerId LobbyDialog::local() const { return session_.transport().local_id(); }  // 0x8d1db4
std::string LobbyDialog::res(uint32_t index) const { return services_.str ? services_.str(0x80000000u | index) : std::string{}; }

void LobbyDialog::resolve_hash(uint16_t id) {
    // 0x4418e0: GetWindowTextA(ctl, t, 10); "#N" -> RES.000[0x2cc + atoi(N)].
    const ui::Control* c = dlg_->item(id);
    if (!c) return;
    std::string t = c->text.substr(0, 9);
    if (t.empty() || t[0] != '#') return;
    int32_t n = std::atoi(t.c_str() + 1);
    dlg_->set_text(id, res(static_cast<uint32_t>(0x2cc + n)));
}

void LobbyDialog::send_with_heartbeat(uint8_t type, std::span<const uint8_t> data) {
    auto& m = session_.messenger_mut();
    m.send(type, kAllPlayers, data);
    m.send(kMsgHeartbeat, kAllPlayers);
}

int32_t LobbyDialog::sdm_cur_sel(uint16_t id) const {
    return dlg_->item(id) ? dlg_->cur_sel(id) : 0;
}

// ---- Window messages ----------------------------------------------------------

void LobbyDialog::init(ui::Dialog& d) {
    dlg_ = &d;
    tick_4dc854_ = 0;
    // 0x443da0 is an empty stub.
    lobby_init();
    d.set_timer(1, 20);
    session_.messenger_mut().refresh_roster();  // 0x443250
    refresh_ui(false);
}

void LobbyDialog::lobby_init() {
    for (auto& t : slots_) {
        t.participant = kParticipantOpen;
        t.faction = 4;
    }
    for (size_t k = 0; k < 7; ++k) {
        filters_4dc860_[k] = 1;
        dlg_->set_check(static_cast<uint16_t>(kFilter + k), 1);
    }
    dlg_->limit_text(kChatEdit, 0x40);
    if (host()) {
        enumerate_maps();
        fill_map_combo();
    }
}

void LobbyDialog::command(ui::Dialog& d, uint16_t id, uint16_t code) {
    dlg_ = &d;
    if (code == 0) {
        if (id == ui::kIdOk) {
            send_chat();
            d.set_text(kChatEdit, "");
        } else if (id == kCancel) {
            cancel_kick();
            session_.transport().wait(150);
            d.kill_timer(1);
            if (services_.music) services_.music(8);
            d.end(2);
        } else if (id == kPlay) {
            start_match();
        } else if (id >= kFilter && id <= kFilter + 6) {
            filters_4dc860_[id - kFilter] ^= 1;
            fill_map_combo();
            refresh_ui(false);
        }
        return;
    }
    if (code != ui::kCbnSelChange) return;
    if (id == kMapCombo) {
        saved_game_4c5b88_ = false;
        int32_t s = d.cur_sel(kMapCombo);
        if (s != ui::kCbErr) {
            saved_game_4c5b88_ = false;
            load_lvl(static_cast<int32_t>(d.item_data(kMapCombo, s)));
            send_block();
        }
        refresh_ui(s != ui::kCbErr);
        play_rule();
    } else if (id >= kSeatCombo && id <= kSeatCombo + 7) {
        int32_t s = d.cur_sel(id);
        if (s != ui::kCbErr) slots_[id - kSeatCombo].participant = d.item_data(id, s);
        fill_seats();
        play_rule();
        send_block();
        send_table();
    } else if (id >= kTeamCombo && id <= kTeamCombo + 3) {
        int32_t s = d.cur_sel(id);
        if (s != ui::kCbErr) block_.set_seat_u8(id - kTeamCombo, kSeatTeam, static_cast<uint8_t>(s));
        fill_seats();
        send_block();
        send_table();
    }
    // The race combos 0x32a.. fall to the default case of 0x464100.
}

void LobbyDialog::timer(ui::Dialog& d, uint32_t) {
    dlg_ = &d;
    ++tick_4dc854_;
    session_.pump(services_.clock ? services_.clock() : 0);  // 0x441220
    if (tick_4dc854_ % 5 == 1) {
        if (host()) session_.messenger_mut().send(kMsgHeartbeat, kAllPlayers);
        if (d.get_modify(kChatEdit)) send_chat();
    }
}

// ---- Network ------------------------------------------------------------------

void LobbyDialog::network_message(const Delivered& m) {
    if (!dlg_) return;
    std::span<const uint8_t> p = m.payload;
    switch (m.type) {
    case kMsgLobbyExit: {  // 0x10 (0x462aaf)
        std::string path;
        if (!saved_game_4c5b88_) path = ".\\DATA\\network\\" + basename_of(block_.file_name());
        std::fill(block_.bytes.begin() + kLobbyFileOffset, block_.bytes.begin() + kLobbyFileOffset + 0x104, 0);
        std::copy(path.begin(), path.end(), block_.bytes.begin() + kLobbyFileOffset);
        session_.messenger_mut().refresh_roster();
        for (size_t i = 0; i < 4; ++i) {
            if (slots_[i].participant == local() || slots_[i].kind == kSlotLocalHuman) {
                local_side_4b7a70_ = static_cast<int32_t>(i + 1);
                local_race_4b7a78_ = slots_[i].faction;
            }
        }
        // 0x464cf0(1) here scans an entity table the lobby already cleared.
        dlg_->kill_timer(1);
        send_with_heartbeat(kMsgLobbyExitAck);
        dlg_->end(8);
        return;
    }
    case 0x11:  // no known sender
        if (auto t = decode_slot_table(p)) slots_ = *t;
        refresh_ui(true);
        fill_seats();
        return;
    case 0x20:
    case kMsgLobbyBlock: {  // 0x34
        block_.bytes.fill(0);
        std::copy_n(p.begin(), std::min(p.size(), block_.bytes.size()), block_.bytes.begin());
        for (size_t i = 0; i < 4; ++i) slots_[i].faction = block_.seat_u8(i, kSeatFaction);
        if (saved_game_4c5b88_) {
            uint8_t b = static_cast<uint8_t>(local_side_4b7a70_);
            send_with_heartbeat(0x46, std::span<const uint8_t>(&b, 1));
        }
        refresh_ui(true);
        // 0x465b70 tears down the entity table, which the port does not keep in the lobby.
        return;
    }
    case 0x23: {
        std::string text = c_string(p);
        show_chat(text, m.from);
        return;
    }
    case kMsgLobbySlots: {  // 0x37
        for (size_t i = 0; i < 4; ++i) {
            if (slots_[i].participant == local() || slots_[i].kind == kSlotLocalHuman) local_race_4b7a78_ = slots_[i].faction;
        }
        if (auto t = decode_slot_table(p)) slots_ = *t;
        refresh_ui(true);
        fill_seats();
        return;
    }
    case 0x38:
        dlg_->end(2);
        dlg_->kill_timer(1);
        return;
    case 0x46:
        fill_seats();
        if (host()) send_table();
        play_rule();
        refresh_ui(true);
        return;
    case 0x47: saved_game_4c5b88_ = true; return;
    case 0x48: saved_game_4c5b88_ = false; return;
    default: return;
    }
}

void LobbyDialog::roster_changed() {
    if (!dlg_) return;
    session_.messenger_mut().refresh_roster();
    fill_seats();
    if (host()) {
        play_rule();
        if (dlg_->cur_sel(kMapCombo) != ui::kCbErr) send_block();
        send_table();
    }
    send_chat();
}

void LobbyDialog::session_lost() {
    if (!dlg_) return;
    dlg_->end(2);
    dlg_->kill_timer(1);
}

// ---- UI refresh -----------------------------------------------------------------

void LobbyDialog::refresh_ui(bool full) {
    ui::Dialog& d = *dlg_;
    d.caption = res(kStrCaption);
    for (uint16_t i = 0; i < 4; ++i) d.enable(kTeamCombo + i, false);
    if (teams_need_items_4c5b90_) {
        for (uint16_t i = 0; i < 4; ++i) {
            block_.set_seat_u8(i, kSeatTeam, 0);
            for (uint32_t k = 0; k < 3; ++k) d.add_string(kTeamCombo + i, res(kStrTeamNone + k));
        }
        teams_need_items_4c5b90_ = false;
    }
    for (uint16_t i = 0; i < 4; ++i) d.set_cur_sel(kTeamCombo + i, block_.seat_u8(i, kSeatTeam));
    if (full) {
        if (host()) {
            for (uint16_t i = 0; i < 4; ++i) d.enable(kTeamCombo + i, true);
        } else {
            d.reset_content(kMapCombo);
            d.add_string(kMapCombo, c_string(std::span<const uint8_t>(block_.bytes).subspan(0x1f, 0x21)));
            d.set_cur_sel(kMapCombo, 0);
        }
        d.set_text(kDescription, block_.title());
        race_rule();
        for (uint16_t i = 0; i < 8; ++i) {
            d.enable(kSeatCombo + i, host());
            d.reset_content(kSeatCombo + i);
            if (block_.seat_u8(i, kSeatType) == 0) {
                int32_t k = d.add_string(kSeatCombo + i, res(kStrClosed));
                d.set_item_data(kSeatCombo + i, k, kParticipantClosed);
                d.set_cur_sel(kSeatCombo + i, 0);
                d.enable(kSeatCombo + i, false);
                d.enable(kTeamCombo + i, false);
                slots_[i].participant = kParticipantClosed;
            }
        }
        fill_seats();
    } else {
        for (uint16_t id : {uint16_t{0x3f2}, uint16_t{0x3f3}, uint16_t{0x3f4}, uint16_t{0x3f5}, uint16_t{0x7d0}, kPlay, kCancel, kDescription})
            resolve_hash(id);
        if (!host()) {
            for (uint16_t i = 0; i < 4; ++i) d.enable(kTeamCombo + i, false);
        }
        for (uint16_t n = 1; n <= 8; ++n) {
            resolve_hash(static_cast<uint16_t>(kPlayerLabel - 1 + n));  // 0x33d + n
            d.reset_content(static_cast<uint16_t>(0x329 + n));
            d.enable(static_cast<uint16_t>(0x329 + n), false);
            d.enable(static_cast<uint16_t>(0x31f + n), false);
        }
        for (uint16_t id = kFilter; id <= kFilter + 6; ++id) resolve_hash(id);
        if (host()) {
            resolve_hash(kDescription);
        } else {
            d.set_text(kDescription, " ");
            d.enable(kMapCombo, false);
            for (uint16_t id = kFilter; id <= kFilter + 6; ++id) d.enable(id, false);
            for (uint16_t id = kRaceCombo; id <= kRaceCombo + 7; ++id) d.enable(id, false);
            for (uint16_t id = kSeatCombo; id <= kSeatCombo + 7; ++id) d.enable(id, false);
        }
        d.enable(kChatEdit, false);
    }
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].participant == local()) d.enable(kChatEdit, true);
    }
}

bool LobbyDialog::seat_taken(PlayerId id) const {
    for (uint16_t c = kSeatCombo; c <= kSeatCombo + 7; ++c) {
        int32_t s = sdm_cur_sel(c);
        if (s == ui::kCbErr) continue;
        uint32_t data = dlg_->item(c) ? dlg_->item_data(c, s) : 0;
        if (data == id) return true;
    }
    return false;
}

int32_t LobbyDialog::find_data(uint16_t id, uint32_t data) const {
    if (!dlg_->item(id)) return ui::kCbErr;
    int32_t n = dlg_->count(id);
    for (int32_t i = 0; i < n; ++i) {
        if (dlg_->item_data(id, i) == data) return i;
    }
    return ui::kCbErr;
}

void LobbyDialog::fill_seats() {
    ui::Dialog& d = *dlg_;
    for (uint16_t i = 0; i < 4; ++i) {
        if (block_.seat_u8(i, kSeatFaction) == 0) {
            block_.set_seat_u8(i, kSeatType, 0);
            map_types_4bb500_[i] = 0;
            d.enable(kSeatCombo + i, false);
        }
    }
    bool seated = false;
    for (uint16_t i = 0; i < 4; ++i) {
        uint8_t type = block_.seat_u8(i, kSeatType);
        if (type != 0) {
            uint16_t id = kSeatCombo + i;
            d.reset_content(id);
            d.set_item_data(id, d.add_string(id, res(kStrClosed)), kParticipantClosed);
            d.set_item_data(id, d.add_string(id, res(kStrOpen)), kParticipantOpen);
            if (type & 2) d.set_item_data(id, d.add_string(id, res(kStrComputer)), kParticipantComputer);
            if (type & 1) {
                for (const auto& r : session_.messenger().roster_players()) {
                    if (!seat_taken(r.id)) d.set_item_data(id, d.add_string(id, r.name.substr(0, 0x33)), r.id);
                }
            }
            int32_t s = find_data(id, slots_[i].participant);
            if (s == ui::kCbErr) {
                d.set_cur_sel(id, 1);
                slots_[i].participant = kParticipantOpen;
            } else {
                d.set_cur_sel(id, s);
            }
        }
        if (slots_[i].participant == local()) seated = true;
    }
    seated = false;
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].participant == local()) seated = true;
    }
    if (d.cur_sel(kMapCombo) == ui::kCbErr) seated = false;
    d.enable(kChatEdit, seated);
    if (!host() && seated) d.focus = kChatEdit;
}

bool LobbyDialog::play_rule() {
    ui::Dialog& d = *dlg_;
    session_.transport().wait(100);
    if (!host()) {
        d.enable(kPlay, false);
        return false;
    }
    bool all_closed = true;
    for (uint16_t id = kSeatCombo; id <= kSeatCombo + 7; ++id) {
        if (sdm_cur_sel(id) != 0) all_closed = false;
    }
    if (all_closed) { d.enable(kPlay, false); return false; }
    if (d.cur_sel(kMapCombo) == ui::kCbErr && !saved_game_4c5b88_) { d.enable(kPlay, false); return false; }
    for (uint16_t id = kSeatCombo; id <= kSeatCombo + 7; ++id) {
        if (sdm_cur_sel(id) == 1) { d.enable(kPlay, false); return false; }
    }
    d.enable(kPlay, true);
    return true;
}

void LobbyDialog::race_rule() {
    ui::Dialog& d = *dlg_;
    uint8_t cnt[4] = {0, 0, 0, 0};
    for (size_t i = 0; i < 4; ++i) {
        if (block_.seat_u8(i, kSeatType) == 0) continue;
        uint8_t f = block_.seat_u8(i, kSeatFaction);
        if (f == 4) {
            uint8_t c = slots_[i].faction;
            if (c < 4) {
                if (cnt[c] >= 2) slots_[i].faction = 4;
                else ++cnt[c];
            }
        } else if (f < 4) {
            slots_[i].faction = f;
            if (cnt[f] >= 2) slots_[i].faction = 4;
            else ++cnt[f];
        }
    }
    for (uint16_t i = 0; i < 8; ++i) {
        uint16_t id = kRaceCombo + i;
        d.enable(id, false);
        d.reset_content(id);
        if (block_.seat_u8(i, kSeatType) == 0) {
            d.enable(id, false);
            continue;
        }
        uint8_t f = block_.seat_u8(i, kSeatFaction);
        if (f == 4) {
            // cnt[4] reads the low byte of the seat pointer on the stack,
            // which is always at least 2: race 4 is listed only when chosen.
            for (uint8_t k = 0; k <= 4; ++k) {
                bool room = k < 4 ? cnt[k] < 2 : false;
                if (room || slots_[i].faction == k) d.set_item_data(id, d.add_string(id, res(kStrRace + k)), k);
            }
            int32_t s = find_data(id, slots_[i].faction);
            if (s == ui::kCbErr) {
                slots_[i].faction = 4;
                s = find_data(id, 4);
            }
            d.set_cur_sel(id, s);
        } else {
            d.add_string(id, f < 5 ? res(kStrRace + f) : res(kStrMapDefault));
            d.set_cur_sel(id, 0);
            d.enable(id, false);
        }
    }
}

// ---- Maps -------------------------------------------------------------------------

void LobbyDialog::enumerate_maps() {
    // 0x4646b0: "DATA\network\*.lvl" via _findfirst/_findnext. The port lists
    // the folder in name order (NTFS directory order).
    maps_.clear();
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(services_.network_dir, ec)) {
        std::string n = e.path().filename().string();
        std::string low = n;
        for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (low.size() > 4 && low.substr(low.size() - 4) == ".lvl") names.push_back(n);
    }
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return ui::compare_list_strings(a, b) < 0; });
    uint8_t category = 0;  // not reset per file (0x464be0 leaves it on a short read)
    for (const auto& n : names) {
        MapEntry m;
        m.path = "DATA\\network\\" + n;
        std::ifstream f(services_.network_dir / n, std::ios::binary);
        std::string title;
        if (f) {
            char hdr[10], t[64], skip[256], cat[4];
            if (f.read(hdr, 10) && f.read(t, 64)) {
                title.assign(t, t + 64);
                title = title.substr(0, title.find('\0'));
                if (f.read(skip, 256) && f.read(cat, 4)) category = static_cast<uint8_t>(cat[0]);
            }
        }
        m.title = title.substr(0, 0x20);  // all shipped titles fit the 0x21-byte field
        m.category = category;
        maps_.push_back(std::move(m));
    }
}

void LobbyDialog::fill_map_combo() {
    ui::Dialog& d = *dlg_;
    d.reset_content(kMapCombo);
    for (size_t i = 0; i < maps_.size(); ++i) {
        uint8_t cat = maps_[i].category;
        // Categories 7 and up read past the filter flags in the original.
        if (cat < 7 && filters_4dc860_[cat]) {
            int32_t k = d.add_string(kMapCombo, maps_[i].title);
            d.set_item_data(kMapCombo, k, static_cast<uint32_t>(i));
        }
    }
}

void LobbyDialog::load_lvl(int32_t index) {
    if (index < 0 || static_cast<size_t>(index) >= maps_.size()) return;
    const MapEntry& m = maps_[static_cast<size_t>(index)];
    std::string name = basename_of(m.path);
    std::ifstream f(services_.network_dir / name, std::ios::binary);
    std::vector<uint8_t> lvl((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    load_lobby_lvl(block_, map_types_4bb500_, lvl, m.path, saved_game_4c5b88_);
    for (size_t i = 0; i < 4; ++i) slots_[i].participant = kParticipantClosed;
    // 0x464cf0(1): race of each side's leader into seat +0x22 and slot +9.
    if (services_.executable) {
        auto races = scenario_leader_races(lvl, *services_.executable, 1);
        for (size_t o = 1; o <= 4; ++o) {
            if (races[o] < 0) continue;
            block_.set_seat_u8(o - 1, kSeatFaction, static_cast<uint8_t>(races[o]));
            slots_[o - 1].faction = static_cast<uint8_t>(races[o]);
        }
    }
    // 0x465290 clears the entities the load created.
}

// ---- Messages out ----------------------------------------------------------------

void LobbyDialog::send_block() {
    send_with_heartbeat(saved_game_4c5b88_ ? 0x47 : 0x48);
    send_with_heartbeat(kMsgLobbyBlock, block_.bytes);
}

void LobbyDialog::send_table() {
    send_with_heartbeat(saved_game_4c5b88_ ? 0x47 : 0x48);
    send_with_heartbeat(kMsgLobbySlots, encode_slot_table(slots_));
}

void LobbyDialog::send_chat() {
    ui::Dialog& d = *dlg_;
    d.set_modify(kChatEdit, false);
    std::string text = d.get_text(kChatEdit, 0x40);
    std::vector<uint8_t> bytes(text.begin(), text.end());
    bytes.push_back(0);
    session_.messenger_mut().send(0x23, kAllPlayers, bytes);
    show_chat(text, local());
}

void LobbyDialog::show_chat(const std::string& text, PlayerId from) {
    for (uint16_t i = 0; i < 8; ++i) {
        if (slots_[i].participant == from) dlg_->set_text(kChatLine + i, text);
    }
}

void LobbyDialog::cancel_kick() {
    if (!host()) return;
    for (const auto& r : session_.messenger().roster_players()) {
        if (r.id != local()) session_.messenger_mut().send(0x38, r.id);
    }
}

bool LobbyDialog::send_kicks() {
    bool any = false;
    for (const auto& r : session_.messenger().roster_players()) {
        if (!seat_taken(r.id)) {
            session_.messenger_mut().send(0x38, r.id);
            any = true;
        }
    }
    return any;
}

void LobbyDialog::send_kicks_and_wait() {
    int32_t n = 0;
    while (send_kicks()) {
        ++n;
        session_.messenger_mut().refresh_roster();
        session_.transport().wait(100);
        if (n == 50) break;
    }
    if (n == 50) {
        for (const auto& r : session_.messenger().roster_players()) {
            if (!seat_taken(r.id)) session_.transport().destroy_player(r.id);
        }
        session_.messenger_mut().refresh_roster();
    }
}

void LobbyDialog::start_match() {
    ui::Dialog& d = *dlg_;
    d.kill_timer(1);
    send_kicks_and_wait();
    compute_alliance_masks(block_);
    std::string base = basename_of(block_.file_name());
    std::fill(block_.bytes.begin() + kLobbyFileOffset, block_.bytes.begin() + kLobbyFileOffset + 0x104, 0);
    std::copy(base.begin(), base.end(), block_.bytes.begin() + kLobbyFileOffset);
    send_block();
    send_table();
    send_with_heartbeat(kMsgLobbyExit);
    std::string path = saved_game_4c5b88_ ? ".\\NetSaves\\" + base : ".\\DATA\\network\\" + base;
    std::fill(block_.bytes.begin() + kLobbyFileOffset, block_.bytes.begin() + kLobbyFileOffset + 0x104, 0);
    std::copy(path.begin(), path.end(), block_.bytes.begin() + kLobbyFileOffset);
    session_.messenger_mut().refresh_roster();
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].participant == local() || slots_[i].kind == kSlotLocalHuman) {
            local_race_4b7a78_ = slots_[i].faction;
            local_side_4b7a70_ = static_cast<int32_t>(i + 1);
        }
    }
    // 0x464cf0(1) scans the entity table 0x465290 already cleared.
    d.end(8);
}

void LobbyDialog::after_dialog(int32_t result) {
    // 0x464af0
    maps_.clear();
    if (!host() || result != 8) return;
    std::vector<uint32_t> invalid;
    if (auto side = build_slot_table(slots_, local(), &invalid)) local_side_4b7a70_ = *side;
    for (uint32_t slot : invalid) {
        if (services_.message_box) services_.message_box(1, format_int(res(kStrInvalidOpen), static_cast<int32_t>(slot)));
    }
    for (size_t i = 0; i < 4; ++i) {
        if (slots_[i].player == local() || slots_[i].kind == kSlotLocalHuman) local_race_4b7a78_ = slots_[i].faction;
    }
}

}  // namespace ww2::net
