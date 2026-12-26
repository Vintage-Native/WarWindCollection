#pragma once

// The multiplayer lobby, dialog 607 ("War Wind Player Setup"), ported from
// its dialog procedure 0x463b90 and helpers 0x462a70..0x465290. It owns the
// lobby block (0x7434b0), the slot table (0x8ea660) and the map list, talks
// to the other players through the session's messenger, and ends with 8
// (Play!) or 2 (cancelled), like DialogBoxParamA in 0x464ab0.

#include "core/netplay/dialog.hpp"
#include "core/netplay/lobby.hpp"
#include "core/netplay/session.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ww2 {
class Executable;
}

namespace ww2::net {

struct LobbyServices {
    // RES.000 string for a 0x8000xxxx id (0x448df0).
    std::function<std::string(uint32_t)> str;
    // 0x448680: message box of the given level (0..3) with formatted text.
    std::function<void(int32_t level, const std::string& text)> message_box;
    // 0x481f80(track): music request made when the lobby is cancelled.
    std::function<void(int32_t)> music;
    // GetTickCount, for the network pump.
    std::function<uint32_t()> clock;
    // The DATA\NETWORK folder of the installation.
    std::filesystem::path network_dir;
    const Executable* executable = nullptr;
};

class LobbyDialog : public ui::DialogProc, public LobbyListener {
public:
    static constexpr uint16_t kDialogId = 0x25f;  // 607

    LobbyDialog(NetSession& session, LobbyServices services);
    ~LobbyDialog() override;

    // ui::DialogProc
    void init(ui::Dialog& d) override;                          // 0x463bf4
    void command(ui::Dialog& d, uint16_t id, uint16_t code) override;  // 0x463c32
    void timer(ui::Dialog& d, uint32_t timer_id) override;      // 0x464057

    // LobbyListener (0x4639e0)
    void network_message(const Delivered& m) override;           // 0x462a70
    void roster_changed() override;                              // 0x1601 / 0x1602 / 0x1606
    void session_lost() override;                                // 0x1605

    // 0x464af0, after the dialog ended with result r.
    void after_dialog(int32_t result);

    const LobbyBlock& block() const { return block_; }
    const SlotTable& slots() const { return slots_; }
    int32_t local_side() const { return local_side_4b7a70_; }
    int32_t local_race() const { return local_race_4b7a78_; }
    // Scenario path at 0x743788 after Play! / 0x10 (".\DATA\network\NAME.LVL").
    std::string scenario_path() const { return block_.file_name(); }

private:
    struct MapEntry { std::string path; std::string title; uint8_t category = 0; };  // 0x126 bytes

    bool host() const;
    PlayerId local() const;
    std::string res(uint32_t index) const;   // RES.000 index
    void resolve_hash(uint16_t id);          // 0x4418e0
    void send_with_heartbeat(uint8_t type, std::span<const uint8_t> data = {});  // 0x462a30

    void lobby_init();                       // 0x464620
    void refresh_ui(bool full);              // 0x463260
    void fill_seats();                       // 0x462f20
    bool seat_taken(PlayerId id) const;      // 0x4631f0
    int32_t find_data(uint16_t id, uint32_t data) const;  // 0x4629d0
    bool play_rule();                        // 0x462e00
    void race_rule();                        // 0x463760
    void enumerate_maps();                   // 0x4646b0
    void fill_map_combo();                   // 0x464580
    void load_lvl(int32_t index);            // 0x464120
    void send_block();                       // 0x463b40
    void send_table();                       // 0x4639a0
    void send_chat();                        // 0x463ac0
    void show_chat(const std::string& text, PlayerId from);  // 0x463960
    void send_kicks_and_wait();              // 0x4644a0
    bool send_kicks();                       // 0x464520
    void cancel_kick();                      // 0x464450
    void start_match();                      // Play! (0x463d3f)

    // SendDlgItemMessageA on a missing control returns 0.
    int32_t sdm_cur_sel(uint16_t id) const;

    NetSession& session_;
    LobbyServices services_;
    ui::Dialog* dlg_ = nullptr;

    LobbyBlock block_{};                     // 0x7434b0
    SlotTable slots_{};                      // 0x8ea660
    std::array<uint8_t, 8> map_types_4bb500_{};
    std::vector<MapEntry> maps_;             // 0x4dc848 / 0x4dc858
    std::array<uint8_t, 7> filters_4dc860_{};
    uint32_t tick_4dc854_ = 0;
    bool saved_game_4c5b88_ = false;
    bool teams_need_items_4c5b90_ = true;    // set by the main-menu button (0x424652)
    int32_t local_side_4b7a70_ = 0;
    int32_t local_race_4b7a78_ = 0;
};

// Leader race per side 1..4 of a scenario (0x464cf0 scanning the entities a
// map load creates; -1 where no leader was found, which leaves the race
// fields unchanged).
std::array<int32_t, 5> scenario_leader_races(std::span<const uint8_t> lvl, const Executable& exe, int32_t min_side);

}  // namespace ww2::net
