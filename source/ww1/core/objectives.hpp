#pragma once

#include "core/passability.hpp"
#include <array>
#include <functional>
#include <vector>

namespace ww1 {
struct ObjectiveTrace {
    std::vector<std::array<unsigned, 3>> races;  // race, one-based player, result
    std::vector<std::array<unsigned, 2>> polls;  // one-based player, result
};

struct ObjectiveActions {
    std::function<void(unsigned id, unsigned kind)> remove;
    std::function<void()> sequence;
};

// 0x48a684, local command 127. DX is the one-based player.
void loss_command(Memory&, unsigned player);

// 0x42c1e6, called during unit removal before unlinking player lists.
void campaign_casualty(Memory&, unsigned subtype);

// 0x459d48, AX one-based player. Campaign and Built In Scenarios.
Passage campaign_objective(Memory&, unsigned player, std::span<std::uint8_t> maps, ObjectiveTrace* = nullptr,
                           const ObjectiveActions& actions = {});
Passage poll_objectives(Memory&, bool scenario, std::span<std::uint8_t> maps, ObjectiveTrace*,
                        const ObjectiveActions& actions);
}  // namespace ww1
