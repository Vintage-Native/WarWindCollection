#include "core/level.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ww1 {
namespace {

// A read-only stdio stream over the file's bytes, with the Watcom fread/fseek results the loader tests.
class File {
public:
    explicit File(std::span<const std::uint8_t> data) : data_(data) {}

    // fread: copies what is left up to size * count bytes; returns the number of whole items.
    std::size_t read(std::uint8_t* destination, std::size_t size, std::size_t count) {
        const std::size_t want = size * count;
        if (want == 0) return 0;
        const std::size_t left = position_ < data_.size() ? data_.size() - position_ : 0;
        const std::size_t got = std::min(want, left);
        if (got) std::memcpy(destination, data_.data() + position_, got);
        position_ += got;
        return got / size;
    }

    bool read_dword(std::uint32_t& value) {
        std::uint8_t bytes[4];
        if (read(bytes, 4, 1) != 1) return false;
        value = bytes[0] | bytes[1] << 8 | bytes[2] << 16 | static_cast<std::uint32_t>(bytes[3]) << 24;
        return true;
    }

    // fseek: fails (nonzero) only when the target is before the start.
    int seek(std::int64_t target) {
        if (target < 0) return -1;
        position_ = static_cast<std::size_t>(target);
        return 0;
    }
    std::size_t position() const { return position_; }

private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
};

template <typename... Args>
std::string format(const char* pattern, Args... args) {
    char text[256];
    std::snprintf(text, sizeof text, pattern, args...);
    return text;
}

LevelResult proceed(std::uint32_t next) { return {LevelStatus::continues_unported, next}; }
LevelResult stop(std::uint32_t next) { return {LevelStatus::unported, next}; }
constexpr LevelResult kQuit{LevelStatus::quit, 0};
constexpr std::uint32_t kLoaded = 0;  // marker: keep going

// 0x444bd4(file, table, stride, max count; name).
LevelResult read_block(File& file, std::uint8_t* table, std::uint32_t stride, std::uint32_t max_count,
                       const char* name, const ErrorSink& sink) {
    std::uint32_t size = 0, count = 0;
    if (!file.read_dword(size)) {
        if (sink(2, format("could not read %s info (00)", name))) return kQuit;
        return stop(0x444c10);  // goes on with an uninitialised size
    }
    if (stride < size) {
        if (sink(2, format("%s size too large (00)", name))) return kQuit;
        return stop(0x444c29);  // would write past the records
    }
    if (!file.read_dword(count)) {
        if (sink(2, format("could not read %s info (01)", name))) return kQuit;
        return stop(0x444c57);
    }
    if (max_count < count) {
        if (sink(2, format("%s size too large (01)", name))) return kQuit;
        return stop(0x444c71);  // would write past the table
    }
    for (std::uint32_t at = 0; at < count * stride; at += stride) {
        // 0x4157a4 (message pump) and 0x484db0(1, 0, 0) run here; neither touches these tables.
        if (file.read(table + at, size, 1) != 1) {
            if (sink(2, format("Could not read %s (02\t%d)", name, static_cast<int>(at)))) return kQuit;
        }
    }
    return proceed(kLoaded);
}

void zero(std::span<std::uint8_t> bytes) { std::fill(bytes.begin(), bytes.end(), std::uint8_t{0}); }

// 0x446a20 from 0x446b5a: the level at the file's position, then the fixups before 0x447058.
LevelResult read_level(File& file, bool network, LevelTables& t, const ErrorSink& sink) {
    // 0x444920: tag and version.
    std::uint8_t tag[6];
    if (file.read(tag, 1, 6) != 6) {
        if (sink(2, "Could not read level info (00)")) return kQuit;
        return stop(0x444950);  // compares an uninitialised tag
    }
    if (std::memcmp(tag, "WARMAP", 6) != 0 && sink(1, "File tag does not match.  Game may not operate properly."))
        return kQuit;
    std::uint32_t version = 0;
    if (!file.read_dword(version)) {
        if (sink(2, "Could not read level info (01)")) return kQuit;
        return stop(0x44499d);
    }
    if (version != 1 && sink(1, "Map versions do not sync.  Game may not operate properly.")) return kQuit;

    struct Block {
        std::uint8_t* table;
        std::size_t bytes;
        std::uint32_t stride, max_count;
        const char* name;
        bool zeroed;
    };
    const Block blocks[] = {
        {t.base_set.data(), t.base_set.size(), 1, 8, "base set array", false},        // 0x444dbc
        {t.border_set.data(), t.border_set.size(), 1, 8, "border set array", false},  // 0x444dbc
        {t.terrain_map.data(), t.terrain_map.size(), 2, 0x2400, "terrain map", false},  // 0x444e3c
        {t.thing_map.data(), t.thing_map.size(), 2, 0x9000, "thing map", false},        // 0x444efc
        {t.things.data(), t.things.size(), 0x7c, 0x800, "thing", true},                  // 0x444f3c
        {t.units.data(), t.units.size(), 0x78, 0xff, "unit", true},                      // 0x444fa0
        {t.houses.data(), t.houses.size(), 7, 200, "house", true},                       // 0x445004
        {t.cars.data(), t.cars.size(), 0x28, 100, "car", true},                          // 0x445068
        {t.end_marker.data(), t.end_marker.size(), 4, 1, "end marker", false},           // 0x44516c
    };
    for (const Block& block : blocks) {
        if (block.zeroed) zero({block.table, block.bytes});
        const LevelResult result = read_block(file, block.table, block.stride, block.max_count, block.name, sink);
        if (result.status != LevelStatus::continues_unported) return result;
    }

    zero(t.block_5425b8);
    t.byte_4b3ae4 = 0;
    if (network) t.dword_4b2768 = t.things[0] ? 0x800100b4U : 0x800100b2U;
    zero({t.things.data(), 0x7c});  // thing 0
    mark_border_things(t);
    return proceed(0x447058);
}

}  // namespace

LevelResult read_campaign_level(std::span<const std::uint8_t> levels_dat, std::uint8_t level,
                                LevelTables& tables, const ErrorSink& sink) {
    File file(levels_dat);
    std::uint32_t count = 0;
    if (!file.read_dword(count)) {
        if (sink(2, format("Could not read level file (03 %d)", level))) return kQuit;
        return stop(0x446aa0);
    }
    if (static_cast<std::int32_t>(level) > static_cast<std::int32_t>(count) &&
        sink(2, format("Scenario number too high (%d)", level)))
        return kQuit;
    // fseek(4 * level - 4, SEEK_CUR) after the count: the offset table slot level - 1.
    if (file.seek(static_cast<std::int64_t>(file.position()) + 4 * level - 4) != 0) {
        if (sink(2, format("Could not seek level file (00 %d)", level))) return kQuit;
        return stop(0x446af7);
    }
    std::uint32_t offset = 0;
    if (!file.read_dword(offset)) {
        if (sink(2, format("Could not read from level file (01 %d)", level))) return kQuit;
        return stop(0x446b2d);
    }
    if (file.seek(static_cast<std::int32_t>(offset)) != 0) {
        if (sink(2, format("Could not seek level file (02 %d)", level))) return kQuit;
        return stop(0x446b5a);  // the stream's buffered position after a failed seek
    }
    return read_level(file, false, tables, sink);
}

LevelResult read_network_level(std::span<const std::uint8_t> data, std::uint8_t, LevelTables& tables,
                               const ErrorSink& sink) {
    File file(data);
    return read_level(file, true, tables, sink);
}

void mark_border_things(LevelTables& t) {
    for (int row = 0; row < 96; ++row) {
        for (int column = 0; column < 96; ++column) {
            // 0x4157a4 (message pump) runs here.
            const std::size_t at = 2 * (row * 96 + column);
            const unsigned word = t.terrain_map[at] | t.terrain_map[at + 1] << 8;
            if ((word & 0xf000) >= 0x8000) continue;
            const unsigned set = t.border_set[word >> 12];
            if (set < 6 || set > 11) continue;
            if ((word & 0xfc0) != 0xa80) continue;
            // The high byte of thing-map word (2 * row + 1, 2 * column + 1).
            std::uint8_t& cell = t.thing_map[0x180 + 0x300 * row + 4 * column + 3];
            cell = static_cast<std::uint8_t>((cell & 7) | 0xe0);
        }
    }
}

}  // namespace ww1
