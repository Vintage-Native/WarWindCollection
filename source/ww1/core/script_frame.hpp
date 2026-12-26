#pragma once

// The frame of 0x46060c's cases (TASKS 2.1k6 part 7) and the inline patterns the compiler expanded in
// them. Internal to core/script*.cpp.

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <utility>

#include "core/script.hpp"

namespace ww1 {

struct ScriptFrame {
    Memory& m;
    Heap& heap;
    std::span<std::uint8_t> maps;
    const MessageSink& report;
    std::uint32_t list = 0;  // [esp], zeroed in the prologue; the case's current scan list
    std::uint32_t args = 0;  // [esp+4], zeroed in the prologue; the argument chain being built
    // [esp+8] .. [esp+0x68]: written only inside the inline copy loops (empty source: left as it was).
    std::array<std::optional<std::uint32_t>, 0x19> locals{};

    static std::uint32_t value(const Passage& p);

    // 0x457920(k, profile, flags, c).
    void ai(std::uint32_t k, std::uint32_t profile, std::uint8_t flags, std::uint8_t c);
    // 0x45ec2c(type, owner, subtype, x0; y0, x1, y1).
    std::uint32_t scan(std::uint8_t type, std::int32_t owner, std::int32_t subtype, std::int32_t x0, std::int32_t y0,
                       std::int32_t x1, std::int32_t y1);
    // 0x424204(&U.+0x23, mask, op) for the unit of thing node `node`'s thing.
    void unit_flag(std::uint32_t node, std::uint32_t mask, std::uint32_t op);
    // The flag loop on [esp]: for each node the (mask, op) pairs in order, then the node is freed; [esp]
    // follows the list to 0.
    void flag_and_free(std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops);
    // The flag loop of 0x460d18 / 0x461c5f: for each node of [esp] the flag operation, then a thing that is in
    // no group yet (T.+0x31 read at `at`) gets the local at `offset` as a list of itself (0x460d54); the node
    // is freed.
    void flag_and_group_free(std::uint32_t mask, std::uint32_t op, std::uint32_t offset, std::uint32_t at);
    // The flag loop of 0x4617e8: like flag_and_free, but a node whose thing has subtype `skip` (T.+0, read
    // at `at`) gets no flag operation; its node is freed either way.
    void flag_and_free_skip(std::uint8_t skip, std::uint32_t at,
                            std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops);
    // The flag loop of 0x46812e: the node is flagged, the list advances to its successor and that successor
    // is what 0x4105a8 frees (EAX is the new [esp], not the node). A list of one node ends there; a longer
    // one goes on over a freed block, whose bytes the CRT's free replaced with free-list links: Unmapped{at}.
    void flag_and_free_next(std::uint32_t mask, std::uint32_t op, std::uint32_t at);
    // The flag walk of 0x460ffe: like flag_and_free, but the nodes stay on the list.
    void flag_walk(std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> ops);
    // An inline reversed copy of `source` into [esp + offset] (offset 8..0x68): the local is written per
    // node, so an empty source leaves it as it was.
    void copy_to(std::uint32_t offset, std::uint32_t source);
    // Reads [esp + offset] at instruction `at`; never written: Unmapped{at} (the original reads stale stack).
    std::uint32_t local(std::uint32_t offset, std::uint32_t at) const;
    // A plain store into [esp + offset] (offset 8..0x68), as `mov [esp + offset], eax` does between two calls.
    void set_local(std::uint32_t offset, std::uint32_t value);
    // 0x45eb10 on `list`. For an empty list the original returns ESI, the caller's value: that value when
    // `esi` has one, else Unmapped{at} (the port does not know the caller's register).
    std::uint32_t copy_list_esi(std::uint32_t list, std::optional<std::uint32_t> esi, std::uint32_t at);
    // The inline reversed copy whose head stays in a register (EDI at 0x46584d, ESI at 0x4659b7, EBP at
    // 0x4659fe). An empty source leaves the register as the caller left it: Unmapped{at}.
    std::uint32_t copy_head(std::uint32_t source, std::uint32_t at);
    // 0x45e500(value, kind), linked in front of [esp+4].
    void arg(std::uint32_t value, std::uint32_t kind);
    // A word pair (0x41056c(4)).
    std::uint32_t pair(std::uint16_t x, std::uint16_t y);
    // 0x4603dc(cond, action, [esp+4], things, c0, c1).
    void trigger(std::uint32_t cond, std::uint32_t action, std::uint32_t things, std::uint8_t c0, std::uint8_t c1);
    // 0x460484(cond, action, [esp+4], things, c), then 0x45ebd0([esp+4]).
    void each(std::uint32_t cond, std::uint32_t action, std::uint32_t things, std::uint8_t c);
    // 0x42b314(list).
    void group(std::uint32_t list_);
    // 0x423e58(type, x, y): the thing of that type covering the cell, or 0 (the original's AX).
    std::uint32_t cell(std::uint8_t type, std::uint8_t x, std::uint8_t y);
    // 0x45ea50 on a list kept in a host variable (the original's [esp] or a local): {value, old head} on
    // the front.
    void push(std::uint32_t& head, std::uint32_t value);
    // The singleton group of 0x460d54: the local at `offset` is zeroed, the thing pushed on it and grouped.
    void singleton_group(std::uint32_t offset, std::uint32_t thing);
    // The inline "link b after the last node of a" of 0x461ae4 and 0x462a6e. There is no null test: an
    // empty a reads address 4 at `at_read` (the original crashes there).
    void link_after_last(std::uint32_t a, std::uint32_t b, std::uint32_t at_read, std::uint32_t at_walk,
                         std::uint32_t at_write);
    // The local player, byte [0x4b342c].
    std::uint32_t local_player(std::uint32_t at) const;
    // The word at 0x544192 (P[1].+0x70): the index of the player's thing.
    std::uint32_t player_thing(std::uint32_t at) const;
    // T.+6 / T.+4 of thing `index` as the original reads them (0x464f25, 0x464f62): the high word of the dword
    // at T.+4 / T.+2, sign-extended by `sar eax, 0x10`.
    std::uint32_t thing_y(std::uint32_t index, std::uint32_t at) const;
    std::uint32_t thing_x(std::uint32_t index, std::uint32_t at) const;
};

// Runs the case at `target` (a 0x4604e0 entry). False: no case is ported there.
bool run_script_case(ScriptFrame& frame, std::uint32_t target);

}  // namespace ww1
