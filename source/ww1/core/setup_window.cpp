#include "core/lobby.hpp"

#include "core/exe.hpp"

#include <algorithm>
#include <array>

namespace ww1 {
namespace {

unsigned allocate(Memory& m, Heap& heap, unsigned size) {
    const auto result = calloc_41056c(m, heap, size);
    if (result.unported) throw Unmapped{result.unported};
    return result.value;
}

// 0x48648d clears only the 509-byte session. The password, player
// name and worker flag are outside that range.
void commit_sheet(Memory& m, const SetupState& state) {
    m.w32(0x4ba490, state.provider, 0x486687);
    const auto& s = state.session;
    m.w32(0x61254c, s.create, 0x486687);
    m.w32(0x612550, s.bypass, 0x486687);
    m.w32(0x612554, s.player_event, 0x486687);
    m.w32(0x612558, s.application_id, 0x486687);
    m.w32(0x61255c, s.local_player, 0x486687);
    for (unsigned i = 0; i < s.remaining.size(); ++i) m.w8(0x612560 + i, s.remaining[i], 0x486687);
    m.w8(0x612749, state.after_session, 0x486687);
    m.w8(0x61274a, state.list_flag, 0x486687);
    for (unsigned i = 0; i < state.player_name.size(); ++i) m.w8(0x612510 + i, state.player_name[i], 0x486687);
    for (unsigned i = 0; i < state.password.size(); ++i) m.w8(0x6124c0 + i, state.password[i], 0x486687);
}

}  // namespace

// 0x48699c after a successful create. Only bytes 0 through 4 change
// in each 14-byte record. The local player index is one-based.
void Lobby::convert_slots() {
    if (m.u32(0x4ba490, 0x4868b0)) io.set_session(0);
    for (unsigned slot = 0; slot < 8; ++slot) {
        const auto at = 0x61a150 + slot * 14;
        const auto id = m.u32(at + 10, 0x4869e4);
        if (id == 254) ui.report(0x43e, 1, slot);
        if (id == 254 || id == 255) {
            m.w32(at + 1, 0xffffffff, 0x486a1d);
            m.w8(at, 2, 0x486a23);
        } else if (id == 253) {
            m.w32(at + 1, 0xffffffff, 0x486a2b);
            m.w8(at, 1, 0x486a35);
        } else {
            m.w32(at + 1, id, 0x486a4a);
            if (id == m.u32(0x61255c, 0x486a44)) {
                m.w8(at, 8, 0x486a58);
                m.w8(0x4b342c, slot + 1, 0x486a5e);
            } else m.w8(at, 16, 0x486a77);
        }
    }
}

// 0x488b7c, no arguments, result in EAX, plain RET. The dialog result
// survives the cleanup, including the error return 0xffffffff.
Passage Lobby::open(SetupWindow& window) {
    try {
        const auto result = window.dialog(m.u32(0x4c2c20, 0x488b86), 107, *this);
        heap.free(m.u32(0x612760, 0x4869a4));
        m.w32(0x612760, 0, 0x4869b6);
        m.w32(0x612af8, 0, 0x4869bc);
        if (m.u32(0x61254c, 0x4869b0) && result == 8) convert_slots();
        window.clear_cursor();
        return {result, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x4863d8, no arguments, plain RET. 0x484af8 frees a node's optional
// payload before the node itself. The provider list survives Cancel.
Passage Lobby::disconnect() {
    try {
        if (m.u32(0x4ba490, 0x4863dd)) {
            if (m.u8(0x612564, 0x4863e7)) io.remove(m.u32(0x61255c, 0x4863f0));
            io.close_session();
            io.release();
        }
        m.w32(0x4ba490, 0, 0x486423);
        m.w8(0x612564, 0, 0x486429);
        if (const auto data = m.u32(0x612508, 0x486419)) {
            heap.free(data);
            m.w32(0x612508, 0, 0x48643a);
        }
        auto node = m.u32(0x6124bc, 0x486440);
        while (node) {
            const auto next = m.u32(node + 12, 0x486449);
            heap.free(m.u32(node + 8, 0x484af8));
            heap.free(node);
            node = next;
        }
        m.w32(0x6124bc, 0, 0x486459);
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x485194, EAX points to the selected GUID. The Single Player entry
// compares equal before DirectPlayCreate. EAX is the result, plain RET.
Passage Lobby::initialize_provider(const ExeImage& exe, unsigned item, SetupState& state) {
    const auto cleanup = disconnect();
    if (cleanup.unported) return cleanup;
    try {
        state.provider = 0;
        state.session.remaining[4] = 0;
        for (unsigned i = 0; i < 40; ++i) m.w8(0x6124d0 + i, 0, 0x4851b7);
        m.w32(0x6124d0, 40, 0x4851c3);
        const auto guid = exe.bytes(item, 16);
        const auto local = exe.bytes(0x484ae0, 16);
        if (guid.size() != 16 || local.size() != 16) return {0, 0x4851cb};
        if (!std::equal(guid.begin(), guid.end(), local.begin())) return {0, 0x4851f2};
        state.session.bypass = 1;
        m.w32(0x612550, 1, 0x4851dd);
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x48512c (five stack arguments, RET 20) and the extra entry at
// 0x4864a7 both prepend a node holding a duplicated ANSI name.
void Lobby::add_provider(const SetupProvider& provider) {
    const auto node = allocate(m, heap, 12);
    m.w32(node + 4, provider.data, 0x48513c);
    const auto size = static_cast<unsigned>(provider.name.size());
    const auto name = heap.malloc(size + 1);
    if (!name) throw Unmapped{0x49b781};
    for (unsigned i = 0; i < size; ++i) m.w8(name + i, provider.name[i], 0x49b781);
    m.w8(name + size, 0, 0x49b781);
    m.w32(node, name, 0x485148);
    const auto head = m.u32(0x4ba494, 0x48514a);
    m.w32(0x4ba494, node, 0x48514f);
    m.w32(node + 8, head, 0x485155);
}

// 0x486464, no arguments, EAX result, plain RET. The host owns
// the modal sheet, bitmap and window handles.
Passage Lobby::setup(const ExeImage& exe, SetupWindow& window) {
    try {
        if (m.u32(0x4ba490, 0x486470)) return {};
        if (m.u32(0x4c2c08, 0x410277) && m.u32(0x4c2b28, 0x410280)) window.flip_to_gdi();
        for (unsigned i = 0; i < 509; ++i) m.w8(0x61254c + i, 0, 0x48648d);
        if (!m.u32(0x4ba494, 0x486492)) {
            for (const auto& provider : window.providers()) add_provider(provider);
            add_provider({label(0x23a), 0x484ae0});
        }

        const auto owner = m.u32(0x4c2c20, 0x486630);
        m.w32(0x612548, 0, 0x4864e3);
        const auto dib = wizard_bitmap(exe);
        if (!dib.empty()) {
            if (dib.size() < 0x428) throw Unmapped{0x486580};
            const auto at = allocate(m, heap, 948);
            m.w16(at, 0x300, 0x486510);
            m.w16(at + 2, 236, 0x486518);
            for (unsigned i = 0; i < 944; ++i) m.w8(at + 4 + i, m.u8(0x4c2168 + i, 0x486524), 0x486524);
            const auto handle = window.bitmap(owner, heap.block(at).first(948), dib, dib.subspan(0x428));
            m.w32(0x612548, handle, 0x48659a);
            heap.free(at);
        }
        std::array<WizardPage, 6> pages;
        for (unsigned i = 0; i < pages.size(); ++i)
            pages[i] = {100 + i, m.u32(0x4ba49c + 4 * i, 0x4865f6), label(0x22c)};
        std::vector<SetupProvider> providers;
        for (auto node = m.u32(0x4ba494, 0x4853b2); node; node = m.u32(node + 8, 0x4853b2)) {
            const auto name = heap.block(m.u32(node, 0x4853b2));
            const auto end = std::find(name.begin(), name.end(), 0);
            providers.push_back({{reinterpret_cast<const char*>(name.data()), static_cast<std::size_t>(end - name.begin())},
                                 m.u32(node + 4, 0x4853b2)});
        }
        SetupState state;
        state.after_session = m.u8(0x612749, 0x486687);
        state.list_flag = m.u8(0x61274a, 0x486687);
        for (unsigned i = 0; i < state.player_name.size(); ++i) state.player_name[i] = m.u8(0x612510 + i, 0x486687);
        for (unsigned i = 0; i < state.password.size(); ++i) state.password[i] = m.u8(0x6124c0 + i, 0x486687);
        window.sheet(owner, lobby_string(m, 0x4b1b00, 0x486626), pages, providers, m.u32(0x612548, 0x486687), state);
        commit_sheet(m, state);
        if (const auto bitmap = m.u32(0x612548, 0x48668e)) window.delete_bitmap(bitmap);
        if (!m.u32(0x4ba490, 0x4866a0) && !m.u32(0x612550, 0x4866a9)) {
            m.w8(0x612564, 0, 0x4866cc);
            return {};
        }
        const auto result = open(window);
        if (result.unported) return result;
        if (result.value == 2) return disconnect();
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
