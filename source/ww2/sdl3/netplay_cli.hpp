#pragma once

// Command-line multiplayer: host or join a LAN match between two or more
// instances of the port, skipping the setup wizard.
//
//   --net-host PORT [--map FILE.LVL] [--net-players N] [--net-computers]
//   --net-join HOST:PORT
//   [--net-name NAME] [--net-frames N] [--net-move-frame F]
//
// Without --net-frames the lobby (dialog 607) opens on screen. With
// --net-frames the lobby is scripted (the host picks --map, seats the
// players and presses Play!), the match runs headless for N lockstep frames
// and prints one "NETPLAY ..." line with a state hash, so two instances can
// be compared. The full flow starts from the main menu's Multiplayer button.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace ww2 {

struct NetplayArgs {
    bool hosting = false;
    std::string address;
    uint16_t port = 47700;
    std::string map;
    std::string name = "Player";
    int32_t players = 2;
    bool computers = false;
    int32_t frames = 0;        // 0: graphical match
    int32_t move_frame = 20;   // headless: frame at which the local leader is ordered to move
};

class WarWindEngine;

// DATA/NETWORK (or NetSaves) file by name, case-insensitive; a path that
// exists is returned as is.
std::optional<std::filesystem::path> find_network_map(const std::filesystem::path& app_dir, const std::string& name);

// The installation's DATA\NETWORK folder (matched case-insensitively).
std::filesystem::path find_network_dir(const std::filesystem::path& app_dir);

// Opens the transport and shows the lobby (dialog 607) on the multiplayer
// screen; after Play! the engine loads the map and drives the lockstep frames.
void start_graphical_netplay(WarWindEngine& engine, const NetplayArgs& args, const std::filesystem::path& app_dir);

// Removes the --net-* arguments it recognises. Returns nullopt when no
// --net-host / --net-join was given.
std::optional<NetplayArgs> take_netplay_args(std::vector<std::string>& args);

// Headless match; returns the process exit code.
int run_netplay_headless(const NetplayArgs& args, const std::filesystem::path& app_dir);

// In-process loopback check (two sessions, lossy hub). Returns true on pass.
bool run_netplay_selftest(const std::filesystem::path& app_dir, std::ostream& log);

}  // namespace ww2
