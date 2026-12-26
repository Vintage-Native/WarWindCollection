#pragma once

#include "core/dialog.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ww1 {

// The page procedures receive these codes in NMHDR +8. The return value of
// the callback and the dialog result written by SetWindowLongA are separate.
enum class SetupNotice : std::int32_t {
    activate = -200, back = -206, next = -207, finish = -208, query_cancel = -209
};

enum class SetupKey : std::uint32_t {
    provider = 0x4b1a84, password = 0x4b1a9c, create = 0x4b1ab0,
    game_name = 0x4b1ac4, player_name = 0x4b1ad8
};

enum class SetupMessage : std::uint32_t {
    get_check = 0xf0, set_check = 0xf1, reset = 0x184, select = 0x186,
    selection = 0x188, item_data = 0x199, press_button = 0x471
};

// The callbacks clear exactly 509 bytes at 0x61254c. The byte at
// 0x61274a, reset independently on page 104, is outside that region.
struct SetupSession {
    std::uint32_t create = 0;
    std::uint32_t bypass = 0;
    std::uint32_t player_event = 0;
    std::uint32_t application_id = 0;
    std::uint32_t local_player = 0;
    std::array<std::uint8_t, 509 - 20> remaining{};
};

struct SetupState : SetupPageState {
    SetupSession session;
    std::uint8_t after_session = 0;  // 0x612749
    std::uint8_t list_flag = 0;
    SetupHandle sheet = 0;
    SetupHandle game_list = 0;
    std::int32_t game_index = 0;
    SetupHandle worker_list = 0, worker = 0;
    std::uint32_t worker_id = 0, enumeration_count = 0;
    SetupHandle provider = 0;
    std::uint32_t status = 0;
    std::array<char, 16> password{};
    std::array<char, 52> player_name{};
};

using SetupDescriptor = std::array<std::uint8_t, 124>;

// Requests made by a single setup page. The adapter owns handles, settings
// and message delivery. All text buffers include space for the terminator.
struct SetupEvents {
    virtual ~SetupEvents() = default;
    virtual SetupHandle find(std::uint16_t id) = 0;
    virtual void focus(SetupHandle control) = 0;
    virtual void result(std::int32_t value) = 0;
    virtual void post_buttons(SetupHandle sheet, unsigned mask) = 0;
    virtual std::uint32_t send(SetupHandle control, SetupMessage message, std::uint32_t value = 0) = 0;
    virtual void set_text(SetupHandle control, std::string_view text) = 0;
    virtual void get_text(SetupHandle control, std::span<char> text) = 0;
    virtual std::uint32_t read_number(SetupKey key, std::uint32_t fallback) = 0;
    virtual void read_text(SetupKey key, std::span<char> text, std::uint32_t fallback_address) = 0;
    virtual void save_number(SetupKey key, std::uint32_t value) = 0;
    virtual void save_text(SetupKey key, std::string_view text) = 0;
    // No level means 0x410540. Numbered levels use 0x41051c.
    virtual void report(std::uint32_t resource, std::optional<unsigned> level = {},
                        std::optional<unsigned> detail = {}) = 0;

    // Provider and worker boundaries. No host DirectPlay or networking in the core.
    virtual bool initialize_provider(std::uint32_t item, SetupState& state) = 0;  // 0x485194
    virtual void stop_worker(SetupHandle worker) = 0;
    virtual SetupHandle start_worker(std::uint32_t entry, std::uint32_t& id) = 0;
    virtual SetupHandle load_cursor(std::uint32_t id) = 0;
    virtual void set_cursor(SetupHandle cursor) = 0;
    virtual void enumerate(SetupHandle provider, unsigned timeout, std::uint32_t callback,
                           SetupHandle list, unsigned flags) = 0;
    virtual std::uint32_t open(SetupHandle provider, const SetupDescriptor& descriptor) = 0;
    virtual std::uint32_t create_player(SetupHandle provider, std::uint32_t& player,
                                       std::string_view name, std::uint32_t role_address,
                                       std::uint32_t& event) = 0;
    virtual void delay(unsigned milliseconds) = 0;
    virtual void close(SetupHandle provider) = 0;
    virtual void release(SetupHandle provider) = 0;
};

// Empty on missing executable or resource data. A false callback return
// also occurs after handled WM_COMMAND messages.
std::optional<bool> notify_setup_page(const ExeImage& exe, const Resources& resources,
                                      std::uint16_t page, SetupNotice notice, SetupHandle sheet,
                                      SetupEvents& ui, SetupState& state);
std::optional<bool> command_setup_page(const Resources& resources, std::uint16_t page,
                                       std::uint16_t code, std::uint16_t id, SetupHandle sender,
                                       SetupEvents& ui, SetupState& state);

}  // namespace ww1
