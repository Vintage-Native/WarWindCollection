#include "core/lobby.hpp"

namespace ww1 {

std::string lobby_string(const Memory& m, unsigned address, unsigned instruction) {
    std::string result;
    while (const auto ch = m.u8(address++, instruction)) result += static_cast<char>(ch);
    return result;
}

namespace {
constexpr unsigned general = 0x4b1b9c;
constexpr unsigned players = 0x4b1c38;
constexpr unsigned map_stride = 0x126;
constexpr unsigned profile = 0x612764;

// 0x486b34, EAX output buffer, plain RET. The installation directory
// is resolved before the original current directory is restored.
std::string map_directory(const Memory& m, LobbyFiles& files) {
    const auto original = files.directory();
    files.change_directory(lobby_string(m, m.u32(0x4b2718, 0x486b4f), 0x486b56));
    auto resolved = files.directory();
    files.change_directory(original);
    return resolved + lobby_string(m, 0x4b1b74, 0x486b82) + lobby_string(m, 0x4b1b88, 0x486e4e);
}

void copy(Memory& m, unsigned destination, std::string_view text, unsigned capacity, unsigned pc) {
    unsigned i = 0;
    while (i + 1 < capacity && i < text.size() && text[i]) {
        m.w8(destination + i, static_cast<std::uint8_t>(text[i]), pc);
        ++i;
    }
    m.w8(destination + i, 0, pc);
}

void read_text(Memory& m, LobbyFiles& files, std::string_view path, unsigned section, unsigned key,
               unsigned fallback, unsigned destination, unsigned capacity, unsigned pc) {
    const auto value = files.text(path, section, key, fallback, destination, capacity);
    copy(m, destination, value, capacity, pc);
}
}  // namespace

// 0x486ba8, no arguments, plain RET. Two searches in provider order.
// The first counts entries. Only the second supplies filenames.
Passage enumerate_lobby_maps(Memory& m, Heap& heap, LobbyFiles& files) {
    try {
        if (const auto old = m.u32(0x612760, 0x486bb4)) heap.free(old);
        m.w32(0x612760, 0, 0x486bd4);
        m.w32(0x612af8, 0, 0x486bda);
        const auto pattern = lobby_string(m, m.u32(0x4b2718, 0x486bce), 0x486be1)
                           + lobby_string(m, 0x4b1b78, 0x486c0f);
        if (!files.first(pattern)) return {0, 0};
        unsigned count = 0;
        do {
            m.w32(0x612af8, ++count, 0x486c41);
        } while (files.next());
        files.close();

        const auto directory = map_directory(m, files);
        const auto allocation = calloc_41056c(m, heap, map_stride * count);
        if (allocation.unported) return allocation;
        m.w32(0x612760, allocation.value, 0x486cc1);
        auto name = files.first(pattern);
        if (!name) return {0, 0x486d24};
        unsigned row = 0;
        do {
            if (row >= count) {
                files.close();
                return {0, 0x486d24};
            }
            const auto record = allocation.value + map_stride * row++;
            copy(m, record, *name, 260, 0x486d33);
            const auto path = directory + *name;
            read_text(m, files, path, general, 0x4b1b94, record, record + 260, 33, 0x486dc5);
            m.w8(record + 293, files.number(path, general, 0x4b1ba4, 0), 0x486ded);
            name = files.next();
        } while (name);
        files.close();
        return {count, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x486e24, EAX source index from CB_GETITEMDATA, plain RET. The
// eight players are loaded a field at a time across all slots.
Passage read_lobby_map(Memory& m, LobbyFiles& files, unsigned index) {
    try {
        const auto directory = map_directory(m, files);
        const auto record = m.u32(0x612760, 0x486e67) + map_stride * index;
        const auto path = directory + lobby_string(m, record, 0x486e7a);
        const auto text = [&](unsigned section, unsigned key, unsigned fallback, unsigned offset,
                              unsigned capacity, unsigned pc) {
            read_text(m, files, path, section, key, fallback, profile + offset, capacity, pc);
        };
        m.w8(profile, files.number(path, general, 0x4b1ba4, 0), 0x486ea9);
        m.w8(profile + 1, files.number(path, general, 0x4b1bb0, 0), 0x486ec4);
        m.w32(profile + 2, files.number(path, general, 0x4b1bb8, 0), 0x486edf);
        text(general, 0x4b1bd0, 0x4b1bc4, 6, 25, 0x486efd);
        text(general, 0x4b1b94, record, 31, 33, 0x486f20);
        text(general, 0x4b1bf4, 0x4b1bd8, 400, 256, 0x486f43);
        text(general, 0x4b1c1c, 0x4b1c00, 656, 260, 0x486f66);
        for (unsigned i = 0; i < 8; ++i) {
            const auto delta = 20 * i + (i ? 8 : 0);
            text(players, 0x4b1c30 + delta, 0x4b1c24 + delta, 64 + i * 42, 33, 0x486f86 + i * 32);
        }
        struct Field {
            unsigned section, key, stride, gap, fallback, offset, width, store;
        };
        constexpr Field fields[] = {
            {players, 0x4b1ccc, 8, 0, 3, 33, 1, 0x487083},
            {players, 0x4b1d0c, 8, 0, 4, 34, 1, 0x48715b},
            {0x4b1d54, 0x4b1d4c, 8, 12, 0, 35, 1, 0x487233},
            {0x4b1d98, 0x4b1d4c, 8, 12, 0, 36, 2, 0x48730b},
            {0x4b1da4, 0x4b1d4c, 8, 12, 0, 38, 2, 0x4873eb},
            {0x4b1dbc, 0x4b1db0, 12, 4, 0, 40, 1, 0x4874cb},
            {0x4b1dbc, 0x4b1e14, 8, 0, 0, 41, 1, 0x4875a3},
        };
        for (const auto& field : fields) {
            for (unsigned i = 0; i < 8; ++i) {
                const auto key = field.key + field.stride * i + (i ? field.gap : 0);
                const auto value = files.number(path, field.section, key, field.fallback);
                const auto at = profile + 64 + 42 * i + field.offset;
                if (field.width == 1) m.w8(at, value, field.store + i * 27);
                else m.w16(at, value, field.store + i * 28);
            }
        }
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
