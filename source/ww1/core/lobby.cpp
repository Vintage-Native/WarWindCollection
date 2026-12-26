#include "core/lobby.hpp"

#include "core/dialog.hpp"
#include "core/resources.hpp"

#include <algorithm>
#include <array>
#include <bit>

namespace ww1 {
namespace {
using Msg = LobbyMessage;
constexpr unsigned none = 0xffffffff;

void require(Passage outcome) {
    if (outcome.unported) throw Unmapped{outcome.unported};
}

std::vector<std::uint8_t> bytes(const Memory& m, unsigned at, unsigned length, unsigned pc) {
    std::vector<std::uint8_t> result(length);
    for (unsigned i = 0; i < length; ++i) result[i] = m.u8(at + i, pc);
    return result;
}
}  // namespace

std::string_view Lobby::label(unsigned id) const {
    const auto data = resources.entry(0x80000000u + id);
    const auto end = std::find(data.begin(), data.end(), 0);
    if (end == data.end()) throw Unmapped{0x41094c};
    return {reinterpret_cast<const char*>(data.data()), static_cast<std::size_t>(end - data.begin())};
}

// 0x484ef8 re-reads the current caption. A previous replacement can
// leave ordinary text in place of the template's original #number.
void Lobby::caption(unsigned id) {
    const auto value = ui.get_text(id, 10);
    if (value.empty() || value.front() != '#') return;
    const auto result = dialog_caption(resources, std::u16string(value.begin(), value.end()));
    if (!result) throw Unmapped{0x484f33};
    ui.set_text(id, result->text);
}

// 0x48635c. With the provider bypass set, the one entry has ID zero.
// Otherwise callback 0x4862ac takes five stack arguments and uses RET 20.
void Lobby::enumerate_players() {
    m.w8(0x612564, 0, 0x48636b);
    m.w32(0x612745, 0, 0x486371);
    const auto put_name = [&](unsigned at, std::string_view name, unsigned pc) {
        for (unsigned char c : name) m.w8(at++, c, pc);
        m.w8(at, 0, pc);
    };
    if (m.u32(0x612550, 0x486361)) {
        m.w32(0x612565, 0, 0x486385);
        m.w32(0x61259d, 8, 0x48638b);
        put_name(0x612569, lobby_string(m, 0x612510, 0x486399), 0x48639b);
        m.w8(0x612564, 1, 0x4863b2);
        return;
    }
    if (!m.u32(0x4ba490, 0x4863ba)) return;
    for (const auto& player : io.players()) {
        if (player.flags & 0x20) continue;
        const auto n = m.u8(0x612564, 0x4862c2);
        const auto record = 0x612565 + 60 * n;
        m.w32(record, player.id, 0x4862d1);
        m.w32(record + 56, player.flags, 0x4862e7);
        put_name(record + 4, player.name, 0x48630f);
        m.w8(0x612564, n + 1, 0x486335);
        m.w32(0x612745, m.u32(0x612745, 0x48632b) | (1u << (player.id & 31)), 0x48633f);
        if (player.role.starts_with('H')) m.w32(0x612560, player.id, 0x48634a);
    }
}

void Lobby::add_choice(unsigned id, std::string_view title, unsigned data) {
    const auto row = ui.add(id, title);
    ui.send(id, Msg::set_item, row, data);
}

// 0x486944. EAX window, EDX control, EBX item data, EAX result, plain RET.
unsigned Lobby::find_row(unsigned control, unsigned data) {
    const auto count = std::bit_cast<std::int32_t>(ui.send(control, Msg::count));
    for (int i = 0; i < count; ++i)
        if (ui.send(control, Msg::item, i) == data) return i;
    return none;
}

// 0x487674. Scan current combo values, including the other seven slots.
bool Lobby::assigned(unsigned player) {
    for (unsigned control = 400; control < 408; ++control) {
        const auto row = ui.send(control, Msg::selection);
        if (row != none && ui.send(control, Msg::item, row) == player) return true;
    }
    return false;
}

// 0x4877e0, EAX dialog, plain RET. The duplicate lookup sees all
// earlier rebuilt combos and any later combos still awaiting reset.
void Lobby::player_choices() {
    bool local = false;
    for (unsigned slot = 0; slot < 8; ++slot) {
        const auto id = 400 + slot;
        const auto selected = 0x61a15a + 14 * slot;
        const auto type = m.u8(0x6127c5 + 42 * slot, 0x487805);
        if (type) {
            ui.send(id, Msg::reset);
            add_choice(id, label(0x25b), 255);
            add_choice(id, label(0x25c), 254);
            if (type & 2) add_choice(id, label(0x25d), 253);
            if (type & 1) {
                for (unsigned n = 0; n < m.u8(0x612564, 0x487968); ++n) {
                    const auto player = m.u32(0x612565 + 60 * n, 0x487912);
                    if (!assigned(player))
                        add_choice(id, lobby_string(m, 0x612569 + 60 * n, 0x48793d), player);
                }
            }
            const auto row = find_row(id, m.u32(selected, 0x48797a));
            ui.send(id, Msg::select, row == none ? 1 : row);
            if (row == none) m.w32(selected, 254, 0x4879ac);
        }
        if (m.u32(0x61255c, 0x4879d9) == m.u32(selected, 0x4879df)) local = true;
    }
    if (ui.send(300, Msg::selection) == none) local = false;
    ui.enable(1001, local);
    if (!m.u32(0x61254c, 0x487a58) && local) ui.focus(1001);
}

// 0x487a88, EAX dialog, plain RET. Only the first two holders of
// each race keep it. A fixed choice competes in the same slot order.
void Lobby::race_choices() {
    std::array<unsigned, 4> count{};
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (!m.u8(0x6127c5 + 42 * slot, 0x487aa2)) continue;
        const auto selected = 0x61a159 + 14 * slot;
        const auto fixed = m.u8(0x6127c6 + 42 * slot, 0x487aab);
        if (fixed > 4) continue;
        const auto race = fixed == 4 ? m.u8(selected, 0x487ab5) : fixed;
        if (race >= 4) continue;
        if (fixed < 4) m.w8(selected, race, 0x487adc);
        if (count[race] < 2) ++count[race];
        else m.w8(selected, 4, fixed == 4 ? 0x487acb : 0x487ae7);
    }
    for (unsigned slot = 0; slot < 8; ++slot) {
        const auto id = 410 + slot;
        const auto selected = 0x61a159 + 14 * slot;
        ui.enable(id, m.u32(0x61254c, 0x487b14));
        ui.send(id, Msg::reset);
        if (m.u8(0x6127c5 + 42 * slot, 0x487b4d)) {
            const auto race = m.u8(selected, 0x487c1e);
            if (m.u8(0x6127c6 + 42 * slot, 0x487b5e) == 4) {
                for (unsigned choice = 0; choice < 4; ++choice)
                    if (count[choice] < 2 || choice == race) add_choice(id, label(0x1a5 + choice), choice);
                add_choice(id, label(0x22f), 4);
                auto row = find_row(id, race);
                if (row == none) {
                    m.w8(selected, 4, 0x487c40);
                    row = find_row(id, 4);
                }
                ui.send(id, Msg::select, row);
                continue;
            }
            ui.add(id, label(race < 4 ? 0x1a5 + race : 0x22f));
            ui.send(id, Msg::select, 0);
        }
        ui.enable(id, false);
    }
}

// 0x487d1c. EDX is the presence of a map selection, independent of
// the row number. Resetting does not discard the slot records.
void Lobby::refresh(bool selected) {
    const bool create = m.u32(0x61254c, 0x487d43) != 0;
    ui.set_text(0, label(0x22d));
    if (selected) {
        if (!create) {
            ui.send(300, Msg::reset);
            ui.add(300, lobby_string(m, 0x612783, 0x487d83));
            ui.send(300, Msg::select, 0);
        }
        ui.set_text(1000, lobby_string(m, 0x6128f4, 0x487dcb));
        race_choices();
        for (unsigned i = 0; i < 8; ++i) {
            ui.set_text(430 + i, lobby_string(m, 0x6127a4 + 42 * i, 0x487df7));
            ui.enable(400 + i, create);
            ui.send(400 + i, Msg::reset);
            if (!m.u8(0x6127c5 + 42 * i, 0x487e33)) {
                add_choice(400 + i, label(0x25b), 255);
                ui.send(400 + i, Msg::select);
                ui.enable(400 + i, false);
                m.w32(0x61a15a + 14 * i, 255, 0x487eac);
            }
        }
        player_choices();
        return;
    }
    for (unsigned id : {1010, 1011, 1012, 1013, 8, 2, 1000}) caption(id);
    for (unsigned i = 0; i < 8; ++i) {
        caption(430 + i);
        ui.send(410 + i, Msg::reset);
        ui.enable(410 + i, false);
        ui.enable(400 + i, false);
    }
    for (unsigned id = 200; id <= 206; ++id) caption(id);
    if (create) caption(1000);
    else {
        ui.set_text(1000, lobby_string(m, 0x4b1e54, 0x487fe1));
        ui.enable(300, false);
        for (unsigned id = 200; id <= 206; ++id) ui.enable(id, false);
        for (unsigned i = 0; i < 8; ++i) {
            ui.enable(410 + i, false);
            ui.enable(400 + i, false);
        }
    }
    ui.enable(1001, false);
}

// 0x48807c stores the source index even when a filter hides earlier maps.
void Lobby::rebuild_maps() {
    ui.send(300, Msg::reset);
    for (int i = 0; i < std::bit_cast<std::int32_t>(m.u32(0x612af8, 0x4880a1)); ++i) {
        const auto record = m.u32(0x612760, 0x4880af) + 0x126u * i;
        const auto type = m.u8(record + 293, 0x4880b8);
        if (m.u8(0x612afc + type, 0x4880be))
            add_choice(300, lobby_string(m, record + 260, 0x4880e2), i);
    }
}

// 0x48811c, EAX dialog, plain RET, then the WM_INITDIALOG tail.
void Lobby::initialize() {
    for (unsigned i = 0; i < 8; ++i) {
        m.w32(0x61a15a + 14 * i, 254, 0x488128);
        m.w8(0x61a159 + 14 * i, 4, 0x488132);
    }
    for (unsigned i = 0; i < 7; ++i) {
        m.w8(0x612afc + i, 1, 0x488152);
        ui.send(200 + i, Msg::check, 1);
    }
    ui.send(1001, Msg::limit_text, 64);
    if (m.u32(0x61254c, 0x48818c)) {
        require(enumerate_lobby_maps(m, heap, files));
        rebuild_maps();
    }
    ui.set_timer(1, 100);
    enumerate_players();
    refresh(false);
}

// 0x486a9c checks the selected row number, not the item data.
void Lobby::update_start() {
    bool ready = m.u32(0x61254c, 0x486aa2) && ui.send(300, Msg::selection) != none;
    for (unsigned id = 400; ready && id < 408; ++id)
        if (ui.send(id, Msg::selection) == 1) ready = false;
    ui.enable(8, ready);
}

void Lobby::send_block(unsigned code, unsigned address, unsigned length) {
    const auto data = bytes(m, address, length, 0x48691d);
    io.send(code, 0, data);
}

// 0x4883d8, EDX zero. Description precedes the path in both modes.
void Lobby::send_map() {
    send_block(0x20, 0x612764, 400);
    send_block(0x22, 0x6128f4, 256);
    send_block(0x21, 0x6129f4, 260);
}

// 0x4888c1, 0x488936 and 0x4889af. Combo selection changes.
void Lobby::select(unsigned control) {
    if (control == 300) {
        const auto row = ui.send(control, Msg::selection);
        if (row != none) {
            require(read_lobby_map(m, files, ui.send(control, Msg::item, row)));
            send_map();
        }
        refresh(row != none);
        update_start();
    } else if (control >= 400 && control <= 407) {
        const auto row = ui.send(control, Msg::selection);
        if (row != none)
            m.w32(0x61a15a + 14 * (control - 400), ui.send(control, Msg::item, row), 0x48897f);
        player_choices();
        update_start();
        send_map();
        send_block(0x11, 0x61a150, 112);
    } else if (control >= 410 && control <= 417) {
        const auto row = ui.send(control, Msg::selection);
        const auto at = 0x61a159 + 14 * (control - 410);
        if (row == none) m.w8(at, 4, 0x488a03);
        else m.w8(at, ui.send(control, Msg::item, row), 0x4889fb);
        send_block(0x11, 0x61a150, 112);
        if (ui.send(300, Msg::selection) != none) race_choices();
    }
}

// 0x4881a8, EAX window, EBX sender, EDX text, plain RET.
void Lobby::display_chat(unsigned sender, std::string_view text) {
    for (unsigned i = 0; i < 8; ++i) {
        if (m.u32(0x61a15a + 14 * i, i ? 0x4881e6 : 0x4881af) != sender) continue;
        ui.set_text(420 + i, text);
        return;
    }
}

// 0x4881f0 sends the local DWORD followed by up to 63 bytes and a NUL.
void Lobby::chat() {
    ui.send(1001, Msg::set_modified);
    auto text = ui.get_text(1001, 64);
    if (text.size() > 63) text.resize(63);
    auto data = bytes(m, 0x61255c, 4, 0x48823c);
    data.insert(data.end(), text.begin(), text.end());
    data.push_back(0);
    io.send(0x23, 0, data);
    display_chat(m.u32(0x61255c, 0x488261), text);
}

// 0x48772c sends a Cancel request to each remote player in create mode.
void Lobby::cancel() {
    if (m.u32(0x61254c, 0x487732)) {
        for (unsigned i = 0; i < m.u8(0x612564, 0x487767); ++i) {
            const auto player = m.u32(0x612565 + 60 * i, 0x487749);
            if (player != m.u32(0x61255c, 0x487743)) io.send(0x38, player, {});
        }
    }
    ui.end(2);
    ui.kill_timer(1);
}

void Lobby::reply() {
    io.send(0x26, m.u32(0x612560, 0x4885db), {});
}

// WM_TIMER at 0x4884f7. Modified chat is sent before polling one message.
void Lobby::timer() {
    if (ui.send(1001, Msg::modified)) chat();
    const auto data = io.poll(0);
    if (data.empty()) return;
    const auto code = data[0];
    const auto receive = [&](unsigned address, unsigned size, unsigned pc) {
        if (data.size() <= size) throw Unmapped{pc};
        for (unsigned i = 0; i < size; ++i) m.w8(address + i, data[1 + i], pc);
    };
    switch (code) {
    case 0x10:
        enumerate_players();
        reply();
        ui.end(8);
        ui.kill_timer(1);
        return;
    case 0x11: case 0x37:
        receive(0x61a150, 112, code == 0x11 ? 0x4887aa : 0x48875e);
        refresh(true);
        player_choices();
        if (code == 0x37) reply();
        return;
    case 0x20: case 0x34:
        receive(0x612764, 400, code == 0x20 ? 0x488645 : 0x48860c);
        if (code == 0x20) refresh(true);
        else reply();
        return;
    case 0x21: case 0x35:
        receive(0x6129f4, 260, code == 0x21 ? 0x4886af : 0x488676);
        if (code == 0x35) reply();
        return;
    case 0x22: case 0x36:
        receive(0x6128f4, 256, code == 0x22 ? 0x488723 : 0x4886d4);
        ui.set_text(1000, lobby_string(m, 0x6128f4, 0x488749));
        if (code == 0x36) reply();
        return;
    case 0x23: {
        if (data.size() < 6) throw Unmapped{0x4885c7};
        unsigned player = 0;
        for (unsigned i = 0; i < 4; ++i) player |= unsigned(data[1 + i]) << (8 * i);
        const auto stop = std::find(data.begin() + 5, data.end(), 0);
        if (stop == data.end()) throw Unmapped{0x4885c7};
        display_chat(player, {reinterpret_cast<const char*>(data.data() + 5),
                              static_cast<std::size_t>(stop - data.begin() - 5)});
        return;
    }
    case 0x26: return;
    case 0x38:
        ui.end(2);
        ui.kill_timer(1);
        return;
    default:
        enumerate_players();
        player_choices();
        if (m.u32(0x61254c, 0x4887e9)) {
            update_start();
            if (ui.send(300, Msg::selection) != none) send_map();
            send_block(0x11, 0x61a150, 112);
        }
        chat();
    }
}

// 0x487778, EAX dialog, plain RET. 0x4876d8 reports any unassigned
// player. At the limit the callback rechecks the last enumeration.
void Lobby::prepare_start() {
    for (unsigned attempt = 0; attempt < 50; ++attempt) {
        bool unassigned = false;
        for (unsigned i = 0; i < m.u8(0x612564, 0x487718); ++i) {
            const auto player = m.u32(0x612565 + 60 * i, 0x4876ea);
            if (assigned(player)) continue;
            io.send(0x38, player, {});
            unassigned = true;
        }
        if (!unassigned) return;
        enumerate_players();
        io.delay(100);
    }
    for (unsigned i = 0; i < m.u8(0x612564, 0x4877cd); ++i) {
        const auto player = m.u32(0x612565 + 60 * i, 0x4877ad);
        if (!assigned(player) && m.u32(0x4ba490, 0x486889)) io.remove(player);
    }
    enumerate_players();
}

// 0x488278. EAX window, DL code, EBX zero for all callers here, ECX
// data, length on stack, RET 4. The warning counter spans recipients.
void Lobby::confirm(unsigned code, std::span<const std::uint8_t> data) {
    unsigned remaining = code == 0x10 ? 10u * (m.u8(0x612564, 0x488294) - 1u) : 10;
    for (unsigned i = 0; i < 8; ++i) {
        const auto player = m.u32(0x61a15a + 14 * i, 0x4882af);
        if (player == 253 || player == 254 || player == 255 || player == m.u32(0x61255c, 0x4882dd))
            continue;
        auto deadline = io.clock() + 500;
        io.send(code, player, data);
        for (;;) {
            const auto message = io.poll(500);
            if (!message.empty() && message.front() == 0x26) break;
            if (io.clock() <= deadline) continue;
            if (!--remaining) {
                ui.report(0x43f, 1);
                remaining = 10;
            }
            io.send(code, player, data);
            deadline = io.clock() + 500;
        }
    }
}

void Lobby::start() {
    ui.kill_timer(1);
    prepare_start();
    confirm(0x34, bytes(m, 0x612764, 400, 0x4883f2));
    confirm(0x36, bytes(m, 0x6128f4, 256, 0x488412));
    confirm(0x35, bytes(m, 0x6129f4, 260, 0x48842e));
    confirm(0x37, bytes(m, 0x61a150, 112, 0x488498));
    confirm(0x10, {});
    ui.end(8);
}

void Lobby::button(unsigned control) {
    switch (control) {
    case 1:
        chat();
        ui.set_text(1001, lobby_string(m, 0x4b1e58, 0x488aa5));
        break;
    case 2: cancel(); break;
    case 8: start(); break;
    default:
        if (control >= 200 && control <= 206) {
            const auto flag = 0x612afc + control - 200;
            m.w8(flag, m.u8(flag, 0x488b53) ^ 1, 0x488b5e);
            rebuild_maps();
            refresh(false);
        }
    }
}

// 0x4884c0, four stack arguments, RET 16. All handled messages return zero.
Passage Lobby::dispatch(unsigned message, unsigned word) {
    try {
        if (message == 0x110) initialize();
        else if (message == 0x113) timer();
        else if (message == 0x111) {
            if (!(word >> 16)) button(word);
            else if (word >> 16 == 1) select(word & 0xffff);
        }
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
