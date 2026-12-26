#include "core/setup.hpp"

#include "core/exe.hpp"
#include "core/resources.hpp"

#include <algorithm>
#include <bit>

namespace ww1 {
namespace {

constexpr std::uint32_t empty_setting = 0x4b1a98;
constexpr std::uint32_t application_id = 0x484ad0;

std::string_view text(std::span<const char> buffer) {
    const auto end = std::find(buffer.begin(), buffer.end(), '\0');
    return {buffer.data(), static_cast<std::size_t>(end - buffer.begin())};
}

void put(SetupDescriptor& d, unsigned offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) d[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

bool copy_id(const ExeImage& exe, SetupDescriptor& d, std::uint32_t address) {
    const auto id = exe.bytes(address, 16);
    if (id.empty()) return false;
    std::copy(id.begin(), id.end(), d.begin() + 4);
    return true;
}

std::int32_t selection(SetupEvents& ui, SetupHandle list) {
    return std::bit_cast<std::int32_t>(ui.send(list, SetupMessage::selection));
}

// 0x48574b and 0x4858bf. Both paths still try the missing control 1007.
bool show_choice(const Resources& resources, SetupEvents& ui, const SetupState& s, bool create) {
    ui.send(s.join_button, SetupMessage::set_check, !create);
    ui.send(s.create_button, SetupMessage::set_check, create);
    const auto bytes = resources.entry(create ? 0x8000023eU : 0x8000023fU);
    const auto end = std::find(bytes.begin(), bytes.end(), 0);
    if (end == bytes.end()) return false;
    ui.set_text(ui.find(1007), {reinterpret_cast<const char*>(bytes.data()),
                                static_cast<std::size_t>(end - bytes.begin())});
    return true;
}

void stop_worker(SetupEvents& ui, SetupState& s) {
    if (!s.worker) return;
    ui.stop_worker(s.worker);
    s.worker_id = 0;
    s.worker = 0;
}

std::optional<bool> activate(const Resources& resources, std::uint16_t page, SetupHandle sheet,
                             SetupEvents& ui, SetupState& s) {
    switch (page) {
    case 100:  // 0x48531d
        ui.result(0);
        ui.post_buttons(sheet, 2);
        break;
    case 101: {  // 0x485439
        s.sheet = sheet;
        ui.post_buttons(sheet, 3);
        ui.focus(s.provider_list);
        ui.send(s.provider_list, SetupMessage::select, 0);
        ui.result(0);
        const auto saved = ui.read_number(SetupKey::provider, 0);
        ui.send(s.provider_list, SetupMessage::select, saved);
        s.provider_index = selection(ui, s.provider_list);
        break;
    }
    case 102:  // 0x4856ca
        if (s.session.bypass) {
            s.session.create = 1;
            ui.result(-1);
            break;
        }
        ui.read_text(SetupKey::password, s.password, empty_setting);
        ui.result(0);
        ui.set_text(ui.find(307), text(s.password));
        ui.post_buttons(sheet, 3);
        if (!show_choice(resources, ui, s, ui.read_number(SetupKey::create, 0) == 1))
            return std::nullopt;
        break;
    case 103: {  // 0x485a1b
        if (!s.session.create || s.session.bypass) {
            ui.result(-1);
            break;
        }
        s.sheet = sheet;
        ui.post_buttons(sheet, 3);
        std::array<char, 32> name{};
        ui.read_text(SetupKey::game_name, name, empty_setting);
        ui.set_text(ui.find(308), text(name));
        break;
    }
    case 104:  // 0x485cac
        if (s.session.create) {
            ui.result(-1);
            break;
        }
        s.list_flag = 0;
        s.sheet = sheet;
        ui.post_buttons(sheet, 3);
        s.game_list = ui.find(303);
        ui.send(s.game_list, SetupMessage::reset);
        s.session.application_id = application_id;
        ui.focus(s.game_list);
        stop_worker(ui, s);
        s.worker_list = s.game_list;
        s.worker = ui.start_worker(0x485050, s.worker_id);
        if (!s.worker) {
            // 0x485d6f. Only this fallback enumerates on the calling thread.
            s.enumeration_count = 25;
            ui.set_cursor(ui.load_cursor(0x7f02));
            ui.enumerate(s.provider, 5000, 0x484f70, s.game_list, 1);
            ui.set_cursor(ui.load_cursor(0x7f00));
        }
        break;
    case 105:  // 0x4860ad
        s.sheet = sheet;
        ui.post_buttons(sheet, 5);
        ui.read_text(SetupKey::player_name, s.player_name, empty_setting);
        ui.set_text(ui.find(306), text(s.player_name));
        break;
    default:
        return false;
    }
    return true;
}

void reject_empty(SetupEvents& ui, std::uint16_t id) {
    ui.report(0x8000023cU);
    ui.focus(ui.find(id));
    ui.result(-1);
}

std::optional<bool> next_page(const ExeImage& exe, std::uint16_t page, SetupEvents& ui, SetupState& s) {
    switch (page) {
    case 101: {  // 0x4854cb
        if (s.provider_index == -1) {
            ui.report(0x80000243U, 2);
            ui.result(-1);
            break;
        }
        ui.save_number(SetupKey::provider, s.provider_index);
        const auto item = ui.send(s.provider_list, SetupMessage::item_data, s.provider_index);
        if (!item) ui.report(0x80000242U, 2);
        ui.result(item && ui.initialize_provider(item, s) ? 0 : -1);
        break;
    }
    case 102:  // 0x4857db. The store follows the setting write only for Create.
        ui.get_text(ui.find(307), s.password);
        ui.save_text(SetupKey::password, text(s.password));
        if (ui.send(s.join_button, SetupMessage::get_check) == 1) {
            s.session.create = 0;
            ui.save_number(SetupKey::create, 0);
        } else {
            ui.save_number(SetupKey::create, 1);
            s.session.create = 1;
        }
        break;
    case 103: {  // 0x485a94
        s.session.create = 1;
        SetupDescriptor d{};
        put(d, 0, d.size());
        std::span<char> name{reinterpret_cast<char*>(d.data() + 36), 32};
        ui.get_text(ui.find(308), name);
        if (!name.front()) {
            reject_empty(ui, 308);
            break;
        }
        ui.save_text(SetupKey::game_name, text(name));
        put(d, 32, 2);
        put(d, 24, 8);
        if (!copy_id(exe, d, application_id)) return std::nullopt;
        if (ui.open(s.provider, d)) {
            ui.report(0x80000244U, 1);
            ui.send(s.sheet, SetupMessage::press_button, 5);
            ui.result(-1);
        } else {
            ui.result(0);
        }
        break;
    }
    case 104: {  // 0x485e08
        s.game_index = selection(ui, ui.find(303));
        if (s.game_index == -1) {
            ui.result(-1);
            break;
        }
        stop_worker(ui, s);
        SetupDescriptor d{};
        put(d, 0, d.size());
        if (!copy_id(exe, d, s.session.application_id)) return std::nullopt;
        put(d, 32, 1);
        put(d, 20, ui.send(s.game_list, SetupMessage::item_data, s.game_index));
        const auto error = ui.open(s.provider, d);
        if (error == 0x8877000aU) ui.report(0x80000240U);
        else if (error) ui.report(0x80000245U, 1);
        ui.result(error ? -1 : 0);
        break;
    }
    default:
        return false;
    }
    return true;
}

// 0x486104. Each retryable failure sleeps, even when the tenth attempt fails.
void finish(SetupEvents& ui, SetupState& s) {
    ui.get_text(ui.find(306), s.player_name);
    if (!s.player_name.front()) {
        reject_empty(ui, 306);
        return;
    }
    ui.save_text(SetupKey::player_name, text(s.player_name));
    if (!s.session.bypass) {
        for (unsigned attempt = 0; attempt < 10; ++attempt) {
            s.status = ui.create_player(s.provider, s.session.local_player, text(s.player_name),
                                        s.session.create ? 0x4b1af0 : 0x4b1af4, s.session.player_event);
            if (s.status != 0x88770028U && s.status != 0x8877003cU) break;
            ui.delay(25);
        }
        if (s.status) {
            ui.report(0x80000246U, 2, s.status & 0xffff);
            ui.send(s.sheet, SetupMessage::press_button, 5);
            ui.result(-1);
            return;
        }
    }
    ui.result(0);
}

}  // namespace

std::optional<bool> notify_setup_page(const ExeImage& exe, const Resources& resources,
                                      std::uint16_t page, SetupNotice notice, SetupHandle sheet,
                                      SetupEvents& ui, SetupState& s) {
    if (page < 100 || page > 105) return std::nullopt;
    switch (notice) {
    case SetupNotice::activate:
        return activate(resources, page, sheet, ui, s);
    case SetupNotice::next:
        return next_page(exe, page, ui, s);
    case SetupNotice::finish:
        if (page != 105) return false;
        finish(ui, s);
        return true;
    case SetupNotice::back:
    case SetupNotice::query_cancel:
        if (page == 104) stop_worker(ui, s);
        if (page == 102 || (page >= 103 && notice == SetupNotice::query_cancel)) {
            if (s.provider) ui.release(s.provider);
            s.provider = 0;
            s.session = {};
            return true;
        }
        if (page == 105 && s.provider) ui.close(s.provider);
        return page == 104 || page == 105;
    }
    return false;
}

std::optional<bool> command_setup_page(const Resources& resources, std::uint16_t page,
                                       std::uint16_t code, std::uint16_t id, SetupHandle sender,
                                       SetupEvents& ui, SetupState& s) {
    if (page < 100 || page > 105) return std::nullopt;
    if ((page == 101 || page == 104) && (code == 1 || code == 2)) {
        if (page == 101) {  // 0x485578 and 0x48559d
            s.provider_index = selection(ui, sender);
            if (code == 1) s.provider_list = sender;
        } else {  // 0x485f9e
            s.game_list = sender;
            s.game_index = selection(ui, sender);
        }
        if (code == 2) ui.send(s.sheet, SetupMessage::press_button, 1);
    } else if (page == 102 && code == 0 && (id == 1004 || id == 1005)) {
        if (!show_choice(resources, ui, s, id == 1004)) return std::nullopt;
    }
    return false;
}

}  // namespace ww1
