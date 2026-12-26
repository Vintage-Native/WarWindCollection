#include "warsav.hpp"
#include "world.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace ww2 {

// ===== WarsavMemory =====

uint8_t WarsavMemory::u8(uint32_t a) const {
    auto it = pages.find(a >> kPageBits);
    if (it == pages.end()) return 0;
    return it->second[a & 0xfffu];
}

uint16_t WarsavMemory::u16(uint32_t a) const {
    return static_cast<uint16_t>(u8(a)) | static_cast<uint16_t>(static_cast<uint16_t>(u8(a + 1u)) << 8);
}

uint32_t WarsavMemory::u32(uint32_t a) const {
    return static_cast<uint32_t>(u16(a)) | (static_cast<uint32_t>(u16(a + 2u)) << 16);
}

void WarsavMemory::set8(uint32_t a, uint8_t v) {
    uint32_t p = a >> kPageBits;
    auto it = pages.find(p);
    if (it == pages.end()) {
        if (v == 0) return;
        it = pages.emplace(p, std::array<uint8_t, kPageSize>{}).first;
    }
    it->second[a & 0xfffu] = v;
}

void WarsavMemory::set16(uint32_t a, uint16_t v) {
    set8(a, static_cast<uint8_t>(v & 0xffu));
    set8(a + 1u, static_cast<uint8_t>((v >> 8) & 0xffu));
}

void WarsavMemory::set32(uint32_t a, uint32_t v) {
    set16(a, static_cast<uint16_t>(v & 0xffffu));
    set16(a + 2u, static_cast<uint16_t>((v >> 16) & 0xffffu));
}

std::vector<uint8_t> WarsavMemory::bytes(uint32_t a, size_t n) const {
    std::vector<uint8_t> out(n, 0);
    uint32_t addr = a;
    size_t pos = 0, left = n;
    while (left > 0) {
        size_t off = addr & 0xfffu;
        size_t take = std::min(left, kPageSize - off);
        auto it = pages.find(addr >> kPageBits);
        if (it != pages.end()) {
            std::memcpy(out.data() + pos, it->second.data() + off, take);
        }
        addr += static_cast<uint32_t>(take);
        pos += take;
        left -= take;
    }
    return out;
}

void WarsavMemory::set_bytes(uint32_t a, const uint8_t* data, size_t n) {
    uint32_t addr = a;
    size_t pos = 0;
    while (pos < n) {
        size_t off = addr & 0xfffu;
        uint32_t p = addr >> kPageBits;
        size_t take = std::min(n - pos, kPageSize - off);
        auto it = pages.find(p);
        if (it == pages.end()) {
            bool all_zero = true;
            for (size_t i = 0; i < take; ++i) {
                if (data[pos + i] != 0) { all_zero = false; break; }
            }
            if (all_zero) {
                addr += static_cast<uint32_t>(take);
                pos += take;
                continue;
            }
            it = pages.emplace(p, std::array<uint8_t, kPageSize>{}).first;
        }
        std::memcpy(it->second.data() + off, data + pos, take);
        addr += static_cast<uint32_t>(take);
        pos += take;
    }
}

void WarsavMemory::zero(uint32_t a, size_t n) {
    std::vector<uint8_t> z(n, 0);
    set_bytes(a, z.data(), z.size());
}

void WarsavMemory::copy(uint32_t src, uint32_t dst, size_t n) {
    auto buf = bytes(src, n);
    set_bytes(dst, buf.data(), buf.size());
}

uint32_t WarsavMemory::calloc(size_t n) {
    uint32_t a = heap_next;
    zero(a, n & ~static_cast<size_t>(3));
    heap_next += static_cast<uint32_t>((n + 15u) & ~static_cast<size_t>(15));
    return a;
}

// ===== Warsav serializer / deserializer (0x47fad0 / 0x47f640) =====

namespace {

struct WarsavWriter {
    std::vector<uint8_t> out;

    void raw(const WarsavMemory& m, uint32_t a, size_t n) {
        auto b = m.bytes(a, n);
        out.insert(out.end(), b.begin(), b.end());
    }
    void u32(uint32_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xffu));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
        out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
        out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
    }
    void block(const WarsavMemory& m, uint32_t a, size_t element, size_t count) {
        u32(static_cast<uint32_t>(element));
        u32(static_cast<uint32_t>(count));
        raw(m, a, element * count);
    }
    void block_value(uint32_t v) {
        u32(4); u32(1); u32(v);
    }
};

struct WarsavReader {
    const std::vector<uint8_t>& data;
    size_t pos = 0;

    explicit WarsavReader(const std::vector<uint8_t>& d) : data(d) {}

    void ensure(size_t n) const {
        if (pos + n > data.size()) throw std::runtime_error("shortRead");
    }
    void skip(size_t n) {
        ensure(n);
        pos += n;
    }
    uint32_t u32() {
        ensure(4);
        uint32_t v = static_cast<uint32_t>(data[pos]) |
                     (static_cast<uint32_t>(data[pos + 1]) << 8) |
                     (static_cast<uint32_t>(data[pos + 2]) << 16) |
                     (static_cast<uint32_t>(data[pos + 3]) << 24);
        pos += 4;
        return v;
    }
    void raw(WarsavMemory& m, uint32_t a, size_t n) {
        ensure(n);
        m.set_bytes(a, data.data() + pos, n);
        pos += n;
    }
    void block_47e2e0(WarsavMemory& m, uint32_t a, size_t element, size_t count, const char* name) {
        if (std::strcmp(name, "rip") == 0) return;
        uint32_t fe = u32();
        if (static_cast<uint32_t>(element) < fe) throw std::runtime_error("blockTooLarge");
        uint32_t fc = u32();
        if (static_cast<uint32_t>(count) < fc) throw std::runtime_error("blockTooLarge");
        uint64_t total = static_cast<uint64_t>(fe) * static_cast<uint64_t>(fc);
        uint64_t off = 0;
        while (off < total) {
            raw(m, a + static_cast<uint32_t>(off), element);
            off += static_cast<uint64_t>(fe);
        }
    }
    void block_483b60(WarsavMemory& m, uint32_t a, size_t element, size_t count) {
        uint32_t fe = u32();
        if (static_cast<uint32_t>(element) < fe) throw std::runtime_error("blockTooLarge");
        uint32_t fc = u32();
        if (fc > static_cast<uint32_t>(count)) throw std::runtime_error("blockTooLarge");
        uint64_t total = static_cast<uint64_t>(fc) * static_cast<uint64_t>(element);
        uint64_t off = 0;
        while (off < total) {
            raw(m, a + static_cast<uint32_t>(off), static_cast<size_t>(fe));
            off += static_cast<uint64_t>(element);
        }
    }
    uint32_t value_483b60() {
        WarsavMemory tmp;
        block_483b60(tmp, 0, 4, 1);
        return tmp.u32(0);
    }
};

struct GlobalRun { uint32_t addr; size_t elem; size_t count; };
constexpr std::array<GlobalRun, 50> kGlobalRuns{{
    {0x5c44bc, 4, 1}, {0x4dc71c, 4, 1}, {0x8ee7c0, 0x6e2, 12}, {0x4c6154, 4, 1}, {0x72b184, 1, 1},
    {0x72b180, 1, 1}, {0x743314, 1, 1}, {0x743318, 1, 1}, {0x4b7a70, 1, 1}, {0x4b7a78, 1, 1},
    {0x4b3034, 4, 1}, {0x4b3038, 4, 1}, {0x4c8930, 0x18, 0xe}, {0x4bc38c, 4, 1}, {0x4c6124, 4, 1},
    {0x4c6128, 2, 1}, {0x5c4460, 1, 0x5a}, {0x7177f0, 1, 1}, {0x729174, 1, 1}, {0x4c6158, 1, 1},
    {0x708d60, 2, 1}, {0x74338d, 2, 1}, {0x4c67c8, 4, 1}, {0x7671e0, 0x284, 8}, {0x7497e0, 0x280, 0x18},
    {0x8b0a30, 0x280, 4}, {0x74d3e0, 0x280, 0xc}, {0x8af630, 0x280, 8}, {0x743940, 0x280, 0x18},
    {0x4c558c, 4, 1}, {0x4c4720, 4, 8}, {0x747540, 4, 0x800}, {0x4c55a4, 4, 1}, {0x8b1430, 4, 0x800},
    {0x4c5594, 4, 1}, {0x4c559c, 4, 1}, {0x4c88fc, 4, 1}, {0x573850, 4, 0xc}, {0x4c8b34, 4, 1},
    {0x4c6d3c, 4, 1}, {0x4c6d40, 4, 1}, {0x4c4688, 4, 1}, {0x4c468c, 4, 1}, {0x4c4698, 1, 1},
    {0x4c60f8, 4, 1}, {0x5c8d50, 4, 1}, {0x4cf0c4, 2, 1}, {0x4c60fc, 2, 1}, {0x4c3020, 2, 0xb4},
    {0x4c5e80, 4, 1},
}};

constexpr std::array<uint32_t, 14> kExtraSources{
    0x4b3040, 0x4b3044, 0x4c5cf0, 0x4c5cf1, 0x4c5cf2, 0x4c5cf3, 0x4c5e9c,
    0x4c5ea4, 0x4c5588, 0x4c4824, 0x4c4838, 0x4bbd7c, 0x8cd440, 0x4c5eac
};

void save_list8(const WarsavMemory& m, WarsavWriter& w, uint32_t head) {
    uint32_t n = 0, p = head;
    while (p != 0) { n += 1; p = m.u32(p + 4); }
    w.block_value(n);
    p = head;
    while (p != 0) { w.block(m, p, 8, 1); p = m.u32(p + 4); }
}

void save_value_list(const WarsavMemory& m, WarsavWriter& w, uint32_t head) {
    uint32_t n = 0, p = head;
    while (p != 0) { n += 1; p = m.u32(p + 8); }
    w.block_value(n);
    p = head;
    while (p != 0) {
        w.block(m, p, 0xc, 1);
        uint32_t kind = m.u32(p + 4), v = m.u32(p);
        if (kind == 1) save_list8(m, w, v);
        if (kind == 4) w.block(m, v, 4, 1);
        if (kind == 3) w.block(m, v, 8, 1);
        if (kind == 5) save_value_list(m, w, v);
        p = m.u32(p + 8);
    }
}

uint32_t load_list8(WarsavMemory& m, WarsavReader& r) {
    uint32_t n = r.value_483b60();
    if (n == 0) return 0;
    uint32_t head = m.calloc(8), node = head;
    while (n != 0) {
        r.block_483b60(m, node, 8, 1);
        m.set32(node + 4, 0);
        n -= 1;
        if (n != 0) { uint32_t next = m.calloc(8); m.set32(node + 4, next); node = next; }
    }
    return head;
}

uint32_t load_value_list(WarsavMemory& m, WarsavReader& r) {
    uint32_t n = r.value_483b60();
    if (n == 0) return 0;
    uint32_t head = m.calloc(0xc), node = head;
    while (n != 0) {
        r.block_483b60(m, node, 0xc, 1);
        m.set32(node + 8, 0);
        uint32_t kind = m.u32(node + 4);
        if (kind == 1) m.set32(node, load_list8(m, r));
        if (kind == 4) { uint32_t p = m.calloc(4); m.set32(node, p); r.block_483b60(m, p, 4, 1); }
        if (kind == 3) { uint32_t p = m.calloc(8); m.set32(node, p); r.block_483b60(m, p, 8, 1); }
        if (kind == 5) m.set32(node, load_value_list(m, r));
        n -= 1;
        if (n != 0) { uint32_t next = m.calloc(0xc); m.set32(node + 8, next); node = next; }
    }
    return head;
}

void rebuild_47edd0(WarsavMemory& m) {
    int32_t rows = m.i32(0x4c61ac);
    if (rows <= 0) return;
    uint32_t edi = 0, ecx = 0;
    do {
        int32_t edx = 0;
        if (m.i32(0x4c61a8) > 0) {
            uint32_t ebx = (edi << 7) + 0x575450u;
            do {
                edi += m.u32(0x4c61a8);
                m.set8(ecx + static_cast<uint32_t>(edx) + 0x4eb070u, static_cast<uint8_t>(ebx & 0xffu));
                edx += 1;
                ebx += 0x80u;
            } while (m.i32(0x4c61a8) > edx);
        }
        ecx += 0x80u;
        rows -= 1;
    } while (rows != 0);
}

void restore_extra(WarsavMemory& m) {
    auto b = [&](uint32_t k) -> uint8_t { return m.u8(0x5750f0u + 4u * k); };
    m.set8(0x4b3040, b(0)); m.set8(0x4b3044, b(1));
    if (m.u32(0x575444) == 3) {
        m.set8(0x4c5cf0, b(2)); m.set8(0x4c5cf1, b(3)); m.set8(0x4c5cf2, b(4)); m.set8(0x4c5cf3, b(5));
    }
    m.set8(0x4c5e9c, b(6)); m.set8(0x4c5ea4, b(7));
    uint32_t kind = m.u32(0x575444);
    if (kind == 3 || kind == 1) m.set8(0x4c5588, b(8));
    m.set8(0x4c4824, b(9));
    kind = m.u32(0x575444);
    m.set8(0x4c4838, b(10));
    if (kind == 1 || kind == 2) m.set32(0x4bbd7c, m.u32(0x57511c));
    m.set8(0x8cd440, b(12));
    m.set32(0x4c5eac, m.u32(0x575124));
}

} // namespace

std::vector<uint8_t> Warsav::save(WarsavMemory& m, const std::vector<uint8_t>& minimap) {
    WarsavWriter w;
    constexpr char kMagic[6] = {'W', 'A', 'R', 'M', 'A', 'P'};
    w.out.insert(w.out.end(), kMagic, kMagic + 6);
    w.u32(1);
    w.raw(m, 0x8ee690, 0x40); w.raw(m, 0x8ee3f0, 0x100);
    if (m.u32(0x4b3038) == 1 && m.u8(0x5c44c0) != 0) m.set8(0x4bb50f, 0xff);
    w.raw(m, 0x4bb53c, 4); w.raw(m, 0x4bb538, 4);
    w.block(m, 0x4bb508, 1, 8);
    w.block(m, 0x4bb528, 1, 8);
    w.block(m, 0x4bb500, 1, 8);
    w.raw(m, 0x4bb560, 0x20); w.raw(m, 0x4bb580, 0x20); w.raw(m, 0x4bb5a0, 0x20); w.raw(m, 0x4bb540, 0x20);
    w.raw(m, 0x4d0aec, 1);
    w.block(m, 0x5c6d50, 8, 0x400);
    w.block(m, 0x72b190, 6, 0x4000);

    // 0x47f4c0 saveEntities
    for (uint32_t id = 1; id < 2048; ++id) {
        if (m.u32(E(id) + 4) != 0) { m.set32(0x4c60fc, id); break; }
    }
    uint32_t prev = 0;
    for (uint32_t e = 1; e < 2048; ++e) {
        if (m.u32(E(e) + 4) == 0) continue;
        m.set32(E(e) + 0x96, 0);
        m.set32(E(e) + 0x92, prev);
        if (prev != 0) m.set32(E(prev) + 0x96, e);
        prev = e;
    }
    w.raw(m, 0x4c60fc, 4);
    for (uint32_t id = 0; id < 2048; ++id) {
        if (m.u32(E(id) + 4) != 0) { m.set32(0x4c60fc, id); break; }
    }
    for (uint32_t e = m.u32(0x4c60fc); e != 0; e = m.u32(E(e) + 0x96)) {
        m.copy(E(e), 0x5751c0, 0x280);
        m.set32(0x575440, e);
        w.block(m, 0x5751c0, 0x284, 1);
    }

    w.raw(m, 0x4c5cec, 1);
    w.raw(m, 0x575444, 4);
    w.block(m, 0x4cd1a0, 4, 0x438);
    w.block(m, 0x4b7df0, 4, 1);
    w.block(m, 0x716080, 0x18, 0xfa);
    for (const auto& run : kGlobalRuns) w.block(m, run.addr, run.elem, run.count);

    // 0x483fa0 savePaths
    for (uint32_t id = 1; id < 0x800; ++id) {
        uint32_t cat = m.u32(E(id) + 4);
        if (cat != 1 && cat != 2) continue;
        uint32_t n = 0, p = m.u32(E(id) + 0xd6);
        while (p != 0) { n += 1; p = m.u32(p + 4); }
        if (n == 0) continue;
        w.block_value(id); w.block_value(n);
        p = m.u32(E(id) + 0xd6);
        while (p != 0) { w.block(m, p, 8, 1); p = m.u32(p + 4); }
    }
    w.block_value(0);

    // 0x484220 saveRequestList
    {
        uint32_t n = 0, p = m.u32(0x562e64);
        while (p != 0) { n += 1; p = m.u32(p + 0x1c); }
        w.block_value(n);
        if (n != 0) {
            p = m.u32(0x562e64);
            while (p != 0) { w.block(m, p, 0x20, 1); p = m.u32(p + 0x1c); }
        }
    }

    // 0x484770 / 0x4848d0 saveEntityLists
    for (uint32_t id = 1; id < 0x800; ++id) {
        if (m.u32(E(id) + 0xaa) != 0) { w.block_value(id); save_value_list(m, w, m.u32(E(id) + 0xaa)); }
    }
    w.block_value(0);
    for (uint32_t id = 1; id < 0x800; ++id) {
        if (m.u32(E(id) + 0xb2) != 0) { w.block_value(id); save_list8(m, w, m.u32(E(id) + 0xb2)); }
    }
    w.block_value(0);
    for (uint32_t id = 1; id < 0x800; ++id) {
        if (m.u32(E(id) + 0xae) != 0) { w.block_value(id); save_list8(m, w, m.u32(E(id) + 0xae)); }
    }
    w.block_value(0);

    // 0x484b10 saveTeams
    for (uint32_t i = 0; i < 50; ++i) {
        uint32_t t = m.u32(0x8ee310 + 4u * i);
        if (t == 0) continue;
        w.block_value(i);
        w.block(m, t, 0x18, 1);
        save_value_list(m, w, m.u32(t + 8));
        save_list8(m, w, m.u32(t + 0xc));
    }
    w.block_value(50);

    w.block(m, 0x4c6d34, 1, 1);
    for (uint32_t k = 0; k < 12; ++k) w.block(m, 0x579460 + k * 0x6400u, 0x6400, 1);
    w.block(m, 0x8ea660, 0xe, 8);
    w.block(m, 0x4df190, 0x200, 1);
    w.u32(0x4000); w.u32(1);
    if (minimap.size() == 0x4000) {
        w.out.insert(w.out.end(), minimap.begin(), minimap.end());
    } else {
        w.out.insert(w.out.end(), 0x4000, 0);
    }

    // 0x49da10 saveSlots
    for (uint32_t k = 0; k < 500; ++k) {
        uint32_t slot = 0x4cf0d8 + 4u * k;
        w.block(m, slot, 4, 1);
        uint32_t p = m.u32(slot);
        while (p != 0) { w.block(m, p, 0x14, 1); p = m.u32(p + 0x10); }
    }

    w.block(m, 0x4df390, 0x200, 1);
    w.block(m, 0x4df590, 0x200, 1);

    if (m.u32(0x4b3038) == 1) {
        w.block(m, 0x4d7078, 0x3c00, 1);
        for (uint32_t k = 0; k < 4; ++k) w.block(m, m.u32(0x4c2788 + 4u * k), 0xc00, 1);
        for (uint32_t k = 0; k < 8; ++k) w.block(m, m.u32(0x4c2798 + 4u * k), 4, 1);
        w.block(m, 0x4d4048, 0x10, 1);
        w.block(m, 0x4d4020, 0x10, 1);
        w.block(m, 0x4d7074, 2, 1);
        w.block(m, 0x4dac80, 0xa00, 1);
        w.block(m, 0x8ea6e0, 0x3c05, 1);
        w.block(m, 0x8ea6d4, 4, 1);
    }

    w.block(m, 0x4eb070, 1, 0x400);
    for (uint32_t a : {0x8c1440u, 0x8b5440u, 0x8bd440u, 0x8c5440u, 0x8b9440u, 0x8c9440u}) {
        w.block(m, a, 1, 0x4000);
    }

    // 0x47f000 saveTriggers
    {
        int32_t n = 0;
        for (uint32_t k = 0; k < 200; ++k) {
            if (m.u8(0x4f3080 + k * 0x732u) != 0) n += 1;
        }
        w.u32(static_cast<uint32_t>(n));
        if (n >= 0) {
            for (int32_t k = 0; k <= n; ++k) w.raw(m, 0x4f3080 + static_cast<uint32_t>(k) * 0x732u, 0x732);
        }
    }

    w.block(m, 0x4d0400, 1, 8);
    w.block(m, 0x4d04c8, 4, 0x30);
    w.block(m, 0x4e5b80, 1, 0x4000);
    w.block(m, 0x560e50, 1, 0x400);
    w.block(m, 0x4ea230, 1, 0x400);
    w.block(m, 0x4e5980, 4, 1);
    w.raw(m, 0x4cfd7c, 1);

    for (size_t k = 0; k < kExtraSources.size(); ++k) {
        m.set32(0x5750f0u + 4u * static_cast<uint32_t>(k), static_cast<uint32_t>(m.u8(kExtraSources[k])));
    }
    w.block(m, 0x5750f0, 4, 0x32);
    w.raw(m, 0x4c61a8, 4); w.raw(m, 0x4c61ac, 4);
    w.block(m, 0x4e9e20, 4, 1);
    w.block(m, 0x8ee670, 1, 0x1b);
    w.block(m, 0x8ee550, 1, 0x1b);
    w.block(m, 0x8ee6f0, 1, 0x18);
    w.block(m, 0x8ee600, 1, 0x19);
    w.raw(m, 0x8ee730, 1); w.raw(m, 0x8ee66c, 1); w.raw(m, 0x8ee52c, 1); w.raw(m, 0x8ee731, 1);
    return w.out;
}

WarsavLoadOutcome Warsav::load(const std::vector<uint8_t>& data, WarsavMemory& m, uint32_t name_address) {
    WarsavLoadOutcome outcome;
    try {
        WarsavReader r(data);
        m.set32(0x5750ec, name_address);
        m.set8(0x4c7da0, 0);
        m.zero(0x72b190, 0x18000);
        m.zero(kEntityBase, 0x140000);
        r.skip(6);
        if (r.u32() != 1) {
            m.set8(0x4c7da0, 1);
            outcome.header_failed = true;
            return outcome;
        }
        r.raw(m, 0x8ee690, 0x40); r.raw(m, 0x8ee3f0, 0x100);
        r.raw(m, 0x4bb53c, 4); r.raw(m, 0x4bb538, 4);
        r.block_47e2e0(m, 0x4bb508, 1, 8, "Error reading Stance");
        r.block_47e2e0(m, 0x4bb528, 1, 8, "Error reading Production");
        r.block_47e2e0(m, 0x4bb500, 1, 8, "Error reading Type");
        r.raw(m, 0x4bb560, 0x20); r.raw(m, 0x4bb580, 0x20);
        r.raw(m, 0x4bb5a0, 0x20); r.raw(m, 0x4bb540, 0x20);
        if (m.u8(0x4bb50f) == 0xff) m.set32(0x4c5b88, 1);
        r.raw(m, 0x4d0aec, 1);
        r.block_47e2e0(m, 0x5c6d50, 8, 0x400, "terrain map");
        r.block_47e2e0(m, 0x72b190, 6, 0x4000, "thing map");

        // 0x47f3c0 loadEntities
        m.zero(kEntityBase, 0x140000);
        r.raw(m, 0x4c60fc, 4);
        if (m.u32(0x4c60fc) != 0) {
            do {
                r.block_47e2e0(m, 0x5751c0, 0x284, 1, "thing");
                m.copy(0x5751c0, E(m.u32(0x575440)), 0x280);
            } while (m.u32(0x575256) != 0);
        }

        r.raw(m, 0x4c5cec, 1);
        r.raw(m, 0x575444, 4);
        r.block_47e2e0(m, 0x4cd1a0, 4, 0x438, "read package");
        r.block_483b60(m, 0x4b7df0, 4, 1);
        r.block_483b60(m, 0x716080, 0x18, 0xfa);

        // 0x484cc0 loadGlobals
        r.block_483b60(m, 0x5c44bc, 4, 1);
        uint32_t saved_4dc71c = r.value_483b60();
        r.block_483b60(m, 0x8ee7c0, 0x6e2, 12); r.block_483b60(m, 0x4c6154, 4, 1);
        r.block_483b60(m, 0x72b184, 1, 1); r.block_483b60(m, 0x72b180, 1, 1);
        r.block_483b60(m, 0x743314, 1, 1); r.block_483b60(m, 0x743318, 1, 1);
        if (m.u32(0x4b3038) == 1 && m.u32(0x4c5b88) == 0) {
            r.block_483b60(m, 0x56fc3c, 1, 1); r.block_483b60(m, 0x56fc3c, 1, 1);
        } else {
            r.block_483b60(m, 0x4b7a70, 1, 1);
            m.set32(0x4c5b8c, m.u32(0x4b7a70));
            r.block_483b60(m, 0x4b7a78, 1, 1);
        }
        r.block_483b60(m, 0x4b3034, 4, 1); r.block_483b60(m, 0x4b3038, 4, 1); r.block_483b60(m, 0x4c8930, 0x18, 0xe);
        if (m.u32(0x562ed4) == 1 && m.u32(0x4c5b88) == 0) r.block_483b60(m, 0x4bc38c, 4, 1);
        else r.block_483b60(m, 0x56fc40, 4, 1);
        r.block_483b60(m, 0x4c6124, 4, 1); r.block_483b60(m, 0x4c6128, 2, 1);
        r.block_483b60(m, 0x5c4460, 1, 0x5a); r.block_483b60(m, 0x7177f0, 1, 1);
        r.block_483b60(m, 0x729174, 1, 1); r.block_483b60(m, 0x4c6158, 1, 1);
        r.block_483b60(m, 0x708d60, 2, 1); r.block_483b60(m, 0x74338d, 2, 1);
        r.block_483b60(m, 0x4c67c8, 4, 1);
        uint32_t kind = m.u32(0x575444);
        constexpr std::array<uint32_t, 13> kDestLive{
            0x7671e0, 0x7497e0, 0x8b0a30, 0x74d3e0, 0x8af630, 0x743940, 0x4c558c,
            0x4c4720, 0x747540, 0x4c55a4, 0x8b1430, 0x4c5594, 0x4c559c
        };
        constexpr std::array<uint32_t, 13> kDestScratch{
            0x56abd0, 0x566fb0, 0x56f200, 0x56d3f0, 0x56bff0, 0x56fc50, 0x56fc00,
            0x56abb0, 0x564fb0, 0x56fc04, 0x562ee0, 0x56f1f0, 0x56f1f4
        };
        constexpr std::array<std::pair<size_t, size_t>, 13> kShapes{{
            {0x284, 8}, {0x280, 0x18}, {0x280, 4}, {0x280, 0xc}, {0x280, 8}, {0x280, 0x18},
            {4, 1}, {4, 8}, {4, 0x800}, {4, 1}, {4, 0x800}, {4, 1}, {4, 1}
        }};
        const auto& dest = (kind == 1 || kind == 3) ? kDestLive : kDestScratch;
        for (size_t i = 0; i < 13; ++i) r.block_483b60(m, dest[i], kShapes[i].first, kShapes[i].second);
        r.block_483b60(m, 0x4c88fc, 4, 1); r.block_483b60(m, 0x573850, 4, 0xc); r.block_483b60(m, 0x4c8b34, 4, 1);
        outcome.discarded_4c6d3c = r.value_483b60();
        r.block_483b60(m, 0x4c6d40, 4, 1); r.block_483b60(m, 0x4c4688, 4, 1);
        r.block_483b60(m, 0x4c468c, 4, 1); r.block_483b60(m, 0x4c4698, 1, 1);
        r.block_483b60(m, 0x4c60f8, 4, 1); r.block_483b60(m, 0x5c8d50, 4, 1);
        r.block_483b60(m, 0x4cf0c4, 2, 1); r.block_483b60(m, 0x4c60fc, 2, 1);
        r.block_483b60(m, 0x4c3020, 2, 0xb4); r.block_483b60(m, 0x4c5e80, 4, 1);
        m.set32(0x4dc71c, saved_4dc71c);
        outcome.seed = m.u32(0x4c5e80) + m.u32(0x8ea6e0);
        m.set16(0x4c58a4, m.u16(0x743314)); m.set16(0x4c58a8, m.u16(0x743318));
        m.set32(0x4b7a78, m.u32(0x8ee108u + 0x6e2u * m.u32(0x4b7a70)));

        // 0x483e30 loadPaths
        for (uint32_t id = r.value_483b60(); id != 0; id = r.value_483b60()) {
            uint32_t cat = m.u32(E(id) + 4);
            if (cat == 1 || cat == 2) {
                uint32_t n = r.value_483b60();
                uint32_t node = m.calloc(8);
                m.set32(E(id) + 0xd6, node);
                while (n != 0) {
                    r.block_483b60(m, node, 8, 1);
                    n -= 1;
                    if (n != 0) { uint32_t next = m.calloc(8); m.set32(node + 4, next); node = next; }
                }
                m.set32(node + 4, 0);
                m.set32(E(id) + 0xda, node);
            }
        }

        // 0x484190 loadRequestList
        {
            uint32_t n = r.value_483b60();
            while (n != 0) {
                uint32_t node = m.calloc(0x20);
                r.block_483b60(m, node, 0x20, 1);
                n -= 1;
                if (n != 0) m.set32(node + 0x1c, m.calloc(0x20));
            }
        }

        // 0x484630 / 0x484700 loadEntityLists
        for (uint32_t id = r.value_483b60(); id != 0; id = r.value_483b60()) m.set32(E(id) + 0xaa, load_value_list(m, r));
        for (uint32_t id = r.value_483b60(); id != 0; id = r.value_483b60()) m.set32(E(id) + 0xb2, load_list8(m, r));
        for (uint32_t id = r.value_483b60(); id != 0; id = r.value_483b60()) m.set32(E(id) + 0xae, load_list8(m, r));

        // 0x484990 loadTeams
        m.zero(0x8ee310, 50 * 4);
        uint32_t table = (m.u32(0x575444) == 0 && m.i32(0x4b3034) != -1) ? 0x564ee0u : 0x8ee310u;
        for (uint32_t slot = r.value_483b60(); slot != 50; slot = r.value_483b60()) {
            uint32_t t = m.calloc(0x18);
            m.set32(table + 4u * slot, t);
            r.block_483b60(m, t, 0x18, 1);
            m.set32(t + 8, load_value_list(m, r));
            m.set32(t + 0xc, load_list8(m, r));
        }

        r.block_483b60(m, 0x4c6d34, 1, 1);
        for (uint32_t k = 0; k < 12; ++k) r.block_483b60(m, 0x579460 + k * 0x6400u, 0x6400, 1);

        if (m.u32(0x4c5b88) != 0) {
            WarsavMemory tmp;
            r.block_483b60(tmp, 0, 0xe, 8);
            for (uint32_t k = 0; k < 8; ++k) m.set32(0x8ea665 + 14u * k, tmp.u32(5));
        } else {
            r.pos += 0x78;
        }
        r.block_483b60(m, 0x4df190, 0x200, 1);
        WarsavMemory mini;
        r.block_483b60(mini, 0, 0x4000, 1);
        outcome.minimap = mini.bytes(0, 0x4000);

        // 0x49da80 loadSlots
        for (uint32_t k = 0; k < 500; ++k) {
            uint32_t slot = 0x4cf0d8 + 4u * k;
            r.block_483b60(m, slot, 4, 1);
            if (m.u32(slot) == 0) continue;
            uint32_t node = m.calloc(0x14);
            m.set32(slot, node);
            r.block_483b60(m, node, 0x14, 1);
            while (m.u32(node + 0x10) != 0) {
                uint32_t next = m.calloc(0x14);
                m.set32(node + 0x10, next);
                r.block_483b60(m, next, 0x14, 1);
                node = next;
            }
        }

        r.block_483b60(m, 0x4df390, 0x200, 1);
        r.block_483b60(m, 0x4df590, 0x200, 1);

        if (m.u32(0x4b3038) == 1) {
            r.block_483b60(m, 0x4d7078, 0x3c00, 1);
            for (uint32_t k = 0; k < 4; ++k) r.block_483b60(m, m.u32(0x4c2788 + 4u * k), 0xc00, 1);
            for (uint32_t k = 0; k < 8; ++k) r.block_483b60(m, m.u32(0x4c2798 + 4u * k), 4, 1);
            r.block_483b60(m, 0x4d4048, 0x10, 1);
            r.block_483b60(m, 0x4d4020, 0x10, 1);
            r.block_483b60(m, 0x4d7074, 2, 1);
            r.block_483b60(m, 0x4dac80, 0xa00, 1);
            r.block_483b60(m, 0x8ea6e0, 0x3c05, 1);
            r.block_483b60(m, 0x8ea6d4, 4, 1);
        }

        r.block_47e2e0(m, 0x575450, 1, 0x4000, "Terrain Bit Map");
        rebuild_47edd0(m);
        for (uint32_t a : {0x8c1440u, 0x8b5440u, 0x8bd440u, 0x8c5440u, 0x8b9440u, 0x8c9440u}) {
            r.block_47e2e0(m, a, 1, 0x4000, "Bit Map");
        }

        // 0x47f0c0 loadTriggers
        for (uint32_t k = 0; k < 200; ++k) m.set32(0x4f3084 + k * 0x732u, 0xffffffffu);
        m.zero(0x4f3080, 0x167c4 * 4);
        int32_t tn = static_cast<int32_t>(r.u32());
        if (tn >= 0) {
            for (int32_t k = 0; k <= tn; ++k) r.raw(m, 0x4f3080 + static_cast<uint32_t>(k) * 0x732u, 0x732);
        }

        r.block_47e2e0(m, 0x4d0400, 1, 8, "Error reading LDP");
        r.block_47e2e0(m, 0x4d04c8, 4, 0x30, "Error reading SDP");
        r.block_47e2e0(m, 0x4e5b80, 1, 0x4000, "thing map");
        r.block_47e2e0(m, 0x560e50, 1, 0x400, "thing map");
        r.block_47e2e0(m, 0x4ea230, 1, 0x400, "thing map");
        r.block_47e2e0(m, 0x4e5980, 4, 1, "reading end marker");
        int16_t gx = m.i16(0x4e5980), gy = m.i16(0x4e5982);
        if (gy != 0xc8 && gx != 0xc8) {
            m.set32(0x8ee7b8, m.u32(0x4e5980));
            m.set8(static_cast<uint32_t>((static_cast<int32_t>(gy) << 7) + static_cast<int32_t>(gx) + 0x4e18a0), 1);
        } else {
            m.set16(0x8ee7b8, 0); m.set16(0x8ee7ba, 0);
        }
        r.raw(m, 0x4cfd7c, 1);
        r.block_47e2e0(m, 0x5750f0, 4, 0x32, "Error reading extra");
        restore_extra(m);
        r.raw(m, 0x4c61a8, 4); r.raw(m, 0x4c61ac, 4);
        r.block_47e2e0(m, 0x4e9e20, 4, 1, "start marker");
        int16_t sx = m.i16(0x4e9e20), sy = m.i16(0x4e9e22);
        if (sy != 0xc8 && sx != 0xc8) {
            m.set8(static_cast<uint32_t>((static_cast<int32_t>(sy) << 7) + static_cast<int32_t>(sx) + 0x4ef080), 1);
        }
        r.block_47e2e0(m, 0x8ee670, 1, 0x1b, "Error reading SunCheckedItems");
        r.block_47e2e0(m, 0x8ee550, 1, 0x1b, "Error reading OverlordCheckedItems");
        r.block_47e2e0(m, 0x8ee6f0, 1, 0x18, "Error reading MarineCheckedItems");
        r.block_47e2e0(m, 0x8ee600, 1, 0x19, "Error reading DescendantCheckedItems");
        r.raw(m, 0x8ee730, 1); r.raw(m, 0x8ee66c, 1); r.raw(m, 0x8ee52c, 1); r.raw(m, 0x8ee731, 1);
    } catch (const std::exception& ex) {
        outcome.ok = false;
        outcome.error = ex.what();
    }
    return outcome;
}

std::optional<Cell> Warsav::level_start_marker(const std::vector<uint8_t>& data) {
    WarsavMemory m;
    auto out = load(data, m);
    if (!out.ok || out.header_failed) return std::nullopt;
    return Cell{m.i16(0x4e9e20), m.i16(0x4e9e22)};
}

void Warsav::finish_load(WarsavMemory& m, int32_t mode, bool failed) {
    if (!failed) {
        fix_records_47fa70(m);
        if (mode != 8) {
            uint32_t x = m.u32(0x743314) + 0x210u;
            m.set32(0x5608e8, x); m.set32(0x5608e0, x - 0x14u);
            uint32_t y = m.u32(0x743318) + 0x174u;
            m.set32(0x5608ec, y); m.set32(0x5608e4, y - 0x14u);
        } else {
            m.set32(0x5608e0, 0x1fc); m.set32(0x5608e8, 0x210);
            m.set32(0x5608e4, 0x160); m.set32(0x5608ec, 0x174);
            m.set32(0x72b180, 0); m.set32(0x72b184, 0);
            m.set32(0x743318, 0); m.set32(0x743314, 0);
        }
    }
    if (!failed && m.u8(0x8ee300) == 0) {
        m.set16(0x4c58a4, m.u16(0x743314));
        m.set16(0x4c58a8, m.u16(0x743318));
    }
}

void Warsav::fix_records_47fa70(WarsavMemory& m) {
    for (uint32_t e = 1; e < 2048; ++e) {
        if (m.i32(E(e) + 4) != 1) continue;
        if (m.i32(E(e) + 0x4a) >= 0x5a) m.set32(E(e) + 0x52, 0x8001000fu);
        else if (m.i32(E(e)) == 2 && m.i32(E(e) + 8) == 1) m.set32(E(e) + 8, 0);
    }
}

// ===== WarsavRuntimeState =====

void WarsavRuntimeState::initialize(const WarMap& map, const Executable& exe) {
    const auto& b = map.bytes();
    if (b.size() >= 515) {
        std::memcpy(title_8ee690.data(), b.data() + 10, 0x40);
        std::memcpy(description_8ee3f0.data(), b.data() + 74, 0x100);
        scenario_4bb53c = static_cast<uint32_t>(map.integer(330));
        scenario_4bb538 = static_cast<uint32_t>(map.integer(334));
        std::memcpy(stance_4bb508.data(), b.data() + 346, 8);
        std::memcpy(production_4bb528.data(), b.data() + 362, 8);
        std::memcpy(type_4bb500.data(), b.data() + 378, 8);
        std::memcpy(scenario_4bb560.data(), b.data() + 386, 0x20);
        std::memcpy(scenario_4bb580.data(), b.data() + 418, 0x20);
        std::memcpy(scenario_4bb5a0.data(), b.data() + 450, 0x20);
        std::memcpy(scenario_4bb540.data(), b.data() + 482, 0x20);
    }
    if (auto t = map.trigger_records(); t.has_value() && t->size() >= trigger_records_4f3080.size()) {
        std::memcpy(trigger_records_4f3080.data(), t->data(), trigger_records_4f3080.size());
    }
    value_4bc38c = exe.u32(0x4bc38c);
    value_4c67c8 = exe.u32(0x4c67c8);
    value_4c60f8 = exe.u32(0x4c60f8);
    byte_4c6d34 = exe.byte(0x4c6d34);
    for (uint32_t i = 0; i < 4; ++i) campaign_bytes_4c5cf0[i] = exe.byte(0x4c5cf0 + i);
    for (uint32_t i = 0; i < 8; ++i) ldp_4d0400[i] = exe.byte(0x4d0400 + i);
    for (uint32_t i = 0; i < 0x30 * 4; ++i) sdp_4d04c8[i] = exe.byte(0x4d04c8 + i);
    for (uint32_t i = 0; i < 0x438 * 4; ++i) package_4cd1a0[i] = exe.byte(0x4cd1a0 + i);
    for (uint32_t i = 0; i < 0xe * 0x18; ++i) table_4c8930[i] = exe.byte(0x4c8930 + i);
    if (b.size() >= 139) {
        size_t t = b.size() - 4;
        tail_8ee730 = b[t]; tail_8ee66c = b[t + 1]; tail_8ee52c = b[t + 2]; tail_8ee731 = b[t + 3];
    }
}

// ===== WarsavBridge & LoadRestore =====

WarsavMemory MovementWorld::warsav_executable_base(const Executable& image) {
    WarsavMemory m;
    for (const auto& s : image.section_contents()) {
        m.set_bytes(s.address, s.bytes);
    }
    return m;
}

namespace {

constexpr std::array<std::pair<uint32_t, size_t>, 17> kHallSavedRegions{{
    {0x7671e0, 0x284 * 8}, {0x7497e0, 0x280 * 0x18}, {0x8af630, 0x280 * 8}, {0x743940, 0x280 * 0x18},
    {0x4c558c, 4}, {0x4c4720, 4 * 8}, {0x747540, 4 * 0x800}, {0x4c55a4, 4},
    {0x8b1430, 4 * 0x800}, {0x4c5594, 4}, {0x4c559c, 4},
    {0x4c6d40, 4}, {0x4c4688, 4}, {0x4c468c, 4}, {0x4c4698, 1},
    {0x4c4824, 1}, {0x4c4838, 1},
}};

uint32_t write_list8_bridge(WarsavMemory& m, const std::vector<int32_t>& values) {
    if (values.empty()) return 0;
    uint32_t head = m.calloc(8), node = head;
    for (size_t i = 0; i < values.size(); ++i) {
        m.set32(node, static_cast<uint32_t>(values[i]));
        if (i + 1 < values.size()) {
            uint32_t next = m.calloc(8);
            m.set32(node + 4, next);
            node = next;
        } else {
            m.set32(node + 4, 0);
        }
    }
    return head;
}

std::vector<int32_t> read_list8_bridge(const WarsavMemory& m, uint32_t head) {
    std::vector<int32_t> out;
    uint32_t p = head;
    int steps = 0;
    while (p != 0 && steps < 4096) {
        steps += 1;
        out.push_back(m.i32(p));
        p = m.u32(p + 4);
    }
    return out;
}

uint32_t write_value_list_bridge(WarsavMemory& m, const std::vector<ScriptValue>& values) {
    if (values.empty()) return 0;
    uint32_t head = m.calloc(0xc), node = head;
    for (size_t i = 0; i < values.size(); ++i) {
        const auto& val = values[i];
        m.set32(node + 4, static_cast<uint32_t>(val.kind));
        switch (val.kind) {
        case 0: case 2: m.set32(node, static_cast<uint32_t>(val.int_val)); break;
        case 1: m.set32(node, write_list8_bridge(m, val.entities_val)); break;
        case 4: {
            uint32_t p = m.calloc(4);
            m.set16(p, static_cast<uint16_t>(val.cell_x));
            m.set16(p + 2, static_cast<uint16_t>(val.cell_y));
            m.set32(node, p);
            break;
        }
        case 5: m.set32(node, write_value_list_bridge(m, val.nested_val)); break;
        default: m.set32(node, static_cast<uint32_t>(val.int_val)); break;
        }
        if (i + 1 < values.size()) {
            uint32_t next = m.calloc(0xc);
            m.set32(node + 8, next);
            node = next;
        } else {
            m.set32(node + 8, 0);
        }
    }
    return head;
}

std::vector<ScriptValue> read_value_list_bridge(const WarsavMemory& m, uint32_t head, int depth = 0) {
    if (depth >= 16) return {};
    std::vector<ScriptValue> out;
    uint32_t p = head;
    int steps = 0;
    while (p != 0 && steps < 4096) {
        steps += 1;
        uint32_t v = m.u32(p), kind = m.u32(p + 4);
        if (kind == 0) out.push_back(ScriptValue::make_int(static_cast<int32_t>(v)));
        else if (kind == 1) out.push_back(ScriptValue::make_entities(read_list8_bridge(m, v)));
        else if (kind == 2) out.push_back(ScriptValue::make_op(static_cast<int32_t>(v)));
        else if (kind == 4) out.push_back(ScriptValue::make_cell(m.i16(v), m.i16(v + 2)));
        else if (kind == 5) {
            ScriptValue sv; sv.kind = 5; sv.nested_val = read_value_list_bridge(m, v, depth + 1);
            out.push_back(std::move(sv));
        } else {
            out.push_back(ScriptValue::make_int(static_cast<int32_t>(v)));
        }
        p = m.u32(p + 8);
    }
    return out;
}

} // namespace

WarsavMemory MovementWorld::warsav_image(const WarsavMemory& base) const {
    WarsavMemory m = base;
    m.set_bytes(0x8ee690, warsav_state.title_8ee690);
    m.set_bytes(0x8ee3f0, warsav_state.description_8ee3f0);
    m.set32(0x4bb53c, warsav_state.scenario_4bb53c);
    m.set32(0x4bb538, warsav_state.scenario_4bb538);
    m.set_bytes(0x4bb508, warsav_state.stance_4bb508);
    m.set_bytes(0x4bb528, warsav_state.production_4bb528);
    m.set_bytes(0x4bb500, warsav_state.type_4bb500);
    m.set_bytes(0x4bb560, warsav_state.scenario_4bb560);
    m.set_bytes(0x4bb580, warsav_state.scenario_4bb580);
    m.set_bytes(0x4bb5a0, warsav_state.scenario_4bb5a0);
    m.set_bytes(0x4bb540, warsav_state.scenario_4bb540);

    const auto& raw = entities.raw_bytes();
    m.set_bytes(0x5c8d60, raw.data(), std::min<size_t>(raw.size(), 0x140000));
    if (raw.size() < 0x140000) m.zero(0x5c8d60u + static_cast<uint32_t>(raw.size()), 0x140000u - raw.size());

    for (int32_t id = 1; id < 2048; ++id) {
        uint32_t e_addr = Warsav::E(static_cast<uint32_t>(id));
        auto pit = paths.find(id);
        if (pit != paths.end() && !pit->second.empty()) {
            const auto& path = pit->second;
            uint32_t head = m.calloc(8), node = head;
            for (size_t idx = 0; idx < path.size(); ++idx) {
                m.set16(node, static_cast<uint16_t>(static_cast<int16_t>(path[idx].x)));
                m.set16(node + 2, static_cast<uint16_t>(static_cast<int16_t>(path[idx].y)));
                if (idx + 1 < path.size()) {
                    uint32_t next = m.calloc(8);
                    m.set32(node + 4, next);
                    node = next;
                } else {
                    m.set32(node + 4, 0);
                }
            }
            m.set32(e_addr + 0xd6, head);
            m.set32(e_addr + 0xda, node);
        } else {
            m.set32(e_addr + 0xd6, 0);
            m.set32(e_addr + 0xda, 0);
        }
        auto ucp = unit_callback_payloads.find(id);
        m.set32(e_addr + 0xaa, (ucp != unit_callback_payloads.end() && !ucp->second.empty())
            ? write_value_list_bridge(m, ucp->second) : 0);
        auto et = entity_teams.find(id);
        m.set32(e_addr + 0xb2, (et != entity_teams.end() && !et->second.empty())
            ? write_list8_bridge(m, et->second) : 0);
        auto sl = shared_unit_lists.find(id);
        m.set32(e_addr + 0xae, (sl != shared_unit_lists.end() && !sl->second.empty())
            ? write_list8_bridge(m, sl->second) : 0);
    }

    if (!pending_requests.requests.empty()) {
        uint32_t head = m.calloc(0x20), node = head;
        for (size_t idx = 0; idx < pending_requests.requests.size(); ++idx) {
            const auto& req = pending_requests.requests[idx];
            m.set32(node + 0x00, static_cast<uint32_t>(req.entity));
            m.set32(node + 0x04, static_cast<uint32_t>(req.start.x));
            m.set32(node + 0x08, static_cast<uint32_t>(req.start.y));
            m.set32(node + 0x0c, static_cast<uint32_t>(req.goal.x));
            m.set32(node + 0x10, static_cast<uint32_t>(req.goal.y));
            m.set32(node + 0x14, static_cast<uint32_t>(req.parameter));
            m.set32(node + 0x18, static_cast<uint32_t>(req.priority));
            if (idx + 1 < pending_requests.requests.size()) {
                uint32_t next = m.calloc(0x20);
                m.set32(node + 0x1c, next);
                node = next;
            } else {
                m.set32(node + 0x1c, 0);
            }
        }
        m.set32(0x562e64, head);
    } else {
        m.set32(0x562e64, 0);
    }

    m.zero(0x8ee310, 50 * 4);
    for (size_t slot = 0; slot < std::min<size_t>(50, teams.size()); ++slot) {
        if (!teams[slot].has_value()) continue;
        const auto& team = *teams[slot];
        uint32_t t = m.calloc(0x18);
        m.set32(t + 0x00, static_cast<uint32_t>(team.condition));
        m.set32(t + 0x04, static_cast<uint32_t>(team.action));
        m.set32(t + 0x08, write_value_list_bridge(m, team.payload));
        m.set32(t + 0x0c, write_list8_bridge(m, team.members));
        m.set8(t + 0x10, team.one_shot);
        m.set32(t + 0x14, static_cast<uint32_t>(team.deferred));
        m.set32(0x8ee310u + static_cast<uint32_t>(4 * slot), t);
    }

    for (int32_t c = 0; c < 0x4000; ++c) {
        uint32_t a = 0x72b190u + static_cast<uint32_t>(6 * c);
        m.set16(a, static_cast<uint16_t>(occupants[static_cast<size_t>(c)]));
        m.set32(a + 2, static_cast<uint32_t>(scenery(c)));
    }
    if (map.bytes().size() >= 8715) {
        m.set_bytes(0x5c6d50, map.bytes().data() + 523, 8715 - 523);
    }

    // Flat 12 player blocks (sides 1..12) directly from PlayerTable!
    for (int32_t side = 1; side < 13; ++side) {
        uint32_t p = 0x8ee0deu + static_cast<uint32_t>(0x6e2 * side);
        auto block = players.record(side);
        m.set_bytes(p, block.data(), block.size());
    }
    m.set32(0x8ee7b4, static_cast<uint32_t>(local_working_flag));
    m.set16(0x8ee7b8, static_cast<uint16_t>(static_cast<int16_t>(level_goal_cell.x)));
    m.set16(0x8ee7ba, static_cast<uint16_t>(static_cast<int16_t>(level_goal_cell.y)));
    if (campaign_latch_8eea6a != 0) m.set32(0x8eea6a, static_cast<uint32_t>(campaign_latch_8eea6a));
    if (campaign_latch_8eea6e != 0) m.set32(0x8eea6e, static_cast<uint32_t>(campaign_latch_8eea6e));

    for (size_t k = 0; k < 12; ++k) {
        uint32_t base_k = 0x579460u + static_cast<uint32_t>(k) * 0x6400u;
        m.set_bytes(base_k, warsav_state.computer_players_raw[k]);
        m.set32(base_k + 0x0000, static_cast<uint32_t>(computer_player_mode[k]));
        m.set32(base_k + 0x0004, static_cast<uint32_t>(computer_player_side[k]));
        m.set32(base_k + 0x0008, static_cast<uint32_t>(computer_player_flags[k]));
        m.set32(base_k + 0x320c, static_cast<uint32_t>(ai_attack_ready[k]));
        m.set32(base_k + 0x3210, static_cast<uint32_t>(ai_slot_mask[k]));
        m.set32(base_k + 0x3214, static_cast<uint32_t>(ai_tech_mask[k]));
        m.set32(base_k + 0x3218, static_cast<uint32_t>(ai_enhance_mask[k]));
        for (size_t idx = 0; idx < 12; ++idx) {
            if (ai_target_03[k][idx] != 0) m.set32(base_k + 0x3220u + static_cast<uint32_t>(4 * idx), static_cast<uint32_t>(ai_target_03[k][idx]));
        }
        for (size_t s = 0; s < 160; ++s) {
            uint32_t s_addr = base_k + 0x3254u + static_cast<uint32_t>(16 * s);
            m.set32(s_addr + 0x0, static_cast<uint32_t>(ai_slot_disabled[k][s]));
            m.set32(s_addr + 0x4, static_cast<uint32_t>(ai_slot_base_weight[k][s]));
            m.set32(s_addr + 0x8, static_cast<uint32_t>(ai_slot_bonus_weight[k][s]));
            m.set32(s_addr + 0xc, static_cast<uint32_t>(ai_slot_entities[k][s]));
        }
        for (const auto& [plan_idx, plan] : ai_build_plans[k]) {
            if (plan_idx < 0 || plan_idx >= 44) continue;
            uint32_t p_addr = base_k + 0x3e58u + static_cast<uint32_t>(153 * plan_idx);
            m.set32(p_addr + 0, static_cast<uint32_t>(plan.x));
            m.set32(p_addr + 4, static_cast<uint32_t>(plan.y));
            m.set8(p_addr + 8, plan.status);
            for (size_t g = 0; g < 36; ++g) {
                m.set32(p_addr + 9u + static_cast<uint32_t>(4 * g), static_cast<uint32_t>(plan.grid[g]));
            }
        }
        m.set32(base_k + 0x58c0, static_cast<uint32_t>(ai_attack_enabled[k]));
        m.set32(base_k + 0x58c4, static_cast<uint32_t>(ai_cyber_pending[k]));
        for (size_t idx = 0; idx < 12; ++idx) {
            if (ai_target_18[k][idx] != 0) m.set32(base_k + 0x58c8u + static_cast<uint32_t>(4 * idx), static_cast<uint32_t>(ai_target_18[k][idx]));
        }
    }

    m.zero(0x716080, 0xfa * 0x18);
    m.set32(0x4b7df0, static_cast<uint32_t>(status_entries.size()));
    for (size_t i = 0; i < status_entries.size() && i < 0xf9; ++i) {
        uint32_t a = 0x716098u + static_cast<uint32_t>(0x18 * i);
        m.set32(a, static_cast<uint32_t>(status_entries[i].entity));
        m.set32(a + 8, static_cast<uint32_t>(status_entries[i].timer));
        m.set32(a + 0xc, static_cast<uint32_t>(status_entries[i].copy));
        m.set32(a + 0x10, static_cast<uint32_t>(status_entries[i].kind));
    }

    m.set_bytes(0x8c5440, wall_maps.defensive);
    m.set_bytes(0x8bd440, wall_maps.offensive);
    m.set_bytes(0x8b9440, wall_maps.type1f);
    m.set_bytes(0x8c9440, wall_maps.type20);
    m.set_bytes(0x8c1440, wall_maps.ruin_walls);
    m.set_bytes(0x8b5440, wall_maps.paths_bitmap);
    m.set_bytes(0x4eb070, terrain_map_4eb070.data(), 0x400);
    m.set_bytes(0x4df190, warsav_state.explored_mask_4df190);
    m.set_bytes(0x4e5b80, warsav_state.thing_map_4e5b80);
    m.set_bytes(0x560e50, warsav_state.thing_map_560e50);
    m.set_bytes(0x4ea230, warsav_state.thing_map_4ea230);

    for (size_t i = 0; i < visibility.words.size(); ++i) {
        m.set32(0x4df390u + static_cast<uint32_t>(4 * i), visibility.words[i]);
    }
    m.set_bytes(0x4f3080, warsav_state.trigger_records_4f3080);

    for (auto [addr, cnt] : kHallSavedRegions) {
        m.set_bytes(addr, hall_memory.bytes(addr, cnt));
    }
    m.set_bytes(0x8b0a30, hero_roster_8b0a30);
    m.set_bytes(0x74d3e0, hero_cargo_74d3e0);
    m.set8(0x4c5588, leader_type_4c5588);

    m.set_bytes(0x8ee670, restricted_race1);
    m.set_bytes(0x8ee550, restricted_race2);
    m.set_bytes(0x8ee6f0, restricted_race3);
    m.set_bytes(0x8ee600, restricted_race4);
    m.set8(0x8ee730, warsav_state.tail_8ee730);
    m.set8(0x8ee66c, warsav_state.tail_8ee66c);
    m.set8(0x8ee52c, warsav_state.tail_8ee52c);
    m.set8(0x8ee731, warsav_state.tail_8ee731);

    m.zero(0x4cf0d8, 500 * 4);
    for (size_t k = 0; k < 500; ++k) {
        const auto& nodes = warsav_state.slots_49da10[k];
        if (nodes.empty()) continue;
        uint32_t head = m.calloc(0x14), node = head;
        for (size_t idx = 0; idx < nodes.size(); ++idx) {
            m.set_bytes(node, nodes[idx].data(), 0x10);
            if (idx + 1 < nodes.size()) {
                uint32_t next = m.calloc(0x14);
                m.set32(node + 0x10, next);
                node = next;
            } else {
                m.set32(node + 0x10, 0);
            }
        }
        m.set32(0x4cf0d8u + static_cast<uint32_t>(4 * k), head);
    }

    m.set_bytes(0x8ea660, warsav_state.session_slots_8ea660);
    for (size_t s = 1; s <= 8; ++s) {
        if (session_slot_flags_8ea652[s] != 0) m.set8(0x8ea652u + static_cast<uint32_t>(14 * s), session_slot_flags_8ea652[s]);
    }
    for (size_t s = 1; s < 5; ++s) {
        if (session_factions[s] != 0) m.set8(0x8ea65bu + static_cast<uint32_t>(14 * s), session_factions[s]);
        if (participant_ids[s] != 0) m.set32(0x8ea66au + static_cast<uint32_t>(14 * (s - 1)), static_cast<uint32_t>(participant_ids[s]));
    }
    for (size_t s = 0; s < 4; ++s) {
        if (network_slot_ticks_8ea665[s] != 0) m.set32(0x8ea665u + static_cast<uint32_t>(14 * s), network_slot_ticks_8ea665[s]);
    }
    m.set32(0x8ea6d4, network_min_tick_8ea6d4);

    m.set_bytes(0x4cd1a0, warsav_state.package_4cd1a0);
    m.set32(0x5c44bc, warsav_state.frame_counter_5c44bc);
    m.set32(0x4dc71c, warsav_state.value_4dc71c);
    m.set32(0x4c6154, hall_frame_deadline_4c6154);
    m.set8(0x72b184, warsav_state.scroll_y_72b184);
    m.set8(0x72b180, warsav_state.scroll_x_72b180);
    m.set8(0x743314, static_cast<uint8_t>(camera_cell.x));
    m.set8(0x743318, static_cast<uint8_t>(camera_cell.y));
    m.set32(0x4b7a70, static_cast<uint32_t>(local_player));
    int32_t lp = std::clamp<int32_t>(local_player, 0, 12);
    int32_t f_val = player_i32(lp, 0x2a);
    m.set8(0x4b7a78, static_cast<uint8_t>(f_val != 0 ? f_val : warsav_state.local_faction_4b7a78));
    m.set32(0x4b3034, static_cast<uint32_t>(mission_index));
    m.set32(0x4b3038, static_cast<uint32_t>(session_mode));
    m.set_bytes(0x4c8930, warsav_state.table_4c8930);
    m.set32(0x4bc38c, warsav_state.value_4bc38c);
    m.set32(0x4c6124, static_cast<uint32_t>(command_bar.display_offset));
    m.set16(0x4c6128, static_cast<uint16_t>(command_bar.display_count));
    m.set_bytes(0x5c4460, command_bar.display_entries.data(), 0x5a);
    m.set8(0x7177f0, warsav_state.byte_7177f0);
    m.set8(0x729174, warsav_state.byte_729174);
    m.set8(0x4c6158, static_cast<uint8_t>(command_bar.targeting_placement));
    m.set16(0x708d60, static_cast<uint16_t>(command_bar.placement_type));
    m.set16(0x74338d, static_cast<uint16_t>(command_bar.placement_preview_color));
    m.set32(0x4c67c8, warsav_state.value_4c67c8);
    m.set32(0x4c88fc, static_cast<uint32_t>(list_overlay_records.size()));
    for (size_t i = 0; i < 12; ++i) m.set32(0x573850u + static_cast<uint32_t>(4 * i), static_cast<uint32_t>(roll_index_573850[i]));
    m.set32(0x4c8b34, static_cast<uint32_t>(list_overlay_mode));
    m.set32(0x4c6d3c, static_cast<uint32_t>(dword_4c6d3c));
    m.set32(0x4c60f8, warsav_state.value_4c60f8);
    m.set32(0x5c8d50, warsav_state.value_5c8d50);
    m.set16(0x4cf0c4, static_cast<uint16_t>(ionic_brakus_head));
    m.set16(0x4c60fc, static_cast<uint16_t>(live_entity_head));
    for (size_t g = 0; g < 10; ++g) {
        for (size_t s = 0; s < 18; ++s) {
            m.set16(0x4c3020u + static_cast<uint32_t>(2 * (18 * g + s)), static_cast<uint16_t>(hotkey_groups[g][s]));
        }
    }
    m.set32(0x4c5e80, hud_random_seed_base);
    m.set32(0x8ea6e0, hud_random_clock);
    m.set8(0x4c6d34, warsav_state.byte_4c6d34);
    m.set8(0x4d0aec, wall_sprite_option);
    m.set8(0x4c5cec, tutorial_mode ? 1 : 0);
    m.set32(0x575444, static_cast<uint32_t>(save_kind));
    m.set_bytes(0x4d0400, warsav_state.ldp_4d0400);
    m.set_bytes(0x4d04c8, warsav_state.sdp_4d04c8);
    m.set32(0x4e5980, warsav_state.end_marker_4e5980);
    m.set8(0x4cfd7c, warsav_state.byte_4cfd7c);
    m.set32(0x4c61a8, static_cast<uint32_t>(width));
    m.set32(0x4c61ac, static_cast<uint32_t>(height));
    m.set32(0x4e9e20, warsav_state.start_marker_4e9e20);

    m.set8(0x4b3040, mission_branch_4b3040);
    m.set8(0x4b3044, mission_flag_4b3044);
    for (uint32_t i = 0; i < 4; ++i) m.set8(0x4c5cf0 + i, warsav_state.campaign_bytes_4c5cf0[i]);
    m.set8(0x4c5e9c, static_cast<uint8_t>(scenario_byte_4c5e9c));
    m.set8(0x4c5ea4, static_cast<uint8_t>(kill_tally_4c5ea4));
    m.set8(0x4bbd7c, alternate_resource_rules ? 1 : 0);
    m.set8(0x8cd440, scenario_byte_8cd440);
    m.set8(0x4c5eac, static_cast<uint8_t>(overlord_gate_4c5eac));
    m.set_bytes(0x575128, warsav_state.extra_tail_575128);
    return m;
}

void MovementWorld::apply_warsav(const WarsavMemory& m, const WarsavLoadOutcome& outcome, bool run_restore) {
    auto copy_arr = [&](auto& arr, uint32_t addr) {
        auto b = m.bytes(addr, arr.size());
        std::memcpy(arr.data(), b.data(), arr.size());
    };
    copy_arr(warsav_state.title_8ee690, 0x8ee690);
    copy_arr(warsav_state.description_8ee3f0, 0x8ee3f0);
    warsav_state.scenario_4bb53c = m.u32(0x4bb53c);
    warsav_state.scenario_4bb538 = m.u32(0x4bb538);
    copy_arr(warsav_state.stance_4bb508, 0x4bb508);
    copy_arr(warsav_state.production_4bb528, 0x4bb528);
    copy_arr(warsav_state.type_4bb500, 0x4bb500);
    copy_arr(warsav_state.scenario_4bb560, 0x4bb560);
    copy_arr(warsav_state.scenario_4bb580, 0x4bb580);
    copy_arr(warsav_state.scenario_4bb5a0, 0x4bb5a0);
    copy_arr(warsav_state.scenario_4bb540, 0x4bb540);

    entities.restore_bytes(m.bytes(0x5c8d60, 0x140000));

    paths.clear();
    unit_callback_payloads.clear();
    entity_teams.clear();
    shared_unit_lists.clear();
    for (int32_t id = 1; id < 2048; ++id) {
        uint32_t e_addr = Warsav::E(static_cast<uint32_t>(id));
        uint32_t cat = m.u32(e_addr + 4);
        if ((cat == 1 || cat == 2) && m.u32(e_addr + 0xd6) != 0) {
            std::vector<Cell> cells;
            uint32_t p = m.u32(e_addr + 0xd6);
            int steps = 0;
            while (p != 0 && steps < 4096) {
                steps += 1;
                cells.emplace_back(m.i16(p), m.i16(p + 2));
                p = m.u32(p + 4);
            }
            if (!cells.empty()) paths[id] = std::move(cells);
        }
        if (uint32_t aa = m.u32(e_addr + 0xaa); aa != 0) {
            auto list = read_value_list_bridge(m, aa);
            if (!list.empty()) unit_callback_payloads[id] = std::move(list);
        }
        if (uint32_t b2 = m.u32(e_addr + 0xb2); b2 != 0) {
            auto list = read_list8_bridge(m, b2);
            if (!list.empty()) entity_teams[id] = std::move(list);
        }
        if (uint32_t ae = m.u32(e_addr + 0xae); ae != 0) {
            auto list = read_list8_bridge(m, ae);
            if (!list.empty()) shared_unit_lists[id] = std::move(list);
        }
    }

    pending_requests = PathQueue{};
    teams.assign(50, std::nullopt);
    for (size_t slot = 0; slot < 50; ++slot) {
        uint32_t t = m.u32(0x8ee310u + static_cast<uint32_t>(4 * slot));
        if (t == 0) continue;
        teams[slot] = ScriptTeam{
            m.i32(t + 0x00), m.i32(t + 0x04),
            read_value_list_bridge(m, m.u32(t + 0x08)),
            read_list8_bridge(m, m.u32(t + 0x0c)),
            m.u8(t + 0x10), m.i32(t + 0x14)
        };
    }

    scenery_changes.clear();
    for (int32_t c = 0; c < 0x4000; ++c) {
        uint32_t a = 0x72b190u + static_cast<uint32_t>(6 * c);
        occupants[static_cast<size_t>(c)] = static_cast<int32_t>(m.u16(a));
        int32_t sc = m.i32(a + 2);
        if (sc != map.scenery(c)) scenery_changes[c] = sc;
    }

    for (int32_t side = 1; side < 13; ++side) {
        uint32_t p = 0x8ee0deu + static_cast<uint32_t>(0x6e2 * side);
        auto b = m.bytes(p, 0x6e2);
        auto block = players.record(side);
        std::memcpy(block.data(), b.data(), 0x6e2);
    }
    local_working_flag = m.i32(0x8ee7b4);
    level_goal_cell = Cell{m.i16(0x8ee7b8), m.i16(0x8ee7ba)};
    campaign_latch_8eea6a = m.i32(0x8eea6a);
    campaign_latch_8eea6e = m.i32(0x8eea6e);

    for (size_t k = 0; k < 12; ++k) {
        uint32_t base_k = 0x579460u + static_cast<uint32_t>(k) * 0x6400u;
        warsav_state.computer_players_raw[k] = m.bytes(base_k, 0x6400);
        computer_player_mode[k] = m.i32(base_k + 0x0000);
        computer_player_side[k] = m.i32(base_k + 0x0004);
        computer_player_flags[k] = m.i32(base_k + 0x0008);
        ai_attack_ready[k] = m.i32(base_k + 0x320c);
        ai_slot_mask[k] = m.i32(base_k + 0x3210);
        ai_tech_mask[k] = m.i32(base_k + 0x3214);
        ai_enhance_mask[k] = m.i32(base_k + 0x3218);
        ai_target_03[k].fill(0);
        for (size_t idx = 0; idx < 12; ++idx) ai_target_03[k][idx] = m.i32(base_k + 0x3220u + static_cast<uint32_t>(4 * idx));
        for (size_t s = 0; s < 160; ++s) {
            uint32_t s_addr = base_k + 0x3254u + static_cast<uint32_t>(16 * s);
            ai_slot_disabled[k][s] = m.i32(s_addr + 0x0);
            ai_slot_base_weight[k][s] = m.i32(s_addr + 0x4);
            ai_slot_bonus_weight[k][s] = m.i32(s_addr + 0x8);
            ai_slot_entities[k][s] = m.i32(s_addr + 0xc);
        }
        ai_build_plans[k].clear();
        for (int32_t plan_idx = 0; plan_idx < 44; ++plan_idx) {
            uint32_t p_addr = base_k + 0x3e58u + static_cast<uint32_t>(153 * plan_idx);
            int32_t px = m.i32(p_addr + 0), py = m.i32(p_addr + 4);
            uint8_t st = m.u8(p_addr + 8);
            std::array<int32_t, 36> grid{};
            bool any_nz = (px != 0 || py != 0 || st != 0);
            for (size_t g = 0; g < 36; ++g) {
                int32_t gv = m.i32(p_addr + 9u + static_cast<uint32_t>(4 * g));
                grid[g] = gv;
                if (gv != 0) any_nz = true;
            }
            if (any_nz) ai_build_plans[k][plan_idx] = AIBuildPlan{px, py, st, grid};
        }
        ai_attack_enabled[k] = m.i32(base_k + 0x58c0);
        ai_cyber_pending[k] = m.i32(base_k + 0x58c4);
        ai_target_18[k].fill(0);
        for (size_t idx = 0; idx < 12; ++idx) ai_target_18[k][idx] = m.i32(base_k + 0x58c8u + static_cast<uint32_t>(4 * idx));
    }

    size_t status_count = std::min<size_t>(0xf9, m.u32(0x4b7df0));
    status_entries.clear();
    status_entries.reserve(status_count);
    for (size_t i = 0; i < status_count; ++i) {
        uint32_t a = 0x716098u + static_cast<uint32_t>(0x18 * i);
        StatusEntry row(m.i32(a), m.i32(a + 0x10), m.i32(a + 8));
        row.copy = m.i32(a + 0xc);
        status_entries.push_back(row);
    }

    copy_arr(wall_maps.defensive, 0x8c5440);
    copy_arr(wall_maps.offensive, 0x8bd440);
    copy_arr(wall_maps.type1f, 0x8b9440);
    copy_arr(wall_maps.type20, 0x8c9440);
    copy_arr(wall_maps.ruin_walls, 0x8c1440);
    copy_arr(wall_maps.paths_bitmap, 0x8b5440);
    copy_arr(terrain_map_4eb070, 0x4eb070);
    copy_arr(warsav_state.explored_mask_4df190, 0x4df190);
    copy_arr(warsav_state.thing_map_4e5b80, 0x4e5b80);
    copy_arr(warsav_state.thing_map_560e50, 0x560e50);
    copy_arr(warsav_state.thing_map_4ea230, 0x4ea230);

    std::vector<uint32_t> vis_words(visibility.words.begin(), visibility.words.end());
    for (size_t i = 0; i < std::min<size_t>(0x100, vis_words.size()); ++i) {
        vis_words[i] = m.u32(0x4df390u + static_cast<uint32_t>(4 * i));
    }
    visibility.restore_words(vis_words);
    warsav_state.trigger_records_4f3080 = m.bytes(0x4f3080, 200 * 0x732);

    for (auto [addr, cnt] : kHallSavedRegions) hall_memory.set_bytes(addr, m.bytes(addr, cnt));
    copy_arr(hero_roster_8b0a30, 0x8b0a30);
    copy_arr(hero_cargo_74d3e0, 0x74d3e0);
    leader_type_4c5588 = m.u8(0x4c5588);

    restricted_race1 = m.bytes(0x8ee670, 0x1b);
    restricted_race2 = m.bytes(0x8ee550, 0x1b);
    restricted_race3 = m.bytes(0x8ee6f0, 0x18);
    restricted_race4 = m.bytes(0x8ee600, 0x19);
    warsav_state.tail_8ee730 = m.u8(0x8ee730);
    warsav_state.tail_8ee66c = m.u8(0x8ee66c);
    warsav_state.tail_8ee52c = m.u8(0x8ee52c);
    warsav_state.tail_8ee731 = m.u8(0x8ee731);

    for (size_t k = 0; k < 500; ++k) {
        warsav_state.slots_49da10[k].clear();
        uint32_t p = m.u32(0x4cf0d8u + static_cast<uint32_t>(4 * k));
        int steps = 0;
        while (p != 0 && steps < 4096) {
            steps += 1;
            std::array<uint8_t, 0x10> node_bytes{};
            auto b = m.bytes(p, 0x10);
            std::memcpy(node_bytes.data(), b.data(), 0x10);
            warsav_state.slots_49da10[k].push_back(node_bytes);
            p = m.u32(p + 0x10);
        }
    }

    copy_arr(warsav_state.session_slots_8ea660, 0x8ea660);
    for (size_t s = 1; s <= 8; ++s) session_slot_flags_8ea652[s] = m.u8(0x8ea652u + static_cast<uint32_t>(14 * s));
    for (size_t s = 1; s < 5; ++s) {
        session_factions[s] = m.u8(0x8ea65bu + static_cast<uint32_t>(14 * s));
        participant_ids[s] = m.i32(0x8ea66au + static_cast<uint32_t>(14 * (s - 1)));
    }
    for (size_t s = 0; s < 4; ++s) network_slot_ticks_8ea665[s] = m.u32(0x8ea665u + static_cast<uint32_t>(14 * s));
    network_min_tick_8ea6d4 = m.u32(0x8ea6d4);

    warsav_state.package_4cd1a0 = m.bytes(0x4cd1a0, 0x438 * 4);
    warsav_state.frame_counter_5c44bc = m.u32(0x5c44bc);
    warsav_state.value_4dc71c = m.u32(0x4dc71c);
    hall_frame_deadline_4c6154 = m.u32(0x4c6154);
    warsav_state.scroll_y_72b184 = m.u8(0x72b184);
    warsav_state.scroll_x_72b180 = m.u8(0x72b180);
    camera_cell = Cell{static_cast<int32_t>(m.u8(0x743314)), static_cast<int32_t>(m.u8(0x743318))};
    local_player = static_cast<int32_t>(m.u8(0x4b7a70));
    warsav_state.local_faction_4b7a78 = m.u8(0x4b7a78);
    mission_index = m.i32(0x4b3034);
    session_mode = m.i32(0x4b3038);
    copy_arr(warsav_state.table_4c8930, 0x4c8930);
    warsav_state.value_4bc38c = m.u32(0x4bc38c);
    command_bar.display_offset = m.i32(0x4c6124);
    command_bar.display_count = static_cast<int32_t>(m.u16(0x4c6128));
    copy_arr(command_bar.display_entries, 0x5c4460);
    warsav_state.byte_7177f0 = m.u8(0x7177f0);
    warsav_state.byte_729174 = m.u8(0x729174);
    command_bar.targeting_placement = static_cast<int32_t>(m.u8(0x4c6158));
    command_bar.placement_type = static_cast<uint8_t>(m.u16(0x708d60));
    command_bar.placement_preview_color = static_cast<uint8_t>(m.u16(0x74338d));
    warsav_state.value_4c67c8 = m.u32(0x4c67c8);
    for (size_t i = 0; i < 12; ++i) roll_index_573850[i] = m.i32(0x573850u + static_cast<uint32_t>(4 * i));
    list_overlay_mode = m.i32(0x4c8b34);
    warsav_state.value_4c60f8 = m.u32(0x4c60f8);
    warsav_state.value_5c8d50 = m.u32(0x5c8d50);
    ionic_brakus_head = static_cast<int32_t>(m.u16(0x4cf0c4));
    live_entity_head = static_cast<int32_t>(m.u16(0x4c60fc));
    for (size_t g = 0; g < 10; ++g) {
        for (size_t s = 0; s < 18; ++s) {
            hotkey_groups[g][s] = m.i16(0x4c3020u + static_cast<uint32_t>(2 * (18 * g + s)));
        }
    }
    hud_random_seed_base = m.u32(0x4c5e80);
    hud_random_clock = m.u32(0x8ea6e0);
    warsav_state.byte_4c6d34 = m.u8(0x4c6d34);
    wall_sprite_option = m.u8(0x4d0aec);
    tutorial_mode = m.u8(0x4c5cec) != 0;
    save_kind = m.i32(0x575444);
    copy_arr(warsav_state.ldp_4d0400, 0x4d0400);
    copy_arr(warsav_state.sdp_4d04c8, 0x4d04c8);
    warsav_state.end_marker_4e5980 = m.u32(0x4e5980);
    warsav_state.byte_4cfd7c = m.u8(0x4cfd7c);
    warsav_state.start_marker_4e9e20 = m.u32(0x4e9e20);

    mission_branch_4b3040 = m.u8(0x4b3040);
    mission_flag_4b3044 = m.u8(0x4b3044);
    for (uint32_t i = 0; i < 4; ++i) warsav_state.campaign_bytes_4c5cf0[i] = m.u8(0x4c5cf0 + i);
    scenario_byte_4c5e9c = static_cast<int32_t>(m.u8(0x4c5e9c));
    kill_tally_4c5ea4 = static_cast<int32_t>(m.u8(0x4c5ea4));
    alternate_resource_rules = m.u32(0x4bbd7c) != 0;
    scenario_byte_8cd440 = m.u8(0x8cd440);
    overlord_gate_4c5eac = m.i32(0x4c5eac);
    copy_arr(warsav_state.extra_tail_575128, 0x575128);

    if (outcome.minimap.size() == 0x4000) warsav_state.last_minimap = outcome.minimap;
    movement_rng = CRand(outcome.seed);

    if (run_restore && save_kind != 0) {
        restore_world_47fd40();
        restore_sprite_bases_47f900();
    }
    if (run_restore) {
        build_passability_bitmaps();
        build_region_map();
    }
    int32_t p1f = player_i32(1, 0x2a);
    if (session_mode == 0 && p1f >= 1 && p1f <= 4) {
        campaign_faction = p1f;
        campaign_mission = mission_index;
        death_script = campaign_death_script(campaign_faction, campaign_mission);
    }
}

std::vector<uint8_t> MovementWorld::save_warsav(const std::optional<std::vector<uint8_t>>& minimap) const {
    WarsavMemory mem = warsav_image(warsav_executable_base(tables.executable));
    const auto& mini = (minimap.has_value() && minimap->size() == 0x4000) ? *minimap : warsav_state.last_minimap;
    return Warsav::save(mem, mini);
}

std::optional<std::pair<MovementWorld, WarsavLoadOutcome>> MovementWorld::load_warsav(
    const std::vector<uint8_t>& data, const Executable& exe, int32_t mode, bool run_restore) {
    auto map_opt = WarMap::parse(data);
    if (!map_opt.has_value()) return std::nullopt;
    WarsavMemory mem = warsav_executable_base(exe);
    auto outcome = Warsav::load(data, mem);
    if (!outcome.ok || outcome.header_failed) return std::nullopt;
    Warsav::finish_load(mem, mode, false);
    MovementWorld world(*map_opt, exe);
    world.apply_warsav(mem, outcome, run_restore);
    return std::make_pair(std::move(world), std::move(outcome));
}

// ===== LoadRestore =====

void MovementWorld::restore_world_47fd40() {
    int32_t tiles_wide = width / 4, tiles_high = height / 4;
    selection.portrait = 0;
    selection.head = 0;
    live_entity_head = 0;
    command_bar.previous_panel = 7;
    for (auto& s : shots) {
        s.cls = 0; s.x = 0; s.y = 0; s.end_x = 0; s.end_y = 0;
        s.kind = 0; s.facing = 0; s.shooter = 0; s.target = 0; s.anim = 0;
    }
    entities.ensure_record(2047);
    int32_t previous = 0;
    for (int32_t id = 1; id < 2048; ++id) {
        int32_t category = entities.category(id);
        if (live_entity_head == 0) {
            if (category != 0) { live_entity_head = id; previous = id; }
        } else if (category != 0 &&
                   ((entities.flags(id) & 0x20) != 0 || (entities.x(id) < width && entities.y(id) < height))) {
            entities.set_int32(id, 0x96, 0);
            entities.set_int32(id, 0x92, 0);
            entities.set_int32(previous, 0x96, id);
            entities.set_int32(id, 0x92, previous);
            entities.set_int32(id, 0x96, 0);
            previous = id;
        }
        if (category == 1 && entities.type(id) == 0x18) {
            int32_t v = entities.int32(id, 0x1e8);
            if (v >= 0 && v < 2048 && entities.category(v) == 1 && entities.type(v) == 0x13) {
                entities.set_int32(v, 0x4a, entities.int32(id, 0x4a));
            } else if (v < 0 || v >= 2048) {
                diagnostics.emplace_back(0x47fe4d, id);
            }
        }
        set_flag(id, 0x56, 1, false);
        entities.set_int32(id, 0x86, 0);
        entities.set_int32(id, 0x82, 0);
        bool active = true;
        int32_t owner = entities.int32(id, 0x4a);
        if (session_mode == 1 && owner != local_player) {
            active = (owner >= 1 && owner <= 8)
                ? (session_slot_flags_8ea652[static_cast<size_t>(owner)] == 1 && network_game_active)
                : network_game_active;
        }
        if (active) set_flag(id, 0x56, static_cast<int32_t>(0x80000000u), true);
    }
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) occupants[static_cast<size_t>(y * 128 + x)] = 0;
    }
    int32_t e = live_entity_head, steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        for (int32_t k = 0; k < 4; ++k) entities.set_int32(e, 0x1ee + 4 * k, 0);
        e = entities.int32(e, 0x96);
    }
    live_entity_count_4cf954 = 0;
    e = live_entity_head; steps = 0;
    while (e != 0 && steps < 2048) {
        steps += 1;
        int32_t category = entities.category(e), x = entities.x(e), y = entities.y(e);
        auto block = [&]() {
            insert_occupant(e, x, y); insert_occupant(e, x + 1, y);
            insert_occupant(e, x, y + 1); insert_occupant(e, x + 1, y + 1);
        };
        if ((entities.flags(e) & 0x20) != 0) {
            if (category == 7 && entities.type(2047) == 0xb) delete_entity(e);
        } else {
            switch (category) {
            case 1: case 2:
                if (tables.unit_class(entities.type(e)) != 1 && entities.int32(e, 0x4a) < 0x5a) block();
                else insert_occupant(e, x, y);
                break;
            case 3: place_building_492580(e, x, y); break;
            case 4: case 5: block(); break;
            case 7:
                if (entities.type(e) == 0xb) {
                    auto [carrier, slot] = item_holder(e);
                    if (carrier > 0) delete_held_item(e, carrier, slot);
                    else delete_entity(e);
                } else {
                    insert_occupant(e, x, y);
                }
                break;
            case 6: case 8: insert_occupant(e, x, y); break;
            default: break;
            }
        }
        e = entities.int32(e, 0x96);
        live_entity_count_4cf954 += 1;
    }
    const auto& tiles = map.bytes();
    for (int32_t col = 0; col < std::max<int32_t>(0, tiles_wide); ++col) {
        for (int32_t row = 0; row < std::max<int32_t>(0, tiles_high); ++row) {
            size_t t = 523u + static_cast<size_t>(8 * col + 0x100 * row);
            if (t + 4 > tiles.size()) continue;
            int32_t first = static_cast<int32_t>(tiles[t]) | (static_cast<int32_t>(tiles[t + 1]) << 8);
            int32_t second = static_cast<int32_t>(tiles[t + 2]) | (static_cast<int32_t>(tiles[t + 3]) << 8);
            if (second == 0 && first < 0x21) {
                terrain_map_4eb070[static_cast<size_t>(col + 0x80 * row)] = tables.executable.byte(0x4c5a20 + first);
            }
        }
    }
}

void MovementWorld::place_building_492580(int32_t e, int32_t x, int32_t y) {
    auto size = tables.building_size(entities.type(e));
    for (int32_t col = x; col < x + size.width; ++col) {
        for (int32_t row = y; row < y + size.height; ++row) insert_occupant(e, col, row);
    }
    for (int16_t c16 = static_cast<int16_t>(x); static_cast<int32_t>(c16) < x + size.width; c16 = static_cast<int16_t>(c16 + 1)) {
        for (int16_t r16 = static_cast<int16_t>(y); static_cast<int32_t>(r16) < y + size.height; r16 = static_cast<int16_t>(r16 + 1)) {
            refresh_cell(static_cast<int32_t>(c16), static_cast<int32_t>(r16));
        }
    }
}

void MovementWorld::restore_sprite_bases_47f900() {
    int32_t option = static_cast<int32_t>(wall_sprite_option);
    auto table = [&](int32_t a) -> int32_t { return tables.executable.int32(a + 4 * option); };
    int32_t limit = std::min<int32_t>(2048, static_cast<int32_t>(entities.count()));
    for (int32_t id = 0; id < limit; ++id) {
        int32_t type = entities.type(id), owner = entities.int32(id, 0x4a);
        std::optional<int32_t> sprite;
        switch (entities.category(id)) {
        case 1:
            loading_level = true;
            if (owner >= 0x5a && owner <= 0x63) sprite = static_cast<int32_t>(0x80010384u);
            else sprite = table(boarding_sprite(id, owner) != 0 ? 0x4c5f90 : 0x4c5f80) + type;
            loading_level = false;
            break;
        case 2:
            sprite = table(boarding_sprite(id, owner) != 0 ? 0x4c5f90 : 0x4c5f80) + type;
            break;
        case 3: {
            loading_level = true;
            int32_t base = table(boarding_sprite(id, owner) != 0 ? 0x4c5f88 : 0x4c5f78);
            loading_level = false;
            sprite = base + type;
            break;
        }
        case 4: sprite = static_cast<int32_t>(0x80010375u); break;
        case 5: sprite = static_cast<int32_t>(0x80010374u); break;
        case 6:
            if (type >= 0x10 && type <= 0x1c) sprite = static_cast<int32_t>(0x8001034eu);
            else if (type >= 0x1f && type <= 0x20) sprite = static_cast<int32_t>(static_cast<uint32_t>(option) + 0x80080006u);
            break;
        case 7: sprite = static_cast<int32_t>(0x8001034eu); break;
        default: break;
        }
        if (sprite.has_value()) entities.set_int32(id, 0x52, *sprite);
    }
}

} // namespace ww2
