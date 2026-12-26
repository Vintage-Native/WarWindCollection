#include "core/save.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace ww1 {
namespace {

struct Record {
    unsigned address, size, count;
    unsigned label = 0;
};

// 0x444dfc through 0x44512c in 0x448990 call order.
constexpr Record tables[] = {
    {0x4da4e0, 1, 8, 0x4b0a8c}, {0x4da4f0, 1, 8, 0x4b0a9c}, {0x4d5b78, 2, 9216, 0x4b0ab0}, {0x4f1f28, 2, 36864, 0x4b0ae4},
    {0x5044a0, 124, 2048, 0x4b0af0}, {0x4ea7a0, 120, 255, 0x4b0af8}, {0x503f28, 7, 200, 0x4b0b00}, {0x4e9800, 40, 100, 0x4b0b08},
    {0x5440f4, 4, 1, 0x4b0b20}, {0x4b3ae4, 4, 1, 0x4b0b0c}, {0x5425b8, 9, 750, 0x4b0b18}
};

// 0x446288. Both 0x446300 and 0x44631b pass the selection count address.
constexpr Record globals[] = {
    {0x5440f8, 257, 12, 0x4b0cd4}, {0x4b274c, 2, 1, 0x4b0cdc}, {0x4b274c, 2, 1, 0x4b0cec}, {0x4b2744, 4, 1, 0x4b0cf4},
    {0x5440e3, 1, 1, 0x4b0d00}, {0x5440e2, 1, 1, 0x4b0d0c}, {0x5440e5, 1, 1, 0x4b0d18}, {0x5440e4, 1, 1, 0x4b0d24},
    {0x4b342c, 1, 1, 0x4b0d30}, {0x4b342e, 1, 1, 0x4b0d3c}, {0x4b66e8, 4, 1, 0x4b0d48}, {0x4b66ec, 4, 1, 0x4b0d58},
    {0x4b6594, 10, 14, 0x4b0d68}, {0x4b6e98, 4, 1, 0x4b0d70}, {0x4b271c, 4, 1, 0x4b0d7c}, {0x4b2720, 2, 1, 0x4b0d84},
    {0x544016, 1, 90, 0x4b0d8c}, {0x5440de, 1, 1, 0x4b0d98}, {0x5440df, 1, 1, 0x4b0da4}, {0x4b2748, 1, 1, 0x4b0dac},
    {0x544070, 2, 1, 0x4b0db8}, {0x544072, 2, 1, 0x4b0dc4}, {0x4b33cc, 4, 1, 0x4b0dd4}, {0x5e14e0, 120, 8, 0x4b0de0},
    {0x5e18a0, 124, 8, 0x4b0df0}, {0x4b6f20, 4, 8, 0x4b0dfc}, {0x4b6f40, 4, 8, 0x4b0e08}, {0x4b6f60, 4, 1, 0x4b0e18},
    {0x5e0ca8, 124, 16, 0x4b0e2c}, {0x5e1468, 120, 1, 0x4b0e3c}, {0x5e1c80, 124, 1, 0x4b0e48}, {0x5e0bb0, 124, 2, 0x4b0e54},
    {0x4b6560, 4, 1, 0x4b0e60}, {0x57f1f0, 4, 12, 0x4b0e6c}, {0x4b66a0, 4, 1, 0x4b0e7c}, {0x4b6e84, 4, 1, 0x4b0e8c},
    {0x4b6e88, 4, 1, 0x4b0ea0}, {0x4b6f14, 4, 1, 0x4b0eb4}, {0x4b6f18, 4, 1, 0x4b0ec4}, {0x4b6f1c, 1, 1, 0x4b0ed4},
    {0x4b26cc, 4, 1, 0x4b0ee4}, {0x4b2768, 4, 1, 0x4b0ef4}, {0x4b4800, 2, 1, 0x4b0efc}, {0x4b26d0, 2, 1, 0x4b0f10},
    {0x4b99e0, 2, 180, 0x4b0f20}, {0x4b2650, 4, 1, 0x4b0f2c},
};

struct Writer {
    const Memory& m;
    const SaveWrite& write;
    const WriteError& error;
    std::vector<std::uint8_t> item;

    static std::array<std::uint8_t, 4> dword(unsigned value) {
        return {std::uint8_t(value), std::uint8_t(value >> 8),
                std::uint8_t(value >> 16), std::uint8_t(value >> 24)};
    }

    // 0x444b51 and 0x444b7b pass the source as %s, even for binary data.
    void metadata(unsigned size, unsigned count, unsigned address,
                  std::span<const std::uint8_t> local = {}) {
        const auto field = [&](unsigned value, unsigned format) {
            if (write(dword(value)) == 4) return;
            std::string text;
            if (address) {
                while (auto c = m.u8(address + text.size(), 0x444b51)) text.push_back(c);
            } else {
                const auto end = std::find(local.begin(), local.end(), 0);
                if (end == local.end()) throw Unmapped{0x41051c};
                text.assign(local.begin(), end);
            }
            error(format, 0, 0, text);
        };
        field(size, 0x4b09ac);
        field(count, 0x4b09cc);
    }

    // 0x444b28, EAX stream, EDX source, EBX size, ECX count, stack label, RET 4.
    void record(Record rec) {
        metadata(rec.size, rec.count, rec.address);
        item.resize(rec.size);
        for (unsigned offset = 0; offset < rec.size * rec.count; offset += rec.size) {
            for (unsigned i = 0; i < rec.size; ++i)
                item[i] = m.u8(rec.address + offset + i, 0x444b99);
            if (write(item) != rec.size) error(0x4b09ec, rec.label, offset, {});
        }
    }

    void local_record(std::span<const std::uint8_t> data, unsigned label) {
        metadata(unsigned(data.size()), 1, 0, data);
        if (write(data) != data.size()) error(0x4b09ec, label, 0, {});
    }

    void scalar(unsigned value, unsigned label) { local_record(dword(value), label); }

    unsigned length(unsigned head, unsigned next) const {
        unsigned count = 0;
        for (auto p = head; p; p = m.u32(p + next, 0x4453ba)) ++count;
        return count;
    }

    // 0x445364. A single zero terminates the combined unit and vehicle paths.
    void paths() {
        for (unsigned id = 1; id < 2048; ++id) {
            const auto thing = 0x5044a0 + 124 * id;
            const auto kind = m.u8(thing + 1, 0x44537f);
            if (kind != 2 && kind != 8 && kind != 3) continue;
            const auto slot = m.u16(thing + 2, 0x44539d);
            const auto head = m.u32(kind == 3 ? 0x4e9804 + 40 * slot : 0x4ea7a4 + 120 * slot, 0x4453ad);
            if (!head) continue;
            scalar(id, kind == 3 ? 0x4b0b60 : 0x4b0b2c);
            scalar(length(head, 8), kind == 3 ? 0x4b0b4c : 0x4b0b34);
            for (auto p = head; p; p = m.u32(p + 8, 0x445431)) record({p, 12, 1, kind == 3 ? 0x4b0b58u : 0x4b0b40u});
        }
        scalar(0, 0x4b0b68);
        // 0x4455a0 writes pending path requests separately.
        const auto head = m.u32(0x5e1dc0, 0x4455ac);
        scalar(length(head, 26), 0x4b0b70);
        for (auto p = head; p; p = m.u32(p + 26, 0x445605)) record({p, 30, 1, 0x4b0b94});
    }

    // 0x4457a4 / 0x445874 take EAX head, EDX stream, plain RET.
    void list(unsigned head, bool parameters) {
        const unsigned next = parameters ? 8 : 4;
        scalar(length(head, next), parameters ? 0x4b0c3c : 0x4b0c0c);
        for (auto p = head; p; p = m.u32(p + next, 0x4458d8)) {
            record({p, next + 4, 1, parameters ? 0x4b0c54u : 0x4b0c24u});
            if (!parameters) continue;
            // 0x445810 emits the pointed-to payload after the parameter node.
            const auto data = m.u32(p, 0x445820);
            switch (m.u32(p + 4, 0x445818)) {
            case 1: list(data, false); break;
            case 3: record({data, 8, 1, 0x4b0bd0}); break;
            case 4: record({data, 4, 1, 0x4b0bc4}); break;
            case 5: list(data, true); break;
            }
        }
    }

    void scripts() {
        // 0x4459fc and 0x445aec each scan all thing slots for each field.
        for (unsigned field : {45, 81, 49}) {
            for (unsigned id = 1; id < 2048; ++id) {
                const auto head = m.u32(0x5044a0 + 124 * id + field, 0x445a0d);
                if (!head) continue;
                scalar(id, field == 49 ? 0x4b0c7c : 0x4b0c6c);
                list(head, field == 45);
            }
            scalar(0, 0x4b0c6c);
        }
        // 0x445c18 uses a zero-based index and terminates with 50.
        for (unsigned index = 0; index < 50; ++index) {
            const auto trigger = m.u32(0x5e0ae0 + 4 * index, 0x445c2c);
            if (!trigger) continue;
            scalar(index, 0x4b0c88);
            record({trigger, 18, 1, 0x4b0c98});
            list(m.u32(trigger + 8, 0x445c72), true);
            list(m.u32(trigger + 12, 0x445c88), false);
        }
        scalar(50, 0x4b0c88);
    }
};

}  // namespace

std::vector<std::uint8_t> save_game(const Memory& m, std::span<const std::uint8_t> minimap) {
    std::vector<std::uint8_t> bytes;
    write_save(m, minimap, [&](std::span<const std::uint8_t> part) {
        bytes.insert(bytes.end(), part.begin(), part.end());
        return part.size();
    }, {});
    return bytes;
}

void write_save(const Memory& m, std::span<const std::uint8_t> minimap,
                const SaveWrite& write, const WriteError& error) {
    Writer out{m, write, error, {}};
    constexpr std::uint8_t signature[] = {'W', 'A', 'R', 'S', 'A', 'V'};
    if (write(signature) != 6) error(0x4b096c, 0, 0, {});
    if (write(Writer::dword(1)) != 4) error(0x4b098c, 0, 0, {});
    for (const auto& rec : tables) out.record(rec);
    out.record({0x542530, 4, 1, 0x4b0cc4});
    out.scalar(m.u32(0x4c29ec, 0x410988), 0x4b0ccc);
    for (const auto& rec : globals) out.record(rec);
    out.paths();
    out.scripts();
    out.record({0x4b66e4, 1, 1, 0x4b0ca8});
    // 0x445d5e writes thirteen independent records.
    for (unsigned i = 0; i < 13; ++i) out.record({0x580a80 + i * 0x7628, 0x7628, 1, 0x4b0cb4});
    out.record({0x61a150, 14, 8, 0x4b0f40});
    out.record({0x556410, 0x480, 1, 0x4b0f68});
    if (minimap.size() < 0x2400) throw Unmapped{0x44688f};
    out.local_record(minimap.first(0x2400), 0x4b0f78);
    out.record({0x4b2640, 2, 1, 0x4b0f4c});
    // 0x47b8a0 saves the bucket pointer even for empty chains.
    for (unsigned bucket = 0x4b9c1c; bucket < 0x4b9c1c + 500 * 4; bucket += 4) {
        out.record({bucket, 4, 1, 0x4b1890});
        for (auto p = m.u32(bucket, 0x47b8cf); p; p = m.u32(p + 16, 0x47b8f2))
            out.record({p, 20, 1, 0x4b18a0});
    }
    out.record({0x57f1b0, 4, 11, 0x4b0abc});
    out.record({0x4b48c4, 4, 1, 0x4b0acc});
    out.record({0x545190, 0x480, 1, 0x4b0f84});
    out.record({0x544d10, 0x480, 1, 0x4b0f90});
    out.record({0x545610, 0x480, 60, 0x4b0f9c});
    if (m.u32(0x4b66ec, 0x448aa8) == 1) throw Unmapped{0x488bc8};
    out.record({0x4b6564, 4, 12, 0x4b0f58});
}

namespace {
struct Reader {
    Memory& m;
    Heap& heap;
    std::span<const std::uint8_t> input;
    const std::function<void()>& pump;
    const SaveReport& report;

    std::span<const std::uint8_t> take(unsigned n, unsigned at) {
        if (n > input.size()) throw Unmapped{at};
        auto result = input.first(n);
        input = input.subspan(n);
        return result;
    }

    struct Header { unsigned size, count; };

    // 0x444bd4, same register order and RET 4 as the writer. Shorter
    // records advance by the destination stride at 0x444cb7.
    template<class Store>
    Header items(unsigned stride, unsigned limit, Store store, unsigned label, const Header* previous = nullptr) {
        const auto error = [&](unsigned format, unsigned at) {
            if (label) report(2, format, label, 0);
            throw Unmapped{at};
        };
        const auto word = [&](unsigned value, unsigned format, unsigned at) {
            const auto part = take(std::min<std::size_t>(input.size(), 4), at);
            for (unsigned i = 0; i < part.size(); ++i)
                value = (value & ~(255u << (8*i))) | (unsigned(part[i]) << (8*i));
            if (part.size() < 4) {
                if (!previous || !label) error(format, at);
                report(2, format, label, 0);
            }
            return value;
        };
        const auto size = word(previous ? previous->size : 0, 0x4b0a08, 0x444bf2);
        if (size > stride) error(0x4b0a24, 0x444c10);
        const auto count = word(previous ? previous->count : 0, 0x4b0a3c, 0x444c39);
        if (count > limit) error(0x4b0a58, 0x444c57);
        for (unsigned i = 0; i < count; ++i) {
            if (pump) pump();
            // 0x49abfb..0x49ac02 copies buffered bytes before 0x49ad52
            // returns the number of whole items. A zero size returns zero.
            const auto available = input.size() < size ? unsigned(input.size()) : size;
            const auto bytes = take(available, 0x444c98);
            for (unsigned j = 0; j < available; ++j) store(i * stride + j, bytes[j]);
            if (!size || available != size) {
                if (!label) throw Unmapped{0x444c98};
                report(2, 0x4b0a70, label, i * stride);
            }
        }
        return {size, count};
    }

    Header record(Record rec, const Header* previous = nullptr) {
        return items(rec.size, rec.count, [&](unsigned i, std::uint8_t v) {
            m.w8(rec.address + i, v, 0x444c98);
        }, rec.label, previous);
    }

    unsigned scalar(unsigned label, Header* previous = nullptr) {
        unsigned value = 0;
        const auto header = items(4, 1, [&](unsigned i, std::uint8_t v) {
            value |= unsigned(v) << (8 * i);
        }, label, previous);
        if (previous) *previous = header;
        return value;
    }

    unsigned allocate(unsigned bytes) {
        const auto result = calloc_41056c(m, heap, bytes);
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    }

    // Only the unread bytes enter the size/count comparisons. The guest
    // FILE slots share their high bytes. The local moves by one word
    // (0x1feef0 or 0x1feef4) with no change to any of these comparisons.
    static constexpr unsigned file_slot = 0x4ba592, local = 0x1feef0;

    // 0x4451ac replaces both pointers in the owning unit or vehicle.
    Header paths(unsigned release) {
        // 0x410bb7..0x410bc0 leaves the timer handle and priority.
        // The single-threaded timer uses the guest fixture's success handle.
        Header previous{1, 15};
        while (const auto id = scalar(0x4b0b2c, &previous)) {
            if (id >= 2048) throw Unmapped{0x4451df};
            const auto thing = 0x5044a0 + 124 * id;
            const auto kind = m.u8(thing + 1, 0x4451df);
            if (kind != 2 && kind != 8 && kind != 3) continue;
            const auto slot = m.u16(thing + 2, 0x44521a);
            if (slot >= (kind == 3 ? 100 : 255)) throw Unmapped{0x44521a};
            const auto owner = kind == 3 ? 0x4e9800 + 40 * slot : 0x4ea7a0 + 120 * slot;
            auto count = scalar(kind == 3 ? 0x4b0b4c : 0x4b0b34, &previous);
            auto p = allocate(12);
            m.w32(owner + 4, p, 0x445231);
            while (count) {
                // The pushes at 0x49a398 and 0x49a399 save the byte
                // count from 0x410570 and EDX from the previous read.
                const Header allocated{0, 12};
                previous = record({p, 12, 1, kind == 3 ? 0x4b0b58u : 0x4b0b40u}, &allocated);
                const auto next = --count ? allocate(12) : 0;
                m.w32(p + 8, next, 0x445267);
                if (next) p = next;
            }
            m.w32(owner + 8, p, 0x445281);
        }
        // 0x445547 allocates again at the loop head. The JNE at
        // 0x445558 skips the store to the queue head for nonzero counts.
        previous = {previous.count, local};
        Header next{local, release};
        for (auto count = scalar(0x4b0b70, &previous); count; --count) {
            const auto p = allocate(30);
            const Header allocated{0, 30};
            record({p, 30, 1, 0x4b0b84}, &allocated);
            // 0x4458e8 reuses the destination and saved EBP (remaining
            // requests at 0x445551, mouse release if the queue was empty).
            next = {p, count};
            if (count > 1) m.w32(p + 26, allocate(30), 0x44558a);
        }
        return next;
    }

    // 0x445618 and 0x44571c, EAX stream, plain RET. Discard the saved
    // next pointers and reconstruct payloads in stream order.
    unsigned list(bool parameters, Header& previous, unsigned depth = 0) {
        if (depth > 512) throw Unmapped{0x44571c};
        const unsigned next = parameters ? 8 : 4;
        unsigned head = 0, last = 0;
        unsigned count = scalar(parameters ? 0x4b0bdc : 0x4b0ba4, &previous);
        // 0x44563d / 0x445741 puts the remaining length in EDX on
        // the first allocation. Subsequent nodes reuse the last EDX.
        Header allocated{count, next + 4};
        for (; count; --count) {
            const auto p = allocate(next + 4);
            if (last) m.w32(last + next, p, 0x445690);
            else head = p;
            last = p;
            previous = record({p, next + 4, 1, parameters ? 0x4b0bf4u : 0x4b0bb4u}, &allocated);
            allocated.size = 0;
            m.w32(p + next, 0, 0x445671);
            if (!parameters) continue;
            // 0x4456a0, EAX parameter, EDX stream.
            const auto type = m.u32(p + 4, 0x4456a0);
            // 0x44577a passes the stream in EDX. A point or pair
            // performs another read, which returns with EDX zero.
            allocated.size = file_slot;
            if (type == 1 || type == 5) {
                // 0x4456b0 / 0x44570d put the nested length reader's
                // locals over the filters pushed at 0x4157ab and 0x4157b0
                // by the parent record's message pump (0x444c75).
                Header child{0x200, 0x200};
                const auto data = list(type == 5, child, depth + 1);
                m.w32(p, data, type == 1 ? 0x4456b5 : 0x445712);
            }
            if (type == 3 || type == 4) {
                const unsigned size = type == 3 ? 8 : 4;
                const auto payload = allocate(size);
                m.w32(p, payload, 0x4456cb);
                const Header data{file_slot, size};
                record({payload, size, 1, type == 3 ? 0x4b0bd0u : 0x4b0bc4u}, &data);
                allocated.size = 0;
            }
        }
        return head;
    }

    void scripts(Header previous, unsigned release) {
        for (unsigned field : {45, 81, 49}) {
            while (const auto id = scalar(field == 49 ? 0x4b0c7c : 0x4b0c6c, &previous)) {
                if (id >= 2048) throw Unmapped{0x44590f};
                Header first{previous.size, local + 8 + previous.size};
                m.w32(0x5044a0 + 124 * id + field, list(field == 45, first), 0x44590f);
                previous = {0, release};  // exhausted length and EBP
            }
        }
        previous = {0, 0x444c9d};  // last byte offset and fread return address
        for (;;) {
            const auto index = scalar(0x4b0c88, &previous);
            if (index == 50) break;
            if (index > 50) throw Unmapped{0x445ba3};
            const auto trigger = allocate(18);
            m.w32(0x5e0ae0 + 4 * index, trigger, 0x445ba3);
            const Header allocated{0, 18};
            const auto queue = record({trigger, 18, 1, 0x4b0c98}, &allocated);
            Header child{queue.size, trigger + queue.size};
            m.w32(trigger + 8, list(true, child), 0x445bd0);
            m.w32(trigger + 12, list(false, child), 0x445be4);
            previous = {0, 18}; // last length and EBP set at 0x445b99
        }
    }
};
}  // namespace

void load_game(Memory& m, Heap& heap, WatcomRand& rng, std::span<std::uint8_t> minimap,
               std::span<const std::uint8_t> stream, unsigned release, const std::function<void()>& pump,
               const SaveReport& report) {
    Reader in{m, heap, stream, pump, report};
    // 0x444a24 reuses the last twelve local bytes left by 0x415e04.
    // The EDX push at 0x44fed4 leaves 1 at +4. Any short signature
    // therefore ends with zero at +5, regardless of the earlier ESI.
    const auto signature = in.take(std::min<std::size_t>(6, in.input.size()), 0x444a3b);
    if (signature.size() < 6) report(2, 0x4b08c8, 0, 0);
    if (signature.size() < 6 || !std::equal(signature.begin(), signature.end(), "WARSAV"))
        report(1, 0x4b08f0, 0, 0);
    // The return address pushed at 0x415f0a occupies +8. A short
    // four-byte fread replaces only the available low bytes.
    unsigned version = 0x00415f0f;
    const auto part = in.take(std::min<std::size_t>(4, in.input.size()), 0x444a88);
    for (unsigned i = 0; i < part.size(); ++i)
        version = (version & ~(255u << (8*i))) | (unsigned(part[i]) << (8*i));
    if (part.size() < 4) report(2, 0x4b0910, 0, 0);
    if (version != 1) report(1, 0x4b0930, 0, 0);
    // 0x444a88 leaves zero remaining bytes and the EBP saved by 0x49ab5e.
    // 0x444dd6 and 0x444df1 share both words. 0x444e3c pushes one register
    // fewer, so its locals overlap the border count and destination.
    const Reader::Header initial{0, release};
    const auto base = in.record(tables[0], part.size() == 4 && version == 1 ? &initial : nullptr);
    const auto border = in.record(tables[1], &base);
    const Reader::Header terrain{border.count, tables[1].address};
    const auto map = in.record(tables[2], &terrain);
    const auto things = in.record(tables[3], &map);

    // 0x444f3c saves three more registers than 0x444efc. Its locals
    // overlap the FILE* and byte offset saved by the last 0x49ab5c.
    // All static FILE slots (0x49cca4) have the same upper two bytes
    // and give identical size comparisons for 0..3 bytes read.
    constexpr unsigned file_slot = Reader::file_slot;
    Reader::Header previous{file_slot, (things.count - 1) * tables[3].size};
    constexpr unsigned clears[]{0x444f5f, 0x444fc3, 0x445027, 0x44508b};
    for (unsigned i = 0; i < std::size(clears); ++i) {
        const auto& rec = tables[4 + i];
        for (unsigned j = 0; j < rec.size * rec.count; j += 4)
            m.w32(rec.address + j, 0, clears[i]);
        previous = in.record(rec, i || things.count ? &previous : nullptr);
    }

    // 0x44516c moves back up three words to the saved EBP and EDI.
    // The latter points just past the car array cleared at 0x44508b.
    const auto& cars = tables[7];
    const Reader::Header marker{file_slot, cars.address + cars.size * cars.count};
    const auto end = in.record(tables[8], &marker);
    const Reader::Header end_timer{file_slot, 0};
    for (unsigned i = 0; i < 0x1a5e; ++i) m.w8(0x5425b8 + i, 0, 0x4450ef);
    const auto timer = in.record(tables[9], end.count ? &end_timer : nullptr);
    const auto timers = in.record(tables[10], &timer);

    // 0x445d70 uses one fewer word than 0x4450cc. Every remaining
    // call through 0x446263 shares this size and count pair.
    const Reader::Header frames{timers.count, tables[10].address};
    previous = in.record({0x542530, 4, 1, 0x4b0cc4}, &frames);
    const auto clock = in.scalar(0x4b0ccc, &previous);
    for (const auto& rec : globals) previous = in.record(rec, &previous);
    m.w32(0x4c29ec, clock, 0x410b8b);
    rng.seed(m.u32(0x61a1ec, 0x488bc0) + m.u32(0x4b2650, 0x446275));
    const auto first_script = in.paths(release);
    in.scripts(first_script, release);

    // 0x445cc8 reuses the trigger index count and its local address.
    // 0x446794 instead sees ESI (one past the last opponent) and EDI.
    previous = {1, Reader::local};
    previous = in.record({0x4b66e4, 1, 1, 0x4b0ca8}, &previous);
    unsigned opponent = 0x580a80;
    for (unsigned i = 0; i < 13; ++i, opponent += 0x7628)
        previous = in.record({opponent, 0x7628, 1, 0x4b0cb4}, &previous);
    previous = {opponent, file_slot};
    previous = in.record({0x61a150, 14, 8, 0x4b0f40}, &previous);
    previous = {0x444c9d, previous.size};
    previous = in.record({0x556410, 0x480, 1, 0x4b0f68}, &previous);
    if (minimap.size() < 0x2400) throw Unmapped{0x4468f1};
    previous = in.items(0x2400, 1, [&](unsigned i, std::uint8_t v) { minimap[i] = v; }, 0x4b0f78, &previous);
    // 0x4467d4 overlaps the count and the locked minimap destination.
    // Both guest destinations retain a nonzero high byte for every
    // interrupted count. The host pixel buffer has no guest address.
    previous = {previous.count, 0x2e09a9c};
    previous = in.record({0x4b2640, 2, 1, 0x4b0f4c}, &previous);
    previous = {previous.size, file_slot};
    // 0x47b918 consumes saved pointer values as presence flags.
    for (unsigned bucket = 0x4b9c1c; bucket < 0x4b9c1c + 500 * 4; bucket += 4) {
        previous = in.record({bucket, 4, 1, 0x4b1890}, &previous);
        auto link = bucket;
        while (m.u32(link, 0x47b94e)) {
            const auto p = in.allocate(20);
            m.w32(link, p, 0x47b972);
            const Reader::Header allocated{0, 20};
            previous = in.record({p, 20, 1, link == bucket ? 0x4b18acu : 0x4b18a0u}, &allocated);
            link = p + 16;
        }
    }
    // 0x444e5c sees the saved last bucket index and stream. Its frame
    // matches 0x446990. 0x446814 saves one fewer register.
    previous = {499, file_slot};
    previous = in.record({0x57f1b0, 4, 11, 0x4b0abc}, &previous);
    previous = in.record({0x4b48c4, 4, 1, 0x4b0acc}, &previous);
    previous = in.record({0x545190, 0x480, 1, 0x4b0f84}, &previous);
    previous = in.record({0x544d10, 0x480, 1, 0x4b0f90}, &previous);
    previous = in.record({0x545610, 0x480, 60, 0x4b0f9c}, &previous);
    if (m.u32(0x4b66ec, 0x448d83) == 1) throw Unmapped{0x488e40};
    previous = {previous.count, 0x545610};
    in.record({0x4b6564, 4, 12, 0x4b0f58}, &previous);
}

}  // namespace ww1
