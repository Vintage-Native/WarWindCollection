#include "core/world.hpp"
#include "core/data_path.hpp"
#include "core/resources.hpp"
#include <iostream>
#include <memory>
#include <unordered_map>
#include <unordered_set>

int main(int argc, char** argv) {
    const auto app_dir = ww2::resolve_game_data_path(argc, argv);
    auto data_dir = app_dir / "DATA";
    auto exe = ww2::Executable::load(app_dir / "WARWIND2.EXE");
    auto lvl_bytes = ww2::load_archive_entry(data_dir / "SCENARIO/LEVELS/LEVELS.DAT", 12);
    if (!lvl_bytes) { std::cerr << "Level data missing\n"; return 1; }
    auto map = ww2::WarMap::parse(*lvl_bytes);
    if (!exe || !lvl_bytes || !map) { std::cerr << "load failed\n"; return 1; }

    auto w_ptr = std::make_unique<ww2::MovementWorld>(*map, *exe);
    auto& w = *w_ptr;
    w.visibility.build_high_ground(*lvl_bytes);
    w.start_live_mission(2, 0, false);
    w.start_recording_world_draws();

    // Order u=4..10 (no leader!) to march to (24, 24) right between b=16 (22,18), b=18 (22,27), b=14 (30,22)
    for (int32_t u : {4, 5, 6, 7, 8, 9, 10}) {
        w.post(u, 0, 0, 24 * 128 + 24, true);
    }

    w.camera_cell = ww2::Cell{16, 14};
    std::unordered_set<int32_t> explored;
    struct State { int32_t base = -1, roof = -1, flags = -1, rb = -1; };
    std::unordered_map<int32_t, State> prev;

    for (int32_t f = 1; f <= 300; ++f) {
        (void)w.update_sight_40cb50(explored, f % 16 == 0);
        (void)w.live_game_frame(f);
        std::unordered_map<int32_t, State> cur;
        for (const auto& s : w.world_draws) {
            if (s.kind == ww2::WorldSubmission::Kind::Sprite && s.args.size() >= 10 && s.args[7] == 3) {
                int32_t bid = s.args[6];
                auto& st = cur[bid];
                if (s.site == 0x4784a5) {
                    st.base = s.args[1];
                    st.flags = s.args[4];
                    st.rb = w.roof_building(w.entities.x(bid), w.entities.y(bid));
                }
                if (s.site == 0x4786db) {
                    st.roof = s.args[1];
                }
            }
        }
        for (const auto& [bid, st] : cur) {
            auto it = prev.find(bid);
            if (it != prev.end() && (it->second.base != st.base || it->second.roof != st.roof || it->second.flags != st.flags)) {
                std::cout << "f=" << f << " b=" << bid << "(t=" << w.entities.type(bid)
                          << ",pos=" << w.entities.x(bid) << "," << w.entities.y(bid) << ")"
                          << " base:" << it->second.base << "->" << st.base
                          << " roof:" << it->second.roof << "->" << st.roof
                          << " fl:0x" << std::hex << it->second.flags << "->0x" << st.flags << std::dec
                          << " rb=" << st.rb << " hp=" << w.entities.i32(bid, 0xca) << "\n";
            }
            prev[bid] = st;
        }
    }
    return 0;
}
