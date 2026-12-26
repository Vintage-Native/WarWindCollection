#include "core/save.hpp"
#include "core/verify.hpp"
#include "core/hud.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/crt.hpp"
#include "core/ai_block.hpp"
#include "core/region_map.hpp"
#include "core/walk_cost.hpp"
#include "core/boarding.hpp"
#include "core/carry_over.hpp"
#include "core/cars.hpp"
#include "core/cell_chains.hpp"
#include "core/dialog.hpp"
#include "core/lobby.hpp"
#include "core/setup.hpp"
#include "core/draw.hpp"
#include "core/exe.hpp"
#include "core/format.hpp"
#include "core/graphics.hpp"
#include "core/level.hpp"
#include "core/lists.hpp"
#include "core/mission_begin.hpp"
#include "core/mission_start.hpp"
#include "core/notice.hpp"
#include "core/main_menu.hpp"
#include "core/unit_route.hpp"
#include "core/timer.hpp"
#include "core/script.hpp"
#include "core/mission_startup.hpp"
#include "core/pass_maps.hpp"
#include "core/passability.hpp"
#include "core/resources.hpp"
#include "core/text.hpp"
#include "core/things.hpp"
#include "core/world_draw.hpp"

namespace ww1 {
namespace {

struct Suite {
    std::ostream& out;
    const std::filesystem::path& data_directory;
    int failures = 0;

    void report(std::string_view name, bool passed) {
        out << (passed ? "PASS " : "FAIL ") << name << '\n';
        if (!passed) ++failures;
    }
};

// Memory::map keeps the earliest mapping of each byte. The live game
// maps individual globals and whole tables on adjacent or shared pages.
void memory_ranges(Suite& suite) {
    Memory memory;
    constexpr std::array<std::uint8_t, 2> fixed{0x12, 0x34};
    std::array<std::uint8_t, 8> first{};
    std::array<std::uint8_t, 4> next{};
    constexpr unsigned base = 0x4ffffc;
    memory.map(base + 2, fixed);
    memory.map(base, std::span<std::uint8_t>(first));
    memory.map(base + first.size(), std::span<std::uint8_t>(next));
    suite.report("memory first mapping across pages", memory.u32(base + 1, 0) == 0x00341200);
    bool stopped = false;
    try {
        memory.w32(base, 0x55667788, 0x1234);
    } catch (const Unmapped& e) {
        stopped = e.address == 0x1234;
    }
    suite.report("memory read-only overlap and partial write",
                 stopped && memory.u32(base, 0) == 0x34127788 && !first[2] && !first[3]);
    memory.w32(base + 6, 0xaabbccdd, 0);
    suite.report("memory adjacent writable ranges", first[6] == 0xdd && first[7] == 0xcc &&
                 next[0] == 0xbb && next[1] == 0xaa && memory.u32(base + 6, 0) == 0xaabbccdd);
    auto copy = memory;
    copy.map(base + 16, fixed);
    bool gap = false;
    try {
        memory.u8(base + 16, 0x5678);
    } catch (const Unmapped& e) {
        gap = e.address == 0x5678;
    }
    suite.report("memory independent maps after copy", gap && copy.u16(base + 16, 0) == 0x3412 &&
                 copy.u32(base + 6, 0) == 0xaabbccdd);
}

// Reference: the original rand 0x49a7cc under the QEMU probe (checks/ww1/check-rand.py covers the full
// comparison: 176 draws). Captured 2026-12-10, WW.EXE d0c051f2…7795: the first 8 draws from the
// startup state and after srand 0x49a7f0 with two seeds.
void crt_rand(Suite& suite) {
    struct Case {
        std::string_view name;
        bool seeded;
        std::uint32_t seed;
        std::array<int, 8> draws;
    };
    const Case cases[] = {
        {"crt rand: startup state", false, 0, {16838, 5758, 10113, 17515, 31051, 5627, 23010, 7419}},
        {"crt rand: srand(12345)", true, 12345, {21468, 9988, 22117, 3498, 16927, 16045, 19741, 12122}},
        {"crt rand: srand(0xffffffff)", true, 0xffffffffU, {15929, 4409, 9862, 26718, 8713, 28226, 9080, 32063}},
    };
    for (const Case& c : cases) {
        WatcomRand rand;
        if (c.seeded) rand.seed(c.seed);
        bool same = true;
        for (int expected : c.draws) same = same && rand.next() == expected;
        suite.report(c.name, same);
    }
}

// Reference: the Watcom sprintf 0x49a559 under the QEMU probe (checks/ww1/check-format.py compares 50
// cases). Captured 2026-12-10: three of its Watcom-specific results.
void crt_format(Suite& suite) {
    const FormatArg half[] = {{70000, nullptr}};
    suite.report("crt sprintf: %hd of 70000", format("%hd", half) == "4464");
    const FormatArg zeros[] = {{0, "abc"}, {68, nullptr}};
    suite.report("crt sprintf: %05s and %03c pad with zeros", format("%05s|%03c", zeros) == "00abc|00D");
    const FormatArg null[] = {{0, nullptr}, {0, "x"}};
    suite.report("crt sprintf: null %s, unknown conversion", format("[%s]% t%s", null) == "[]tx");
}

// Reference: the original open path 0x4107b8 and lookup 0x41094c under the QEMU probe
// (checks/ww1/check-resources.py compares every entry of every archive). Captured 2026-12-10 from the GOG
// installation: count, entries 0, 1, 5, and the two indexes past the table.
void resources(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "RES.000")) {
        suite.out << "SKIP resources: no RES.000 in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    const Resources r = Resources::open(dir);
    struct Case {
        std::string_view name;
        std::uint32_t archive, count;
        std::array<std::uint32_t, 5> offsets;  // entries 0, 1, 5, count, count + 1
    };
    const Case cases[] = {
        {"resources: RES.000 table", 0, 1646, {0x19bc, 0x19d2, 0x19f7, 0x20646944, 0x20756f79}},
        {"resources: RES.004 table", 4, 95, {0x184, 0x195c96, 0x6526d2, 0x1bf43b6, 0x52473344}},
    };
    for (const Case& c : cases) {
        const ResourceArchive* a = r.archive(c.archive);
        bool same = a && a->count() == c.count;
        const std::uint32_t indexes[] = {0, 1, 5, c.count, c.count + 1};
        for (int i = 0; same && i < 5; ++i) same = a->entry_offset(indexes[i]) == c.offsets[i];
        same = same && r.entry(resource_id(c.archive, 1)).data() == a->bytes().data() + c.offsets[1];
        suite.report(c.name, same);
    }
}

// CRC-32 (IEEE, as Python's zlib.crc32) of the bytes, for comparing whole frames and tables.
std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t i = 0; i < values.size(); ++i) {
            auto c = i;
            for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xedb88320U & (0U - (c & 1U)));
            values[i] = c;
        }
        return values;
    }();
    std::uint32_t crc = 0xffffffffU;
    for (auto b : bytes) crc = (crc >> 8) ^ table[(crc ^ b) & 0xffu];
    return ~crc;
}

#include "setup_checks.inc"
#include "lobby_checks.inc"
#include "lobby_callback_checks.inc"
#include "setup_window_checks.inc"

// Reproduce the handles and list replies from checks/ww1/check-dialogs.py check_pages.
// Only the native control boundary is simulated here.
struct SetupTrace final : SetupControls {
    const DialogTemplate& layout;
    const ResourceArchive& strings;
    std::vector<std::uint8_t> bytes;
    bool valid = true;
    SetupHandle last = 0;

    SetupTrace(const DialogTemplate& page, const ResourceArchive& archive) : layout(page), strings(archive) {}

    void append(std::uint32_t value, unsigned size = 4) {
        for (unsigned i = 0; i < size; ++i)
            bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }

    SetupHandle find(std::uint16_t id) override {
        append(id, 2);
        last = 0;
        for (const auto& c : layout.controls)
            if (c.id == id) last = 0x390000 + 16U * id;
        return last;
    }

    void set_caption(SetupHandle handle, DialogCaption caption) override {
        const auto offset = strings.entry_offset(resource_index(caption.resource_id));
        valid &= offset.has_value() && handle == last && handle != 0;
        append(offset.value_or(0));
    }

    std::int32_t add_provider(SetupHandle list, std::string_view name) override {
        valid &= name == "A" || name == "B";
        append(list);
        append(0x180);
        append(0);
        append(name == "A" ? 0x38b100 : 0x38b110);
        return name == "A" ? -1 : 3;
    }

    void set_provider_data(SetupHandle list, std::int32_t row, std::uint32_t data) override {
        append(list);
        append(0x19a);
        append(row);
        append(data);
    }

    void limit_text(SetupHandle control, unsigned limit) override {
        append(control);
        append(0xc5);
        append(limit);
        append(0);
    }

    void focus(SetupHandle control) override { append(control); }
};

// checks/ww1/check-dialogs.py --list prints independent CRCs over decoded fields.
// Numbers use little-endian DWORDs. Text has a length prefix, ordinals a high bit.
void dialog_templates(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP dialog templates: no WW.EXE (set WW1_DATA)\n";
        return;
    }
    struct Case { std::uint16_t id; std::uint32_t crc; };
    const Case cases[] = {
        {100, 0x6dead449U},
        {101, 0xbfea18e3U},
        {102, 0xceb68e55U},
        {103, 0x2f75caa7U},
        {104, 0x947413aeU},
        {105, 0xc10ef177U},
        {107, 0x3cb51d1dU},
    };
    const auto archives = Resources::open(suite.data_directory);
    // Original SetWindowTextA source offsets followed by the NUL-terminated bytes.
    std::vector<std::uint8_t> captions;
    auto resolve = [&](const DialogField& title) {
        const auto caption = dialog_caption(archives, title);
        if (!caption) return;
        const auto* archive = archives.archive(resource_archive(caption->resource_id));
        const auto offset = archive->entry_offset(resource_index(caption->resource_id)).value();
        for (unsigned shift = 0; shift < 32; shift += 8)
            captions.push_back(static_cast<std::uint8_t>(offset >> shift));
        captions.insert(captions.end(), caption->text.begin(), caption->text.end());
        captions.push_back(0);
    };
    for (const auto& c : cases) {
        const auto dialog = read_dialog(*exe, c.id);
        std::vector<std::uint8_t> bytes;
        auto number = [&](std::uint32_t n) {
            for (unsigned shift = 0; shift < 32; shift += 8)
                bytes.push_back(static_cast<std::uint8_t>(n >> shift));
        };
        auto field = [&](const DialogField& value) {
            if (const auto* text = std::get_if<std::u16string>(&value)) {
                number(static_cast<std::uint32_t>(text->size()));
                for (auto unit : *text) number(unit);
            } else {
                number(0x80000000U | std::get<std::uint16_t>(value));
            }
        };
        auto rect = [&](DialogRect r) {
            number(r.x); number(r.y); number(r.width); number(r.height);
        };
        if (dialog) {
            number(dialog->style);
            number(dialog->extended_style);
            rect(dialog->rect);
            field(dialog->menu);
            field(dialog->window_class);
            field(dialog->title);
            if (dialog->points) {
                number(*dialog->points);
                field(dialog->font);
            }
            for (const auto& control : dialog->controls) {
                number(control.id);
                field(control.kind);
                field(control.title);
                resolve(control.title);
                rect(control.rect);
                number(control.style);
                number(control.extended_style);
            }
        }
        suite.report("dialog template " + std::to_string(c.id), dialog && crc32(bytes) == c.crc);
    }
    suite.report("dialog template 106 absent", !read_dialog(*exe, 106));
    for (const auto* edge : {u"#", u"#n", u"# +5z", u"#-1", u"#\t12", u"#000000014", u"literal", u""})
        resolve(std::u16string(edge));
    suite.report("dialog captions: 32 controls and eight conversion cases", crc32(captions) == 0x1c498eefU);
    constexpr std::uint32_t initialization[] = {
        0x2c922098U, 0xddc9b32fU, 0x17c64376U, 0xeb67b8a5U, 0xb4e281a7U, 0x188913d6U,
    };
    const SetupProvider providers[] = {{"A", 11}, {"B", 22}};
    const auto* strings = archives.archive(0);
    SetupPageState state;
    for (std::uint16_t page = 100; page <= 105; ++page) {
        const auto layout = read_dialog(*exe, page);
        bool match = false;
        if (layout && strings) {
            SetupTrace ui(*layout, *strings);
            const auto result = initialize_setup_page(*exe, archives, page, providers, ui, state);
            ui.append(result.value_or(false), 1);
            if (page == 101) {
                ui.append(state.provider_list);
                ui.append(state.provider_index);
            } else if (page == 102) {
                ui.append(state.create_button);
                ui.append(state.join_button);
            }
            match = result.has_value() && ui.valid && crc32(ui.bytes) == initialization[page - 100];
        }
        suite.report("setup page initialization " + std::to_string(page), match);
    }
    if (strings) setup_checks(suite, *exe, archives, *strings);
    lobby_map_checks(suite, *exe);
    if (strings) lobby_callback_checks(suite, *exe, archives);
    if (strings) setup_window_checks(suite, *exe, archives);
}

// Reference: the original 0x4135e4 surface fill (checks/ww1/check-d3gr-frames.py) and palette load 0x41191c
// in full screen (checks/ww1/check-palette.py) under the QEMU probe; CRC-32 of the frame's rows and of the
// PALETTEENTRY table 0x4c2140. Captured 2026-12-10 from the GOG installation.
void graphics(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "RES.004")) {
        suite.out << "SKIP graphics: no RES.004 in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    const Resources r = Resources::open(dir);
    struct FrameCase {
        std::string_view name;
        std::uint32_t entry;
        int frame, width, height;
        std::uint32_t crc;
    };
    const FrameCase frames[] = {
        {"d3gr frame: RES.004[19] frame 0", 19, 0, 640, 480, 0xf7e728d8U},
        {"d3gr frame: RES.004[0] frame 41", 0, 41, 62, 67, 0xc6cecafbU},
    };
    for (const FrameCase& c : frames) {
        const auto f = d3gr_frame(r.entry(resource_id(4, c.entry)), c.frame);
        suite.report(c.name, f && f->width == c.width && f->height == c.height && crc32(f->pixels) == c.crc);
    }
    PaletteTable table;
    const bool first = table.apply(r.entry(resource_id(4, 15)), false);
    suite.report("palette: RES.004[15] full screen", first && crc32(table.entries()) == 0xacd8ad89U);
    const bool second = table.apply(r.entry(resource_id(4, 90)), false);
    suite.report("palette: then RES.004[90]", second && crc32(table.entries()) == 0xaaade87bU);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Reference: the original loader 0x446a20 up to 0x447058 under the QEMU probe (checks/ww1/check-level.py
// compares every level byte for byte). Each table is first filled with its own byte (0x11, 0x22, ...
// in the check's REGIONS order); the CRC-32 covers the tables in that order. Captured 2026-12-10 from
// the GOG installation.
// Reference: 0x425568 under the QEMU probe right after 0x446a20 loaded LEVELS.DAT 1 (.bss zero, so the
// event count dword is 0), every cell 0..191 x 0..191 in row order, one result byte per cell
// (checks/ww1/check-passability.py; captured 2026-12-10). The port loads the level with its own loader.
void passability(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP passability: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 1, t, quit);
    const std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    Memory memory;
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, count);
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    struct Case {
        std::string_view name;
        std::int16_t mover;
        std::uint32_t crc;
    };
    const Case cases[] = {
        {"passability: LEVELS.DAT 1, mover -1", -1, 0x3655cb1cU},
        {"passability: LEVELS.DAT 1, mover -3", -3, 0x03639168U},
        {"passability: LEVELS.DAT 1, mover -4", -4, 0x96e6d519U},
        {"passability: LEVELS.DAT 1, mover -5", -5, 0xe50e40e6U},
    };
    for (const Case& c : cases) {
        std::vector<std::uint8_t> cells;
        bool ported = true;
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 192; ++x) {
                const Passage p = passable(memory, c.mover, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), 0);
                ported = ported && p.unported == 0;
                cells.push_back(static_cast<std::uint8_t>(p.value));
            }
        suite.report(c.name, ported && crc32(cells) == c.crc);
    }
    // 0x416098, 0x416150, 0x4165bc, 0x416a28 (checks/ww1/check-pass-maps.py; captured 2026-12-10): every
    // cell in row order from zeroed maps; then cells 40..59 x 40..59 get ground 0xe000, cells
    // 100..119 x 100..119 the word 0xf000 and cells 130..149 x 30..49 the word 0x1000, and the cells
    // with x and y even are refreshed in reverse row order, which leaves stale footprint bits. CRC-32 of
    // the 0x4800 bytes at 0x57a990 after each step. Cells at odd x or y are not refreshed the second
    // time, so every corner the refresh sets matters.
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    std::vector<std::uint8_t> maps(kPassMapsSize);
    bool ported = true;
    const auto refresh = [&](int x, int y) {
        const auto px = static_cast<std::int16_t>(x), py = static_cast<std::int16_t>(y);
        ported = ported && refresh_cell(memory, maps, px, py).unported == 0;
        for (const FootprintMap m : {FootprintMap::mover_minus6, FootprintMap::mover_minus2, FootprintMap::mover_minus3})
            ported = ported && refresh_footprints(memory, maps, m, px, py).unported == 0;
    };
    for (int y = 0; y < 192; ++y)
        for (int x = 0; x < 192; ++x) refresh(x, y);
    suite.report("pass maps: LEVELS.DAT 1, every cell", ported && crc32(maps) == 0x451546f2U);
    for (int y = 40; y < 60; ++y)
        for (int x = 40; x < 60; ++x) {
            std::uint8_t& high = t.thing_map[static_cast<std::size_t>(2 * (y * 192 + x) + 1)];
            high = static_cast<std::uint8_t>((high & 7) | 0xe0);
        }
    const auto open_area = [&](std::uint16_t word, int x0, int y0) {
        for (int y = y0; y < y0 + 20; ++y)
            for (int x = x0; x < x0 + 20; ++x) {
                t.thing_map[static_cast<std::size_t>(2 * (y * 192 + x))] = static_cast<std::uint8_t>(word);
                t.thing_map[static_cast<std::size_t>(2 * (y * 192 + x) + 1)] = static_cast<std::uint8_t>(word >> 8);
            }
    };
    open_area(0xf000, 100, 100);
    open_area(0x1000, 130, 30);
    for (int y = 191; y >= 0; --y)
        for (int x = 191; x >= 0; --x)
            if (x % 2 == 0 && y % 2 == 0) refresh(x, y);
    suite.report("pass maps: then areas blocked and opened, even cells in reverse", ported && crc32(maps) == 0x6a75f7feU);
}

// Reference: 0x423cd0, 0x4253ec and 0x425210 under the QEMU probe right after 0x446a20 loaded
// LEVELS.DAT 1, pass maps zero (checks/ww1/check-chains.py's sequence for that level, cut to 12 queries,
// 10 unlinks, 10 links and the queries again; captured 2026-12-10): CRC-32 of the queries' EAX
// (4 bytes each) and of the things, thing map and pass maps afterwards.
void cell_chains(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP cell chains: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 1, t, quit);
    std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::vector<std::uint8_t> maps(kPassMapsSize);
    Memory memory;
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    struct Query {
        std::uint32_t thing;
        std::uint8_t x, y;
    };
    const Query queries[] = {{2, 22, 58},           {0xffffffffU, 22, 58}, {2, 23, 58},   {4, 27, 58},
                             {0xffffffffU, 27, 58}, {4, 28, 58},           {6, 27, 61},   {0xffffffffU, 27, 61},
                             {6, 28, 61},           {10, 102, 164},        {0xffffffffU, 102, 164}, {10, 103, 164}};
    struct Move {
        std::uint16_t thing;
        std::uint8_t from_x, from_y, to_x, to_y;
    };
    const Move moves[] = {{1, 24, 57, 25, 57},     {3, 25, 60, 25, 60},     {5, 22, 60, 22, 60},
                          {7, 22, 85, 23, 85},     {8, 56, 109, 56, 109},   {9, 103, 164, 103, 164},
                          {12, 100, 164, 100, 164}, {15, 97, 164, 97, 164}, {20, 94, 162, 94, 162},
                          {23, 94, 159, 94, 159}};
    std::vector<std::uint8_t> results;
    bool ported = true;
    const auto ask = [&] {
        for (const Query& q : queries) {
            const Passage p = in_cell(memory, q.thing, q.x, q.y);
            ported = ported && p.unported == 0;
            for (int i = 0; i < 4; ++i) results.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
        }
    };
    ask();
    for (const Move& m : moves) ported = ported && unlink(memory, maps, m.thing, m.from_x, m.from_y).unported == 0;
    for (const Move& m : moves) ported = ported && link(memory, maps, m.thing, m.to_x, m.to_y).unported == 0;
    ask();
    suite.report("cell chains: LEVELS.DAT 1, queries", ported && crc32(results) == 0xefc2b278U);
    std::vector<std::uint8_t> after(t.things.begin(), t.things.end());
    after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), maps.begin(), maps.end());
    suite.report("cell chains: LEVELS.DAT 1, after unlinks and links", ported && crc32(after) == 0xbfe79931U);
}

// Reference: 0x42b3c0 for subtypes 0-255 written into record 0x7ff, then 0x44a778 and 0x44b99c on
// houses 49, 99 and 100 and six events by 0x426ef8, under the QEMU probe right after 0x446a20 loaded
// LEVELS.DAT 1, pass maps zero (captured 2026-12-10 with checks/ww1/check-things.py's routines): CRC-32 of
// the races (4 bytes each) and of the things, thing map, pass maps, event queue and count afterwards.
void action_cleanup(Suite& suite) {
    static constexpr unsigned refs[][4] = {
#include "action_cleanup.inc"
    };
    std::array<std::uint8_t, 96 * 9> queue{};
    std::array<std::uint8_t, 4> count{}, flags{};
    Memory m;
    m.map(0x5425c1, std::span<std::uint8_t>(queue));
    m.map(0x4b3ae4, std::span<std::uint8_t>(count));
    m.map(0x504530, std::span<std::uint8_t>(flags));
    for (const auto& [state, bits, remaining, crc] : refs) {
        m.w32(0x504530, 0xffffffff, 0);
        m.w32(0x4b3ae4, 96, 0);
        for (unsigned i = 0; i < 96; ++i) {
            const auto e = 0x5425c1 + 9 * i;
            m.w16(e, i / 32 == 1 ? 2 : 1, 0);
            m.w32(e + 2, i, 0);
            m.w8(e + 7, i % 32, 0);
        }
        const auto result = cancel_action_event(m, 1, state);
        suite.report("action cleanup state " + std::to_string(state),
                     !result.unported && m.u32(0x504530, 0) == bits &&
                     m.u32(0x4b3ae4, 0) == remaining && crc32(queue) == crc);
    }
}

void thing_helpers(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP thing helpers: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 1, t, quit);
    std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::vector<std::uint8_t> maps(kPassMapsSize);
    std::vector<std::uint8_t> events(t.block_5425b8.begin(), t.block_5425b8.end());
    events.resize(0x1a67);  // entry 0x2ee ends 9 bytes past the loader's block
    Memory memory;
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(events));
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    std::vector<std::uint8_t> races;
    bool ported = true;
    for (int s = 0; s < 256; ++s) {
        t.things[0x7ff * 0x7c] = static_cast<std::uint8_t>(s);
        const Passage p = race_of(memory, 0x7ff);
        ported = ported && p.unported == 0;
        for (int i = 0; i < 4; ++i) races.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }
    suite.report("thing helpers: race of subtypes 0-255", ported && crc32(races) == 0x59aad2d6U);
    struct House {
        std::uint16_t thing, x, y;
    };
    for (const House& h : {House{49, 104, 163}, House{99, 101, 151}, House{100, 123, 150}}) {
        ported = ported && unlink_house(memory, maps, h.thing).unported == 0;
        ported = ported && link_house(memory, maps, h.thing, h.x, h.y).unported == 0;
    }
    const MessageSink none = [](int, std::uint32_t) { return false; };
    for (std::uint16_t n = 0; n < 6; ++n)
        ported = ported && add_event(memory, static_cast<std::uint16_t>(n + 1), static_cast<std::uint16_t>(10 * n + 1),
                                     static_cast<std::uint8_t>(n % 3), none).unported == 0;
    std::vector<std::uint8_t> after(t.things.begin(), t.things.end());
    after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), maps.begin(), maps.end());
    after.insert(after.end(), events.begin(), events.end());
    after.insert(after.end(), count, count + 4);
    suite.report("thing helpers: LEVELS.DAT 1, houses relinked and events added", ported && crc32(after) == 0x8eb4c1b2U);
}

// Reference: under the QEMU probe right after 0x446a20 loaded LEVELS.DAT 1, pass maps zero,
// srand(0x1234567): 0x446dcc on 18 things in the slot 0x43c664 gives (subtypes 3 and 4 written into
// some first), then 0x43c590 and 0x43fb08 on things 1, 3, 5, 7, then rand() twice (checks/ww1/check-cars.py's
// sequence for that level without its table-filling part; captured 2026-12-10): CRC-32 of the answers
// (4 bytes each) and of the things, cars, thing map and pass maps afterwards.
void cars(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP cars: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 1, t, quit);
    std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::vector<std::uint8_t> maps(kPassMapsSize);
    Memory memory;
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(0x4b4804, exe->bytes(0x4b4804, 0x1c00));
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    WatcomRand rand;
    rand.seed(0x1234567);
    struct Make {
        std::uint16_t thing;
        int subtype;  // written into T.+0 first; -1 none
    };
    const Make makes[] = {{1, -1},   {3, 3},    {5, 4},    {7, -1},   {8, -1},   {101, 3},
                          {102, 4},  {103, -1}, {104, -1}, {106, 3},  {107, 4},  {117, -1},
                          {221, -1}, {263, 3},  {265, 4},  {266, -1}, {275, -1}, {276, 3}};
    std::vector<std::uint8_t> answers;
    bool ported = true;
    const auto answer = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int i = 0; i < 4; ++i) answers.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    };
    for (const Make& m : makes) {
        if (m.subtype >= 0) t.things[m.thing * 0x7cu] = static_cast<std::uint8_t>(m.subtype);
        const Passage slot = free_car(memory);
        ported = ported && slot.unported == 0;
        answer(make_car(memory, maps, rand, m.thing, static_cast<std::uint16_t>(slot.value)));
    }
    for (const std::uint16_t thing : {1, 3, 5, 7}) {
        ported = ported && park_car(memory, maps, thing).unported == 0;
        ported = ported && settle(memory, maps, thing).unported == 0;
    }
    answer({static_cast<std::uint32_t>(rand.next()), 0});
    answer({static_cast<std::uint32_t>(rand.next()), 0});
    suite.report("cars: LEVELS.DAT 1, answers and rand", ported && crc32(answers) == 0x5e6fd5b2U);
    std::vector<std::uint8_t> after(t.things.begin(), t.things.end());
    after.insert(after.end(), t.cars.begin(), t.cars.end());
    after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), maps.begin(), maps.end());
    suite.report("cars: LEVELS.DAT 1, 18 made, 4 parked", ported && crc32(after) == 0xe8c70c6fU);
}

// Reference: under the QEMU probe right after 0x446a20 loaded LEVELS.DAT 11, pass maps zero: local
// player byte 2, [0x61254c] 1, player 3's +0x72 = 8; 0x43b89c gives every live thing (index order n)
// from -1 to player n % 5; each player p's last two then go to (p+1) % 5 and (p+2) % 5; 0x43c008 seats
// the first 9 on-map units (record < 255) in the first 3 cars (car < 100) in turn (captured
// 2026-12-10): CRC-32 of the 9 answers and of things, cars, units, thing map, pass maps and the
// players' area 0x544016..0x544d2e afterwards.
void boarding(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP boarding: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::uint8_t local[4] = {2, 0, 1, 0}, network[4] = {1, 0, 0, 0};
    constexpr std::uint32_t kArea = 0x544016;
    std::vector<std::uint8_t> players(0x544122 + 12 * 0x101 - kArea);
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - kArea));
    players[0x544122 + 3 * 0x101 + 0x72 - kArea] = 8;
    std::vector<std::uint8_t> maps(kPassMapsSize);
    Memory memory;
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(kArea, std::span<std::uint8_t>(players));
    memory.map(0x4b342c, std::span<std::uint8_t>(local));
    memory.map(0x61254c, std::span<std::uint8_t>(network));
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    const auto field = [&](std::uint32_t i, std::uint32_t at) {
        return static_cast<std::uint16_t>(t.things[i * 0x7c + at] | t.things[i * 0x7c + at + 1] << 8);
    };
    std::vector<std::uint16_t> live, cars, units;
    for (std::uint16_t i = 1; i < 0x800; ++i) {
        const std::uint8_t type = t.things[i * 0x7cu + 1];
        if (type == 0) continue;
        live.push_back(i);
        const auto x = static_cast<std::int16_t>(field(i, 4)), y = static_cast<std::int16_t>(field(i, 6));
        if (type == 3 && field(i, 2) < 100) cars.push_back(i);
        if (type == 2 && field(i, 2) < 0xff && x >= 0 && x < 191 && y >= 0 && y < 191) units.push_back(i);
    }
    bool ported = live.size() > 10 && cars.size() >= 3 && units.size() >= 9;
    for (std::size_t n = 0; ported && n < live.size(); ++n)
        ported = change_owner(memory, live[n], -1, static_cast<std::int16_t>(n % 5)).unported == 0;
    for (std::int16_t p = 0; ported && p < 5; ++p) {
        std::vector<std::uint16_t> members;
        for (std::size_t n = 0; n < live.size(); ++n)
            if (static_cast<std::int16_t>(n % 5) == p) members.push_back(live[n]);
        ported = change_owner(memory, members.end()[-1], p, static_cast<std::int16_t>((p + 1) % 5)).unported == 0 &&
                 change_owner(memory, members.end()[-2], p, static_cast<std::int16_t>((p + 2) % 5)).unported == 0;
    }
    std::vector<std::uint8_t> answers;
    for (std::size_t k = 0; ported && k < 9; ++k) {
        const Passage p = board(memory, maps, cars[k % 3], units[k]);
        ported = p.unported == 0;
        for (int i = 0; i < 4; ++i) answers.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    }
    suite.report("boarding: LEVELS.DAT 11, 9 seats", ported && crc32(answers) == 0xaa307a93U);
    std::vector<std::uint8_t> after(t.things.begin(), t.things.end());
    after.insert(after.end(), t.cars.begin(), t.cars.end());
    after.insert(after.end(), t.units.begin(), t.units.end());
    after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), maps.begin(), maps.end());
    after.insert(after.end(), players.begin(), players.end());
    suite.report("boarding: LEVELS.DAT 11, owners moved and units seated", ported && crc32(after) == 0xe03516cdU);
}

// Reference: under the QEMU probe right after 0x446a20 loaded LEVELS.DAT 1, pass maps zero: a carried
// unit for mode 1 built from the level (unit record of thing 1 with +0x16 = 0x55, +0x18 = 0x66, +0x24 =
// 0xff at 0x5e1468; thing 1 with +0x18 = 0x5a at 0x5e1c80; things 9 and 10 as items of subtypes 1 and
// 9, +0x19 = 0x110 and 0x111, at 0x5e0bb0 and 0x5e0c2c); then 0x44b910, 0x424264 for types 0-9,
// 0x426cfc(9, 10, 20, 0x1234) and 0x469474(0, thing 4, mode 1) (captured 2026-12-10): CRC-32 of the 13
// answers and of houses..0x5425b8, cars..thing map, [0x4b26d0] and 0x5e0bb0..0x5e1d00 afterwards.
void carry_over(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP carry-over: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 1, t, quit);
    std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::uint8_t list[2] = {};
    std::vector<std::uint8_t> past_things(0x5425b8 - 0x5424a0), campaign(0x1150);
    const auto put = [&](std::uint32_t address, std::span<const std::uint8_t> bytes) {
        std::copy(bytes.begin(), bytes.end(), campaign.begin() + (address - 0x5e0bb0));
    };
    const std::span<const std::uint8_t> things(t.things);
    std::vector<std::uint8_t> unit(t.units.begin() + 0x78, t.units.begin() + 0xf0);  // thing 1's unit is 1
    unit[0x16] = 0x55, unit[0x17] = 0, unit[0x18] = 0x66, unit[0x19] = 0, unit[0x24] = 0xff;
    std::vector<std::uint8_t> carried(things.begin() + 0x7c, things.begin() + 0xf8);
    carried[0x18] = 0x5a;
    std::vector<std::uint8_t> item1(things.begin() + 9 * 0x7c, things.begin() + 10 * 0x7c);
    std::vector<std::uint8_t> item2(things.begin() + 10 * 0x7c, things.begin() + 11 * 0x7c);
    item1[0] = 1, item1[0x19] = 0x10, item1[0x1a] = 1;
    item2[0] = 9, item2[0x19] = 0x11, item2[0x1a] = 1;
    put(0x5e1468, unit), put(0x5e1c80, carried), put(0x5e0bb0, item1), put(0x5e0c2c, item2);
    Memory memory;
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5424a0, std::span<std::uint8_t>(past_things));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(0x4b26d0, std::span<std::uint8_t>(list));
    memory.map(0x5e0bb0, std::span<std::uint8_t>(campaign));
    memory.map(0x4b3b08, exe->bytes(0x4b3b08, 0x2130));
    memory.map(0x4b6f20, exe->bytes(0x4b6f20, 0x144));
    std::vector<std::uint8_t> answers;
    bool ported = true;
    const auto answer = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int i = 0; i < 4; ++i) answers.push_back(static_cast<std::uint8_t>(p.value >> 8 * i));
    };
    answer(free_house(memory));
    for (std::uint8_t type = 0; type < 10; ++type) answer(new_thing(memory, type));
    answer(new_item(memory, 9, 10, 20, 0x1234));
    answer(restore_unit(memory, 0, 4, 1));
    suite.report("carry-over: LEVELS.DAT 1, answers", ported && crc32(answers) == 0xbea1b835U);
    std::vector<std::uint8_t> after(t.houses.begin(), t.houses.end());
    after.insert(after.end(), t.things.begin(), t.things.end());
    after.insert(after.end(), past_things.begin(), past_things.end());
    after.insert(after.end(), t.cars.begin(), t.cars.end());
    after.insert(after.end(), t.units.begin(), t.units.end());
    after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), list, list + 2);
    after.insert(after.end(), campaign.begin(), campaign.end());
    suite.report("carry-over: LEVELS.DAT 1, 11 things made, a carried unit restored", ported && crc32(after) == 0x37be2db7U);
}

// References: 0x447058 under the QEMU probe right after 0x446a20 loaded LEVELS.DAT 11, mission index 0,
// local player 1, srand(0x2468ace), pass maps zero, stopped at 0x447577 (phases 0-2b), 0x448627
// (phases 0-3) or 0x448983 (all, phases 0-7) (checks/ww1/check-startup.py without its synthetic cases;
// captured 2026-12-10): CRC-32 of
// 0x4e9800..0x544d2e (cars, units, thing map, houses, things, the event queue, players), the pass maps
// and [0x4b342c] afterwards, and the next two rand() draws. After phases 0-7, 0x448fe0 as the loader
// calls it next: [0x4b48c4] and the 11 dwords at 0x57f1b0.
void mission_startup(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP mission startup: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.parent_path().string()
                  << " (set WW1_DATA)\n";
        return;
    }
    const std::vector<std::uint8_t> archive = read_file(dir / "SCENARIO/LEVELS.DAT");
    struct Case {
        const char* label;
        int last_phase;
        std::uint32_t crc, a, b;
    };
    for (const Case& c : {Case{"phases 0-2b", 2, 0x49f84b82U, 0x24a6U, 0x5769U},
                          Case{"phases 0-3", 3, 0x069a8c94U, 0x2a23U, 0x411eU},
                          Case{"phases 0-7", 7, 0x26812042U, 0x2a23U, 0x411eU}}) {
        auto tables = std::make_unique<LevelTables>();
        LevelTables& t = *tables;
        const ErrorSink quit = [](int, const std::string&) { return true; };
        read_campaign_level(archive, 11, t, quit);
        const auto dgroup_bytes = exe->bytes(0x4b3b08, 0x4b7700 - 0x4b3b08);
        std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end());
        if (dgroup.empty() || exe->bytes(0x4b2774, 0xb0).empty()) {
            suite.report("mission startup: DGROUP 0x4b2774, 0x4b3b08..0x4b7700 in WW.EXE", false);
            return;
        }
        for (int k = 0; k < 4; ++k) dgroup[0x4b66e8 - 0x4b3b08 + k] = 0;  // mission index 0
        std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0}, local[4] = {1, 0, 1, 0}, list[2] = {};
        constexpr std::uint32_t kPlayersArea = 0x544016;
        std::vector<std::uint8_t> players(0x544d2e - kPlayersArea), past_things(0x5425b8 - 0x5424a0),
            campaign(0x1150), slots(8 * 0xe), maps(kPassMapsSize);
        std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - kPlayersArea));
        Memory memory;
        memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
        memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
        memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
        memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
        memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
        memory.map(0x5424a0, std::span<std::uint8_t>(past_things));
        memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
        memory.map(kPlayersArea, std::span<std::uint8_t>(players));
        memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
        memory.map(0x4b342c, std::span<std::uint8_t>(local));
        memory.map(0x4b26d0, std::span<std::uint8_t>(list));
        memory.map(0x4b3b08, std::span<std::uint8_t>(dgroup));
        memory.map(0x5e0bb0, std::span<std::uint8_t>(campaign));
        memory.map(0x61a150, std::span<std::uint8_t>(slots));
        memory.map(0x4445a0, exe->bytes(0x4445a0, 0x10));
        memory.map(0x4b2774, exe->bytes(0x4b2774, 0xb0));
        std::vector<std::uint8_t> kinds(0x2c);
        memory.map(0x57f1b0, std::span<std::uint8_t>(kinds));
        WatcomRand rand;
        rand.seed(0x2468ace);
        MissionStartup startup(memory, maps, rand, {});
        const Passage run = c.last_phase == 7   ? startup.phases_0_to_7()
                            : c.last_phase == 3 ? startup.phases_0_to_3()
                                                : startup.phases_0_to_2();
        const bool ported = run.unported == 0;
        std::vector<std::uint8_t> after(t.cars.begin(), t.cars.end());
        after.insert(after.end(), t.units.begin(), t.units.end());
        after.insert(after.end(), t.thing_map.begin(), t.thing_map.end());
        after.insert(after.end(), t.houses.begin(), t.houses.end());
        after.insert(after.end(), t.things.begin(), t.things.end());
        after.insert(after.end(), past_things.begin(), past_things.end());
        after.insert(after.end(), t.block_5425b8.begin(), t.block_5425b8.end());
        after.insert(after.end(), players.begin(), players.end());
        after.insert(after.end(), maps.begin(), maps.end());
        after.insert(after.end(), local, local + 4);
        const std::string label = std::string("mission startup: LEVELS.DAT 11, ") + c.label;
        suite.report(label, ported && crc32(after) == c.crc);
        const auto a = static_cast<std::uint32_t>(rand.next()), b = static_cast<std::uint32_t>(rand.next());
        suite.report(label + ", rand after", ported && a == c.a && b == c.b);
        if (c.last_phase == 7) {  // then 0x448fe0, as the loader: [0x4b48c4] = 3, kinds 7, 3, 0xa
            const bool listed = list_kinds(memory).unported == 0;
            const std::vector<std::uint8_t> want{7, 0, 0, 0, 3, 0, 0, 0, 0xa, 0, 0, 0};
            suite.report("0x448fe0 class-0xb kinds: LEVELS.DAT 11 after the startup",
                         listed && memory.u32(0x4b48c4, 0) == 3 &&
                             std::equal(want.begin(), want.end(), kinds.begin()) &&
                             std::all_of(kinds.begin() + 12, kinds.end(), [](std::uint8_t v) { return v == 0; }));
        }
    }
}

// Reference: 0x41f64c's instructions 0x41f6a2-0x41f7b4, 0x41f83b-0x41fa60 and 0x41fa6a-0x41fb65 (the resets, the pass maps
// 0x415f1c with the region maps 0x481778, 0x42a1bc, the [0x4b2768] choice) under the QEMU probe right
// after 0x446a20 loaded LEVELS.DAT 11 (its tail skipped), [0x4b342e] = 1, [0x4b66e8] = 2 (mission
// level 3 for side 0), archive 1 served from RES.001 (checks/ww1/check-mission-start.py without its pokes;
// captured 2026-12-11): CRC-32 of the thing map, 0x544016..0x545190, 0x4b2640..0x4b2760,
// 0x4da378..0x4da4f0, 0x556984..0x55698c, the pass maps 0x57a990..0x57f190, 0x556410..0x556890,
// [0x4b2768] (0x800100b3), 0x5e1dd0..0x612490 (obstacle components, region labels, bridge spans and
// their counters), [0x4ba48c] and 0x4b2760..0x4b3380 afterwards. The stretch runs on to 0x41fb65 past
// the view redraw 0x41913c (0x41fa60-0x41fa6a), with a stand-in surface for 0x4216fc.
void mission_start(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT") || !std::filesystem::exists(dir / "RES.001")) {
        suite.out << "SKIP mission start: no WW.EXE, SCENARIO/LEVELS.DAT or RES.001 under "
                  << dir.parent_path().string() << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2640, 0x120);
    const auto masks = exe->bytes(0x4b3bac, 0x80);
    if (dgroup_bytes.empty() || masks.empty()) {
        suite.report("mission start: 0x4b2640 and 0x4b3bac in WW.EXE", false);
        return;
    }
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end());
    constexpr std::uint32_t kPlayersArea = 0x544016;
    std::vector<std::uint8_t> players(0x545190 - kPlayersArea), da(0x178), theme(8);
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - kPlayersArea));
    std::copy(t.base_set.begin(), t.base_set.end(), da.begin() + (0x4da4e0 - 0x4da378));
    std::uint8_t local[4] = {1, 0, 1, 0};
    std::uint8_t mode[8] = {2, 0, 0, 0, 0, 0, 0, 0};  // [0x4b66e8] mission 2, [0x4b66ec] 0
    const std::uint8_t count[4] = {t.byte_4b3ae4, 0, 0, 0};
    std::vector<std::uint8_t> maps(kPassMapsSize), table_556410(0x480), regions(0x612490 - 0x5e1dd0);
    std::uint8_t merge_list[4] = {};
    const auto dgroup2_bytes = exe->bytes(0x4b2760, 0x4b3380 - 0x4b2760);  // [0x4b2768], the tables to 0x4b3364
    std::vector<std::uint8_t> dgroup2(dgroup2_bytes.begin(), dgroup2_bytes.end());
    Memory memory;
    memory.map(0x4b66e8, std::span<std::uint8_t>(mode));  // first: the read-only 0x4b5e4c map covers it
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x4b3ae4, count);
    memory.map(0x4b3c38, exe->bytes(0x4b3c38, 0x2000));
    memory.map(0x4b5e4c, exe->bytes(0x4b5e4c, 0x1800));
    memory.map(0x4b48ac, exe->bytes(0x4b48ac, 0x10));
    memory.map(0x4b2760, std::span<std::uint8_t>(dgroup2));
    memory.map(0x57a990, std::span<std::uint8_t>(maps));
    memory.map(0x556410, std::span<std::uint8_t>(table_556410));
    memory.map(0x5e1dd0, std::span<std::uint8_t>(regions));
    memory.map(0x4d5b78, std::span<std::uint8_t>(t.terrain_map));
    memory.map(0x4b3420, exe->bytes(0x4b3420, 0x100));
    memory.map(0x4ba48c, std::span<std::uint8_t>(merge_list));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(kPlayersArea, std::span<std::uint8_t>(players));
    memory.map(0x4b2640, std::span<std::uint8_t>(dgroup));
    memory.map(0x4b342c, std::span<std::uint8_t>(local));
    memory.map(0x4b3bac, masks);
    memory.map(0x4da378, std::span<std::uint8_t>(da));
    memory.map(0x556984, std::span<std::uint8_t>(theme));
    Resources resources;
    resources.set(1, ResourceArchive(read_file(dir / "RES.001")));
    const bool ported = clear_player_tallies(memory).unported == 0 &&
                        reset_after_load(memory, resources, [](int, std::uint32_t) { return false; }).unported == 0 &&
                        rebuild_pass_maps(memory, maps).unported == 0 && clear_556410(memory).unported == 0 &&
                        pick_level_resource(memory).unported == 0 && clear_4b274c(memory).unported == 0;
    Surface8 minimap{0x80, 0x60, std::vector<std::uint8_t>(0x3000)};
    const bool minimap_ported = draw_minimap(memory, minimap).unported == 0 &&
                                player_start_values(memory, [](int, std::uint32_t) { return false; }).unported == 0;
    std::vector<std::uint8_t> after(t.thing_map.begin(), t.thing_map.end());
    after.insert(after.end(), players.begin(), players.end());
    after.insert(after.end(), dgroup.begin(), dgroup.end());
    after.insert(after.end(), da.begin(), da.end());
    after.insert(after.end(), theme.begin(), theme.end());
    after.insert(after.end(), maps.begin(), maps.end());
    after.insert(after.end(), table_556410.begin(), table_556410.end());
    after.insert(after.end(), dgroup2.begin() + 8, dgroup2.begin() + 12);
    after.insert(after.end(), regions.begin(), regions.end());
    after.insert(after.end(), merge_list, merge_list + 4);
    after.insert(after.end(), dgroup2.begin(), dgroup2.end());
    suite.report("mission start: LEVELS.DAT 11, 0x41f6a2-0x41f7ae, 0x41f83b-0x41fa5b and 0x41fa6a-0x41fb65",
                 ported && minimap_ported && crc32(after) == 0xace9810cU);
    // 0x4216fc again after the explored bits 0x556410 get the bytes (0x29 + 0x6b k) & 0xff: CRC-32 of
    // the 0x80 x 0x60 surface (the stand-in surface's pitch is 0x80)
    for (std::uint32_t k = 0; k < 0x480; ++k)
        table_556410[k] = static_cast<std::uint8_t>((0x29 + 0x6b * k) & 0xff);
    const bool drawn = minimap_ported && draw_minimap(memory, minimap).unported == 0;
    suite.report("mission start: LEVELS.DAT 11, minimap 0x4216fc over patterned explored bits",
                 drawn && crc32(minimap.pixels) == 0x6dc1ccb8U);
    // the reveal-map cheat byte [0x4b266d] reaches 0x42a450, which is not ported
    dgroup[0x4b266d - 0x4b2640] = 1;
    suite.report("mission start: [0x4b266d] set reports 0x42a450 unported at 0x41fa56",
                 clear_4b274c(memory).unported == 0x41fa56);
}

// Same word contents as check_coarse_maps and check_spell_maps in
// checks/ww1/check-visibility-reference.py, immediately before their queries.
void visibility_queries(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP visibility queries: no WW.EXE\n";
        return;
    }
    Memory m;
    std::vector<std::uint8_t> planes(0x480 + 0x10e00, 0xff);
    m.map(0x545190, std::span<std::uint8_t>(planes));
    m.map(0x4b3bac, exe->bytes(0x4b3bac, 0x80));
    m.w32(0x545194, 0x7fffffff, 0);
    suite.report("fog at x=31 and cleared x=32", fog_at(m, 31, 0) && !fog_at(m, 32, 0));
    m.w32(0x545194, 0xffffffff, 0);
    suite.report("fog set again at x=32", fog_at(m, 32, 0));

    constexpr unsigned base = 0x545610;
    std::fill(planes.begin() + 0x480 + 0xb400, planes.end(), 0xa5);
    m.w32(base, 0xfffffffe, 0);
    m.w32(base + 4, 0xefffffff, 0);  // x=35 in both plane 1 and plane 5
    for (unsigned i = 1; i <= 4; ++i)
        m.w32(base + 0x480 * i + 4, ~(0x80000000u >> (i - 1)), 0);
    m.w32(base + 0xb400 - 4, 0xfffffffe, 0);
    m.w32(base + 0x10e00 - 4, 0xfffffffe, 0);
    constexpr unsigned masks[]{1, 2, 4, 8, 16, 32};
    for (unsigned i = 0; i < std::size(masks); ++i)
        suite.report("spell sight at x=" + std::to_string(30 + i),
                     spell_mask(m, 0, i, 30 + i, 0) == masks[i] &&
                     spell_mask(m, 0, i + 1, 30 + i, 0) == 0);
    struct Query { int player; unsigned tier, expected; };
    constexpr Query queries[]{{11,5,32}, {7,5,32}, {10,5,0}, {11,0,1}, {-1,0,0}, {11,32,1}, {11,16,0}};
    for (const auto& q : queries)
        suite.report("spell sight at (95,95), player " + std::to_string(q.player) +
                     " tier " + std::to_string(q.tier), spell_mask(m, q.player, q.tier, 95, 95) == q.expected);
}

// Reference: python3 -I checks/ww1/check-visibility-reference.py --minimap-grid.
void detour_minimap(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP detour minimap: no WW.EXE\n";
        return;
    }
    constexpr std::uint32_t thing_map_address = 0x4f1f28;
    constexpr std::uint32_t explored_address = 0x556410;
    std::vector<std::uint8_t> thing_map(0x12000);
    std::array<std::uint8_t, 0x4800> terrain{};
    std::array<std::uint8_t, 0x480> explored{};
    const std::array<std::uint8_t, 1> terrain_base{2};
    Memory memory;
    memory.map(thing_map_address, std::span<std::uint8_t>(thing_map));
    memory.map(explored_address, std::span<std::uint8_t>(explored));
    memory.map(0x4d5b78, std::span<std::uint8_t>(terrain));
    memory.map(0x4da4e0, std::span<const std::uint8_t>(terrain_base));
    memory.map(0x4b3bac, exe->bytes(0x4b3bac, 0x80));
    memory.map(0x4b3420, exe->bytes(0x4b3420, 0x100));
    const auto cell = [](unsigned x, unsigned y) { return thing_map_address + 2 * (192 * y + x); };
    for (unsigned y = 7; y <= 13; ++y)
        for (unsigned x = 61; x <= 69; ++x)
            memory.w16(cell(x, y), 0x0800, 0);
    memory.w16(cell(65, 10), 0xe000, 0);
    memory.w16(cell(66, 10), 0x0801, 0);

    const std::array<std::array<std::uint32_t, 2>, 6> frame14{{
        {1, 0xc0000000U}, {3, 0xe0000000U}, {3, 0xe0000000U},
        {3, 0xe0000000U}, {3, 0xe0000000U}, {1, 0xc0000000U},
    }};
    for (std::uint32_t row = 0; row < frame14.size(); ++row) {
        const auto address = explored_address + 12 * (row + 2);
        memory.w32(address, frame14[row][0], 0);
        memory.w32(address + 4, frame14[row][1], 0);
    }
    Surface8 minimap{0x80, 0x60, std::vector<std::uint8_t>(0x3000, 0xa5)};
    suite.report("detour minimap: frame 14 before sight update",
                 draw_minimap(memory, minimap).unported == 0 && crc32(minimap.pixels) == 0xbd684814U);
    for (std::uint32_t row = 4; row <= 6; ++row)
        memory.w32(explored_address + 12 * row + 4, 0xf0000000U, 0);
    memory.w32(explored_address + 12 * 7 + 4, 0xe0000000U, 0);
    suite.report("detour minimap: frame 15 after sight update",
                 draw_minimap(memory, minimap).unported == 0 && crc32(minimap.pixels) == 0x4e65b05eU);
}

// Reference: python3 -I checks/ww1/check-loaded-move.py --minimap-grid.
void loaded_move_minimap(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    const auto level_file = read_file(dir / "SCENARIO/LEVELS.DAT");
    if (!exe || level_file.empty()) {
        suite.out << "SKIP loaded move minimap: requires WW.EXE and SCENARIO/LEVELS.DAT\n";
        return;
    }
    auto level = std::make_unique<LevelTables>();
    const auto load = read_campaign_level(level_file, 1, *level, [](int, const std::string&) { return true; });
    std::array<std::uint8_t, 16> base{};
    std::copy(level->base_set.begin(), level->base_set.end(), base.begin());
    constexpr std::uint32_t map_address = 0x4f1f28;
    constexpr std::uint32_t explored_address = 0x556410;
    std::array<std::uint8_t, 0x480> explored{};
    Memory memory;
    memory.map(map_address, std::span<const std::uint8_t>(level->thing_map));
    memory.map(explored_address, std::span<std::uint8_t>(explored));
    memory.map(0x4d5b78, std::span<const std::uint8_t>(level->terrain_map));
    memory.map(0x4da4e0, std::span<const std::uint8_t>(base));
    memory.map(0x4b3bac, exe->bytes(0x4b3bac, 0x80));
    memory.map(0x4b3420, exe->bytes(0x4b3420, 0x100));

    // This renderer reads only the rock classification from the thing map.
    // The replay and the level loader both supply maps without rock cells here.
    bool equivalent = load.status == LevelStatus::continues_unported &&
                      crc32(level->terrain_map) == 0xa21ce2feU &&
                      base == std::array<std::uint8_t, 16>{0, 7, 6, 9, 3, 8};
    for (std::uint32_t offset = 0; equivalent && offset < level->thing_map.size(); offset += 2)
        equivalent = (memory.u16(map_address + offset, 0) & 0xf800) != 0xe000;
    suite.report("loaded move minimap: level 1 terrain, base set and rock classification", equivalent);
    if (!equivalent) return;

    constexpr std::array<std::uint32_t, 10> frame27{
        0x007f8000U, 0x00ffc000U, 0x01ffc000U, 0x01ffc000U, 0x01ffc000U,
        0x01ffc000U, 0x01ffc000U, 0x01ffc000U, 0x01ffc000U, 0x00ff8000U,
    };
    for (std::uint32_t row = 0; row < frame27.size(); ++row)
        memory.w32(explored_address + 12 * (25 + row), frame27[row], 0);
    Surface8 minimap{0x80, 0x60, std::vector<std::uint8_t>(0x3000)};
    suite.report("loaded move minimap: frame 27 before sight update",
                 draw_minimap(memory, minimap).unported == 0 && crc32(minimap.pixels) == 0xef9f99c0U);
    memory.w32(explored_address + 12 * 25, frame27[0] | 0x4000U, 0);
    for (std::uint32_t row = 1; row <= 6; ++row)
        memory.w32(explored_address + 12 * (25 + row), frame27[row] | 0x2000U, 0);
    suite.report("loaded move minimap: frame 28 after sight update",
                 draw_minimap(memory, minimap).unported == 0 && crc32(minimap.pixels) == 0x0f3410a8U);
}

constexpr unsigned level7_targets[] = {
    19, 42, 44, 45, 47, 104, 173, 174, 175, 177, 179, 180, 181, 183, 185, 186, 187, 188, 190, 191,
    192, 196, 197, 198, 199, 200, 221, 232, 34, 35, 37, 39, 40, 41, 70, 71, 72, 73, 74, 75, 76, 77,
    78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 105, 112, 113, 114, 115, 116, 117, 118, 119, 120,
    121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 193, 201, 233, 234, 235};

// Prepared states from checks/ww1/check-objectives.py. Check the evaluator
// before the result screen consumes the outcome and clears events.
static void objective_boundaries(Suite& suite, Memory& m, std::span<std::uint8_t> maps, unsigned level) {
    const auto matches = [&](bool expected) {
        const auto answer = campaign_objective(m, 1, maps);
        if (answer.unported) suite.out << "  objective stop " << std::hex << answer.unported << std::dec << '\n';
        return !answer.unported && answer.value == unsigned(expected);
    };
    if (level == 7) {
        for (auto id : level7_targets) {
            const auto at = 0x5044b0 + 124 * id;
            m.w8(at, m.u8(at, 0) & 127, 0);
        }
        const auto hash = [&](unsigned base, unsigned size) {
            std::vector<std::uint8_t> bytes(size);
            for (unsigned i = 0; i < size; ++i) bytes[i] = m.u8(base + i, 0);
            return crc32(bytes);
        };
        m.w32(0x5044a0 + 2*124 + 4, 12 | (34 << 16), 0);
        m.w16(0x544130, 39, 0);
        suite.report("level 7 below spawn threshold", m.u16(0x544192, 0) == 2 && m.u16(0x544190, 0) == 30 &&
                     matches(true) && m.u16(0x4fd8ae, 0) == 0xf800 && m.u32(0x596767, 0) == 0xffffffff);
        m.w16(0x544130, 40, 0);
        suite.report("level 7 spawn at equality", matches(false) && m.u16(0x4fd8ae, 0) == 0xf824 &&
                     m.u32(0x596767, 0) == 6540);
        m.w16(0x544130, 0, 0);
        suite.report("level 7 repeat poll with subtype 54", matches(false) && m.u16(0x4fd8ae, 0) == 0xf824 &&
                     m.u32(0x596767, 0) == 6540 && hash(0x5044a0 + 36*124, 124) == 0xc9761537 &&
                     hash(0x4ea7a0 + 4*120, 120) == 0x977668b5 && crc32(maps) == 0x6cad4409 &&
                     hash(0x4f1f28, 0x12000) == 0x49d67330);
    }
    if (level == 17) {
        m.w32(0x544124, 9999, 0);
        bool ok = matches(false);
        m.w32(0x544124, 10000, 0);
        suite.report("objective balance at 9999 and 10000", ok && matches(true));
    }
    if (level == 2 || level == 8) {
        const std::array<unsigned, 6> minimum = level == 2 ? std::array<unsigned, 6>{1,1,5,0,1,0}
                                                          : std::array<unsigned, 6>{1,1,7,0,0,0};
        for (unsigned i = 0; i < minimum.size(); ++i) m.w8(0x544134 + i, minimum[i], 0);
        bool ok = true;
        if (level == 8) {
            m.w8(0x54414d + 6, 2, 0);
            m.w8(0x54414d + 16, 1, 0);
            ok = matches(false);
            m.w8(0x54414d + 16, 2, 0);
        }
        for (unsigned i = 0; i < minimum.size(); ++i) {
            if (!minimum[i]) continue;
            m.w8(0x544134 + i, minimum[i] - 1, 0);
            ok &= matches(false);
            m.w8(0x544134 + i, minimum[i], 0);
        }
        suite.report("objective player counts level " + std::to_string(level), ok && matches(true));
    }
    const auto move = [&](unsigned id, int x, int y) {
        const unsigned t = 0x5044a0 + 124 * id;
        commit_step(m, maps, t, id, m.u32(t + 4, 0), x, y);
    };
    const auto leader = m.u16(0x544192, 0);
    if (level == 61 || level == 59 || level == 26) {
        const int x = m.u16(0x5440f4, 0), y = m.u16(0x5440f6, 0);
        const auto check = [&](int dx, int dy, bool expected) {
            const auto allowed = passable(m, leader, x + dx, y + dy, 0);
            if (allowed.unported || !allowed.value) return false;
            move(leader, x + dx, y + dy);
            return matches(expected);
        };
        bool ok = true;
        if (level == 61) ok = check(2, 2, true) && check(3, 2, false) && check(-2, -3, false);
        if (level != 26) ok &= check(-2, -2, true) && check(-3, -2, false);
        if (level != 61) ok &= check(2, 0, true);
        if (level == 26) ok &= check(3, 0, false);
        suite.report("objective leader location level " + std::to_string(level), ok && check(2, 3, false));
    }
    struct Area { unsigned level, id; int outside_x, outside_y, inside_x, inside_y; };
    constexpr Area areas[] = {
        {6,264,51,183,55,180}, {11,8,174,8,178,8}, {19,41,59,36,63,36},
        {24,21,154,176,158,176}, {25,72,45,4,48,5}, {27,10,188,189,191,189},
        {56,2,4,0,3,0}, {66,5,141,62,139,61},
    };
    for (const auto& area : areas) {
        if (area.level != level) continue;
        bool ok = true;
        if (level == 6) {
            move(area.id, area.inside_x, area.inside_y);
            ok = matches(false);
            move(leader, 174, 21);
        }
        move(area.id, area.outside_x, area.outside_y);
        ok &= matches(false);
        move(area.id, area.inside_x, area.inside_y);
        suite.report("objective area level " + std::to_string(level), ok && matches(true));
    }
    if (level == 16) {
        for (unsigned id : {39,94,95,100,104,108,109,112,117}) move(id, 11, 5);
        const bool nine = matches(false);
        move(118, 11, 5);
        suite.report("objective area nine and ten stacked items", nine && matches(true));
    }
}

static void check_campaign_start(Suite& suite, const ExeImage& exe, Resources& resources,
                                 std::span<const std::uint8_t> initialized,
                                 std::span<const std::uint8_t> level_file, unsigned side, unsigned mission,
                                 std::uint8_t level) {
    std::vector<std::uint8_t> dgroup(initialized.begin(), initialized.end());
    constexpr std::uint32_t bss_base = 0x4c0000;
    std::vector<std::uint8_t> bss(0x612550 - bss_base);
    const auto bytes = [&](std::uint32_t address, std::size_t size) {
        return std::span(bss).subspan(address - bss_base, size);
    };
    // These ranges leave the level tables to start_mission.
    constexpr std::uint32_t regions[][2] = {
        {0x4c29e0, 0x3d0}, {0x4da378, 0x168}, {0x4da4e8, 8},
        {0x544016, 0xde}, {0x5440f8, 0x1f08}, {0x556410, 0x480},
        {0x556984, 8}, {0x57a990, 0x4800}, {0x57f1b0, 0x43c},
        {0x580a80, 0x612490 - 0x580a80}, {0x61254c, 4},
    };
    Memory memory;
    memory.map(0x4b0000, std::span(dgroup));
    memory.map(0x4445a0, exe.bytes(0x4445a0, 0x10));
    memory.map(0x4604e0, exe.bytes(0x4604e0, 75 * 4));
    for (const auto& region : regions)
        memory.map(region[0], bytes(region[0], region[1]));
    memory.w32(0x4b66ec, 0, 0);
    memory.w32(0x4b66e8, mission, 0);
    memory.w8(0x4b342c, 1, 0);
    memory.w8(0x4b342e, side, 0);
    memory.w8(0x544122, side, 0);
    memory.w8(0x4b2663, 1, 0);
    memory.w8(0x4b2666, 1, 0);

    struct Screen final : MissionScreen {
        int calls = 0;
        void set_cursor(Memory&, std::uint32_t) override { ++calls; }
        void sound(Memory&, std::uint32_t) override { ++calls; }
        std::uint32_t blit_fast(Memory&, std::uint32_t, std::uint32_t, std::uint32_t,
                                std::uint32_t, std::uint32_t) override { ++calls; return 0; }
        std::uint32_t blt_view(Memory&) override { ++calls; return 0; }
        void flip_back(Memory&) override { ++calls; }
        std::uint32_t flip_front(Memory&) override { ++calls; return 0; }
        void set_palette(Memory&, std::uint32_t) override { ++calls; }
        void draw_view(Memory&, std::uint32_t) override {}
        void erase_layer(Memory&, std::uint32_t, std::uint32_t) override { ++calls; }
        void build_surfaces(Memory&) override { ++calls; }
        void draw(Memory&, std::uint32_t, std::uint32_t) override { ++calls; }
    } screen;
    auto tables = std::make_unique<LevelTables>();
    Heap heap(memory);
    WatcomRand rand;
    Surface8 minimap{0x80, 0x60, std::vector<std::uint8_t>(0x3000, 0xa5)};
    MissionStart fixture{
        .memory = memory, .tables = *tables, .resources = resources, .heap = heap,
        .maps = bytes(0x57a990, 0x4800), .rand = rand, .screen = &screen, .minimap = &minimap,
        .level_file = level_file, .level = level, .pump = {},
        .report = [&](int, std::uint32_t) { ++screen.calls; return false; },
        .missing = {},
        .level_error = [&](int, const std::string&) { ++screen.calls; return false; },
    };
    const auto result = start_mission(fixture);
    if (result.quit || result.unported) {
        suite.report("full mission start: LEVELS.DAT " + std::to_string(level) + " reached the closing notice", false);
        if (result.unported)
            suite.out << "  Original instruction " << std::hex << result.unported << std::dec << '\n';
        return;
    }
    const auto evaluation = campaign_objective(memory, 1, fixture.maps);
    if (evaluation.unported)
        suite.out << "  objective stop " << std::hex << evaluation.unported << std::dec << '\n';
    suite.report("fresh objective LEVELS.DAT " + std::to_string(level),
                 !evaluation.unported && !evaluation.value && memory.u16(0x544192, 0) &&
                 !memory.u32(0x4b274e, 0) && !memory.u16(0x4b2752, 0));
    // 0x459d48 sets the loss word immediately. The timer opens the result screen later.
    const auto leader = memory.u16(0x544192, 0);
    const auto command_mode = memory.u32(0x4ba4b4, 0);
    memory.w32(0x4ba4b4, 1, 0);
    memory.w16(0x544192, 0, 0);
    const auto missing = campaign_objective(memory, 1, fixture.maps);
    suite.report("missing leader before timer LEVELS.DAT " + std::to_string(level),
                 !missing.unported && !missing.value && !memory.u16(0x4b274e, 0) &&
                 memory.u16(0x4b2750, 0) == 1 && !memory.u16(0x4b2752, 0) &&
                 !memory.u16(0x4b26ca, 0));
    memory.w16(0x544192, leader, 0);
    memory.w16(0x4b2750, 0, 0);
    memory.w32(0x4ba4b4, command_mode, 0);
    if (level != 11) {
        objective_boundaries(suite, memory, fixture.maps, level);
        return;
    }
    int triggers = 0;
    for (std::uint32_t i = 0; i < 50; ++i)
        triggers += memory.u32(0x5e0ae0 + 4 * i, 0) != 0;
    auto things = tables->things;
    for (std::size_t at = 0; at < things.size(); at += 0x7c) {
        std::fill_n(things.begin() + at + 0x31, 4, 0);
        std::fill_n(things.begin() + at + 0x51, 4, 0);
    }
    suite.report("full mission start: LEVELS.DAT 11 players and AI",
                 crc32(bytes(0x544122, 12 * 0x101)) == 0x0d8c8d2dU &&
                 crc32(bytes(0x580a80, 13 * 0x7628)) == 0x539e8076U);
    suite.report("full mission start: LEVELS.DAT 11 entities, occupancy, events and triggers",
                 crc32(things) == 0xd6ecb429U && crc32(tables->units) == 0x6b3df2d3U &&
                 crc32(tables->thing_map) == 0xb92eb381U && crc32(tables->block_5425b8) == 0xf3b81439U &&
                 triggers == 3);
    suite.report("full mission start: LEVELS.DAT 11 minimap and boundary calls",
                 crc32(minimap.pixels) == 0xc1a4ec82U && screen.calls == 12);
    suite.report("full mission start: LEVELS.DAT 11 RNG", rand.next() == 18680 && rand.next() == 20432);
    objective_boundaries(suite, memory, fixture.maps, level);
}

// Reference: python3 -I checks/ww1/check-startup-full.py --grid, WW.EXE d0c051f2…7795.
void full_mission_start(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    const auto level_file = read_file(dir / "SCENARIO/LEVELS.DAT");
    const auto archive = read_file(dir / "RES.001");
    if (!exe || level_file.empty() || archive.empty()) {
        suite.out << "SKIP full mission start: requires WW.EXE, SCENARIO/LEVELS.DAT and RES.001\n";
        return;
    }

    const auto initialized = exe->bytes(0x4b0000, 0xac00);
    if (initialized.empty()) {
        suite.report("full mission start: DGROUP in WW.EXE", false);
        return;
    }
    // checks/ww1/check-objectives.py checks all 40 fresh campaign evaluations.
    Resources resources;
    resources.set(1, ResourceArchive(archive));
    for (unsigned side = 0; side < 4; ++side) {
        for (unsigned mission = 0; mission < 10; ++mission) {
            const auto level = initialized[0x2774 + 44 * side + 4 * mission];
            check_campaign_start(suite, *exe, resources, initialized, level_file, side, mission, level);
        }
    }
}

// Reference: checks/ww1/check-notice-step.py, including state at completion dispatch.
void frame_cache(Suite& suite, const Resources& resources) {
    struct Case {
        std::uint32_t id, frame, height, width, caps, releases, calls, skips, hr, head, tail, crc;
    };
    constexpr Case cases[] = {
#include "frame_cache_refs.inc"
    };
    Memory m;
    std::vector<std::uint8_t> globals(0x300), caps(4);
    m.map(0x4c2940, std::span<std::uint8_t>(globals));
    m.map(0x4b25fc, std::span<std::uint8_t>(caps));
    m.w32(0x4b25fc, 0x40, 0);
    m.w32(0x4c2b28, 0x2e0000, 0);
    m.w32(0x4c2944, 0xfffffffc, 0);
    m.w32(0x4c294c, 0xfffffffe, 0);
    Heap heap(m);
    FrameCache cache(m, heap, resources);
    DrawState state;
    std::map<std::pair<unsigned, unsigned>, Surface8*> seen;
    const auto id_at = [&](unsigned at) {
        const auto node = m.u32(at, 0);
        return node ? m.u32(node, 0) : 0u;
    };
    unsigned step = 0;
    for (const auto& c : cases) {
        m.w32(0x4c2c1c, 123, 0);
        state.last_result = 123;
        bool ok = true;
        if (!c.id) {
            cache.clear();
            seen.clear();
            ok = heap.live_blocks() == 0;
        } else {
            auto* surface = cache(c.id, c.frame, state);
            const auto [it, inserted] = seen.emplace(std::make_pair(c.id, c.frame), surface);
            ok = surface && inserted == (c.width != 0) && it->second == surface;
            if (ok && inserted) {
                ok = surface->width == static_cast<int>(c.width) && surface->height == static_cast<int>(c.height) &&
                     crc32(surface->pixels) == c.crc && cache.last_caps() == c.caps;
                surface->has_source_key = true;
            } else if (ok) {
                ok = surface->has_source_key;
            }
        }
        suite.report("frame cache step " + std::to_string(++step), ok && cache.releases() == c.releases &&
                     m.u32(0x4c2944, 0) == c.calls && m.u32(0x4c294c, 0) == c.skips &&
                     m.u32(0x4c2c1c, 0) == c.hr && state.last_result == static_cast<int>(c.hr) &&
                     id_at(0x4c2940) == c.head && id_at(0x4c2948) == c.tail);
    }
}

void notice_sequence(Suite& suite, const Resources& resources) {
    struct Checkpoint { unsigned call, clock, crc; };
    constexpr Checkpoint steps[] = {
#include "notice_sequence_refs.inc"
    };
    struct Display final : IndexedMissionScreen {
        using IndexedMissionScreen::IndexedMissionScreen;
        Surface8 front{40, 40, std::vector<std::uint8_t>(1600)};
        Surface8 back{40, 40, std::vector<std::uint8_t>(1600)};
        void flip_back(Memory&) override {}
        std::uint32_t flip_front(Memory&) override {
            front.pixels.swap(back.pixels);
            return 0;
        }
        std::uint32_t checksum(std::vector<std::uint8_t> bytes) {
            for (auto* s : {&front, &back, &device.surface(0x4c2c35), &device.surface(0x4c2cc5)})
                bytes.insert(bytes.end(), s->pixels.begin(), s->pixels.end());
            return crc32(bytes);
        }
        void set_cursor(Memory&, std::uint32_t) override { throw Unmapped{0x41f7b4}; }
        void sound(Memory&, std::uint32_t) override { throw Unmapped{0x47c854}; }
        std::uint32_t blit_fast(Memory&, unsigned, unsigned, unsigned, unsigned, unsigned) override {
            throw Unmapped{0x41468c};
        }
        std::uint32_t blt_view(Memory&) override { throw Unmapped{0x4145cf}; }
        void set_palette(Memory&, unsigned) override { throw Unmapped{0x41191c}; }
        void draw_view(Memory&, unsigned) override { throw Unmapped{0x41913c}; }
    };
    Memory m;
    std::vector<std::uint8_t> state(0x2b0), timer(4), globals(0x80);
    m.map(0x4c2b00, std::span<std::uint8_t>(state));
    m.map(0x4c29ec, std::span<std::uint8_t>(timer));
    m.map(0x4b25fc, std::span<std::uint8_t>(globals));
    m.w32(0x4b25fc, 0x840, 0);
    m.w32(0x4c2b28, 0x3e2000, 0);
    m.w32(0x4c2c04, 0x3e2004, 0);
    m.w32(0x4c2b30, 0x3e2008, 0);
    m.w8(0x4c2dad, 2, 0);
    m.w8(0x4c2c24, 1, 0);
    m.w16(0x4c2c25, 18, 0);
    m.w16(0x4c2c27, 16, 0);
    SoftwareBlitter blitter;
    DrawState ds;
    std::vector<std::uint8_t> cache_globals(16);
    m.map(0x4c2940, std::span<std::uint8_t>(cache_globals));
    Heap heap(m);
    FrameCache cache(m, heap, resources);
    Display screen(resources, blitter, ds, {0, 39, 0, 39}, std::ref(cache), [&](unsigned handle) -> Surface8& {
        if (handle == 0x3e2004) return screen.front;
        if (handle == 0x3e2008) return screen.back;
        throw Unmapped{0x412fe0};
    }, {});
    for (unsigned i = 0; i < 1600; ++i) {
        screen.front.pixels[i] = (i * 7) & 255;
        screen.back.pixels[i] = (i * 5 + 3) & 255;
    }
    struct SilentTimer final : TimerIO {
        void sleep_ms(unsigned delay) override {
            if (delay != 20) throw Unmapped{0x410b09};
        }
        unsigned play_cursor(unsigned) override { throw Unmapped{0x410b39}; }
        int lock(unsigned, unsigned, unsigned, StreamLock&, unsigned) override { throw Unmapped{0x4109c1}; }
        void read_file(unsigned, unsigned, unsigned) override { throw Unmapped{0x410a60}; }
        void unlock(unsigned, const StreamLock&) override { throw Unmapped{0x410aa6}; }
        void post(unsigned, unsigned, unsigned, unsigned) override { throw Unmapped{0x410aed}; }
    } io;
    for (const auto& step : steps) {
        m.w32(0x4c29ec, step.call == 0x410b00 ? step.clock - 20 : step.clock, 0);
        Passage result;
        switch (step.call) {
        case 0x413eb8: result = show_notice(m, resources, 0x800100be, 0, 3, 2, 1, &screen); break;
        case 0x410b00: result = timer_iteration(m, io, resources, {}, &screen); break;
        case 0x414588: result = present_screen(m, screen); break;
        case 0x413fc8: result = hide_notice(m, &screen); break;
        case 0x413ff8: result = resume_notice(m, &screen); break;
        default: result.unported = step.call;
        }
        suite.report("notice sequence clock " + std::to_string(step.clock),
                     !result.unported && m.u32(0x4c29ec, 0) == step.clock && screen.checksum(state) == step.crc);
    }
    cache.clear();
}

void notice_surfaces(Suite& suite, const Resources& resources) {
    struct Case { int first, last, mode, old, hr1, hr2; std::uint32_t crc; };
    constexpr Case cases[] = {
#include "notice_surface_refs.inc"
    };
    struct Device final : NoticeDevice {
        Memory& memory;
        const Case& c;
        Device(Memory& m, const Case& test) : memory(m), c(test) {}
        void release(std::uint32_t handle) override {
            const auto n = memory.u32(0x3e0000, 0);
            memory.w32(0x3e0004 + 4 * n, handle, 0);
            memory.w32(0x3e0000, n + 1, 0);
        }
        std::int32_t create(Memory& m, std::uint32_t dd, std::uint32_t desc, std::uint32_t slot,
                            std::uint32_t outer) override {
            const auto n = m.u32(0x3e000c, 0);
            auto log = 0x3e0010 + n * 20;
            for (auto arg : {dd, desc, slot, outer, m.u32(0x4c2c1c, 0)}) {
                m.w32(log, arg, 0);
                log += 4;
            }
            m.w32(0x4b25fc, m.u32(0x4b25fc, 0) + 1, 0);
            m.w32(0x3e000c, n + 1, 0);
            const int hr = n ? c.hr2 : c.hr1;
            if (!hr) m.w32(slot, 100 + n, 0);
            return hr;
        }
    };
    for (const auto& c : cases) {
        std::vector<std::uint8_t> bytes(394), globals(0x230), caps(4);
        std::fill_n(bytes.begin(), 338, 0x5b);
        Memory m;
        m.map(0x4c2c1c, std::span<std::uint8_t>(bytes).first(338));
        m.map(0x3e0000, std::span<std::uint8_t>(bytes).subspan(338));
        m.map(0x4c29ec, std::span<std::uint8_t>(globals));
        m.map(0x4b25fc, std::span<std::uint8_t>(caps));
        m.w32(0x4c2b28, 0x3e2000, 0);
        m.w32(0x4b25fc, 0x840, 0);
        m.w32(0x4c29ec, 200, 0);
        m.w8(0x4c2c24, 0, 0);
        m.w32(0x4c2c35, c.old * 0x3e2004, 0);
        m.w32(0x4c2cc5, c.old * 0x3e2008, 0);
        SoftwareBlitter blitter;
        DrawState ds;
        Device device(m, c);
        NoticeLayers screen(resources, blitter, ds, {}, {}, {}, {}, &device);
        const auto result = show_notice(m, resources, 0x800100be, c.first, c.last, 2, c.mode, &screen);
        suite.report("notice surfaces " + std::to_string(c.first) + ".." + std::to_string(c.last) +
                     " mode " + std::to_string(c.mode) + " first HRESULT " + std::to_string(c.hr1),
                     !result.unported && crc32(bytes) == c.crc);
    }
}

void notice_layers(Suite& suite, const Resources& resources) {
    struct Case { int counter, layer, x, y, mode, visible; std::uint32_t drawn, erased; };
    constexpr Case cases[] = {
#include "notice_layer_refs.inc"
    };
    for (const auto& c : cases) {
        Memory m;
        std::vector<std::uint8_t> state(338), timer(4);
        m.map(0x4c2c1c, std::span<std::uint8_t>(state));
        m.map(0x4c29ec, std::span<std::uint8_t>(timer));
        m.w8(0x4c2c24, c.counter, 0);
        m.w16(0x4c2c25, c.x, 0);
        m.w16(0x4c2c27, c.y, 0);
        m.w32(0x4c2c29, 0x00140015, 0);
        m.w32(0x4c2c2d, 0x800100be, 0);
        m.w32(0x4c2c35, 2, 0);
        m.w32(0x4c2cc5, 3, 0);
        m.w8(0x4c2d55 + c.layer, c.visible, 0);
        for (int offset : {0x70, 0x80}) {
            const auto rect = 0x4c2c35 + c.layer * 0x90 + offset;
            m.w32(rect + 8, 4, 0);
            m.w32(rect + 12, 5, 0);
        }
        m.w32(0x4c2d60, 3, 0);
        m.w8(0x4c2d64, 1, 0);
        m.w8(0x4c2d65, c.mode, 0);
        m.w32(0x4c2d6a, 50, 0);
        m.w32(0x4c29ec, 100, 0);
        Surface8 surfaces[3], sprite;
        for (auto& s : surfaces) s = {40, 40, std::vector<std::uint8_t>(1600)};
        for (unsigned i = 0; i < 1600; ++i) surfaces[0].pixels[i] = (i * 7 + 13) & 255;
        auto fetch = [&](std::uint32_t id, int frame, DrawState&) -> Surface8* {
            const auto f = d3gr_frame(resources.entry(id), frame);
            if (!f) return nullptr;
            sprite = {f->width, f->height, {f->pixels.begin(), f->pixels.end()}};
            return &sprite;
        };
        auto resolve = [&](unsigned handle) -> Surface8& {
            if (handle < 1 || handle > 3) throw Unmapped{0x412fe0};
            return surfaces[handle - 1];
        };
        auto checksum = [&]() {
            std::vector<std::uint8_t> bytes(state.begin() + 8, state.end());
            for (const auto& s : surfaces) bytes.insert(bytes.end(), s.pixels.begin(), s.pixels.end());
            return crc32(bytes);
        };
        SoftwareBlitter blitter;
        DrawState ds;
        ds.skip_drawing = true;
        NoticeLayers screen(resources, blitter, ds, {3, 38, 2, 37}, fetch, resolve, {});
        const auto label = "notice layer at x=" + std::to_string(c.x) + " counter=" + std::to_string(c.counter);
        try {
            screen.draw(m, 1, c.layer);
            const auto drawn = checksum();
            screen.erase_layer(m, 1, c.layer);
            suite.report(label, drawn == c.drawn && checksum() == c.erased);
        } catch (const Unmapped&) {
            suite.report(label, false);
        }
    }
}

void tips_frames(Suite& suite, MainMenu& screen) {
    struct Frame { unsigned message, point, rng, deadline, flags, maps, pixels; };
    constexpr Frame frames[] = {
#include "tip_frame_refs.inc"
    };
    const auto& m = screen.memory;
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned base, unsigned size) {
        for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(base + j, 0));
    };
    for (unsigned i = 0; i < std::size(frames); ++i) {
        const auto& f = frames[i];
        Passage result{};
        if (f.message) result = screen.input(f.message, f.point, [](unsigned) {});
        if (i && !result.unported) result = screen.idle(1160 + 80 * i);
        bytes.clear();
        append(0x4ba514, 16);
        append(0x4b33ac, 12);
        const auto flags = crc32(bytes);
        bytes.clear();
        append(0x57a990, 0x4800);
        const auto maps = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool equal = !result.unported && !m.u32(0x542530, 0) && m.u32(0x4b2744, 0) == f.deadline &&
                           screen.rng.state() == f.rng && flags == f.flags && maps == f.maps && pixels == f.pixels;
        suite.report("level 1 tips frame " + std::to_string(i+1), equal);
        if (!equal) {
            suite.out << "  stop " << std::hex << result.unported << " rng " << screen.rng.state()
                      << " flags " << flags << " maps " << maps << " pixels " << pixels << std::dec << '\n';
            if (result.unported) break;
        }
    }
}

void tip_buttons(Suite& suite, MainMenu& screen) {
    struct Step {
        unsigned msg, x, y, result, writes, saved, down, visible, tip, next, close, enabled,
                 hint, duration, flags, text;
    };
    constexpr Step cases[] = {
#include "tip_button_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4ba514, 60, 0);
    m.w32(0x4ba520, 1, 0);
    m.w8(0x4b264c, 2, 0);
    m.w32(0x4b271c, 123, 0);
    m.w16(0x4b2720, 960, 0);
    m.w8(0x544016, 65, 0);
    unsigned writes = 0, saved = 0;
    screen.save_tips = [&](unsigned value) {
        ++writes;
        saved = value;
        return true;
    };
    unsigned index = 0;
    for (const auto& c : cases) {
        const auto result = screen.input(c.msg, c.x | (c.y << 16), [](unsigned) {});
        suite.report("tips input " + std::to_string(++index),
                     !result.unported && result.value == c.result && writes == c.writes && saved == c.saved &&
                     m.u32(0x4b33c4, 0) == c.down && m.u32(0x4b2648, 0) == c.visible &&
                     m.u32(0x4ba514, 0) == c.tip && m.u32(0x4ba518, 0) == c.next &&
                     m.u32(0x4ba51c, 0) == c.close && m.u32(0x4ba520, 0) == c.enabled &&
                     m.u32(0x4b271c, 0) == c.hint && m.u16(0x4b2720, 0) == c.duration &&
                     m.u8(0x4b264c, 0) == c.flags && m.u8(0x544016, 0) == c.text);
    }
    screen.save_tips = {};
}

// Serialize linked values, never allocation addresses. Match the order
// in checks/ww1/check-live-loop.py, including empty lists and nested arguments.
unsigned live_lists(const Memory& m) {
    std::vector<std::uint8_t> bytes;
    auto append = [&](unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    for (unsigned u = 0x4ea7a0; u < 0x4f1f28; u += 120) {
        unsigned last = 0;
        for (auto node = m.u32(u + 4, 0); node; node = m.u32(node + 8, 0)) {
            bytes.push_back(1);
            append(node, 8);
            last = node;
        }
        if (last != m.u32(u + 8, 0)) return 0;
        bytes.push_back(0);
    }
    auto chain = [&](unsigned head) {
        for (auto node = head; node; node = m.u32(node + 4, 0)) {
            bytes.push_back(1);
            append(node, 4);
        }
        bytes.push_back(0);
    };
    for (unsigned t = 0x50451c; t < 0x5424a0; t += 124) {
        chain(m.u32(t + 0x51, 0));
        chain(m.u32(t + 0x31, 0));
    }
    auto arguments = [&](auto& self, unsigned head) -> void {
        for (auto node = head; node; node = m.u32(node + 8, 0)) {
            bytes.push_back(1);
            append(node + 4, 4);
            const auto value = m.u32(node, 0);
            switch (m.u32(node + 4, 0)) {
            case 1: chain(value); break;
            case 3: append(value, 8); break;
            case 4: append(value, 4); break;
            case 5: self(self, value); break;
            default: append(node, 4); break;
            }
        }
        bytes.push_back(0);
    };
    for (unsigned i = 0; i < 50; ++i) {
        const auto r = m.u32(0x5e0ae0 + 4 * i, 0);
        bytes.push_back(r != 0);
        if (!r) continue;
        append(r, 8);
        append(r + 16, 2);
        arguments(arguments, m.u32(r + 8, 0));
        chain(m.u32(r + 12, 0));
    }
    return crc32(bytes);
}

// check-visibility-reference.py checks every call to 0x440778 with
// the whole pass map closed. Retain repeated visits in the CRC.
void exhausted_destinations(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP destination exhaustion: no WW.EXE\n";
        return;
    }
    Memory m;
    std::vector<std::uint8_t> bytes(0x57f1b0 - 0x4b2500);
    const auto initialized = exe->bytes(0x4b2500, 0x8700);
    std::copy(initialized.begin(), initialized.end(), bytes.begin());
    m.map(0x4b2500, std::span(bytes));
    m.map(0x4b193c, exe->bytes(0x4b193c, 0x14));
    struct SearchCase { unsigned x, y, count, crc, result; int distance; };
    constexpr SearchCase cases[] = {
        {96, 96, 37055, 0xfa042495, 0, 13576},
        {1, 1, 72963, 0x03ec1c43, 0xbf00bf, 26870},
        {0, 0, 72965, 0x97484fe3, 0xbf00bf, 27011},
        {191, 191, 72965, 0xe7b8b7af, 0, 27011},
        {190, 1, 72963, 0x0653442e, 0xbf0000, 26870},
        {0, 100, 30013, 0x884b42c8, 100, 14142},
    };
    for (const auto& c : cases) {
        const auto goal = c.x | (c.y << 16);
        std::vector<unsigned> visits;
        const auto result = search_destination(m, 1, 0xa0040, goal, &visits);
        std::vector<std::uint8_t> stream;
        stream.reserve(4 * visits.size());
        for (auto cell : visits)
            for (unsigned shift = 0; shift < 32; shift += 8) stream.push_back(cell >> shift);
        suite.report("exhausted destination " + std::to_string(c.x) + "," + std::to_string(c.y),
                     visits.size() == c.count && crc32(stream) == c.crc && result == c.result &&
                     route_distance(m, result, goal) == c.distance);
    }
}

// check_blocked_entrance and check_open_entrance in check-visibility-reference.py.
void building_routes(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP building routes: no WW.EXE\n";
        return;
    }
    enum class Exit { none, straight, detour, blocked };
    struct Case { const char* name; bool retry; unsigned end; Exit exit = Exit::none; };
    constexpr Case cases[] = {
        {"request south", false, 0xb0043}, {"retry south", true, 0xb0043},
        {"request ring", false, 0xc0044}, {"retry ring", true, 0xc0044},
        {"queue entrance", false, 0xa0043}, {"queue interior", false, 0x90043},
        {"straight exit", false, 0xc0044, Exit::straight},
        {"exit detour", false, 0xc0044, Exit::detour},
        {"blocked exit", false, 0xc0044, Exit::blocked},
    };
    for (const auto& [name, retry, end, exit] : cases) {
        const bool leaving = exit != Exit::none;
        const bool open = end == 0xa0043 || end == 0x90043;
        Memory m;
        Heap heap(m);
        std::vector<std::uint8_t> bytes(0x6124a1 - 0x4b2500);
        auto maps = std::span(bytes).subspan(kPassMaps - 0x4b2500, kPassMapsSize);
        const auto initialized = exe->bytes(0x4b2500, 0x8700);
        std::copy(initialized.begin(), initialized.end(), bytes.begin());
        m.map(0x4b2500, std::span(bytes));
        m.map(0x4b193c, exe->bytes(0x4b193c, 0x14));
        constexpr unsigned t = 0x5044a0 + 124, u = 0x4ea7a0 + 120, house = t + 124;
        m.w16(0x4b26d0, 1, 0);
        m.w8(0x4b342c, 1, 0);
        m.w16(t, 0x20c, 0);
        m.w16(t + 2, 1, 0);
        m.w32(t + 4, 0xa0040, 0);
        m.w8(t + 9, 3, 0);
        m.w8(t + 16, 2, 0);
        m.w8(t + 24, 1, 0);
        m.w16(u, 1, 0);
        m.w16(u + 20, 0x102, 0);
        m.w8(u + 28, 4, 0);
        m.w8(u + 30, 3, 0);
        m.w32(u + 84, 0xa0042, 0);
        m.w16(house, 0x102, 0);
        m.w16(house + 2, 1, 0);
        m.w32(house + 4, leaving ? 0x9003f : 0x80042, 0);
        if (leaving) {
            m.w16(t + 14, 2, 0);
            m.w32(u + 84, end, 0);
        }
        bool ok = true;
        for (unsigned y = 7; y <= 13; ++y) {
            for (unsigned x = 61; x <= 69; ++x) {
                unsigned word = x == 64 && y == 10 ? 0x801 : 0x800;
                if (leaving) {
                    if (x >= 63 && x <= 65 && y >= 9 && y <= 11 && word != 0x801)
                        word = x == 64 && y == 11 && exit != Exit::blocked ? 0x802 : 0xe002;
                    if (exit == Exit::detour && x == 66 && y == 12) word = 0xe000;
                } else if (x >= 66 && x <= 68 && y >= 8 && y <= 10) {
                    const bool floor = x == 67 && open && y >= (end >> 16);
                    word = floor ? 0x802 : 0xe002;
                }
                if (!leaving && end == 0xc0044 && x == 67 && y == 11) word = 0xe000;
                m.w16(0x4f1f28 + 2 * (192 * y + x), word, 0);
                ok &= !refresh_cell(m, maps, x, y).unported;
            }
        }
        if (leaving) {
            const auto request = unit_route(m, heap, 1, 0xa0040, end);
            ok &= !request.unported && !request.value && m.u32(0x5e1dc0, 0);
            const auto result = consume_route(m, heap, maps);
            const bool blocked = exit == Exit::blocked;
            ok &= !result.unported && !m.u32(0x5e1dc0, 0) && !m.u32(u + 35, 0) &&
                  m.u32(0x612498, 0) == end && m.u32(t + 16, 0) == (blocked ? 0x80000u : 2u);
            std::vector<unsigned> expected;
            if (!blocked) expected = {0xb0040, end};
            if (exit == Exit::detour) expected = {0xb0040, 0xc0041, 0xb0042, end};
            auto point = m.u32(u + 4, 0);
            unsigned last = 0;
            for (auto cell : expected) {
                if (!point) { ok = false; break; }
                ok &= m.u32(point, 0) == cell && !m.u32(point + 4, 0);
                last = point;
                point = m.u32(point + 8, 0);
            }
            suite.report(std::string("building ") + name, ok && !point &&
                         last == m.u32(u + 8, 0) && heap.live_blocks() == expected.size());
            replace_route(m, heap, u, 0);
            continue;
        }
        if (retry) {
            const auto old = calloc_41056c(m, heap, 12);
            if (old.unported) throw Unmapped{old.unported};
            m.w32(old.value, 0x80042, 0);
            replace_route(m, heap, u, old.value);
        }
        auto result = retry ? retry_unit_route(m, heap, 1, maps) : unit_route(m, heap, 1, 0xa0040, 0x80042);
        if (open && !result.unported) {
            const auto request = m.u32(0x5e1dc0, 0);
            ok &= !result.value && request && m.u32(request + 10, 0) == 67 &&
                  m.u32(request + 14, 0) == (end >> 16) && m.u32(u + 35, 0) == 0x200000;
            result = consume_route(m, heap, maps);
            ok &= m.u32(0x612498, 0) == end;
        } else ok &= result.value != 0;
        if (result.unported) suite.out << "  building stop " << std::hex << result.unported << std::dec << '\n';
        const auto head = m.u32(u + 4, 0), tail = m.u32(u + 8, 0);
        ok &= !result.unported && !m.u32(0x5e1dc0, 0) && !m.u32(u + 35, 0) &&
              m.u32(0x57f1a4, 0) == (end == 0xc0044 ? 141u : 0u) &&
              head && tail && m.u32(tail, 0) == end && !m.u32(tail + 4, 0) && !m.u32(tail + 8, 0) &&
              (open ? head != tail && m.u32(head, 0) == 0xb0042 && !m.u32(head + 4, 0) &&
                      m.u32(head + 8, 0) == tail : head == tail);
        replace_route(m, heap, u, 0);
        suite.report(std::string("building ") + name, ok && heap.live_blocks() == !retry);
    }
}

// After frame 446, block three map bytes as in check-live-loop.py --search.
// Restore them before continuing the same mission.
void check_destination_ring(Suite& suite, Memory& m) {
    constexpr unsigned first = 0x57cd90 + 24 * 62 + 3;
    std::array<unsigned, 3> saved{};
    for (unsigned i = 0; i < saved.size(); ++i) {
        saved[i] = m.u8(first + 24 * i, 0);
        m.w8(first + 24 * i, 0, 0);
    }
    std::vector<unsigned> visits;
    const auto point = search_destination(m, 8, 0x410018, 0x3f0019, &visits);
    for (unsigned i = 0; i < saved.size(); ++i) m.w8(first + 24 * i, saved[i], 0);
    suite.report("level 1 blocked destination ring",
                 point == 0x3d0018 && route_distance(m, point, 0x3f0019) == 223 &&
                 visits == std::vector<unsigned>{0x400018, 0x3f0018, 0x3e0018, 0x3e0019,
                                                  0x3e001a, 0x3f001a, 0x40001a, 0x400019,
                                                  0x400018, 0x3f0018, 0x3e0018, 0x3d0018});
}

enum class LiveVariant {
    ordinary, fast_blocker, slow_blocker, radius_11, radius_12, queued_turn,
    retry_direct, retry_detour, successive, perimeter, exit_strip, health, selected, enclosed, sealed, limit, moving, fixed, removed, surviving
};

// Continue from the normal first level 1 Flip, one timer per deadline.
void live_loop(Suite& suite, MainMenu& screen, LiveVariant variant) {
    static constexpr unsigned ordinary[][20] = {
#include "live_refs.inc"
    };
    static constexpr unsigned delayed[][20] = {
#include "blocked_refs.inc"
    };
    static constexpr unsigned slow[][20] = {
#include "slow_refs.inc"
    };
    static constexpr unsigned pursuit[][2][20] = {
        {
#include "pursuit_11_refs.inc"
        }, {
#include "pursuit_12_refs.inc"
        }
    };
    static constexpr unsigned turn[][20] = {
#include "queued_turn_refs.inc"
    };
    static constexpr unsigned exit_frames[][20] = {
#include "exit_refs.inc"
    };
    static constexpr unsigned health_frames[][20] = {
#include "health_refs.inc"
    };
    static constexpr unsigned selected_frames[][20] = {
#include "selected_refs.inc"
    };
    static constexpr unsigned strip[][20] = {
#include "perimeter_refs.inc"
    };
    static constexpr unsigned obstacles[][20] = {
#include "successive_refs.inc"
    };
    static constexpr unsigned direct_retry[][20] = {
#include "retry_direct_refs.inc"
    };
    static constexpr unsigned detour_retry[][20] = {
#include "retry_detour_refs.inc"
    };
    const auto remaining = variant == LiveVariant::retry_direct ? direct_retry :
                           variant == LiveVariant::retry_detour ? detour_retry : nullptr;
    static constexpr unsigned surrounded[][20] = {
#include "enclosed_refs.inc"
    };
    static constexpr unsigned sealed_goal[][20] = {
#include "sealed_refs.inc"
    };
    static constexpr unsigned limited[][20] = {
#include "limit_refs.inc"
    };
    static constexpr unsigned mobile[][20] = {
#include "moving_refs.inc"
    };
    static constexpr unsigned fixed_frames[][20] = {
#include "fixed_refs.inc"
    };
    static constexpr unsigned removed_frames[][20] = {
#include "removed_refs.inc"
    };
    static constexpr unsigned surviving_frames[][20] = {
#include "surviving_refs.inc"
    };
    const bool surviving = variant == LiveVariant::surviving;
    const bool removed = variant == LiveVariant::removed;
    const bool fixed = surviving || removed || variant == LiveVariant::fixed;
    const bool moving = variant == LiveVariant::moving;
    const bool limit = moving || variant == LiveVariant::limit;
    const bool sealed = variant == LiveVariant::sealed;
    const bool enclosed = fixed || sealed || variant == LiveVariant::enclosed;
    const bool selected = variant == LiveVariant::selected;
    const bool health = selected || variant == LiveVariant::health;
    const bool leaving = variant == LiveVariant::exit_strip;
    const bool perimeter = leaving || variant == LiveVariant::perimeter;
    const bool successive = variant == LiveVariant::successive;
    const bool queued = successive || variant == LiveVariant::queued_turn;
    const bool slower = variant == LiveVariant::slow_blocker;
    const bool blocked = slower || variant == LiveVariant::fast_blocker;
    const unsigned radius = variant == LiveVariant::radius_11 ? 11 : variant == LiveVariant::radius_12 ? 12 : 0;
    const auto refs = slower ? slow : blocked ? delayed : ordinary;
    constexpr auto ordinary_frames = std::size(ordinary) - 7;
    const auto frames = health ? 4 : remaining ? 155 : fixed && !removed ? 46 : (perimeter || queued || enclosed || limit) ? 42 : radius ? 41 :
                        slower ? std::size(slow) : blocked ? std::size(delayed) : ordinary_frames;
    const auto prefix = variant == LiveVariant::retry_direct ? "level 1 direct retry frame " :
                        variant == LiveVariant::retry_detour ? "level 1 detour retry frame " :
                        surviving ? "level 1 surviving obstacle frame " :
                        removed ? "level 1 removed obstacle frame " :
                        fixed ? "level 1 fixed obstacle frame " :
                        moving ? "level 1 moving blocker frame " :
                        limit ? "level 1 search limit frame " :
                        sealed ? "level 1 sealed goal frame " :
                        enclosed ? "level 1 enclosed mover frame " :
                        selected ? "level 1 selected health trigger frame " :
                        health ? "level 1 health trigger frame " :
                        leaving ? "level 1 unit exit frame " :
                        perimeter ? "level 1 perimeter frame " :
                        successive ? "level 1 successive obstacles frame " :
                        queued ? "level 1 queued turn frame " :
                        radius ? "level 1 pursuit radius " + std::to_string(radius) + " frame " :
                        slower ? "level 1 slow blocker frame " :
                        blocked ? "level 1 blocked frame " : "level 1 world frame ";
    auto& m = screen.memory;
    std::vector<std::uint8_t> data;
    MainMenu::AiTrace trace;
    MainMenu::AiTrace second, detour, group, retry;
    ObjectiveTrace objectives;
    bool death_sprite = true, overlays = true;
    MainMenu::UnitTrace sound;
    sound.checkpoint = 0;
    unsigned route_distance_at_40 = 0, previous_tail = 0;
    std::array<unsigned, 13> modes{};
    for (unsigned i = 0; i < frames; ++i) {
        const auto label = prefix + std::to_string(i + 1);
        if (remaining && (i == 153 || i == 154)) {
            constexpr auto cell = 0x4f1f28 + 2 * (192 * 73 + 23);
            if (i == 153) {
                constexpr auto t = 0x5044a0 + 124 * 2047;
                m.w8(t + 1, 2, 0);
                m.w16(t + 2, 254, 0);
                m.w32(t + 4, 23 + (73 << 16), 0);
                const auto slot = m.u16(0x5044a2 + 124 * 218, 0);
                previous_tail = m.u32(0x4ea7a8 + 120 * slot, 0);
                if (variant == LiveVariant::retry_direct) m.w32(previous_tail, 0x480018, 0);
                screen.ai_trace = &retry;
            }
            m.w16(cell, (m.u16(cell, 0) & 0xf800) | (i == 153 ? 2047 : 0), 0);
        }
        if (limit && i == 39) {
            const int bottom = moving ? 78 : 76;
            for (int y = 5; y <= bottom; ++y) {
                for (int x = 4; x <= 88; ++x) {
                    if (x != 4 && x != 88 && y != 5 && y != bottom) continue;
                    const auto cell = 0x4f1f28 + 2 * (192 * y + x);
                    m.w16(cell, (m.u16(cell, 0) & 2047) | 0xe000, 0);
                }
            }
            const auto byte = 0x57cd90 + 24 * bottom + 3;
            m.w8(byte, m.u8(byte, 0) & ~0x80, 0);
        }
        if (enclosed && i == 39) {
            const int center = sealed ? 63 : 81;
            for (int y = center - 1; y <= center + 1; ++y) {
                for (int x = 23; x <= 25; ++x) {
                    if (x == 24 && y == center) continue;
                    const auto cell = 0x4f1f28 + 2 * (192 * y + x);
                    m.w16(cell, (m.u16(cell, 0) & 2047) | 0xe000, 0);
                    const auto byte = 0x57cd90 + 24 * y + x / 8;
                    m.w8(byte, m.u8(byte, 0) & ~(0x80 >> (x % 8)), 0);
                }
            }
        }
        if (fixed && i == 39) {
            m.w16(0x5044a0 + 124 * 2047, 0x501, 0);
            if (surviving) m.w16(0x5044a0 + 124 * 2047 + 25, 100, 0);
            m.w32(0x5044a4 + 124 * 2047, 0x500018, 0);
            m.w16(0x4f1f28 + 2 * (192 * 80 + 24), 0xe7ff, 0);
        }
        if (removed && i == 40) {
            m.w16(0x4f1f28 + 2 * (192 * 80 + 24), 0x800, 0);
            const auto byte = 0x57cd90 + 24 * 80 + 3;
            m.w8(byte, m.u8(byte, 0) | 0x80, 0);
        }
        if (health && i == 1) {
            m.w16(0x4ea7a0 + 120 * 37 + 16, 20, 0);
            if (selected) {
                m.w16(0x4b2640, 1, 0);
                m.w16(0x4b274c, 1, 0);
            }
        }
        if (leaving && i == 40) {
            std::array<std::uint8_t, kPassMapsSize> maps;
            for (unsigned j = 0; j < maps.size(); ++j) maps[j] = m.u8(kPassMaps + j, 0);
            const auto old = unlink(m, maps, 102, 124, 151);
            const auto moved = link(m, maps, 102, 64, 190);
            for (unsigned j = 0; j < maps.size(); ++j) m.w8(kPassMaps + j, maps[j], 0);
            suite.report("unit 102 enters exit strip", !old.unported && !moved.unported);
            m.w32(0x5044a4 + 124 * 102, 64 + (190 << 16), 0);
        }
        if (perimeter && !leaving && i >= 40) {
            constexpr auto t = 0x5044a0 + 124 * 2047;
            m.w8(t + 1, 2, 0);
            m.w8(t + 24, 4, 0);
            m.w32(t + 4, 64 + ((150 + i) << 16), 0);
            m.w16(0x4f1f28 + 2 * (192 * 190 + 64), i == 40 ? 0xfff : 0x800, 0);
            if (i == 41) m.w16(0x4f1f28 + 2 * (192 * 191 + 64), 0xfff, 0);
        }
        if (perimeter && i >= 40) {
            sound.exit_actions.clear();
            screen.unit_trace = &sound;
        }
        if (queued && i == 40) {
            m.w32(0x4ea7a0 + 120 * 34 + 84, 0, 0);
            m.w8(0x57cd90 + 24 * 72 + 3, 0, 0);
            if (successive)
                for (auto y : {76, 72}) m.w16(0x4f1f28 + 2 * (192 * y + 24), 0xe000, 0);
        }
        if (radius && i == 39) {
            constexpr auto flags = 0x5044a0 + 124 * 7 + 16;
            m.w8(flags, m.u8(flags, 0) | 16, 0);
            m.w8(0x4b3c45 + 32 * 33, radius, 0);
        }
        if (blocked && (i == 6 || i == 7)) {
            constexpr unsigned cell = 0x4f1f28 + 2 * (192 * 83 + 24), t = 0x5044a0 + 124 * 2047;
            if (i == 6) {
                m.w8(t + 1, 2, 0);
                m.w16(t + 2, 254, 0);
                m.w32(t + 4, 24 + (83 << 16), 0);
                m.w8(t + 16, 2, 0);
                m.w8(0x4ea7a0 + 120 * 254 + 29, slower ? 7 : 10, 0);
            }
            m.w16(cell, (m.u16(cell, 0) & 0xf800) | (i == 6 ? 2047 : 0), 0);
        }
        if (i) {
            const auto page = screen.back().pixels.data();
            if (!blocked && (i == 38 || i == 39 || i == 60)) screen.ai_trace = &trace;
            if (i == 108) screen.ai_trace = &second;
            if (i == 152) screen.ai_trace = &detour;
            if (i == 348) screen.ai_trace = &group;
            if (i == 446) screen.ai_trace = &retry;
            if (i == 284) {
                sound.hit_rolls.clear();
                screen.unit_trace = &sound;
            }
            if (!blocked && i == 158) screen.objective_trace = &objectives;
            if (i == 77 || i == 151 || (fixed && !removed && i == 43)) {
                sound.sounds.clear();
                screen.unit_trace = &sound;
            }
            if (i >= 175 && i < 220) {
                sound.overlays.clear();
                screen.unit_trace = &sound;
            }
            const auto step = screen.idle(1240 + 62 * i);
            if (perimeter && i >= 40) {
                screen.unit_trace = nullptr;
                std::vector<std::array<unsigned, 4>> actions;
                if (!leaving || i == 40)
                    for (unsigned id : {101, 102, 103, 104, 106, 107, 266, 283, 673, 674, 675, 676, 680})
                        actions.push_back({id, leaving ? 102u : 2047u, 64, 150 + i});
                suite.report(label + " action 8 arguments", actions == sound.exit_actions);
            }
            if (fixed && !removed && i == 43) {
                screen.unit_trace = nullptr;
                const std::array<unsigned, 3> request{0x5044a0 + 124 * 2047, 0,
                                                     surviving ? 0x800201e0u : 0x800201e3u};
                suite.report(surviving ? "obstacle damage sound" : "obstacle destruction sound",
                             std::count(sound.sounds.begin(), sound.sounds.end(), request) == 1);
            }
            if (i >= 175 && i < 220) {
                screen.unit_trace = nullptr;
                using Overlay = std::array<unsigned, 6>;
                overlays &= sound.overlays.size() == 2 &&
                    sound.overlays[0] == Overlay{655, 0x80010108, 2, 189, 416, 0} &&
                    sound.overlays[1] == Overlay{667, 0x80010108, 0, 189, 464, 0};
                if (i == 219) suite.report("level 1 overlay draw calls", overlays);
            }
            if (i >= 159 && i <= 171) {
                constexpr auto victim = 0x5044a0 + 124 * 681;
                death_sprite &= unit_frame(m, victim) == (i == 159 ? 42u : 43u) &&
                                m.u8(victim + 8, 0) == (i == 159 ? 2 : (i - 160) / 4);
                if (i == 171) suite.report("level 1 held death sprite", death_sprite);
            }
            if (i == 231 || i == 239) {
                // Unit 7 (slot 34) is still dying when its target 3 (slot 24) dies.
                const bool detached = i == 239;
                suite.report(detached ? "level 1 dying pursuer detached" : "level 1 player 4 unit death",
                    m.u16(0x544495, 0) == 0 && m.u16(0x4eb792, 0) == (detached ? 0 : 3) &&
                    m.u8(0x4eb7a5, 0) == 2 && m.u8(0x50480c, 0) == (detached ? 2 : 0) &&
                    m.u8(0x504814, 0) == (detached ? 128 : 144) && m.u8(0x4eb2f5, 0) == (detached ? 2 : 0));
            }
            if (i == 284) {
                screen.unit_trace = nullptr;
                using Rolls = std::vector<std::array<unsigned, 3>>;
                suite.report("level 1 same-tick idle roll before unit 218",
                             sound.hit_rolls == Rolls{{5, 39, 8320}, {218, 48, 1784}});
                // 0x426cfc reuses thing 3. 0x425210 puts it ahead of 219.
                suite.report("level 1 item drop", m.u8(0x504614, 0) == 5 && m.u8(0x504615, 0) == 6 &&
                    m.u16(0x504618, 0) == 24 && m.u16(0x50461a, 0) == 70 &&
                    m.u16(0x504622, 0) == 219 && m.u16(0x50462d, 0) == 3 && m.u16(0x4f8858, 0) == 0x803);
            }
            if (i == 285) {
                // The item is below the clip rectangle, so inspect the queue itself.
                const auto bucket = m.u32(0x5425ac, 0) + 8 * 0x3fc;
                unsigned matches = 0;
                for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0)) {
                    if (m.u16(n + 26, 0) != 3) continue;
                    if (m.u16(n + 4, 0) == 1 && m.u16(n + 6, 0) == 264 && m.u16(n + 8, 0) == 552 &&
                        m.u32(n + 10, 0) == 0x800100e2 && m.u16(n + 14, 0) == 2 && m.u16(n + 16, 0) == 64 &&
                        m.u16(n + 18, 0) == 6 && m.u32(n + 20, 0) == 0x1246 && !m.u16(n + 24, 0)) ++matches;
                }
                suite.report("level 1 item sprite queue", matches == 1);
            }
            if (i >= 411 && i <= 414) {
                // Sprite, direction and unit +37 for units 105 and 220.
                constexpr unsigned waiting[][6] = {
                    {6,7,0,2,0,0}, {2,0,32,2,0,32}, {0,0,0,0,0,32}, {1,0,0,0,0,0}
                };
                const auto& row = waiting[i - 411];
                const auto matches = [&](unsigned id, unsigned slot, unsigned j) {
                    const auto u = 0x4ea7a0 + 120 * slot;
                    return unit_frame(m, 0x5044a0 + 124 * id) == row[j] &&
                           m.u8(u + 20, 0) == row[j + 1] && m.u8(u + 37, 0) == row[j + 2];
                };
                suite.report(label + " queued route sprites", matches(105, 40, 0) && matches(220, 47, 3));
            }
            if (i == 418 || i == 419)
                suite.report(label + " player 4 balance", m.u32(0x54412c + 257 * 3, 0) == (i == 418 ? 2645u : 5000u));
            if (i == 446) {
                using Routes = std::vector<std::array<unsigned, 4>>;
                using Chain = std::vector<std::array<unsigned, 2>>;
                const auto& solution = retry.solver;
                suite.report("level 1 saved goal and discarded waypoint retry",
                    retry.routes == Routes{{105, 0x3a0018, 0x390018, 0x42df78},
                                           {105, 0x400017, 0x3a0018, 0x42da38}} &&
                    m.u32(0x4ebab4, 0) == 0x390018);
                const auto head = m.u32(0x4eba64, 0), tail = m.u32(0x4eba68, 0);
                suite.report("level 1 single surviving detour",
                    solution.chains[0] == Chain{{0x400017, 0}, {0x3f0017, 100}, {0x3e0018, 241}} &&
                    solution.chains[1].empty() && solution.costs[0] == 641 &&
                    m.u32(0x612490, 0) == 2 && m.u32(0x612494, 0) == 1 &&
                    head && tail && m.u32(head, 0) == 0x3f0017 && m.u32(head + 8, 0) == tail &&
                    m.u32(tail, 0) == 0x3a0018 && !m.u32(tail + 8, 0));
            }
            if (i >= 659 && i <= 661) {
                constexpr auto thing = 0x5044a0 + 124 * 682;
                const bool expired = i == 661;
                const auto count = m.u32(0x4b3ae4, 0);
                bool match = count == (expired ? 8u : 9u);
                unsigned contacts = 0;
                for (unsigned j = 0; match && j < count; ++j) {
                    const auto entry = 0x5425c1 + 9 * j;
                    if (m.u16(entry, 0) == 682 + 2048 && m.u8(entry + 7, 0) == 31) {
                        ++contacts;
                        match = m.u16(entry + 3, 0) == 661 - i;
                    }
                }
                suite.report(expired ? "level 1 unit 682 contact expires" :
                    "level 1 unit 682 contact countdown",
                    match && contacts == (expired ? 0u : 1u) &&
                    m.u8(thing + 17, 0) == (expired ? 65 : 81) && !m.u8(thing + 23, 0));
            }
            if (i == 466) {
                constexpr unsigned events[][2] = {
                    {2049,15}, {2317,15}, {2329,15}, {105,1}, {218,1}, {1,1}, {2,1}, {4,1}, {682,1},
                    {2049,31}, {2050,31}, {2153,31}, {2052,31}, {2266,31}, {2730,31}, {2056,31},
                    {2311,31}, {8,0}, {263,0}
                };
                bool match = m.u32(0x4b3ae4, 0) == std::size(events);
                for (unsigned j = 0; match && j < std::size(events); ++j) {
                    const auto entry = 0x5425c1 + 9 * j;
                    match = m.u16(entry, 0) == events[j][0] && m.u8(entry + 7, 0) == events[j][1];
                }
                suite.report("level 1 contact events after unit 6 dies", match);
            }
            if (i == 445) check_destination_ring(suite, m);
            if (i == 348) {
                suite.report("level 1 category 4 group order", group.order[13] == 4 &&
                    group.order[15] == 263 && group.order[16] == 5 && group.order[17] == 0);
            }
            if (i == 172) {
                const auto link = [&](unsigned n, unsigned offset) {
                    return m.u16(0x5044a0 + 124 * n + offset, 0);
                };
                bool cleared = true;
                for (unsigned j = 0; j < 124; j += 4)
                    cleared &= m.u32(0x5044a0 + 124 * 681 + j, 0) == 0;
                for (unsigned j = 0; j < 120; j += 4)
                    cleared &= m.u32(0x4ea7a0 + 120 * 80 + j, 0) == 0;
                suite.report("level 1 unit 681 removal", cleared &&
                    m.u16(0x544190, 0) == 7 && m.u8(0x544150, 0) == 1 &&
                    m.u16(0x4f86d6, 0) == 0xf800 && m.u16(0x5441b9, 0) == 682 &&
                    link(680, 77) == 682 && link(682, 75) == 680 &&
                    link(6, 61) == 682 && link(682, 59) == 6 && link(682, 63) == 0);
            }
            if (i == 158 || i == 159) {
                const unsigned calls = i == 159 ? 8 : 0;
                bool match = objectives.races.size() == calls && objectives.polls.size() == calls;
                for (unsigned player = 1; match && player <= calls; ++player)
                    match = objectives.races[player - 1] == std::array<unsigned, 3>{2, player, player == 4} &&
                            objectives.polls[player - 1] == std::array<unsigned, 2>{player, player == 4};
                suite.report(i == 159 ? "level 1 first objective poll" : "level 1 before objective poll",
                             match && !m.u32(0x4b274e, 0) && !m.u16(0x4b2752, 0));
                if (i == 159) screen.objective_trace = nullptr;
            }
            if (remaining && i == 153) {
                const auto slot = m.u16(0x5044a2 + 124 * 218, 0);
                const auto head = m.u32(0x4ea7a4 + 120 * slot, 0), tail = m.u32(0x4ea7a8 + 120 * slot, 0);
                if (variant == LiveVariant::retry_direct)
                    suite.report("direct retry keeps surviving point", head && head == tail && tail == previous_tail);
                else
                    suite.report("queued retry replaces surviving point", head && tail && head != tail &&
                        tail != previous_tail && retry.solver.args == std::array<unsigned, 4>{218, 0x4a0017, 0x420018, 0x42dacc});
            }
            if (i == 152) {
                const auto& solution = detour.solver;
                using Chain = std::vector<std::array<unsigned, 2>>;
                suite.report("level 1 detour candidates and totals",
                             solution.args == std::array<unsigned, 4>{218, 0x4a0017, 0x420018, 0x42da38} &&
                             solution.chains[0] == Chain{{0x470018, 0}, {0x460017, 141}, {0x450018, 282}} &&
                             solution.chains[1] == Chain{{0x470018, 0}, {0x460019, 141}, {0x450018, 282}} &&
                             solution.costs == std::array<unsigned, 2>{841, 923} &&
                             m.u32(0x612490, 0) == 2 && m.u32(0x612494, 0) == 1 &&
                             m.u8(0x5044a8 + 124 * 681, 0) == 1 && !m.u32(0x5e1dc0, 0));
            }
            if (i == 151) {
                screen.unit_trace = nullptr;
                const auto& death = ordinary[ordinary_frames + 6];
                suite.report("level 1 death sound", std::any_of(sound.sounds.begin(), sound.sounds.end(),
                    [&](const auto& call) { return std::equal(call.begin(), call.end(), death); }));
            }
            if (i == 77) {
                screen.unit_trace = nullptr;
                sound.pursuit[17] = m.u32(0x5e0ad0, 0);
                sound.pursuit[18] = m.u8(0x4b6d84, 0);
                const auto& expected = ordinary[ordinary_frames + 4];
                for (unsigned j = 0; j < sound.pursuit.size(); ++j)
                    if (sound.pursuit[j] != expected[j])
                        suite.out << "  impact field " << j << " got " << sound.pursuit[j] << " expected " << expected[j] << '\n';
                suite.report("level 1 pursuit sound and impact", std::equal(sound.pursuit.begin(), sound.pursuit.end(), expected));
            }
            screen.ai_trace = nullptr;
            if (i == 39) route_distance_at_40 = m.u32(0x57f1a4, 0);
            if (i == 60) {
                for (unsigned j = 0; j < modes.size(); ++j) modes[j] = m.u32(0x4b6560 + 4 * j, 0);
            }
            if (step.unported || screen.front().pixels.data() != page) {
                suite.out << "  live stop " << std::hex << step.unported << std::dec << '\n';
                suite.report(label, false);
                return;
            }
        }
        const auto& expected = remaining && i >= 153 ? remaining[i - 153] :
                               fixed && i >= 39 ? (removed ? removed_frames : surviving ? surviving_frames : fixed_frames)[i - 39] :
                               limit && i >= 39 ? (moving ? mobile : limited)[i - 39] :
                               enclosed && i >= 39 ? (sealed ? sealed_goal : surrounded)[i - 39] :
                               health && i ? (selected ? selected_frames : health_frames)[i - 1] :
                               perimeter && i >= 40 ? (leaving ? exit_frames : strip)[i - 40] :
                               queued && i >= 40 ? (successive ? obstacles : turn)[i - 40] :
                               radius && i >= 39 ? pursuit[radius - 11][i - 39] : refs[i];
        unsigned field = 0;
        bool ok = !limit || i != 39 || (m.u32(0x612490, 0) == 513 && m.u8(0x6124a0, 0) == (moving ? 4 : 1));
        if (health && i)
            ok &= m.u16(0x4b2640, 0) == selected && m.u16(0x4b274c, 0) == selected && !m.u32(0x4b2704, 0);
        if (fixed && i >= 39) {
            constexpr unsigned t = 0x5044a0 + 124 * 7;
            constexpr unsigned u = 0x4ea7a0 + 120 * 34;
            const bool destroyed = !removed && !surviving && i >= 43;
            const bool restored = destroyed || (removed && i >= 40);
            const bool pursuing = !removed && i >= 40 && !destroyed;
            const auto flags = destroyed ? 0x80081090u : restored ? 0x80000082u :
                               i > 43 ? 0x800010d0u : i == 43 ? 0x80001090u : 0x80000080u;
            ok = m.u8(0x6124a0, 0) == (destroyed ? 1 : 2) &&
                 m.u32(u + 84, 0) == (restored ? 0x3e0017u : pursuing ? 0x500018u : 0x3f0018u) &&
                 m.u16(u + 2, 0) == (pursuing ? 2047 : 0) && m.u8(u + 21, 0) == pursuing &&
                 m.u32(u + 35, 0) == 9216 && m.u32(t + 16, 0) == flags &&
                 m.u32(t + 20, 0) == (removed && restored ? 0u : i >= 40 ? 2u : 1u) &&
                 m.u16(t + 25, 0) == (pursuing || destroyed ? 15384 : 0) &&
                 m.u32(u + 97, 0) == (restored ? 0u : 11u) && m.u32(u + 101, 0) == (restored ? 0u : 15384u) &&
                 !m.u8(u + 105, 0) && !m.u16(u + 106, 0) && !m.u32(u + 108, 0) &&
                 !m.u32(u + 112, 0) && m.u32(u + 116, 0) == 11927;
            if (!removed) {
                constexpr auto obstacle = 0x5044a0 + 124 * 2047;
                ok &= m.u16(0x4f1f28 + 2 * 15384, 0) == (destroyed ? 0xe000 : 0xe7ff);
                std::array<unsigned, 31> record{};
                if (!destroyed) {
                    record[0] = 0x501;
                    record[1] = 0x500018;
                }
                if (surviving) {
                    record[4] = i >= 43 ? 0x1000 : 0;
                    record[6] = (i >= 43 ? 84u : 100u) << 8;
                }
                for (unsigned j = 0; j < record.size(); ++j)
                    ok &= m.u32(obstacle + 4 * j, 0) == record[j];
            }
        }
        auto check = [&](unsigned got) {
            if (got != expected[field]) {
                suite.out << "  live field " << field << " got " << std::hex << got << " expected "
                          << expected[field] << std::dec << '\n';
                ok = false;
            }
            ++field;
        };
        check(screen.rng.state());
        check(m.u32(0x542530, 0));
        check(m.u32(0x4b2744, 0));
        constexpr unsigned regions[][2] = {
            {0x5044a0,2048*124}, {0x4ea7a0,255*120}, {0x544122,12*257}, {0x580a80,13*0x7628},
            {0x4f1f28,0x12000}, {0x57a990,0x4800}, {0x545190,0x480}, {0x556410,0x480},
            {0x4c2de8,0x1400}, {0x4b3ae4,4}, {0x5425b8,0x1a5e}
        };
        for (auto [base,size] : regions) {
            data.resize(size);
            for (unsigned j = 0; j < size; ++j) data[j] = m.u8(base + j, 0);
            if (base == 0x5044a0) {
                for (unsigned offset : {0x31, 0x51}) for (unsigned j = offset; j < size; j += 124) {
                    std::fill_n(data.begin() + j, 4, 0);
                    data[j] = m.u32(base + j, 0) != 0;
                }
            } else if (base == 0x4ea7a0) {
                for (unsigned j = 4; j < size; j += 120) {
                    const auto a = m.u32(base + j, 0), b = m.u32(base + j + 4, 0);
                    std::fill_n(data.begin() + j, 8, 0);
                    data[j] = a != 0;
                    data[j + 4] = !b ? 0 : b == a ? 1 : 2;
                }
            }
            check(crc32(data));
        }
        check(crc32(screen.minimap().pixels));
        for (auto [base, size] : {std::pair{0x4e9800, 100 * 40}, {0x503f28, 200 * 7}}) {
            data.resize(size);
            for (int j = 0; j < size; ++j) data[j] = m.u8(base + j, 0);
            check(crc32(data));
        }
        check(crc32(screen.front().pixels));
        check(crc32(screen.back().pixels));
        check(live_lists(m));
        suite.report(label, ok && field == std::size(refs[0]));
        if (!blocked && i == 73) {
            const auto& sight = ordinary[ordinary_frames + 3];
            const auto from = m.u32(0x5044a4 + 124 * 219, 0x45cf12);
            data.clear();
            unsigned clear = 0;
            for (unsigned y = 1; y < 96; ++y)
                for (unsigned x = 1; x < 96; ++x) {
                    data.push_back(clear_line(m, from, x | (y << 16), 219, 681));
                    clear += data.back();
                }
            suite.report("level 1 pursuit line of sight", crc32(data) == sight[0] && clear == sight[1]);
        }
    }
    if (variant != LiveVariant::ordinary) return;
    // Arguments, both score returns and the dispatch at 0x494d23.
    const auto& order = refs[frames];
    const auto& route = ordinary[ordinary_frames + 1];
    bool match = trace.consumer[0] == order[18] && trace.consumer[1] == order[19];
    if (!match) suite.out << "  AI consumer thing, id " << std::hex << trace.consumer[0]
                          << " " << trace.consumer[1] << std::dec << '\n';
    for (unsigned j = 0; j < trace.order.size(); ++j) {
        if (trace.order[j] == order[j]) continue;
        suite.out << "  AI order field " << j << " got " << trace.order[j] << " expected " << order[j] << '\n';
        match = false;
    }
    suite.report("level 1 first AI order", match);
    suite.report("level 1 first pursuit route", std::equal(trace.follow.begin(), trace.follow.end(), route) &&
                 route_distance_at_40 == route[4]);
    const auto& count = ordinary[ordinary_frames + 2];
    suite.report("level 1 AI unit count and modes", std::equal(trace.count.begin(), trace.count.end(), count) &&
                 std::equal(modes.begin(), modes.end(), count + 3));
    const auto& next = ordinary[ordinary_frames + 5];
    suite.report("level 1 second AI order, reused row and decision",
                 std::equal(second.order.begin(), second.order.end(), next) && second.decision == next[18]);

    // check-live-loop.py --contact selects player 4's unit 101 after frame 700.
    constexpr unsigned actor = 0x5044a0 + 124 * 101, unit = 0x4ea7a0 + 120 * 36;
    const auto contact = [&](bool active, unsigned expected_crc) {
        std::array<std::uint8_t, 244> records{};
        for (unsigned j = 0; j < records.size(); ++j)
            records[j] = m.u8(j < 124 ? actor + j : unit + j - 124, 0);
        // The two heaps assign different addresses. Preserve pointer presence.
        for (unsigned offset : {49u, 81u}) {
            records[offset] = m.u32(actor + offset, 0) != 0;
            std::fill_n(records.begin() + offset + 1, 3, 0);
        }
        return crc32(records) == expected_crc &&
               m.u16(0x4b2640, 0) == (active ? 101 : 0) && m.u16(0x4b274c, 0) == (active ? 101 : 0) &&
               m.u8(0x4b264c, 0) == 0xf0 && m.u8(0x4b2658, 0) == active &&
               m.u32(0x4b3ae4, 0) == (active ? 7u : 6u);
    };
    suite.report("level 1 foreign contact initial", contact(false, 0xf43a4649));
    for (unsigned i : {700u, 701u}) {
        const bool subtype4 = i == 701;
        if (subtype4) {
            m.w8(actor, 4, 0);
            m.w8(unit + 30, 1, 0);
            m.w8(actor + 8, 3, 0);
        }
        m.w16(0x4b2640, 101, 0);
        m.w16(0x4b274c, 101, 0);
        m.w8(0x4b2658, 1, 0);
        m.w16(actor + 16, 0x1081, 0);
        const auto event = add_event(m, 101 + 2048, 1, 31, [](int, std::uint32_t) { return false; });
        const auto label = "level 1 selected foreign contact " + std::to_string(i + 1);
        suite.report(label, !event.unported && contact(true, subtype4 ? 0xe87caefa : 0xc01c617c));
        sound.sounds.clear();
        sound.selection_sounds.clear();
        screen.unit_trace = &sound;
        const auto expiry = screen.idle(1240 + 62 * i);
        screen.unit_trace = nullptr;
        const std::array<unsigned, 3> request{actor, 0, 0x800201ee};
        suite.report(label + " expiry", !expiry.unported && contact(false, subtype4 ? 0xb715e6fc : 0xf43a4649) &&
                     std::count(sound.sounds.begin(), sound.sounds.end(), request) == int(subtype4));
        if (subtype4) {
            data.clear();
            for (unsigned j = 0; j < 0x4800; ++j) data.push_back(m.u8(0x57a990 + j, 0));
            suite.report(label + " footprint search", m.u8(0x57f1ae, 0) == 2 &&
                         m.u32(0x57f1a4, 0) == 0x5c81 && crc32(data) == 0xbce587c5);
            const std::array<unsigned, 2> restored{101, 0x80020075};
            const auto& calls = sound.selection_sounds;
            suite.report(label + " selection sound", std::find(calls.begin(), calls.end(), restored) != calls.end() &&
                         !m.u32(0x4b2704, 0));
        }
        if (expiry.unported) suite.out << "  stop " << std::hex << expiry.unported << std::dec << '\n';
    }
}

void first_world(Suite& suite, MainMenu& screen, unsigned scenario, LiveVariant variant = LiveVariant::ordinary) {
    constexpr unsigned refs[][66] = {
#include "world_refs.inc"
    };
    auto& m = screen.memory;
    const bool pending = scenario == 4;
    bool ok = !pending || !screen.idle(1198).unported;
    constexpr unsigned point = (240u << 16) | 345;
    m.w32(0x4c2c25, point, 0);
    screen.save_tips = [](unsigned value) { return value == 1; };
    for (auto msg : {0x201, 0x202})
        ok &= !screen.input(msg, point, [](unsigned) {}).unported;
    if (pending) {
        const auto page = screen.back().pixels.data();
        ok &= !screen.idle(1240).unported && page == screen.front().pixels.data() && !m.u32(0x542530, 0);
    }
    if (scenario == 5) m.w32(0x4c2c25, (240u << 16) | 517, 0);
    if (scenario == 6) m.w16(0x4b60ee, 3, 0);
    if (scenario == 7 || scenario == 8) {
        m.w32(0x4c2c25, (240u << 16) | 300, 0);
        m.w32(0x4b33b0, 1, 0);
        unsigned a = 0x4c2de8;
        for (auto value : {1, 240, 300, 240, 300}) {
            m.w16(a, value, 0);
            a += 2;
        }
        if (scenario == 8) {
            const auto flags = 0x4ea7c5 + 120 * m.u16(0x50451e, 0);
            m.w8(flags, m.u8(flags, 0) | 1, 0);
        }
    }
    if (scenario >= 9 && scenario <= 12) {
        for (auto a : {0x5440f0, 0x5568a0, 0x5e1db0}) m.w32(a, 0x12345678, 0);
        m.w8(0x5044a0 + 281 * 124 + 0x1c, 4, 0);
        m.w16(0x5425c4, 1, 0);
    }
    if (scenario == 9) {
        m.w8(0x5425c8, 11, 0);
        m.w16(0x5425cd, 1, 0);
        m.w16(0x5425d6, 0, 0);
    }
    if (scenario == 10) m.w8(0x50452c, m.u8(0x50452c, 0) | 4, 0);
    if (scenario == 11) m.w8(0x4b2661, 1, 0);
    if (scenario == 12) m.w8(0x5425c8, 5, 0);
    if (scenario == 26 || scenario == 27) {
        constexpr unsigned t = 0x5044a0 + 124, tile = 0x5044a0 + 2047 * 124;
        m.w16(tile, scenario == 26 ? 0x503 : 0x504, 0);
        m.w16(t + 14, 2047, 0);
    }
    if (scenario == 13 || scenario == 14) {
        constexpr unsigned t = 0x5044a0 + 281 * 124, u = 0x4ea7a0 + 3 * 120;
        m.w8(t + 0x25, 7, 0);
        m.w32(u + 0x23, 0x800, 0);
        if (scenario == 13) screen.rng.seed(0);
        else {
            m.w8(t + 9, 3, 0);
            m.w8(u + 0x59, 8, 0);
            m.w8(t + 0x1b, 4, 0);
        }
    }
    if (scenario == 15) {
        m.w16(0x5425cd, 1, 0);
        m.w32(0x57f210, 2, 0);
    }
    if (scenario == 16 || scenario == 23) {
        m.w8(0x4ea7a0 + 120 + 0x14, 7, 0);
        m.w8(0x50451c + 8, 5, 0);
    }
    if (scenario == 17) {
        for (int x : {23, 25}) {
            const unsigned cell = 0x4f1f28 + 2 * (57 * 192 + x);
            m.w16(cell, (m.u16(cell, 0) & 0x7ff) | ((x == 23 ? 12 : 1) << 11), 0);
        }
    }
    if (scenario == 20) {
        m.w8(0x50451c, 5, 0);
        m.w8(0x504524, 3, 0);
    }
    if (scenario == 18) m.w32(0x542530, 14, 0);
    screen.world_clock = [pending] { return pending ? 1273u : 1240u; };
    MainMenu::UnitTrace dispatch{};
    if (scenario == 19) dispatch.checkpoint = 0x41a9b8;
    if (scenario == 21) dispatch.checkpoint = 0x41aad3;
    if (scenario == 22 || scenario == 23) dispatch.checkpoint = 0x41aae1;
    if (scenario == 24) dispatch.checkpoint = 0x41ac1a;
    if (scenario == 25) dispatch.checkpoint = 0;
    const auto old_back = screen.back().pixels.data();
    screen.unit_trace = &dispatch;
    const auto tick = screen.idle(pending ? 1260 : 1240);
    screen.unit_trace = nullptr;
    if (tick.unported != dispatch.checkpoint || (!dispatch.checkpoint && old_back != screen.front().pixels.data())) {
        suite.out << "  world stop " << std::hex << tick.unported << std::dec << '\n';
        ok = false;
    }
    unsigned i = 0;
    auto check = [&](unsigned got) {
        if (got != refs[scenario][i]) {
            suite.out << "  world field " << i << " got " << std::hex << got << " expected "
                      << refs[scenario][i] << std::dec << '\n';
            ok = false;
        }
        ++i;
    };
    check(screen.rng.state());
    auto region = [&](unsigned base, unsigned size) {
        std::vector<std::uint8_t> data(size);
        for (unsigned j = 0; j < size; ++j) data[j] = m.u8(base + j, base+j);
        check(crc32(data));
    };
    constexpr unsigned regions[][2] = {
        {0x542530,4}, {0x4b2744,4}, {0x5440dd,1}, {0x4b2648,5}, {0x5440e2,4},
        {0x4c2db0,16}, {0x4b33ac,12}, {0x5425a0,20}, {0x5424a4,20}, {0x4c4238,72000},
        {0x4e77e8,8192}, {0x4c2dc0,40}, {0x4da4f8,54000}, {0x545190,0x480},
        {0x556410,0x480}, {0x545610,0xb400}, {0x4f1f28,0x12000}, {0x4b3c2c,1}, {0x4b9c1c,2000}
    };
    for (auto [base, size] : regions) region(base, size);
    for (unsigned k = 1; k <= 8; ++k) region(0x580a80 + k * 0x7628 + 0x6c09, 0x480);
    region(0x4c2c24, 17);
    region(0x4c2d55, 25);
    check(crc32(screen.minimap().pixels));
    region(0x4b3ae4, 4);
    region(0x5425b8, 0x1a5e);
    region(0x5440f0, 4);
    region(0x5568a0, 4);
    region(0x5e1db0, 4);
    std::vector<std::uint8_t> bytes;
    auto registers = [&](const auto& args) {
        bytes.clear();
        for (auto arg : args)
            for (unsigned j = 0; j < 4; ++j) bytes.push_back(arg >> (8 * j));
        check(crc32(bytes));
    };
    registers(dispatch.first);
    bytes.clear();
    for (unsigned t = 0x5044a0; t < 0x5424a0; t += 124)
        for (auto d : {20, 21, 22, 23, 28}) bytes.push_back(m.u8(t + d, 0));
    check(crc32(bytes));
    check(crc32(screen.front().pixels));
    check(crc32(screen.back().pixels));
    registers(dispatch.nearby);
    for (auto thing : {dispatch.first[0], dispatch.nearby[1]}) {
        region(thing, 124);
        region(0x4ea7a0 + 120 * m.u16(thing + 2, 0), 120);
    }
    // Keep pointer presence and aliasing independent of the heap base.
    const auto t = dispatch.on_map[0];
    if (!t) {
        suite.report("first world missing on-map unit", false);
        return;
    }
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
    const auto script = m.u32(t + 0x51, 0), head = m.u32(u + 4, 0), tail = m.u32(u + 8, 0);
    bytes.resize(124);
    for (unsigned j = 0; j < 124; ++j) bytes[j] = m.u8(t + j, 0);
    std::fill_n(bytes.begin() + 0x51, 4, 0);
    bytes[0x51] = script != 0;
    check(crc32(bytes));
    bytes.resize(120);
    for (unsigned j = 0; j < 120; ++j) bytes[j] = m.u8(u + j, 0);
    std::fill_n(bytes.begin() + 4, 8, 0);
    bytes[4] = head != 0;
    bytes[8] = !tail ? 0 : tail == head ? 1 : 2;
    check(crc32(bytes));
    registers(std::array<unsigned, 4>{static_cast<unsigned>(dispatch.draw.size()), dispatch.on_map[0],
                                      dispatch.on_map[1], dispatch.on_map[2]});
    bytes.clear();
    for (const auto& args : dispatch.draw)
        for (auto arg : args)
            for (unsigned j = 0; j < 4; ++j) bytes.push_back(arg >> (8 * j));
    bytes.resize(2048 * 12);
    check(crc32(bytes));
    region(0x4c2de8, 0x1400);
    bytes.clear();
    for (unsigned t = 0x5044a0; t < 0x5424a0; t += 124)
        for (auto d : {8, 0x4f, 0x50}) bytes.push_back(m.u8(t + d, 0));
    check(crc32(bytes));
    region(0x57f1f0, 48);
    region(0x4b3413, 13);
    registers(std::array<unsigned, 3>{script ? m.u32(script, 0) : 0, head ? m.u32(head, 0) : 0,
                                      tail ? m.u32(tail, 0) : 0});
    registers(std::array<unsigned, 1>{static_cast<unsigned>(dispatch.sounds.size())});
    bytes.clear();
    for (const auto& args : dispatch.sounds)
        for (auto arg : args)
            for (unsigned j = 0; j < 4; ++j) bytes.push_back(arg >> (8 * j));
    bytes.resize(256 * 12);
    check(crc32(bytes));
    bytes.resize(255 * 120);
    for (unsigned j = 0; j < bytes.size(); ++j) bytes[j] = m.u8(0x4ea7a0 + j, 0);
    for (unsigned offset = 4; offset < bytes.size(); offset += 120) {
        const auto a = m.u32(0x4ea7a0 + offset, 0), b = m.u32(0x4ea7a4 + offset, 0);
        std::fill_n(bytes.begin() + offset, 8, 0);
        bytes[offset] = a != 0;
        bytes[offset + 4] = !b ? 0 : b == a ? 1 : 2;
    }
    check(crc32(bytes));
    region(0x57a990, 0x4800);
    bytes.clear();
    for (unsigned thing = 0x5044a0; thing < 0x5424a0; thing += 124)
        for (auto d : {9,16,17,18,19,0x47,0x48,0x49,0x4a}) bytes.push_back(m.u8(thing + d, 0));
    check(crc32(bytes));
    region(0x4b33c0, 1);
    region(0x4b272a, 4);
    region(0x4b265a, 4);
    region(0x4c2120, 16);
    region(0x4b25a8, 2);
    region(0x5440d9, 1);
    region(0x4b33f4, 8);
    constexpr const char* variants[] = {"after pending tips", "panel boundary", "command cursor",
                                        "unit hit", "excluded unit", "event expiry", "frozen event",
                                        "short event reset", "house event", "idle turn", "speed rescale",
                                        "release counter reset", "mirrored sprite", "shared ground priority",
                                        "marker priorities at frame 15", "level 1 entity pass", "four-frame walker",
                                        "sprite pixels", "fog pixels", "mirrored sprite pixels",
                                        "minimap marker pixels", "level 1 presentation", "tile speed 3", "tile speed 4"};
    suite.report(scenario >= 4 ? std::string("first world ") + variants[scenario - 4] :
                                 "first world faction " + std::to_string(scenario),
                 ok && i == std::size(refs[0]));
    if (scenario == 25 && ok) live_loop(suite, screen, variant);
}

// check-live-loop.py --campaign. This uses the briefing caller's mode
// and leaves the mouse at the center with tips disabled.
// Both generated banks, including unused record tails, followed by
// queries against the currently published bank (checks/ww1/check-cursor.py).
void generated_house_cursor(Suite& suite, MainMenu& screen, unsigned x) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x5440e2, 0xa8ae5457, 0);
    const auto move = screen.pointer(x | (90u << 16));
    constexpr unsigned crcs[] = {0x5bc5c985, 0xc30d9176, 0xd7915cad, 0xc30d9176, 0xd7915cad};
    constexpr struct { int x, y; unsigned thing; } points[] = {
        {86,90,345}, {103,90,345}, {150,294,346}, {462,246,347},
        {445,1,348}, {212,1,349}, {315,125,548}, {350,160,0}
    };
    unsigned tick = 0;
    for (auto crc : crcs) {
        const auto result = screen.idle(++tick * 80);
        std::array<std::uint8_t, 12 + 2 * 0xa00> banks{};
        for (unsigned i = 0; i < banks.size(); ++i)
            banks[i] = m.u8(i < 12 ? 0x4b33ac + i : 0x4c2de8 + i - 12, 0);
        const auto label = "level 4 house x=" + std::to_string(x) + " timer " + std::to_string(tick);
        suite.report(label + " banks and cursor", !move.unported && !result.unported &&
                     m.u32(0x542530, 0) == tick && crc32(banks) == crc &&
                     m.u32(0x4c2c2d, 0) == 0x800100be && m.u8(0x4c2d65, 0) == (tick > 1 && x == 86));
        bool hits = true;
        for (auto point : points)
            for (unsigned owner : {0, 1, 2, 4})
                hits &= sprite_at(m, point.x, point.y, owner) == (tick == 1 || owner == 1 ? 0 : point.thing);
        suite.report(label + " owner filters", hits);
    }
}

// Level 4, house 345. Publish a one-pixel hit on unit 4 for the second
// resolver call, leaving the map links and the house footprint unchanged.
void house_cursor(Suite& suite, MainMenu& screen, unsigned test) {
    auto& m = screen.memory;
    const unsigned x = test == 2 ? 103 : 86, y = test == 2 ? 90 : 60;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x5440e2, 0xa8ae5457, 0);
    const auto move = screen.pointer(x | (y << 16));
    const auto first = screen.idle(80);
    const auto matches = [&](unsigned tick, bool animated) {
        return m.u32(0x542530, 0) == tick && m.u32(0x4c2c2d, 0) == 0x800100be &&
               m.u8(0x4c2d65, 0) == animated;
    };
    bool ok = !move.unported && !first.unported && matches(1, false);
    const unsigned bank = m.u32(0x4b33ac, 0) ^ 1;
    m.w32(0x4b33b0 + 4 * bank, 1, 0);
    unsigned address = 0x4c2de8 + 0xa00 * bank;
    for (auto word : {4u, y, x, y, x}) {
        m.w16(address, word, 0);
        address += 2;
    }
    m.w32(0x546c38, test ? 0x200 : 0, 0);
    const auto second = screen.idle(160);
    suite.report("level 4 unit cursor over house " + std::to_string(test),
                 ok && !second.unported && matches(2, test != 1));
}

namespace command_refs {
#include "command_overlay_refs.inc"
}

// 0x426b34 and 0x426cfc followed by 0x425210. Use the live cell
// chains and passability maps, including the order of stacked objects.
void prepare_foundation_objects(Memory& m, unsigned scenario) {
    struct Object { unsigned kind, sub, x, y; };
    constexpr Object edges[] = {{5,2,86,142}, {6,1,86,142}, {6,2,90,145}, {5,3,90,145}, {6,1,91,145}};
    constexpr Object blocked[] = {{5,1,87,143}, {6,1,87,143}};
    constexpr Object stacked[] = {{5,2,87,143}, {5,3,87,143}, {6,1,87,143}, {6,2,87,143}};
    constexpr Object trap[] = {{5,0,86,142}, {5,3,86,142}};
    constexpr Object direct[] = {{5,0,88,144}};
    constexpr Object north[] = {{5,0,88,143}};
    const Object vehicle[] = {{5, 0, scenario == 24 ? 90u : scenario >= 23 ? 88u : 89u,
                               scenario == 24 ? 142u : scenario >= 23 ? 141u : 143u}};
    const std::span<const Object> cases[] = {edges, blocked, stacked, trap, trap, trap, direct, direct,
                                            north, north, north};
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    for (auto [kind, sub, x, y] : scenario >= 17 ? std::span<const Object>(vehicle) : cases[scenario - 6]) {
        const auto made = kind == 6 ? new_item(m, sub, x, y, 0) : new_thing(m, 5);
        if (made.unported) throw Unmapped{made.unported};
        if (kind == 5) {
            constexpr unsigned sprites[] = {0x800100b5, 0x800100b7, 0x800100b6, 0x80010108};
            const auto t = 0x5044a0 + 124 * made.value;
            m.w8(t, sub, 0);
            m.w16(t + 25, sub && sub <= 2 ? 60 : 0, 0);
            if (!sub) {
                m.w8(t + 24, scenario == 10, 0);
                m.w8(t + 8, scenario == 11, 0);
                constexpr unsigned builder = 0x4ea7a0 + 120 * 2;
                m.w8(builder + 27, 7, 0);
                if (scenario == 12 || scenario >= 14) m.w16(builder + 16, scenario == 15 ? 20 : 100, 0);
                if (scenario >= 14) {
                    if (scenario >= 17) {
                        const int action = scenario == 18 ? 71 : scenario == 19 || scenario == 21 || scenario >= 23 ? 72 : 70;
                        m.w8(builder + 21, action, 0);
                        m.w16(0x5044a0 + 124 * 3 + 25, 88 + 142 * 192, 0);
                        m.w8(t + 24, scenario == 20 || scenario == 25 ? 0 : scenario == 22 ? 1 : 2, 0);
                        if (scenario == 27) m.w8(t + 8, 1, 0);
                        if (scenario == 19 || scenario >= 23) m.w32(0x544124, 5000, 0);
                    } else m.w8(builder + 21, scenario == 16 ? 76 : 74, 0);
                    m.w8(builder + 20, 0, 0);
                    m.w8(0x5044a0 + 124 * 3 + 8, 0, 0);
                    m.w8(0x4b2660, scenario != 22, 0);
                }
            }
            m.w32(t + 4, x | (y << 16), 0);
            m.w32(t + 10, sprites[sub], 0);
        }
        if (auto result = link(m, maps, made.value, x, y); result.unported) throw Unmapped{result.unported};
    }
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
}

void start_blocking_worker(Memory& m) {
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (auto result = start_unit_move(m, maps, 3); result.unported) throw Unmapped{result.unported};
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
}

constexpr std::pair<unsigned, unsigned> removal_site(unsigned removal) {
    if (removal == 4) return {0, 0};
    if (removal == 5) return {190, 80};
    if (removal == 6) return {80, 190};
    return {14, 137};
}

void prepare_vehicle_idle(MainMenu& screen, unsigned arrival, unsigned tick, unsigned removal) {
    auto& m = screen.memory;
    if (removal >= 7 && tick == 221) {
        if (removal == 9 || removal == 10) {
            std::array<std::uint8_t, kPassMapsSize> maps;
            for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
            for (unsigned id = 4; id <= removal - 5; ++id) {
                const auto t = 0x5044a0 + 124 * id;
                const auto old = unlink(m, maps, id, m.u8(t + 4, 0), m.u8(t + 6, 0));
                if (old.unported) throw Unmapped{old.unported};
                const unsigned x = id == 4 ? 14 : 15, y = id == 4 ? 137 : 138;
                m.w16(t + 4, x, 0);
                m.w16(t + 6, y, 0);
                const auto placed = link(m, maps, id, x, y);
                if (placed.unported) throw Unmapped{placed.unported};
            }
            for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
        } else {
            screen.place_foundation(19, 14, 137, removal == 12 ? 2 : 1);
            if (removal == 8) m.w16(0x503f2a + 7 * m.u16(0x506fbe, 0), 100, 0);
            if (removal == 11) screen.place_foundation(19, 22, 137, 1);
        }
        return;
    }
    if (removal && tick == 221) {
        const auto [x, y] = removal_site(removal);
        const auto id = screen.place_vehicle(2, x, y);
        const auto t = 0x5044a0 + 124 * id;
        m.w32(t + 10, m.u32(0x4b4840, 0), 0);
        change_vehicle_hp(m, t, 0x4e9800 + 40 * m.u16(t + 2, 0), 0x4b483c, 100);
        return;
    }
    if ((removal == 2 || (removal >= 4 && removal <= 6)) && tick == 222) {
        m.w8(0x4e9850 + 20, 2, 0);
        m.w8(0x506fbc + 24, 1, 0);
        if (const auto result = change_owner(m, 89, -1, 0); result.unported) throw Unmapped{result.unported};
    }
    if (removal == 3 && tick == 222) {
        m.w8(0x506fbc, 5, 0);
        m.w8(0x4e9850 + 21, 0, 0);
    }
    if (arrival == 67 && tick == 221) {
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        for (const auto cell : {137 * 192 + 14, 137 * 192 + 14, 138 * 192 + 15}) {
            const auto col = cell % 192, row = cell / 192;
            const auto item = new_item(m, 1, col, row, 0);
            if (item.unported) throw Unmapped{item.unported};
            const auto result = link(m, maps, item.value, col, row);
            if (result.unported) throw Unmapped{result.unported};
        }
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    }
    if (tick != 222) return;
    constexpr unsigned phases[] = {0, 2, 251, 252, 0, 0, 0};
    m.w8(0x506f48, removal >= 2 && removal <= 6 ? 251 : phases[arrival-61], 0);
    if (arrival == 65 || arrival == 66)
        m.w16(0x4f1f28 + 2 * (137 * 192 + 14), arrival == 65 ? 0xe000 : 0xf000, 0);
    if (arrival == 66) m.w16(0x4f1f28 + 2 * (91 * 192 + 128), 0xe800, 0);
}

void prepare_vehicle_route(MainMenu& screen, unsigned arrival, unsigned order_state = 2) {
    auto& m = screen.memory;
    if (arrival >= 68) {
        screen.place_vehicle_command(arrival - 68, 142 * 192 + 90);
        return;
    }
    if (arrival >= 57) {
        // Reuse the sealed start in 49–50 and the two order shapes in 51–52.
        if (arrival <= 58) prepare_vehicle_route(screen, arrival - 8);
        else if (arrival >= 61) {
            screen.start_vehicle_route(88, {88 | (145 << 16)});
            m.w32(0x4ea818 + 116, 192 * 149 + 88, 0);
            for (int row : {145, 146}) m.w32(0x605dd0 + 192 * row + 86, 0, 0);
        } else {
            if (arrival == 59) screen.start_vehicle_route(88, {88 | (145 << 16)});
            else screen.start_vehicle_route(88, {88 | (143 << 16), 88 | (146 << 16)});
            m.w32(0x4ea818 + 116, 192 * (arrival == 59 ? 146 : 145) + 88, 0);
            m.w32(0x605dd0 + 192 * (arrival == 59 ? 145 : 146) + 86, 0, 0);
        }
        m.w32(0x4e9848, 11, 0);
        m.w8(0x4ea818 + 21, order_state, 0);
        m.w8(0x4ea818 + 105, order_state, 0);
        m.w8(0x4ea818 + 37, m.u8(0x4ea818 + 37, 0) | 32, 0);
        return;
    }
    if (arrival >= 54) {
        screen.start_vehicle_route(88, {88 | (143 << 16), 94 | (142 << 16)});
        m.w8(0x605dd0 + 192 * 142 + 94, 0, 0);
        const auto blocked = 90 + arrival - 54;
        const auto cell = 0x57bb90 + 24 * 142 + blocked / 8;
        m.w8(cell, m.u8(cell, 0) & ~(0x80u >> (blocked % 8)), 0);
        return;
    }
    if (arrival >= 49) {
        if (arrival == 50 || arrival == 52) screen.start_vehicle_route(88, {88 | (143 << 16), 88 | (146 << 16)});
        else screen.start_vehicle_route(88, {arrival == 53 ? 87u | (146 << 16) : 88u | (145 << 16)});
        if (arrival == 51 || arrival == 52) {
            for (int row : {145, 146}) m.w32(0x605dd0 + 192 * row + 86, 0, 0);
            return;
        }
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        const int cx = arrival == 53 ? 87 : 88, cy = arrival == 53 ? 146 : 142;
        for (int row = cy - 1; row <= cy + 2; ++row) {
            for (int col = cx - 1; col <= cx + 2; ++col) {
                if (cx <= col && col <= cx + 1 && cy <= row && row <= cy + 1) continue;
                const auto cell = 0x4f1f28 + 2 * (192 * row + col);
                m.w16(cell, (m.u16(cell, 0) & 2047) | 0xe000, 0);
                const auto r = refresh_footprints(m, maps, FootprintMap::mover_minus3, col, row);
                if (r.unported) throw Unmapped{r.unported};
            }
        }
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
        return;
    }
    if (arrival >= 40 && arrival <= 42) {
        if (arrival == 41) screen.start_vehicle_route(88, {88 | (143 << 16), 88 | (146 << 16)});
        else screen.start_vehicle_route(88, {arrival == 40 ? 88u | (145 << 16) : 87u | (146 << 16)});
        return;
    }
    if (arrival >= 37) {
        const auto bx = arrival < 43 ? 90 : arrival == 44 ? 87 : 88;
        const auto by = arrival < 43 ? 142 : arrival == 44 ? 145 : 146;
        const auto other = screen.place_vehicle(2, bx, by);
        const auto t = 0x5044a0 + 124 * other;
        const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0);
        m.w32(t + 10, m.u32(0x4b4840, 0), 0);
        change_vehicle_hp(m, t, c, 0x4b483c, 100);
        if (arrival >= 43) {
            constexpr unsigned goals[] = {88 | (146 << 16), 87 | (145 << 16), 87 | (145 << 16),
                                          89 | (147 << 16), 88 | (145 << 16), 88 | (145 << 16)};
            const auto goal = goals[arrival - 43];
            if (arrival == 46) screen.start_vehicle_route(88, {88 | (143 << 16), goal});
            else screen.start_vehicle_route(88, {goal});
            if (arrival == 47 || arrival == 48) {
                for (int row = arrival == 47 ? 142 : 143; row <= 148; ++row)
                    m.w16(0x57bb90 + 24 * row + 10, arrival == 47 && row == 145 ? 0x1000 : 0, 0);
            }
            return;
        }
        screen.start_vehicle_route(88, {89 | (142 << 16)});
        if (arrival != 38) screen.start_vehicle_route(other, {(arrival == 37 ? 89u : 91u) | (142 << 16)});
        return;
    }
    if (arrival >= 33) {
        constexpr unsigned south = 88 | (143 << 16), east = 89 | (142 << 16);
        const unsigned last = arrival == 33 ? east : arrival == 34 ? 87 | (143 << 16) : 90 | (142 << 16);
        screen.start_vehicle_route(88, {arrival == 35 ? east : south, last});
        return;
    }
    if (arrival == 26) m.w8(0x4e983d, 40, 0);
    if (arrival == 32) start_blocking_worker(m);
    if (arrival == 30) m.w8(0x4ea7a0 + 120 * 2 + 37, 32, 0);
    const unsigned x = arrival == 24 ? 90 : arrival == 29 ? 87 : 88;
    const unsigned y = arrival == 31 ? 144 : arrival >= 28 ? 143 : arrival == 24 ? 142 : 141;
    screen.start_vehicle_route(88, {x | (y << 16)});
}

unsigned append_worker(const Memory& m, unsigned id, unsigned flag_bytes, std::vector<std::uint8_t>& bytes) {
    const auto t = 0x5044a0 + 124 * id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
    const auto append = [&](unsigned address, unsigned count) {
        for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    append(t + 4, 6);
    append(t + 16, 8);
    append(t + 71, 4);
    append(u + 20, 6);
    append(u + 35, flag_bytes);
    append(u + 97, 8);
    return u;
}

void append_moving_worker(const Memory& m, unsigned id, unsigned flag_bytes, std::vector<std::uint8_t>& bytes) {
    const auto u = append_worker(m, id, flag_bytes, bytes);
    bytes.push_back(m.u32(u + 4, 0) != 0);
    bytes.push_back(m.u32(u + 8, 0) != 0);
}

void connected_destinations(Suite& suite, Memory& m) {
    constexpr unsigned refs[][4] = {
#include "connected_destination_refs.inc"
    };
    unsigned index = 0;
    for (const auto& [start, goal, gaps, expected] : refs) {
        const int x = start & 65535, y = start >> 16;
        const int dx = int(goal & 65535) - x, dy = int(goal >> 16) - y;
        for (int i = 0; i <= std::max(std::abs(dx), std::abs(dy)); ++i) {
            const auto cell = x + std::clamp(dx, -i, i) + 192 * (y + std::clamp(dy, -i, i));
            const bool gap = (gaps << 1) & (1u << i);
            m.w8(0x605dd0 + cell, gap ? 2 : 1, 0);
            m.w32(0x5e1dd0 + 4 * cell, gap, 0);
        }
        suite.report("level 64 connected destination " + std::to_string(++index),
                     connected_destination(m, start, goal) == expected);
    }
}

void house_request(Suite& suite, Memory& m) {
    constexpr unsigned refs[][5] = {
#include "house_request_refs.inc"
    };
    constexpr unsigned offset = 2 * 0x7628;
    for (unsigned i = 0; i < 39; ++i) m.w16(0x587b54 + offset + 11 * i, 0, 0);
    m.w16(0x5441a1 + 257, 9, 0);
    for (unsigned i : {9, 10}) {
        m.w8(0x5044a0 + 124 * i, 0, 0);
        m.w16(0x5044a0 + 124 * i + 61, i == 9 ? 10 : 0, 0);
    }
    m.w8(0x4b5e4c, 1, 0);
    m.w16(0x4b5e5a, 600, 0);
    for (unsigned i = 0; i < 3; ++i) m.w32(0x4b7acc + 4 * i, 1, 0);
    m.w8(0x4ea7a0 + 120 * 2 + 21, 0x6d, 0);
    unsigned index = 0;
    for (const auto& [mode, limit, funds, worker, expected] : refs) {
        m.w8(0x587b09 + offset, mode, 0);
        m.w8(0x58806e + offset, limit, 0);
        m.w32(0x544124 + 257, funds, 0);
        m.w16(0x587b54 + offset, worker, 0);
        const auto result = needs_another_house(m, 2);
        suite.report("level 64 house request " + std::to_string(++index), !result.unported && result.value == expected);
    }
}

void cell_action(Suite& suite, MainMenu& screen) {
    constexpr unsigned refs[][4] = {
#include "cell_action_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    m.w8(0x5440e5, 76, 0);
    m.w8(0x5440e4, 1, 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = 2; row < 6; ++row) m.w32(0x545190 + 12 * row + 4, 0, 0);
    constexpr unsigned u = 0x4ea7a0 + 120 * 2;
    m.w32(u + 97, 44, 0);
    m.w8(u + 21, 76, 0);
    m.w8(u + 40, 76, 0);
    unsigned tick = 1;
    for (const auto& [cell, worker, maps, pixels] : refs) {
        m.w32(u + 101, cell, 0);
        ++tick;
        if (!result.unported) result = screen.idle(80 * tick);
        const auto name = "level 64 order 44 tick " + std::to_string(tick);
        std::vector<std::uint8_t> bytes;
        append_moving_worker(m, 24, 6, bytes);
        suite.report(name + " worker and route", !result.unported && crc32(bytes) == worker);
        bytes.clear();
        for (unsigned i = 0; i < 0x4800; ++i) bytes.push_back(m.u8(0x57a990 + i, 0));
        suite.report(name + " passability", !result.unported && crc32(bytes) == maps);
        suite.report(name + " pixels", !result.unported && crc32(screen.front().pixels) == pixels);
    }
}

void training_completion(Suite& suite, MainMenu& screen, unsigned state) {
    static constexpr unsigned refs[][5] = {
#include "training_completion.inc"
    };
    static_assert(std::size(refs) == 4 * 9);
    constexpr unsigned t = 0x5044a0 + 124 * 441, u = 0x4ea7a0 + 120 * 45;
    auto& m = screen.memory;
    m.w32(0x4b6e84, 4, 0);
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    Passage result{};
    for (unsigned tick = 1; tick < 908 && !result.unported; ++tick) result = screen.idle(tick * 80);
    for (const auto& [variant, tick, expected, rng, frame] : refs) {
        if (variant != state) continue;
        if (tick == 909 && state != 27) m.w8(u + 21, state, 0);
        if (!result.unported) result = screen.idle(tick * 80);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned base, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(base + i, 0));
        };
        append(t, 124);
        for (unsigned offset : {49, 81}) {
            bytes[offset] = m.u32(t + offset, 0) != 0;
            std::fill_n(bytes.begin() + offset + 1, 3, 0);
        }
        append(u, 4);
        append(u + 12, 108);
        append(0x5044a0 + 124 * 164, 124);
        append(0x5440f8 + 2 * 257, 257);
        append(0x4b3ae4, 4);
        append(0x5425b8, 6750);
        append(kPassMaps, kPassMapsSize);
        for (unsigned y = 96; y < 108; ++y) append(0x4f1f28 + 384 * y + 48, 24);
        for (auto link : {u + 4, u + 8}) {
            if (const auto node = m.u32(link, 0)) append(node, 4);
            else bytes.insert(bytes.end(), 4, 0);
        }
        const bool ok = !result.unported && crc32(bytes) == expected && screen.rng.state() == rng &&
                        crc32(screen.front().pixels) == frame;
        suite.report("level 4 training state " + std::to_string(state) + " timer " + std::to_string(tick), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << crc32(bytes)
                           << " rng " << screen.rng.state() << " pixels " << crc32(screen.front().pixels)
                           << std::dec << '\n';
        if (result.unported) break;
    }
}

void house_exit(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr unsigned refs[][6] = {
#include "house_exit_refs.inc"
    };
    static_assert(std::size(refs) == 39);
    const unsigned at = variant == 2 ? 13800 : 1644;
    auto& m = screen.memory;
    m.w32(0x4b6e84, 4, 0);
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    Passage result{};
    for (unsigned tick = 1; tick + 1 < at && !result.unported; ++tick) result = screen.idle(tick * 80);
    m.w32(0x5440e2, 0x10420821, 0);
    for (unsigned row = 36; row < 44; ++row) m.w32(0x545190 + 12 * row, 0, 0);
    if (!result.unported) result = screen.redraw_terrain();
    const auto t = 0x5044a0 + 124 * (at == 1644 ? 444 : 447);
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
    for (const auto& [scenario, tick, rng, state, hit, pixels] : refs) {
        if (scenario != variant) continue;
        if (tick == at) {
            const bool wide = variant == 1;
            for (unsigned y = wide ? 70 : 79; y < (wide ? 90u : 83u); ++y)
                for (unsigned x = wide ? 18 : 26; x < (wide ? 39u : 31u); ++x) {
                    const auto cell = 0x4f1f28 + 2 * (192 * y + x);
                    m.w16(cell, (m.u16(cell, 0) & 2047) | 0xe000, 0);
                }
        }
        if (!result.unported) result = screen.idle(tick * 80);
        if (result.unported) {
            suite.report("level 4 house exit case " + std::to_string(variant), false);
            suite.out << "  timer " << tick << " unported " << std::hex << result.unported << std::dec << '\n';
            break;
        }
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(t, 40);
        append(t + 55, 24);
        append(u, 4);
        append(u + 16, 26);
        append(u + 84, 17);
        append(0x4b48ac, 2);
        append(0x5568b0, 200);
        for (unsigned row = 70; row < 90; ++row) append(0x4f1f28 + 2 * (192 * row + 18), 42);
        append(0x57a990, 0x4800);
        append(0x587b0a + 3 * 0x7628, 4);
        append(0x4b3ae4, 4);
        for (unsigned off : {4, 8}) {
            const auto link = m.u32(u + off, 0);
            const auto pos = link ? m.u32(link, 0) : 0;
            for (unsigned i = 0; i < 4; ++i) bytes.push_back(pos >> (8 * i));
        }
        const auto name = "level 4 house exit case " + std::to_string(variant) + " timer " + std::to_string(tick);
        suite.report(name + " search, route, cell chains and passability",
                     m.u32(0x542530, 0) == tick && screen.rng.state() == rng && crc32(bytes) == state);
        bytes.clear();
        append(0x5425a8, 4);
        append(0x4b33ac, 12);
        append(0x4c2de8, 0x1400);
        suite.report(name + " sprites, mouse targets and pixels",
                     crc32(bytes) == hit && crc32(screen.front().pixels) == pixels);
    }
}

void vehicle_release(Suite& suite, MainMenu& screen, unsigned variant) {
    const unsigned start = variant == 1 ? 103 : 42;
    constexpr unsigned refs[][6] = {
#include "vehicle_release_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b6e84, 4, 0);
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    Passage result{};
    for (unsigned tick = 1; tick <= start && !result.unported; ++tick) result = screen.idle(tick * 80);
    m.w32(0x5440e2, 0x30281814, 0);
    for (unsigned row = 26; row < 32; ++row) m.w32(0x545190 + 12 * row, 0, 0);
    if (!result.unported) result = screen.redraw_terrain();
    constexpr unsigned t = 0x5044a0 + 124 * 467, c = 0x4e9800 + 40 * 4;
    constexpr unsigned p = 0x5044a0 + 124 * 455, u = 0x4ea7a0 + 120 * 59;
    for (const auto& [at, step, rng, state, hit, pixels] : refs) {
        if (variant != at) continue;
        if (step == 7 && (variant == 7 || variant == 8)) {
            for (unsigned seat = 0; seat < 4; ++seat)
                m.w16(0x4ee08c + 2 * seat, variant == 8 && seat == 3 ? 0 : 455, 0);
        }
        if (!result.unported && step == 1) {
            if (variant == 2 || variant == 3 || variant >= 6) {
                const unsigned radius = variant >= 6 ? 4 : variant - 1;
                for (unsigned y = 58 - radius; y <= 58 + radius; ++y)
                    for (unsigned x = 52 - radius; x <= 52 + radius; ++x) {
                        const auto cell = 0x4f1f28 + 2 * (192 * y + x);
                        m.w16(cell, (m.u16(cell, 0) & 2047) | 0xe000, 0);
                    }
            }
            if (variant == 4 || variant == 5) m.w8(0x4ea7a0 + 21, variant - 2, 0);
            m.w8(c + 21, 0, 0);
            try { screen.destroy_vehicle(467); }
            catch (const Unmapped& error) { result.unported = error.address; }
        } else if (!result.unported) result = screen.idle(80 * (start + (step ? step : 1)));
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(t, 40);
        append(t + 55, 24);
        append(c, 40);
        append(p, 40);
        append(p + 55, 24);
        append(u, 4);
        append(u + 16, 26);
        append(u + 84, 17);
        append(0x544199 + 514, 8);
        append(0x54413b + 514, 1);
        append(0x4b48ac, 2);
        append(0x5568b0, 4);
        append(0x5044a0 + 59, 2);
        append(0x4b264c, 1);
        for (unsigned id : {541, 464}) append(0x5044a0 + 124 * id + 55, 8);
        for (unsigned row = 55; row < 62; ++row) append(0x4f1f28 + 2 * (192 * row + 50), 16);
        append(0x57a990, 0x4800);
        append(0x5568b0, 200);
        append(0x544190 + 514, 2);
        append(0x544141 + 514 + 28, 1);
        append(0x5044a0 + 124 * 454, 32);
        append(0x4ec2d0, 4);
        append(0x4ec2d0 + 16, 26);
        append(0x4ee08c, 8);
        const auto name = "level 4 vehicle release case " + std::to_string(variant) + " step " + std::to_string(step);
        suite.report(name + " passenger, lists and passability", !result.unported &&
                     screen.rng.state() == rng && crc32(bytes) == state);
        bytes.clear();
        append(0x5425a8, 4);
        append(0x4b33ac, 12);
        append(0x4c2de8, 0x1400);
        suite.report(name + " sprites, mouse targets and pixels", !result.unported &&
                     crc32(bytes) == hit && crc32(screen.front().pixels) == pixels);
        if (result.unported) {
            suite.out << "  unported " << std::hex << result.unported << std::dec << '\n';
            break;
        }
    }
}

#include "target_ranking_checks.inc"
#include "detour_turn_checks.inc"
#include "house_movement_checks.inc"
#include "vehicle_path_checks.inc"
#include "unit_stationary_checks.inc"
#include "deposit_checks.inc"
#include "collection_warning_checks.inc"
#include "ai67_checks.inc"
#include "ai_training_checks.inc"
#include "ai_upgrade_checks.inc"
#include "group_reveal_checks.inc"
#include "edge_control_checks.inc"
#include "ai_edge_checks.inc"
#include "level22_campaign_checks.inc"
#include "level23_vehicle_checks.inc"
#include "level75_travel_checks.inc"
#include "campaign_spell_checks.inc"
#include "campaign_timer_checks.inc"
#include "level13_sight_checks.inc"
#include "level64_contact_checks.inc"

void vehicle_target(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr unsigned refs[][6] = {
#include "vehicle_target_refs.inc"
    };
    static_assert(std::size(refs) == 259 + 3 * 40);
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    auto* previous = screen.unit_trace;
    screen.unit_trace = &trace;
    auto& m = screen.memory;
    auto result = prepare_vehicle_search(screen, variant != 0);
    constexpr unsigned t = 0x5044a0 + 124 * 81, a = 0x5044a0 + 124 * 83;
    const auto c = 0x4e9800 + 40 * m.u16(t + 2, 0);
    m.w8(a + 24, 1, 0);
    m.w8(a + 17, 16, 0);
    if (!result.unported) result = screen.redraw_terrain();
    for (const auto& [flag, tick, rng, state, hit, pixels] : refs) {
        if (variant != flag) continue;
        if (variant == 2 && tick == 2) screen.move_to_cell(83, 0, 116, 188);
        if (variant == 3 && tick == 9) m.w32(c + 28, 116 | (188 << 16), 0);
        if (variant >= 9 && tick == (variant == 9 ? 27u : variant == 10 ? 30u : 32u)) {
            const auto who = variant == 10 ? 83 : 81;
            const auto obj = 0x5044a0 + 124 * who;
            m.w8(obj + 27, 1, 0);
            m.w8(obj + 38, 1, 0);
            const auto event = add_event(m, who + 2048, 80, 22, [](int, std::uint32_t) { return false; });
            if (event.unported) throw Unmapped{event.unported};
            if (variant == 11) {
                m.w8(c + 21, 0, 0);
                screen.destroy_vehicle(81);
            }
        }
        if (variant >= 4 && variant <= 8 && tick == (variant % 2 ? 9u : 3u)) {
            if (variant == 8) {
                m.w8(0x5044a0 + 124 * 124 + 24, 1, 0);
                m.w16(0x4e9800 + 40 * 6 + 2, 124, 0);
                m.w32(0x4ea7a0 + 120 * 6 + 8, 0x1234, 0);
            } else m.w8(0x605dd0 + 192 * 188 + 130, 0, 0);
            m.w16(0x4ea7a0 + 120 * 6 + 2, 82, 0);
            if (variant >= 6) {
                m.w32(c + 32, 0, 0);
                m.w8(t + 16, 18, 0);
                m.w8(t + 37, 3, 0);
            }
        }
        trace.sounds.clear();
        if (!result.unported) result = screen.idle(80 * tick);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(t, 40);
        append(c, 4);
        append(c + 12, 28);
        append(a, 32);
        for (unsigned offset : {4, 8}) {
            const auto node = m.u32(c + offset, 0);
            if (node) append(node, 4);
            else bytes.insert(bytes.end(), 4, 0);
        }
        append(0x4b3ae4, 4);
        append(0x5425b8 + 9, 32 * 9);
        append(0x4ea7a0 + 120 * m.u16(a + 2, 0) + 16, 2);
        append(0x4ea7a0 + 120 * 6 + 35, 4);
        append(0x4ea7a0 + 120 * 55 + 20, 6);
        append(0x54412c, 6);
        append(0x54412c + 257, 6);
        unsigned sound = 0;
        for (const auto& call : trace.sounds)
            if (call[0] == t && !call[1] && call[2] == 0x800200b2) sound = call[2];
        for (unsigned i = 0; i < 4; ++i) bytes.push_back(sound >> (8 * i));
        append(t + 55, 8);
        append(0x544199 + 257, 8);
        append(0x4ea7a0 + 120 * 6 + 37, 1);
        append(0x4ea7a0 + 120 * 6 + 2, 10);
        append(0x57a990, 0x4800);
        constexpr const char* labels[] = {"disabled ", "enabled ", "moving ", "obstructed ",
                                        "disconnected order 5 ", "disconnected obstructed order 5 ",
                                        "disconnected ", "disconnected obstructed ", "beyond limit ",
                                        "vehicle spell removal ", "unit spell removal ", "destruction spell removal "};
        const auto name = std::string("level 64 vehicle target ") + labels[variant] +
                          "tick " + std::to_string(tick);
        suite.report(name + " pursuit, events, health and sound", !result.unported && screen.rng.state() == rng &&
                     crc32(bytes) == state);
        bytes.clear();
        append(0x5425a8, 4);
        append(0x4b33ac, 12);
        append(0x4c2de8, 0x1400);
        suite.report(name + " sprite count, mouse targets and pixels", !result.unported &&
                     crc32(bytes) == hit && crc32(screen.front().pixels) == pixels);
    }
    screen.unit_trace = previous;
    if (variant) return;

    // 0x4276d4 with references still intact, including a high contact id.
    constexpr unsigned events[][2] = {{81, 0}, {86, 1}, {83, 1}, {81 + 2048, 31}, {82, 1}, {86, 7}};
    m.w16(c + 2, 82, 0);
    m.w16(0x4ea7a0 + 120 * 55 + 2, 82, 0);
    m.w16(0x4ea7a0 + 120 * 58 + 2, 0, 0);
    const auto flags = [](unsigned actor) { return 0x5044a0 + 124 * actor + 20; };
    for (unsigned actor : {81, 82, 83, 86}) m.w32(flags(actor), 3, 0);
    m.w32(0x4b3ae4, std::size(events), 0);
    unsigned entry = 0x5425b8;
    for (const auto& [actor, kind] : events) {
        entry += 9;
        m.w16(entry, actor, 0);
        m.w8(entry + 7, kind, 0);
    }
    const auto removed = remove_unit_events(m, 82);
    suite.report("level 64 vehicle and unit pursuit event cleanup", !removed.unported &&
                 m.u32(0x4b3ae4, 0) == 2 && m.u32(flags(81), 0) == 2 && m.u32(flags(82), 0) == 1 &&
                 m.u32(flags(83), 0) == 1 && m.u32(flags(86), 0) == 3 &&
                 m.u16(0x5425b8 + 9, 0) == 86 && m.u8(0x5425bf + 9, 0) == 1 &&
                 m.u16(0x5425b8 + 18, 0) == 86 && m.u8(0x5425bf + 18, 0) == 7);
}

void house_construction(Suite& suite, MainMenu& screen, bool build) {
    static constexpr unsigned refs[][6] = {
#include "house_construction_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned timer = 0;
    while (timer < 6782 && !result.unported) result = screen.idle(80 * ++timer);
    constexpr unsigned off = 2 * 0x7628, t = 0x5044a0 + 124 * 60, u = 0x4ea7a0 + 120 * 33;
    constexpr unsigned h = 0x5044a0 + 124 * 138;
    m.w8(0x58806e + off, 2, 0);
    m.w32(0x544124 + 257, 10000, 0);
    if (build) m.w8(0x544135 + 257, 0, 0);
    const auto rows = build ? std::span(refs).subspan(20) : std::span(refs).first(20);
    for (const auto& [end, expected, slots, maps, rng, pixels] : rows) {
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        bool decision = true;
        while (timer < end && !result.unported) {
            MainMenu::AiTrace trace;
            auto* previous = screen.ai_trace;
            if (timer == 6782) screen.ai_trace = &trace;
            result = screen.idle(80 * ++timer);
            screen.ai_trace = previous;
            if (timer == 6783) {
                decision = trace.house_request == std::array<unsigned, 4>{2, 3, 2, 1};
                if (build) decision &= trace.build_command == std::array<unsigned, 5>{1, 60, 12, 0, 0x23e2};
            }
            append(0x587b0a + off, 8);
            append(0x587b5f + off, 2);
            append(0x587cf8 + off + 81, 81);
            append(0x544124 + 257, 4);
            append(0x544135 + 257, 1);
            append(0x5441e1 + 257, 4);
            append(t, 28);
            append(t + 71, 4);
            append(u, 4);
            append(u + 12, 28);
            append(u + 84, 5);
            append(u + 97, 8);
            append(h, 28);
            append(h + 61, 2);
            append(h + 79, 2);
            append(0x4b3ae4, 4);
            append(0x5425b8 + 9, 9 * 32);
            for (unsigned link : {4, 8}) bytes.push_back(m.u32(u + link, 0) != 0);
            for (unsigned i = 0; i < 4; ++i) bytes.push_back(screen.rng.state() >> (8 * i));
        }
        const auto state = crc32(bytes);
        bytes.clear();
        append(0x503f28, 1400);
        const auto houses = crc32(bytes);
        bytes.clear();
        append(kPassMaps, kPassMapsSize);
        const auto pass = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = decision && !result.unported && state == expected && houses == slots &&
                        pass == maps && screen.rng.state() == rng && frame == pixels;
        suite.report(std::string(build ? "level 64 build " : "level 64 decline ") + std::to_string(end), ok);
        if (!ok) suite.out << "  decision " << decision << " stop " << std::hex << result.unported
                           << " state " << state << " houses " << houses << " maps " << pass
                           << " rng " << screen.rng.state() << " pixels " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

// 0x474cb4 in the same loaded Level 64 state as check-worker-retry.py.
void worker_retry(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr unsigned refs[][8] = {
#include "worker_retry_refs.inc"
    };
    static_assert(std::size(refs) == 4*9);
    constexpr unsigned off = 2*0x7628, cache = 0x587cf8 + off + 81;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    m.w8(0x58806e + off, 2, 0);
    m.w32(0x544124 + 257, 10000, 0);
    m.w8(0x544135 + 257, 0, 0);
    m.w16(cache, variant == 2 ? 0 : 31, 0);
    constexpr unsigned flag = 0x4ea7a0 + 120*9 + 38;
    if (variant == 1 || variant == 3) m.w8(flag, m.u8(flag, 0) | 2, 0);
    constexpr unsigned head3 = 0x5441b5 + 257, head2 = 0x5441b1 + 257;
    const auto three = m.u16(head3, 0), two = m.u16(head2, 0);
    if (variant == 3) {
        m.w16(head3, 0, 0);
        m.w16(head2, 0, 0);
    }
    MainMenu::AiTrace trace;
    auto* previous = screen.ai_trace;
    screen.ai_trace = &trace;
    try {
        if (!result.unported) screen.ai_build_task(2, 1);
    } catch (const Unmapped& error) {
        result.unported = error.address;
    }
    screen.ai_trace = previous;
    if (variant == 3) {
        m.w16(head3, three, 0);
        m.w16(head2, two, 0);
    }
    for (const auto& [test, timer, actor, cell, expected, seed, maps, pixels] : refs) {
        if (test != variant) continue;
        if (timer && !result.unported) result = screen.idle(80 * timer);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned at, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at+i, 0));
        };
        append(0x587b5f + off, 2);
        append(cache, 81);
        append(0x544124 + 257, 4);
        append(0x544135 + 257, 1);
        constexpr unsigned actors[][2] = {{29, 7}, {31, 9}};
        for (auto [id, slot] : actors) {
            const auto t = 0x5044a0 + 124*id, u = 0x4ea7a0 + 120*slot;
            append(t, 28);
            append(t+71, 4);
            append(u, 4);
            append(u+12, 28);
            append(u+84, 5);
            append(u+97, 8);
        }
        for (auto [id, slot] : actors) {
            const auto u = 0x4ea7a0 + 120*slot;
            bytes.push_back(m.u32(u+4, 0) != 0);
            bytes.push_back(m.u32(u+8, 0) != 0);
        }
        const auto state = crc32(bytes);
        bytes.clear();
        append(kPassMaps, kPassMapsSize);
        const auto pass = crc32(bytes), frame = timer ? crc32(screen.front().pixels) : 0u;
        const std::array<unsigned, 5> command{unsigned(actor != 0), actor, actor ? 12u : 0u, 0, cell};
        const bool ok = !result.unported && trace.build_command == command && state == expected &&
                        screen.rng.state() == seed && pass == maps && frame == pixels;
        suite.report("level 64 worker retry " + std::to_string(test) + " timer " + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " worker " << trace.build_command[1]
            << " cell " << trace.build_command[4] << " state " << state << " map " << pass
            << " rng " << screen.rng.state() << " pixels " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct WorkerSite { unsigned type, x, y; };
constexpr WorkerSite worker_sites[] = {
    {2,120,110}, {2,122,113}, {2,124,109}, {2,123,105}, {2,122,110}, {2,122,110},
    {2,120,110}, {0,120,114}, {1,119,114}, {3,120,110}, {4,120,110}, {5,120,110}
};
// Repeat the tree and cliff with a full inventory, then with no free thing.
constexpr unsigned capacity_sites[] = {3, 4, 3, 4};
constexpr unsigned worker_replays = std::size(worker_sites) + std::size(capacity_sites);

void fill_worker_inventory(Memory& m) {
    constexpr unsigned u = 0x4ea7a0 + 120 * 9;
    const auto item = new_item(m, 2, 0, 0, 0);
    if (item.unported) throw Unmapped{item.unported};
    m.w16(u + 24, item.value, 0);
    const auto flags = 0x5044b0 + 124 * item.value;
    m.w8(flags, m.u8(flags, 0) | 32, 0);
}

void exhaust_thing_table(Memory& m) {
    // 0x424271 scans through 2048, then tests 2049 once.
    for (unsigned i = 1; i <= 2049; ++i) {
        const unsigned kind = 0x5044a1 + 124 * i;
        if (!m.u8(kind, 0)) m.w8(kind, 5, 0);
    }
}

void show_worker_site(Memory& m) {
    m.w8(0x5440e5, 112, 0);
    m.w8(0x5440e4, 100, 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = 50; row <= 60; ++row)
        for (unsigned word : {1, 2}) m.w32(0x545190 + 12 * row + 4 * word, 0, 0);
}

void prepare_worker_site(Memory& m, unsigned scenario) {
    constexpr unsigned assignment = 0x587b54 + 2 * 0x7628;
    constexpr unsigned u = 0x4ea7a0 + 120 * 9;
    const auto [type, x, y] = worker_sites[scenario - 1];
    const auto site = 0x587cfa + 2 * 0x7628 + 81 * type;
    if (type != 2) {
        m.w16(assignment + 22, 0, 0);
        m.w16(assignment + 11 * type, 31, 0);
    }
    m.w32(site, x, 0);
    m.w32(site + 4, y, 0);
    if (scenario == 5 || scenario == 6) {
        fill_worker_inventory(m);
        if (scenario == 6) m.w16(0x5441a1 + 257, 0, 0);
    }
    if (scenario == 7) m.w8(u + 37, 128, 0);
}

void prepare_base_dispatch(Memory& m, unsigned scenario, unsigned tick) {
    if (tick == 797) {
        m.w8(0x5440e5, 94, 0);
        m.w8(0x5440e4, 114, 0);
        m.w8(0x4b266d, 1, 0);
        for (unsigned row = 57; row <= 67; ++row) m.w32(0x545190 + 12 * row + 4, 0, 0);
    }
    if (tick == 798) {
        m.w16(0x5441a1 + 257, 0, 0);
        m.w8(0x544134 + 257, 0, 0);
        if (scenario == 2) {
            constexpr unsigned last = 0x587ede + 2 * 0x7628 + 19 * 20;
            m.w16(last + 4, 104, 0);
            m.w16(last + 6, 124, 0);
        }
    }
}

void level64_worker_site(Suite& suite, MainMenu& screen, unsigned scenario) {
    struct Sample { unsigned which, end, state, rng, pixels, minimap = 0, terrain = 0; };
    static constexpr Sample orders[] = {
#include "order17_refs.inc"
#include "order17_harvest.inc"
    };
    static constexpr Sample bases[] = {
#include "base_dispatch.inc"
    };
    static_assert(std::size(orders) == 101 * std::size(worker_sites) + 23 + 10 * std::size(capacity_sites));
    static_assert(std::size(bases) == 202);
    const bool base = scenario > worker_replays;
    if (base) scenario -= worker_replays;
    const bool capacity = scenario > std::size(worker_sites);
    const unsigned site = capacity ? capacity_sites[scenario - std::size(worker_sites) - 1] : scenario;
    using Samples = std::span<const Sample>;
    const auto refs = base ? Samples(bases) : Samples(orders);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned tick = 0;
    for (auto [which, end, state, rng, pixels, minimap, terrain] : refs) {
        if (which != scenario) continue;
        const bool harvest = !base && end > 898;
        if (harvest && tick == end) {
            // The second sample before pickup distinguishes three adjacent entries.
            constexpr unsigned entries = 0x587cfa + 2 * 0x7628 + 81 * 2 + 9;
            const unsigned reserved = entries + 2 * (site == 3 ? 2 : 7);
            m.w16(reserved + 2, 29, 0);
            m.w16(reserved + 4, 30, 0);
            if (scenario == 13 || scenario == 14) fill_worker_inventory(m);
            else if (site == 4) m.w16(0x4ea7a0 + 120 * 9 + 22, 0, 0);
            if (scenario == 15 || scenario == 16) exhaust_thing_table(m);
        }
        while (!result.unported && tick < end) {
            if (base) prepare_base_dispatch(m, scenario, tick);
            else if (tick == 797) show_worker_site(m);
            else if (tick == 798) prepare_worker_site(m, site);
            result = screen.idle(80 * ++tick);
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        if (base) {
            constexpr unsigned off = 2 * 0x7628, u = 0x4ea7a0 + 120 * 7;
            add(0x587b54 + off, 2);
            add(0x587cf8 + off, 81);
            add(0x587ede + off, 401);
            add(0x5044a0 + 124 * 29, 49);
            add(u, 4);
            add(u + 12, 108);
            add(0x587b0a + off, 8);
            add(0x587b54 + off + 11, 55);
            add(0x544124 + 257, 24);
            add(0x5441a1 + 257, 2);
            add(0x503f28, 1400);
            add(0x5425b8, 0x1a5e);
            add(0x4f1f28 + 2 * (192 * 117 + 94), 384 * 15);
        } else {
            constexpr unsigned u = 0x4ea7a0 + 120 * 9;
            const auto type = worker_sites[site - 1].type;
            add(0x587cfa + 2 * 0x7628 + 81 * type, 79);
            add(0x587b54 + 2 * 0x7628 + 11 * type, 2);
            add(0x5044a0 + 124 * 31, 49);
            add(u, 4);
            add(u + 12, 108);
            add(0x544124 + 257, 12);
            add(0x4b26d0, 2);
            add(0x5425b8, 0x1a5e);
            add(0x4f1f28 + 2 * (192 * 102 + 116), 384 * 16);
            add(0x587b0a + 2 * 0x7628, 8);
            add(0x587b54 + 2 * 0x7628, 66);
            add(0x503f28, 1400);
            if (harvest) {
                add(0x544d10, 0x480);
                add(0x57a990, 0x4800);
                add(0x5044a0 + 124 * (site == 3 ? 73 : 76), 49);
            }
            if (capacity) {
                add(0x4da378, 376);
                add(0x4b264c, 1);
            }
        }
        const auto frame = crc32(screen.front().pixels);
        const auto map = harvest ? crc32(screen.minimap().pixels) : 0;
        const auto ground = harvest ? crc32(screen.terrain().pixels) : 0;
        const bool ok = !result.unported && state == crc32(bytes) && rng == screen.rng.state() &&
                        frame == pixels && map == minimap && ground == terrain;
        suite.report((base ? "level 64 base dispatch case " : "level 64 order 17 case ") + std::to_string(scenario) + " tick " + std::to_string(end), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << crc32(bytes)
                           << " rng " << screen.rng.state() << " pixels " << frame
                           << " map " << map << " terrain " << ground << std::dec << '\n';
        if (result.unported) return;
    }
}

void level64(Suite& suite, MainMenu& screen, bool natural) {
    constexpr unsigned continued[][5] = {
#include "level64_natural.inc"
#include "level64_routes.inc"
#include "level64_vehicles.inc"
    };
    constexpr unsigned prepared[][5] = {
#include "level64_refs.inc"
    };
    const std::span<const unsigned[5]> refs = natural ? std::span<const unsigned[5]>(continued)
                                                     : std::span<const unsigned[5]>(prepared);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned tick = 0;
    static constexpr unsigned orders[][4] = {
#include "level64_orders.inc"
    };
    static_assert(std::size(orders) * 80 == 50000);
    std::vector<std::uint8_t> order_bytes;
    const auto sample_orders = [&] {
        // Vehicle +32 is independent of unit +97 even for matching slot IDs.
        const auto append_word = [&](unsigned word) {
            for (unsigned shift = 0; shift < 32; shift += 8) order_bytes.push_back(word >> shift);
        };
        for (unsigned slot = 0; slot < 100; ++slot) append_word(m.u32(0x4e9820 + slot * 40, 0));
        append_word(screen.rng.state());
        if (tick % 80 && !result.unported) return;
        const auto [end, checksum, rng, pixels] = orders[(tick - 1) / 80];
        const bool ok = !result.unported && tick == end && crc32(order_bytes) == checksum &&
                        screen.rng.state() == rng && crc32(screen.front().pixels) == pixels;
        suite.report("level 64 vehicle orders through " + std::to_string(tick), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " orders " << crc32(order_bytes)
                           << " rng " << screen.rng.state() << " pixels " << crc32(screen.front().pixels)
                           << std::dec << '\n';
        order_bytes.clear();
    };
    for (const auto& ref : refs) {
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        const auto append_group = [&](unsigned t) {
            auto node = m.u32(t + 49, 0);
            for (int i = 0; i < 3; ++i) {
                if (node) {
                    append(node, 2);
                    node = m.u32(node + 4, 0);
                } else bytes.insert(bytes.end(), 2, 0);
            }
        };
        while (tick < ref[0] && !result.unported) {
            ++tick;
            if (!natural && tick == 591) {
                m.w8(0x5440e5, 82, 0);
                m.w8(0x5440e4, 98, 0);
            } else if (!natural && tick == 592) {
                m.w8(0x4b266d, 1, 0);
                for (unsigned row = 53; row <= 55; ++row) m.w32(0x545190 + 12 * row + 4, 0, 0);
            } else if (!natural && (tick == 593 || tick == 594)) {
                for (unsigned slot : {16, 61}) m.w16(0x4ea7a0 + 120 * slot + 16, tick == 593 ? 39 : 40, 0);
            }
            MainMenu::AiTrace trace;
            auto* previous = screen.ai_trace;
            screen.ai_trace = &trace;
            result = screen.idle(80 * tick);
            screen.ai_trace = previous;
            if (natural) sample_orders();
            append(0x542530, 4);
            for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
            constexpr unsigned ai = 0x587b0a + 2 * 0x7628;
            append(ai, 8);
            append(ai + 0xef, 2);
            append(ai + 0x1d6, 2);
            for (unsigned id : {24, 27, 246, 278}) {
                const auto t = 0x5044a0 + 124 * id;
                const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
                append(t + 4, 6);
                append(t + 16, 8);
                append(u + 2, 2);
                append(u + 20, 2);
                append(u + 35, 4);
                append(u + 84, 4);
                append(u + 97, 8);
                append_group(t);
            }
            for (unsigned id = 253; id <= 268; ++id) {
                const auto t = 0x5044a0 + 124 * id;
                append(t, 14);
                append(0x4ea7a0 + 120 * m.u16(t + 2, 0) + 16, 6);
            }
            append(0x5440f8 + 257 + 44, 4);
            append(0x4b3ae4, 4);
            append(0x5425b8 + 9, 9 * 32);
            unsigned accepted = 0xffffffffu;
            for (const auto& test : trace.candidate_tests)
                if (test[0] == 146 && test[1] == 107) accepted = test[2];
            for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(accepted >> shift);
            if (natural) {
                bytes.push_back(trace.ability_actor);
                bytes.push_back(trace.ability_actor >> 8);
                const auto pack = [&](unsigned value, unsigned size) {
                    for (unsigned i = 0; i < size; ++i) bytes.push_back(value >> (8 * i));
                };
                pack(trace.ability_mask, 4);
                const auto& [assignment, x, y, flags, order] = trace.rejected_site;
                pack(assignment, 2);
                pack(x, 4);
                pack(y, 4);
                pack(flags, 1);
                pack(order, 4);
                append(0x587b54 + 2 * 0x7628 + 11 * 2, 2);
                append(0x587cfa + 2 * 0x7628 + 81 * 2, 9);
                for (unsigned id : {31, 32}) {
                    const auto t = 0x5044a0 + 124 * id;
                    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
                    append(t + 4, 6);
                    append(t + 16, 8);
                    append(t + 25, 2);
                    append(u + 2, 2);
                    append(u + 20, 6);
                    append(u + 35, 4);
                    append(u + 84, 4);
                    append(u + 97, 8);
                }
                pack(trace.research_mask, 4);
                append(0x544188 + 257, 4);
                append_moving_worker(m, 60, 4, bytes);
                append_moving_worker(m, 245, 4, bytes);
                const auto worker = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * 245, 0);
                append(worker + 2, 2);
                append(worker + 84, 4);
                for (unsigned offset : {4, 8}) {
                    const auto node = m.u32(worker + offset, 0);
                    pack(node ? m.u32(node, 0) : 0, 4);
                }
                for (auto value : trace.base_edge_route) pack(value, 4);
                for (auto value : trace.base_center_route) pack(value, 4);
                append_moving_worker(m, 110, 4, bytes);
                const auto returning = 0x4ea7a0 + 120 * m.u16(0x5044a2 + 124 * 110, 0);
                append(returning + 2, 2);
                append(returning + 12, 4);
                append(returning + 84, 4);
                for (auto value : trace.house_request) pack(value, 4);
                const auto append_route = [&](unsigned actor) {
                    const auto u = append_worker(m, actor, 4, bytes);
                    append(u + 2, 2);
                    append(u + 12, 4);
                    append(u + 84, 4);
                    for (unsigned offset : {4, 8}) {
                        const auto node = m.u32(u + offset, 0);
                        pack(node ? m.u32(node, 0) : 0, 4);
                    }
                };
                if (tick > 12480) append_route(61);
                if (tick > 15000) {
                    const auto u = append_worker(m, 124, 4, bytes);
                    append(u + 2, 2);
                    append(u + 84, 4);
                    append_group(0x5044a0 + 124 * 124);
                    const auto t = 0x5044a0 + 124 * 81;
                    const auto car = 0x4e9800 + 40 * m.u16(t + 2, 0);
                    append(t + 4, 6);
                    append(t + 16, 9);
                    append(car + 12, 12);
                    append(car + 32, 8);
                    append_route(65);
                    append(car + 24, 8);
                    for (unsigned offset : {4, 8}) {
                        const auto node = m.u32(car + offset, 0);
                        pack(node ? m.u32(node, 0) : 0, 4);
                    }
                }
            }
        }
        const auto name = (natural ? "level 64 natural tick " : "level 64 tick ") + std::to_string(tick);
        suite.report(name + " group, worker, events, targets and traps", !result.unported &&
                     screen.rng.state() == ref[1] && crc32(bytes) == ref[2]);
        bytes.clear();
        append(0x5425a8, 4);
        append(0x4b33ac, 12);
        append(0x4c2de8, 0x1400);
        suite.report(name + " sprite count, mouse targets and pixels", !result.unported &&
                     crc32(bytes) == ref[3] && crc32(screen.front().pixels) == ref[4]);
        if (result.unported) break;
    }
    if (!natural || result.unported) return;
    while (tick < orders[std::size(orders) - 1][0]) {
        result = screen.idle(80 * ++tick);
        sample_orders();
        if (result.unported) return;
    }
    constexpr unsigned cases[][9] = {
#include "ability_refs.inc"
    };
    constexpr unsigned player = 0x5440f8, actor = 0x5044a0 + 124 * 24;
    unsigned index = 0;
    for (const auto& [race, sub, category, flags, enabled, extra, rank, research, expected] : cases) {
        m.w8(actor, sub, 0);
        m.w8(0x4ea7a0 + 120 * 2 + 39, flags, 0);
        m.w8(0x4b3c38 + 32 * sub, category, 0);
        m.w8(0x4b3c4a + 32 * sub, rank, 0);
        m.w8(player + 42, race, 0);
        m.w8(player + 65, enabled, 0);
        m.w8(player + 124, extra, 0);
        m.w32(player + 144, research, 0);
        const auto mask = available_abilities(m, category, 24, player);
        suite.report("level 64 ability mask " + std::to_string(++index), !mask.unported && mask.value == expected);
    }
}

void prepare_reveal(Memory& m) {
    constexpr unsigned t = 0x5044a0 + 124 * 9;
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    commit_step(m, maps, t, 9, m.u32(t + 4, 0), 104, 127);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w8(0x5440e5, 102, 0);
    m.w8(0x5440e4, 118, 0);
}

void place_level7_unit(Memory& m, unsigned id, unsigned x, unsigned y) {
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    const auto t = 0x5044a0 + 124 * id;
    const auto old = unlink(m, maps, id, m.u8(t + 4, 0), m.u8(t + 6, 0));
    if (old.unported) throw Unmapped{old.unported};
    m.w16(t + 4, x, 0);
    m.w16(t + 6, y, 0);
    const auto moved = link(m, maps, id, x, y);
    if (moved.unported) throw Unmapped{moved.unported};
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
}

void prepare_heal_command(Memory& m, unsigned variant) {
    if (variant >= 7) place_level7_unit(m, 9, 170, 85);
    else if (variant != 3) place_level7_unit(m, 9, 169, 77);
    if (variant < 4) m.w16(0x4ea7a0 + 120 * 20 + 16, 47, 0);
    if (variant == 1 || variant == 2) place_level7_unit(m, 10, 170, 77);
    if (variant == 1) m.w16(0x4ea7a0 + 120 * 21 + 16, 49, 0);
}

// 0x42e1bf reads the tier-five bit at half resolution after crossing a cell.
constexpr unsigned step_word(unsigned player, unsigned row) {
    return 0x545610 + 0x1680 * player + 4 * 0x480 + 4 * (3 * row + 85 / 32);
}

void prepare_spell_step(Memory& m, unsigned test) {
    if (test == 5) {
        const auto item = new_item(m, 3, 0, 0, 37);
        if (item.unported) throw Unmapped{item.unported};
        m.w16(0x4ea7a0 + 120 * 20 + 22, item.value, 0);
        const auto flags = 0x5044b0 + 124 * item.value;
        m.w8(flags, m.u8(flags, 0) | 32, 0);
    }
    constexpr unsigned flags = 0x5044a0 + 124 * 9 + 17;
    if (test) m.w8(flags, m.u8(flags, 0) | 4, 0);
    if (test < 2) return;
    for (unsigned row : {41, 42}) {
        for (unsigned p = 0; p < 12; ++p) {
            const bool hit = (row == 42 && ((test == 3 && p == 11) || (test == 5 && !p))) ||
                             (row == 41 && ((test == 4 && !p) || (test == 7 && p == 11)));
            const unsigned clear = hit ? 0x400 : test == 6 ? 0x800 : 0;
            m.w32(step_word(p, row), ~clear, 0);
        }
    }
}

void level7_command(Suite& suite, MainMenu& screen, unsigned variant, bool heal) {
    const bool group = variant == 1 || variant == 2;
    const bool travel = heal && variant >= 5;
    const bool house = variant >= 7;
    const bool spell_step = variant >= 20;
    const bool entered = variant == 6;
    const unsigned second_slot = travel ? 38 : 21;
    static constexpr unsigned healing[][6] = {
#include "heal_command.inc"
#include "heal_travel.inc"
#include "house_delivery.inc"
#include "spell_step.inc"
    };
    constexpr unsigned houses = 5 * 53 + 492 + 853, steps = houses + 13 * 72;
    static_assert(std::size(healing) == steps + 8 * 24);
    const unsigned offset = spell_step ? steps + (variant - 20) * 24 :
                            house ? houses + (variant - 7) * 72 : entered ? 5 * 53 + 492 : variant * 53;
    static constexpr unsigned refs[][6] = {
#include "stop_command.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    unsigned index = 0;
    const auto sample = [&] {
        const auto [which, stage, state, rng, maps, pixels] = heal ? healing[offset + index] : refs[variant * 26 + index];
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(0x4b2640, 2);
        append(0x4b60ec, 16);
        append(0x4b6156, 2);
        append(0x4b6168, 12);
        append(0x4b264c, 1);
        for (unsigned i : {0, 1}) {
            const auto t = 0x5044a0 + 124 * (i ? (travel ? 21 : 10) : 9);
            const auto u = 0x4ea7a0 + 120 * (i ? second_slot : 20);
            append(t, 49);
            append(t + 67, 8);
            append(u, 4);
            append(u + 12, 108);
        }
        if (heal) {
            append(0x4b274c, 2);
            append(0x4b271c, 12);
            append(0x544016, 90);
            append(0x544124, 4);
            append(0x4b3ae4, 4);
            append(0x5425c1, 9 * 16);
        }
        if (spell_step) {
            constexpr unsigned actor = 0x5044a0 + 124 * 9;
            append(actor + 57, 10);
            append(actor + 75, 4);
            append(0x4b26d0, 2);
            append(0x544190, 2);
            append(0x544141 + 15, 1);
            append(0x544192, 2);
            append(0x4f1f28 + 2 * (192 * 81 + 169), 2 * (192 * 5 + 3));
            append(0x5044a0 + 124 * 36, 124);
            for (unsigned row : {41, 42})
                for (unsigned p = 0; p < 12; ++p) append(step_word(p, row), 4);
        } else if (house) {
            append(0x4b265a, 4);
            append(0x5424b8, 4);
            append(0x4b33b8, 4);
            append(0x544128, 4);
            append(0x5044a0 + 124 * 36, 124);
            append(0x4b26d0, 2);
            if (variant >= 12) append(0x5044a0 + 124 * 38, 124);
        }
        for (unsigned slot : {20u, second_slot})
            for (unsigned offset : {4, 8}) bytes.push_back(m.u32(0x4ea7a0 + 120 * slot + offset, 0) != 0);
        const auto actual = crc32(bytes);
        bytes.clear();
        append(kPassMaps, kPassMapsSize);
        const bool ok = !result.unported && which == variant && stage == index && actual == state &&
                        crc32(bytes) == maps && screen.rng.state() == rng && crc32(screen.front().pixels) == pixels;
        const auto label = spell_step ? "level 7 spell step " + std::to_string(variant - 20) + " sample " :
                           heal ? "level 7 heal " + std::to_string(variant) + " sample " :
                           std::string(group ? "level 7 group stop " : "level 7 single stop ");
        suite.report(label + std::to_string(index++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " maps " << crc32(bytes) << " rng " << screen.rng.state()
                           << " pixels " << crc32(screen.front().pixels) << std::dec << '\n';
    };
    const auto input = [&](unsigned msg, unsigned value) {
        if (!result.unported) result = screen.input(msg, value, [](unsigned) {});
    };
    const unsigned last = spell_step ? 24 : house ? 72 : travel ? (entered ? 854 : 493) : heal ? 53 : 25;
    for (unsigned tick = 2; tick <= last; ++tick) {
        if (tick == 4 || (!heal && (tick == 5 || tick == 16))) {
            const unsigned start = tick != 4 ? 591 | (199 << 16) : group ? 255 | (110 << 16) : 276 | (132 << 16);
            const unsigned end = tick == 4 && group ? 340 | (143 << 16) : start;
            if (!result.unported) result = screen.pointer(start);
            input(0x201, start);
            if (start != end && !result.unported) result = screen.pointer(end);
            input(0x202, end);
        }
        if (house) {
            if (tick == 5) {
                prepare_heal_command(m, variant);
                const auto point = 615 | (175 << 16);
                if (!result.unported) result = screen.pointer(point);
                input(0x204, point);
                input(0x205, point);
            }
            if (tick == 13) {
                if (variant == 7 || spell_step) m.w16(0x503f31, 0, 0);
                else m.w8(0x4b5eac, 0, 0);
                constexpr unsigned loads[][2] = {
                    {0, 0}, {0, 0}, {1, 0}, {0, 2}, {6, 0}, {3, 3},
                    {4, 4}, {5, 14}, {14, 5}, {6, 1}, {2, 6}, {3, 3}, {3, 3}
                };
                for (unsigned slot : {0, 1}) {
                    const auto subtype = spell_step ? 0 : loads[variant - 7][slot];
                    if (!subtype) continue;
                    const auto item = new_item(m, subtype, 0, 0, variant < 12 ? 0 : slot ? 59 : 37);
                    if (item.unported) throw Unmapped{item.unported};
                    m.w16(0x4ea7a0 + 120 * 20 + 22 + 2 * slot, item.value, 0);
                    const auto flags = 0x5044b0 + 124 * item.value;
                    m.w8(flags, m.u8(flags, 0) | 32, 0);
                }
                const auto point = 252 | (252 << 16);
                if (!result.unported) result = screen.pointer(point);
                input(0x201, point);
                input(0x202, point);
                sample();
                if (result.unported) break;
                if (spell_step) prepare_spell_step(m, variant - 20);
                else if (variant >= 18) m.w16(0x4ea7a0 + 120 * 20 + 2, 0, 0);
                if (variant == 19) place_level7_unit(m, 10, 170, 81);
            }
        } else if (travel) {
            const auto click = [&](unsigned x, unsigned y, bool center = false) {
                const unsigned point = x | (y << 16);
                if (!result.unported) result = screen.pointer(point);
                input(0x201, point);
                input(0x202, point);
                if (center) {
                    input(0x204, point);
                    input(0x205, point);
                }
            };
            if (entered && tick == 5) click(591, 199);
            if (entered && tick == 6) click(156, 180);
            if (tick == (entered ? 7u : 5u)) {
                m.w16(0x4ea7a0 + 120 * (entered ? 38 : 20) + 16, entered ? 37 : 47, 0);
                if (entered) click(596, 177);
                else click(600, 198);
            }
            if (tick == (entered ? 549u : 215u)) click(615, 175, true);
            if (tick == (entered ? 764u : 403u)) click(252, 252);
            if (tick == (entered ? 790u : 429u)) input(0x100, 'T');
        } else if (heal && tick == 5) {
            prepare_heal_command(m, variant);
            input(0x100, 'T');
            sample();
            if (result.unported) break;
        }
        if (!heal && (tick == 10 || tick == 21)) {
            input(0x100, 'S');
            sample();
            if (result.unported) break;
        }
        if (!result.unported) result = screen.idle(80 * tick);
        sample();
        if (result.unported) break;
    }
}

enum class Reveal { prepared7, spawn7, direct64, waypoint64 };

void player_reveal(Suite& suite, MainMenu& screen, Reveal route) {
    const bool travel = route != Reveal::prepared7;
    const bool waypoint = route == Reveal::waypoint64;
    const bool level64 = waypoint || route == Reveal::direct64;
    constexpr unsigned prepared[][5] = {
#include "player_reveal.inc"
    };
    constexpr unsigned spawn[][5] = {
#include "minimap_travel.inc"
    };
    constexpr unsigned approach[][5] = {
#include "level64_travel.inc"
    };
    constexpr unsigned detour[][5] = {
#include "level64_reveal.inc"
    };
    using Samples = std::span<const unsigned[5]>;
    const Samples refs = waypoint ? Samples(detour) : level64 ? Samples(approach) :
                         travel ? Samples(spawn) : Samples(prepared);
    const std::string name = waypoint ? "level 64 waypoint reveal" : level64 ? "level 64 minimap travel" :
                             travel ? "level 7 minimap travel" : "level 7 player reveal";
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!travel && !result.unported) prepare_reveal(m);
    for (const auto& [tick, state, minimap, rng, pixels] : refs) {
        const auto click = [&](unsigned x, unsigned y, unsigned down = 0x201) {
            const unsigned point = x | (y << 16);
            if (!result.unported) result = screen.pointer(point);
            for (unsigned msg : {down, down + 1})
                if (!result.unported) result = screen.input(msg, point, [](unsigned) {});
        };
        if (level64) {
            if (tick == 4) click(204, 204);
            if (waypoint && tick == 5) click(561, 185);
            if (tick == (waypoint ? 330u : 5u)) click(576, 190);
            if (tick == (waypoint ? 331u : 6u)) click(waypoint ? 576 : 562, waypoint ? 190 : 185, 0x204);
        } else if (!travel) {
            if (tick == 4 || tick == 5) click(tick == 4 ? 60 : 276, 228);
        } else if (!result.unported) {
            if (tick == 4) click(276, 132);
            if (tick == 5) click(591, 199);
            constexpr unsigned goal = 591 | (199 << 16);
            if (tick == 6 || tick == 251) result = screen.input(0x204, goal, [](unsigned) {});
            if ((tick == 6 || tick == 255) && !result.unported)
                result = screen.input(0x205, goal, [](unsigned) {});
            if (tick == 252) result = screen.pointer(530 | (136 << 16));
            if (tick == 253) result = screen.pointer(626 | (232 << 16));
            if (tick == 254) result = screen.pointer(goal);
        }
        if (!result.unported) result = screen.idle(80 * tick);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        if (level64) {
            append(0x5044a0 + 124 * 75, 4);
            append(0x5044a0 + 124 * 75 + 16, 10);
            append(0x4ea7a0 + 120 * 48 + 12, 108);
            append(0x4b33ac, 12);
        }
        append(0x5044a0 + 124 * (level64 ? 75 : 9) + 4, 6);
        append(0x5044a0 + 124 * (level64 ? 253 : 212) + 4, 6);
        append(0x5425a8, 4);
        if (level64) append(0x5044a0 + 124 * 192 + 8, 1);
        else append(0x4ea7a0 + 120 * 20 + 84, 4);
        if (travel) {
            append(0x5440e2, 4);
            append(0x4b272a, 4);
            append(0x4b33c8, 4);
            append(0x4b264c, 1);
            append(0x544124, 8);
            append(0x4b2640, 2);
            append(0x5424b8, 4);
            append(0x4b33b8, 4);
        }
        append(0x545190, 0x480);
        append(0x556410, 0x480);
        append(0x4c2de8, 0x1400);
        const bool ok = !result.unported && crc32(bytes) == state && crc32(screen.minimap().pixels) == minimap &&
                        screen.rng.state() == rng && crc32(screen.front().pixels) == pixels;
        suite.report(name + " tick " + std::to_string(tick), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << crc32(bytes)
                           << " map " << crc32(screen.minimap().pixels) << " rng " << screen.rng.state()
                           << " pixels " << crc32(screen.front().pixels) << std::dec << '\n';
        if (result.unported) break;
    }
}

void neutral_scan(Suite& suite, MainMenu& screen) {
    constexpr unsigned refs[][9] = {
#include "neutral_scan.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    for (unsigned i = 1; i <= 192 && !result.unported; ++i) result = screen.idle(80 * i);
    constexpr unsigned t = 0x5044a0 + 124 * 209;
    if (!result.unported) {
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        commit_step(m, maps, t, 209, m.u32(t + 4, 0), 179, 175);
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    }
    const auto hp = [&](unsigned slot) { return m.u16(0x4ea7a0 + 120 * slot + 16, 0); };
    for (unsigned i = 0; i < std::size(refs); ++i) {
        if (i && !result.unported) result = screen.idle(80 * (192 + i));
        const unsigned actual[] = {m.u32(t + 4, 0), m.u16(t + 8, 0), m.u8(0x4b6d84, 0), m.u32(0x5e0ad0, 0),
                                   hp(106), hp(202), hp(20), screen.rng.state(), crc32(screen.front().pixels)};
        suite.report("level 7 neutral 209 damage, warning, RNG and pixels tick " + std::to_string(192 + i),
                     !result.unported && std::equal(std::begin(actual), std::end(actual), refs[i]));
    }
}

void neutral_events(Suite& suite, MainMenu& screen, bool level7) {
#include "neutral_events_7.inc"
#include "neutral_events_23.inc"
    constexpr unsigned mixed[] = {209, 211, 212, 214, 220}, group[] = {38, 238, 239, 240};
    const std::span<const unsigned> ids = level7 ? std::span<const unsigned>(mixed) : std::span<const unsigned>(group);
    const auto& refs = level7 ? events_7 : events_23;
    const std::string level = level7 ? "level 7" : "level 23";
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    auto* previous = screen.unit_trace;
    screen.unit_trace = &trace;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned tick = 0;
    for (const auto& ref : refs) {
        std::vector<std::uint8_t> state;
        const auto append = [&](unsigned address, unsigned count) {
            for (unsigned i = 0; i < count; ++i) state.push_back(m.u8(address + i, 0));
        };
        const auto word = [&](unsigned value) {
            for (unsigned shift = 0; shift < 32; shift += 8) state.push_back(value >> shift);
        };
        for (unsigned i = 0; i < 80 && !result.unported; ++i) {
            trace.sounds.clear();
            trace.draw.clear();
            result = screen.idle(80 * ++tick);
            append(0x542530, 4);
            word(screen.rng.state());
            append(0x4b3ae4, 4);
            append(0x5425b8 + 9, 9 * m.u32(0x4b3ae4, 0));
            for (auto id : ids) {
                const unsigned t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
                append(t + 4, 6);
                append(t + 16, 8);
                append(u + 20, 2);
                append(u + 35, 4);
                append(u + 84, 4);
            }
            for (const auto& sound : trace.sounds) {
                if (sound[2] == 0x8002008e || sound[2] == 0x8002008f)
                    for (auto argument : sound) word(argument);
            }
        }
        const auto label = level + " natural event 8 through tick " + std::to_string(tick);
        suite.report(label + " queue, neutrals, sounds and RNG", !result.unported &&
                     crc32(state) == ref[0] && screen.rng.state() == ref[1]);
        suite.report(label + " presentation", !result.unported && crc32(screen.front().pixels) == ref[2]);
        if (result.unported) break;
    }
    screen.unit_trace = previous;
    if (!level7 || result.unported) return;

    constexpr unsigned t = 0x5044a0 + 124 * 212;
    m.w8(0x5440e5, (m.u8(t + 4, 0) & 0xfe) - 10, 0);
    m.w8(0x5440e4, (m.u8(t + 6, 0) & 0xfe) - 10, 0);
    for (const auto& view : views_7) {
        if (++tick == 1762) {
            m.w8(0x4b266d, 1, 0);
            const auto row = m.u8(t + 6, 0) / 2;
            for (int i = 0; i < 15; ++i) m.w32(0x545190 + 12 * (row - 2) + 4 * i, 0, 0);
        }
        if (!result.unported) result = screen.idle(80 * tick);
        suite.report("level 7 neutral 212 visibility, position, animation and pixels tick " + std::to_string(tick),
                     !result.unported && m.u32(t + 4, 0) == view[0] && m.u16(t + 8, 0) == view[1] &&
                     m.u32(0x5425a8, 0) == view[2] && crc32(screen.front().pixels) == view[3]);
    }
}

void neutral_frames(Suite& suite, MainMenu& screen) {
    constexpr unsigned refs[][9] = {
#include "neutral_refs.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    m.w8(0x5440e5, 36, 0);
    m.w8(0x5440e4, 66, 0);
    constexpr unsigned t = 0x5044a0 + 124 * 239;
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    auto* previous = screen.unit_trace;
    screen.unit_trace = &trace;
    unsigned tick = 2;
    for (auto& ref : refs) {
        if (++tick == 4) {
            m.w8(0x4b266d, 1, 0);
            m.w32(0x545190 + 12 * 38, 0, 0);
        }
        if (tick == 10) m.w8(0x4ea7a0 + 120 * 71 + 20, 2, 0);
        if (tick == 12 && !result.unported)
            result = add_event(m, 239, 1, 8, [](int, std::uint32_t) { return false; });
        if (tick == 14) m.w16(0x5425b8 + 9 * 9 + 3, 1, 0);
        if (!result.unported) result = screen.idle(80 * tick);
        std::vector<std::uint8_t> events;
        for (unsigned i = 0; i < 9 * (1 + ref[5]); ++i) events.push_back(m.u8(0x5425b8 + i, 0));
        suite.report("level 23 neutral 239 movement, events, RNG and pixels tick " + std::to_string(tick),
                     !result.unported && m.u32(t + 4, 0) == ref[0] && m.u16(t + 8, 0) == ref[1] &&
                     m.u32(0x5425a8, 0) == ref[2] && m.u8(t + 21, 0) == ref[3] &&
                     m.u8(0x4ea7a0 + 120 * 71 + 37, 0) == ref[4] && m.u32(0x4b3ae4, 0) == ref[5] &&
                     crc32(events) == ref[6] && screen.rng.state() == ref[7] &&
                     crc32(screen.front().pixels) == ref[8]);
    }
    screen.unit_trace = previous;
    suite.report("level 23 neutral 239 event 8 sound request",
                 std::count(trace.sounds.begin(), trace.sounds.end(),
                            std::array<unsigned, 3>{t, 0, 0x8002008e}) == 2);
}

void prepare_pending_order(Memory& m, unsigned t, unsigned u, unsigned order) {
    m.w8(t + 18, m.u8(t + 18, 0) | 16, 0);
    m.w8(u + 37, m.u8(u + 37, 0) | 128, 0);
    m.w32(u + 97, order, 0);
}

// East, south and north of the paid level 22 site, then the site and its continuation.
constexpr unsigned tile_sites[][2] = {{92,133}, {91,134}, {91,132}, {91,133}, {91,131}};
struct TileCase { unsigned shortcut, neighbors[3]; };
constexpr TileCase tile_cases[] = {
    {1, {2,1,2}}, {2, {1,2,1}}, {3, {4,3,1}}, {7, {3,4,2}},
    {3, {4,4,0}}, {7, {3,3,0}}, {3, {4,3,2}}, {7, {3,4,1}},
    {1, {}}, {2, {}}, {3, {}}, {7, {}}, {1, {}},
    {1, {2,1,3}}, {2, {1,2,4}}, {3, {4,3,3}}, {7, {3,4,4}},
    {1, {2,1,4}}, {2, {1,2,3}}, {3, {4,3,4}}, {7, {3,4,3}},
    {1, {}}, {2, {}}, {3, {}}, {7, {}}
};

void place_test_tile(Memory& m, std::span<std::uint8_t> maps, unsigned sub, unsigned x, unsigned y) {
    constexpr unsigned sprites[] = {0x800100b5, 0x800100b7, 0x800100b6, 0x80010108, 0x80010109};
    const auto made = new_thing(m, 5);
    if (made.unported) throw Unmapped{made.unported};
    const auto t = 0x5044a0 + 124 * made.value;
    m.w8(t, sub, 0);
    m.w16(t + 25, sub && sub <= 2 ? 60 : 0, 0);
    m.w32(t + 4, x | (y << 16), 0);
    m.w32(t + 10, sprites[sub], 0);
    m.w8(t + 24, sub != 0, 0);
    if (auto result = link(m, maps, made.value, x, y); result.unported) throw Unmapped{result.unported};
}

#include "tile_release_checks.inc"

void prepare_tile_neighbors(Memory& m, unsigned scenario) {
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    unsigned i = 0;
    for (auto sub : tile_cases[scenario - 1].neighbors) {
        if (!sub) break;
        const auto [x, y] = tile_sites[i++];
        place_test_tile(m, maps, sub, x, y);
    }
    for (unsigned j = 0; j < maps.size(); ++j) m.w8(kPassMaps + j, maps[j], 0);
}

void construction_preview(Suite& suite, MainMenu& screen, unsigned site, unsigned arrival = 71, unsigned extra = 0,
                          unsigned order_state = 2, unsigned removal = 0, unsigned building = 0, bool cancel = false,
                          unsigned mixed = 0, unsigned spell_walk = 0) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    const bool level23 = extra == 11;
    const unsigned builder = level23 ? 156 | (132 << 16) : 228 | (300 << 16);
    auto result = screen.pointer(builder);
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    constexpr unsigned points[][2] = {{228,84}, {239,95}, {228,300}, {156,348}, {156,348},
                                          {468,108}, {468,108}, {228,36}, {228,36}};
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned addr, unsigned size) {
        for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(addr + j, 0));
    };
    const unsigned thing = 0x5044a0 + 124 * (level23 ? 2 : 3), unit = 0x4ea7a0 + 120 * 2;
    const auto worker_detail = [&] {
        append(thing + 4, 24);
        append(unit + 20, 22);
        append(unit + 84, 4);
        append(unit + 97, 4);
        append(0x5424b8, 4);
        append(0x4b33b8, 4);
        append(0x4b2659, 1);
        append(0x4c2d57, 1);
    };
    const unsigned targets[] = {builder, 228 | (84 << 16), 156 | (348 << 16)};
    constexpr unsigned offsets[] = {0, 0, 4, 64, 88};
    static_assert(std::size(command_refs::placement_refs) == offsets[4]);
    constexpr char shortcuts[] = " SORKGUPGGG";
    static_assert(std::size(command_refs::extra_refs) == 9 * (std::size(shortcuts) - 2));
    const char shortcut = level23 ? 'G' : shortcuts[extra];
    const bool shore = extra >= 8;
    const bool upgraded = shortcut == 'G' || shortcut == 'U';
    struct Shore { unsigned cx, cy, col, row; };
    constexpr Shore shores[] = {{82, 148, 94, 164}, {64, 154, 81, 170}, {64, 154, 69, 162}, {74, 36, 85, 45}};
    const auto [cx, cy, col, row] = shores[shore ? extra - 8 : 0];
    const auto shore_point = (24 * (col - cx) + 12) | ((24 * (row - cy) + 12) << 16);
    const auto stages = extra ? 10 : site ? 4 + offsets[site + 1] - offsets[site] : 15;
    for (unsigned stage = 0; stage < stages; ++stage) {
        const bool placement = site && stage >= 4;
        const auto& [state, frame] = level23 ? command_refs::shore23_refs[stage]
                                         : extra && stage ? command_refs::extra_refs[9 * (extra - 1) + stage - 1]
                                         : placement ? command_refs::placement_refs[offsets[site] + stage - 4]
                                               : command_refs::preview_refs[stage];
        if (!stage) {
            if (!result.unported) result = screen.input(0x201, builder, sleep);
            if (!result.unported) result = screen.input(0x202, builder, sleep);
        } else if (stage < 4) {
            if (stage == 1 && extra >= 4) {
                m.w8(thing, 44, 0);
                if (upgraded) {
                    m.w32(0x5440f8 + 44, 10000, 0);
                    m.w8(0x5440f8 + 63, 1, 0);
                    m.w8(0x5440f8 + 144, 48, 0);
                }
            }
            const char key = extra && stage == 3 ? shortcut
                           : upgraded && stage == 2 ? 'Z' : "BCI"[stage - 1];
            result = screen.input(0x100, key, sleep);
            if (stage < 3 && !result.unported) result = screen.idle(160 + 80 * stage);
        } else if (extra && stage >= 7) {
            result = stage == 9 ? screen.idle(640)
                                : screen.input(stage == 7 ? 0x201 : 0x202, shore ? shore_point : targets[1], sleep);
        } else if (placement) {
            const auto pos = targets[site - 1];
            if (cancel && stage == 6) prepare_pending_order(m, thing, unit, 11);
            if (stage == 4) {
                result = screen.pointer(pos);
                if (!result.unported) result = screen.idle(400);
                if (!result.unported) result = screen.idle(480);
            } else if (stage >= 7) result = screen.idle(80 * stage);
            else result = screen.input(stage == 5 ? 0x201 : 0x202, pos, sleep);
        } else {
            if (stage < 13) {
                constexpr unsigned cells[] = {2, 3, 0};
                const auto [x, y] = points[extra ? cells[stage - 4] : stage - 4];
                if (shore && stage == 4) {
                    m.w8(0x5440e4, cy, 0);
                    m.w8(0x5440e5, cx, 0);
                }
                result = screen.pointer(shore ? shore_point : x | (y << 16));
            } else {
                result = screen.input(stage == 13 ? 0x204 : 0x205, 228 | (36 << 16), sleep);
            }
            if (!result.unported) result = screen.idle(400 + 80 * (stage - 4));
        }
        if (arrival < 71 && !result.unported) {
            if (stage == (arrival >= 6 ? 24u : 25u)) break;  // tick 18 or 19
            continue;
        }
        if (site && !placement && !result.unported) continue;
        bytes.clear();
        if (placement) {
            append(0x4b60ec, 4);
            append(0x4b2748, 4);
            append(0x544072, 2);
            append(thing + 2, 2);
            append(unit + 21, 1);
            append(unit + 40, 1);
            append(unit + 84, 4);
        }
        append(0x4b60ec, 36);
        append(0x4b6156, 2);
        append(0x4b6168, 12);
        append(0x4b2748, 4);
        append(0x544070, 4);
        append(0x4b6174, 24);
        append(0x4c2db0, 16);
        append(0x4b2640, 2);
        append(0x4b274c, 2);
        append(0x4b33c8, 4);
        if (level23) {
            append(0x542530, 4);
            for (unsigned shift = 0; shift < 32; shift += 8)
                bytes.push_back(static_cast<std::uint8_t>(screen.rng.state() >> shift));
            for (unsigned entity : {38, 238, 239, 240}) {
                const auto t = 0x5044a0 + 124 * entity;
                const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
                append(t + 4, 6);
                append(t + 16, 1);
                append(u + 20, 2);
                append(u + 37, 1);
                append(u + 84, 4);
            }
        }
        if (extra && stage >= 7) worker_detail();
        if (placement) {
            append(0x4b2659, 1);
            append(0x4c2d57, 1);
            append(0x5424b8, 4);
            append(0x4b33b8, 4);
            append(thing + 4, 24);
            append(unit + 20, 22);
            append(unit + 97, 4);
            append(unit + 2, 2);
            append(0x544124, 8);
            append(0x5044a0 + 124 * 87, 25);
        }
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && crc32(bytes) == state && crc == frame;
        const std::string label = extra ? (shore ? "shore " + std::to_string(extra - 7) + " " : "preview ") + shortcut + " step " : site ? "placement site " + std::to_string(site) + " step " : "preview ";
        suite.report((cancel ? "level 22 cancel order " : level23 ? "level 23 construction " : "level 22 construction ") + label + std::to_string(stage), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << crc32(bytes) << " head " << m.u16(0x4b2640, 0) << std::dec << '\n';
        if (result.unported) return;
    }
    if (mixed) {
        static constexpr unsigned refs[][4] = {
#include "mixed_tile_refs.inc"
#include "full_tile_refs.inc"
        };
        static_assert(std::size(refs) == 2140 + 5 * 12 + 2140 + 4 * 12);
        const bool full = mixed >= 9 && mixed <= 13;
        const bool seated = mixed >= 22 && mixed <= 25;
        const unsigned placement_tick = shortcut == 'S' || shortcut == 'R' ? 132 : 292;
        unsigned tick = 1;
        for (auto [scenario, end, state, frame] : refs) {
            if (scenario != mixed) continue;
            while (tick < end && !result.unported) {
                if (!full && !seated && tick == 50) prepare_tile_neighbors(m, mixed);
                if (seated && tick + 1 == placement_tick) {
                    m.w8(thing + 18, m.u8(thing + 18, 0) | 0x30, 0);
                    m.w8(unit + 37, m.u8(unit + 37, 0) | 0x80, 0);
                }
                if (full && tick + 1 == placement_tick) {
                    exhaust_thing_table(m);
                    if (mixed == 13) m.w8(unit + 21, 74, 0);
                }
                result = screen.idle(560 + 80 * ++tick);
            }
            bytes.clear();
            worker_detail();
            append(0x544124, 4);
            if (full || seated) {
                append(0x4b26d0, 2); append(0x4da378, 368); append(0x4b271c, 12);
                append(0x5044a0 + 124 * 87, 28);
                append(0x4f1f28 + 2 * (192 * 133 + 91), 2);
            } else {
                for (unsigned n = 87; n <= 91; ++n) append(0x5044a0 + 124 * n, 28);
                for (auto [x, y] : tile_sites) append(0x4f1f28 + 2 * (192 * y + x), 2);
            }
            const auto pixels = crc32(screen.front().pixels);
            const bool ok = !result.unported && crc32(bytes) == state && pixels == frame;
            suite.report("level 22 mixed tiles " + std::to_string(mixed) + " tick " + std::to_string(end), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << pixels
                               << " state " << crc32(bytes) << std::dec << '\n';
            if (result.unported) return;
        }
        return;
    }
    if (extra) {
        unsigned tick = 1;
        for (const auto& [key, end, state, frame] : command_refs::tile_refs) {
            if (key != static_cast<unsigned>(shortcut) || (key == 'G' && extra != 8)) continue;
            while (tick < end && !result.unported) result = screen.idle(560 + 80 * ++tick);
            bytes.clear();
            worker_detail();
            append(0x544124, 4);
            const unsigned count = shore ? 1 : key == 'P' ? 2 : 6;
            const unsigned cell = shore ? 192 * 164 + 94 : 192 * 133 + 91;
            for (unsigned index = 0; index < count; ++index) {
                append(0x5044a0 + 124 * (87 + index), 28);
                append(0x4f1f28 + 2 * (cell - 192 * index), 2);
            }
            const auto pixels = crc32(screen.front().pixels);
            const bool ok = !result.unported && crc32(bytes) == state && pixels == frame;
            suite.report(std::string("level 22 build ") + static_cast<char>(key) + " tick " + std::to_string(end), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << pixels
                               << " state " << crc32(bytes) << std::dec << '\n';
            if (result.unported) return;
        }
    }
    if (arrival < 71) {
        if (arrival >= 6) prepare_foundation_objects(m, arrival);
        else if (arrival == 0 || arrival == 5) {
            m.w32(0x544124, 1499, 0);
            if (arrival == 5) {
                for (unsigned slot = 0; slot < 4; ++slot) {
                    m.w16(0x4da378 + 90 * slot, 'A' + slot, 0);
                    m.w16(0x4da4e8 + 2 * slot, slot + 1, 0);
                }
            }
        } else if (arrival == 3) m.w16(0x4f1f28 + 2 * (192 * 141 + 86), 0xe800, 0);
        else screen.place_foundation(arrival == 4 ? 20 : 19, 86, 142, arrival == 2 ? 2 : 1);
        MainMenu::AiTrace trace;
        const bool queued_route = arrival >= 40 && arrival <= 67;
        const bool idle_vehicle = arrival >= 61 && arrival <= 67;
        MainMenu::UnitTrace calls;
        calls.checkpoint = 0;
        if (arrival == 59) trace.solver.watch_id = 88;
        unsigned tick = arrival >= 6 ? 18 : 19;
        static constexpr unsigned order_refs[][4] = {
#include "vehicle_order_refs.inc"
#include "vehicle_shared_refs.inc"
#include "vehicle_training.inc"
#include "vehicle_spells.inc"
#include "walking_spells.inc"
#include "in_range_spells.inc"
#include "live_spells.inc"
#include "spell_response.inc"
#include "spell_timers.inc"
#include "spell_success.inc"
#include "terrain_spell.inc"
#include "race3_abilities.inc"
#include "race0_abilities.inc"
#include "race12_abilities.inc"
#include "training_event.inc"
#include "training_categories.inc"
#include "spell_replacement.inc"
        };
        static_assert(std::size(order_refs) == 15 * (88 + 69) + 27 * 7 + 4 * 15 + 5 * 9 + 78 + 30 + 46 * 15);
        static constexpr unsigned idle_order_refs[][4] = {
#include "vehicle_idle_order_refs.inc"
        };
        static_assert(std::size(idle_order_refs) == 45);
        static constexpr unsigned removal_refs[][4] = {
#include "vehicle_removal_refs.inc"
        };
        static_assert(std::size(removal_refs) == 180);
        static constexpr unsigned building_refs[][4] = {
#include "vehicle_building_refs.inc"
        };
        constexpr unsigned building_types[] = {19, 20, 21, 18, 6};
        static_assert(std::size(building_refs) == 2 * 34 * std::size(building_types));
        const bool training = spell_walk >= 34 && spell_walk <= 40;
        const bool variant = order_state != 2;
        std::span<const unsigned[4]> refs = command_refs::arrival_refs;
        if (variant) refs = order_refs;
        if (variant && idle_vehicle) refs = idle_order_refs;
        if (removal) refs = removal_refs;
        if (building) refs = building_refs;
        for (auto [scenario, end, state, frame] : refs) {
            if (scenario != (building ? building : removal ? removal : variant ? order_state + 100 * spell_walk : arrival)) continue;
            while (tick < end) {
                ++tick;
                if (arrival >= 23 && tick == 219) {
                    if (building) {
                        screen.place_foundation(building_types[(building - 1) / 2], 88, 146, 1);
                        if (building % 2) screen.start_vehicle_route(88, {88 | (146 << 16)});
                        else screen.start_vehicle_route(88, {88 | (143 << 16), 89 | (147 << 16)});
                    } else prepare_vehicle_route(screen, arrival, order_state);
                }
                if (tick == 223 && spell_walk == 25) {
                    for (unsigned line = 138; line <= 142; ++line)
                        for (unsigned col = 92; col <= 96; ++col) {
                            const auto addr = 0x4f1f28 + 2 * (192 * line + col);
                            m.w16(addr, (m.u16(addr, 0) & 2047) | ((col - 91) << 11), 0);
                        }
                }
                if (spell_walk >= 34 && spell_walk <= 40) {
                    if (tick == 219 && order_state == 25) {
                        constexpr unsigned types[] = {43, 46, 48, 50};
                        m.w8(0x5044a0 + 124 * 2, types[spell_walk - 37], 0);
                    }
                    if (tick == 223 && order_state != 25) {
                        m.w8(0x4ea818 + 39, 2, 0);
                        m.w32(0x4ea818 + 35, m.u32(0x4ea818 + 35, 0) | 0x1000, 0);
                        if (spell_walk == 35) m.w8(0x4b76b0, 0, 0);
                        if (spell_walk == 36) m.w8(0x5044b8 + 2 * 124, 2, 0);
                        for (unsigned delay : {2, 20}) {
                            const auto event = add_event(m, 2, delay, 14, [](int, std::uint32_t) { return false; });
                            if (event.unported) throw Unmapped{event.unported};
                        }
                    }
                } else if (tick == 224 && spell_walk >= 41 && spell_walk <= 49) {
                    const auto target = spell_walk == 45 ? 7 : spell_walk == 47 ? 88 : 84;
                    const auto victim = 0x5044a0 + 124 * target;
                    m.w16(0x4ea818 + 2, target, 0);
                    m.w8(0x4ea818 + 42, 94, 0);
                    m.w8(0x4ea818 + 41, target == 7 ? 135 : 141, 0);
                    if (spell_walk == 42) m.w8(victim + 24, 2, 0);
                    if (spell_walk == 46) m.w8(0x4ea818 + 18, 0, 0);
                    if (spell_walk == 47) m.w8(0x4b6425, 191, 0);
                    if (spell_walk == 48) m.w8(0x4ea7a0 + 81 * 120 + 21, 2, 0);
                    if (spell_walk <= 44 || spell_walk == 49) {
                        constexpr unsigned effects[] = {2, 6, 5, 1}, events[] = {23, 27, 26, 22};
                        const auto prior = spell_walk == 49 ? 1 : spell_walk - 41;
                        const unsigned who = order_state == 59 ? 2 : 84;
                        m.w8(0x5044a0 + 124 * who + 27, effects[prior], 0);
                        m.w8(0x5044a0 + 124 * who + 38, 3, 0);
                        const auto queue = [&](unsigned member, unsigned delay, unsigned kind) {
                            const auto event = add_event(m, member, delay, kind, [](int, std::uint32_t) { return false; });
                            if (event.unported) throw Unmapped{event.unported};
                        };
                        queue(who + 2048, 60, events[prior]);
                        if (effects[prior] == 5) queue(who, 20, 19);
                    }
                } else if (tick == 225 && spell_walk == 47) {
                    m.w16(0x5425c1 + 5 * 9 + 3, 2, 0);
                } else if (tick == 224 && spell_walk >= 27) {
                    constexpr unsigned actor = 0x4ea7a0 + 81 * 120;
                    constexpr unsigned flags[] = {2, 8, 2, 8, 10, 2, 2};
                    m.w16(0x4ea818 + 2, 84, 0);
                    m.w8(0x4ea818 + 42, 94, 0);
                    m.w8(0x4ea818 + 41, 141, 0);
                    m.w8(0x5044b8 + 84 * 124, 2, 0);
                    if (spell_walk >= 50) {
                        constexpr unsigned player = 0x5440f8 + 257;
                        constexpr unsigned responses[][4] = {
                            {0, 128, 0, 10}, {0, 256, 0, 10}, {0, 1024, 0, 60},
                            {0, 1408, 0, 9}, {0, 0, 22, 100},
                            {1, 32, 0, 15}, {1, 64, 0, 35}, {1, 64, 0, 14},
                            {2, 64, 0, 25}, {2, 0, 16, 60}, {2, 0, 32, 40},
                            {2, 0, 16, 59}, {2, 256, 0, 60}, {2, 0, 8, 25},
                            {2, 0, 32, 40}, {2, 0, 32, 100},
                            {3, 0, 0, 10}, {3, 128, 0, 25}, {3, 128, 0, 9},
                        };
                        const auto [race, research, bits, mana] = responses[spell_walk - 50];
                        m.w8(0x5044a0 + 84 * 124, 21 + 10 * race, 0);
                        m.w8(player + 42, race, 0);
                        m.w8(player + 65, 1, 0);
                        m.w32(player + 144, research, 0);
                        m.w8(actor + 39, bits, 0);
                        m.w8(actor + 18, mana, 0);
                        if (spell_walk == 62) m.w16(actor + 16, 200, 0);
                        if (spell_walk == 63) {
                            m.w8(0x5044b8 + 4 * 124, 2, 0);
                            m.w16(0x4ea7a0 + 3 * 120 + 16, 1, 0);
                        }
                        if (spell_walk == 64 || spell_walk == 65) {
                            constexpr unsigned candidate = 0x5044a0 + 4 * 124;
                            std::array<std::uint8_t, kPassMapsSize> maps;
                            for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
                            const auto old = unlink(m, maps, 4, m.u16(candidate + 4, 0), m.u16(candidate + 6, 0));
                            if (old.unported) throw Unmapped{old.unported};
                            m.w8(candidate, 1, 0);
                            m.w8(candidate + 16, m.u8(candidate + 16, 0) | 128, 0);
                            m.w32(candidate + 4, 94 | (141 << 16), 0);
                            const auto placed = link(m, maps, 4, 94, 141);
                            if (placed.unported) throw Unmapped{placed.unported};
                            for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
                        }
                    } else {
                        m.w8(actor + 39, flags[spell_walk - 27], 0);
                        m.w8(actor + 18, spell_walk == 32 ? 9 : 100, 0);
                    }
                    if (spell_walk == 29 || spell_walk == 30 || spell_walk == 33) {
                        m.w8(0x5044b8 + 4 * 124, 2, 0);
                        if (spell_walk == 30) m.w8(0x5044a0 + 4 * 124, 42, 0);
                        else m.w16(0x4ea7a0 + 3 * 120 + 16, spell_walk == 29 ? 10 : 28, 0);
                    }
                } else if (tick == 224 && spell_walk == 26) {
                    m.w32(0x4b272a, 0x00060008, 0);
                    std::array<std::uint8_t, kPassMapsSize> maps;
                    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
                    const auto old = unlink(m, maps, 2, 93, 140);
                    if (old.unported) throw Unmapped{old.unported};
                    m.w32(0x5044a4 + 2 * 124, 82 | (129 << 16), 0);
                    const auto placed = link(m, maps, 2, 82, 129);
                    if (placed.unported) throw Unmapped{placed.unported};
                    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
                    m.w8(0x4ea818 + 42, 79, 0);
                    m.w8(0x4ea818 + 41, 126, 0);
                } else if (tick == 224 && spell_walk == 25) {
                    m.w8(0x4ea818 + 42, 94, 0);
                    m.w8(0x4ea818 + 41, 140, 0);
                } else if (tick == 224 && spell_walk >= 22) {
                    m.w8(0x4ea818 + 18, 100, 0);
                    m.w8(0x4ea818 + 42, 94, 0);
                    m.w8(0x4ea818 + 41, spell_walk == 22 ? 140 : 141, 0);
                    if (spell_walk >= 23) m.w16(0x4ea818 + 2, 84, 0);
                    if (spell_walk == 24) m.w8(0x5044a0 + 2 * 124 + 24, 2, 0);
                }
                if (tick == 224 && spell_walk == 15) m.w16(0x4ea7a0 + 81 * 120 + 16, 47, 0);
                if (tick == 224 && spell_walk >= 17 && spell_walk <= 20) {
                    constexpr unsigned health[] = {47, 49, 50, 47};
                    constexpr unsigned target_unit = 0x4ea7a0 + 81 * 120;
                    m.w16(target_unit + 16, health[spell_walk - 17], 0);
                    m.w8(target_unit + 21, 95, 0);
                    if (spell_walk == 20) m.w32(0x544124, 4, 0);
                    const auto event = add_event(m, 84, 1, 19, [](int, std::uint32_t) { return false; });
                    if (event.unported) throw Unmapped{event.unported};
                }
                if (tick == 224 && spell_walk >= 4 && spell_walk <= 16 && spell_walk != 14) {
                    m.w16(0x4ea818 + 2, 84, 0);
                    m.w8(0x4ea818 + 42, 94, 0);
                    m.w8(0x4ea818 + 41, 141, 0);
                    if (spell_walk == 12 || spell_walk == 13) {
                        if (order_state == 66) {
                            const unsigned status = spell_walk - 10;
                            m.w8(0x4ea7a0 + 81 * 120 + 21, status, 0);
                            m.w8(0x4ea818 + 52, 2 * status - 1, 0);
                        } else {
                            m.w8(0x5044b8 + 84 * 124, spell_walk - 10, 0);
                        }
                    }
                    if (spell_walk > 4 && spell_walk < 11) {
                        const unsigned old = spell_walk - 4;
                        constexpr unsigned target = 0x5044a0 + 84 * 124;
                        m.w8(target + 27, old, 0);
                        m.w8(target + 38, 7, 0);
                        auto seed = [&](unsigned actor, unsigned kind) {
                            auto result = add_event(m, actor, 80, kind, [](int, std::uint32_t) { return false; });
                            if (result.unported) throw Unmapped{result.unported};
                        };
                        seed(2132, m.u8(0x4b6550 + 2 * old, 0));
                        if (old == 5) {
                            m.w32(target + 20, m.u32(target + 20, 0) | 0x80000, 0);
                            seed(84, 19);
                        }
                    }
                }
                if (tick == 225 && spell_walk == 11) {
                    const unsigned kind = order_state == 57 ? 23 : order_state == 60 ? 25 : order_state == 62 ? 26 : 27;
                    for (unsigned i = 1; i <= m.u32(0x4b3ae4, 0); ++i) {
                        const auto e = 0x5425b8 + 9 * i;
                        if (m.u16(e, 0) == 2132 && m.u8(e + 7, 0) == kind) m.w16(e + 3, 1, 0);
                    }
                }
                if (tick == 224 && spell_walk == 21) {
                    m.w8(0x4ea818 + 42, 92, 0);
                    m.w8(0x4ea818 + 41, 141, 0);
                } else if (tick == 224 && (spell_walk == 1 || spell_walk == 3 || spell_walk == 14 || (spell_walk >= 17 && spell_walk <= 20))) {
                    m.w8(0x4ea818 + 42, spell_walk == 1 ? 100 : 94, 0);
                    m.w8(0x4ea818 + 41, 140, 0);
                } else if (tick == 224 && spell_walk == 2) {
                    const auto caster = 0x5044a0 + 124 * 2;
                    m.w8(caster + 16, m.u8(caster + 16, 0) | 2, 0);
                    m.w8(caster + 9, 0, 0);
                }
                if (idle_vehicle) {
                    prepare_vehicle_idle(screen, arrival, tick, removal);
                    calls.sounds.clear();
                    if (tick >= 218) screen.unit_trace = &calls;
                }
                if (training) {
                    calls.training_sound = {};
                    calls.training_row = {};
                    screen.unit_trace = &calls;
                }
                if (queued_route) screen.ai_trace = &trace;
                result = screen.idle(80 * (tick + 6));
                screen.ai_trace = nullptr;
                if (idle_vehicle || training) screen.unit_trace = nullptr;
                if (result.unported) break;
            }
            bytes.clear();
            append(0x544124, 4);
            append(unit + 2, 2);
            append(unit + 21, 1);
            if (arrival >= 6) {
                append(0x4b26d0, 2);
                append(0x5044a0 + 124 * 87, 124 * 6);
                append(thing + 4, 24);
                append(0x503f28 + 7 * 3, 7);
                append(0x4f1f28 + 2 * 192 * 141, 2 * 192 * 6);
                append(kPassMaps, kPassMapsSize);
                append(0x4c4238, 72000);
                append(0x4e77e8, 8192);
                if (arrival >= 9) {
                    append(unit + 16, 12);
                    append(0x5e0ad0, 4);
                    append(0x4b6d84, 1);
                    append(0x4da4e8, 8);
                    append(0x4da378, 360);
                }
                if (arrival >= 14) {
                    append(unit + 35, 4);
                    append(unit + 97, 8);
                }
                if (arrival >= 17) {
                    const auto car = bytes.size();
                    append(0x4e9828, 40);
                    if (arrival >= 23) {
                        // Heap addresses differ. Compare the presence of both route links.
                        for (unsigned offset : {4, 8}) {
                            bytes[car + offset] = m.u32(0x4e9828 + offset, 0) != 0;
                            std::fill_n(bytes.begin() + car + offset + 1, 3, 0);
                        }
                    }
                    append(0x54413b, 3);
                    append(0x4b3ae4, 4);
                    append(0x5425c1, 9 * 12);
                    if (arrival >= 23) {
                        append(0x4b264c, 1);
                        append(0x54413b - 257, 3);
                        append(0x544199 - 257, 8);
                        if (arrival >= 28) append(0x57f1ac, 3);
                        if (variant) {
                            if (order_state >= 50 && order_state <= 69) {
                                append(0x4ea818 + 12, 108);
                                append(0x5440f8 + 44, 257 - 44);
                                append(0x4ea7a0 + 84 * 120, 4);
                                append(0x4ea7a0 + 84 * 120 + 12, 108);
                                append(0x4f1f28, 8);
                                append(0x4b48c4, 4);
                                append(0x545610 + 4 * 0x480, 0x480);
                                append(0x4b3c2c, 1);
                            }
                            if (training) {
                                for (const auto value : order_state == 25 ? calls.training_row : calls.training_sound)
                                    for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(value >> shift);
                                append(0x4ea818 + 12, 108);
                            }
                            if (spell_walk == 25 || spell_walk == 26) {
                                for (unsigned base : {192 * 124 + 77, 192 * 138 + 92})
                                    for (unsigned line = 0; line < 5; ++line)
                                        append(0x4f1f28 + 2 * (base + 192 * line), 10);
                                append(0x544d10, 0x480);
                                append(0x4b272a, 4);
                                append(0x5440e2, 4);
                                append(0x4b2672, 1);
                            }
                            if (spell_walk >= 41) append(0x5425a8, 4);
                            if (spell_walk >= 22) {
                                append(0x5425c1 + 12 * 9, 42 * 9);
                                const auto first = bytes.size();
                                append(0x5044a0 + 124, 86 * 124);
                                for (unsigned member = 0; member < 86; ++member) {
                                    for (unsigned link : {49, 81}) {
                                        const auto offset = member * 124 + link;
                                        bytes[first + offset] = m.u32(0x5044a0 + 124 + offset, 0) != 0;
                                        std::fill_n(bytes.begin() + first + offset + 1, 3, 0);
                                    }
                                }
                                append(0x5440f8 + 257, 257);
                                for (unsigned slot : {2, 3, 4, 81}) {
                                    const auto base = 0x4ea7a0 + slot * 120;
                                    append(base, 4);
                                    append(base + 12, 108);
                                }
                            }
                            if (spell_walk == 14) {
                                append(0x5425c1 + 12 * 9, 42 * 9);
                            } else if (spell_walk >= 4 && spell_walk <= 20) {
                                append(0x5044a0 + 84 * 124, 124);
                                append(0x4ea7a0 + 81 * 120, 4);
                                append(0x4ea7a0 + 81 * 120 + 12, 108);
                            }
                            if ((spell_walk == 3 || spell_walk == 21) && order_state == 52) {
                                for (unsigned member : {3, 4, 5, 84}) {
                                    const auto unit_base = 0x4ea7a0 + (member == 84 ? 81 : member - 1) * 120;
                                    append(0x5044a0 + member * 124, 124);
                                    append(unit_base, 4);
                                    append(unit_base + 12, 108);
                                }
                            }
                            if (spell_walk == 3 || spell_walk == 14 || spell_walk >= 21) {
                                append(0x5044a0 + 93 * 124, (305 - 93) * 124);
                                append(0x4ea7a0, 4);
                                append(0x4ea7a0 + 12, 108);
                            }
                            if (spell_walk) {
                                append(0x5044a0, 124);
                                append(0x4ea7a0 + 85 * 120, 4);
                                append(0x4ea7a0 + 85 * 120 + 12, 108);
                                append(0x4f1f28 + 2 * (192 * 140 + 92), 20);
                                const auto head = m.u32(0x4ea818 + 4, 0);
                                const auto point = head ? m.u32(head, 0) : 0;
                                for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(point >> shift);
                                bytes.push_back(head != m.u32(0x4ea818 + 8, 0));
                            }
                            append(0x4ea818, 4);
                            append(0x5044a0 + 124 * 2, 40);
                            for (unsigned shift = 0; shift < 32; shift += 8)
                                bytes.push_back(screen.rng.state() >> shift);
                        }
                        if (arrival == 59) bytes.push_back(trace.solver.flags_before_request);
                        if (idle_vehicle) {
                            const auto word = [&](unsigned value) {
                                for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(value >> shift);
                            };
                            if (removal >= 7) {
                                append(0x5044a0 + 124 * 4, 248);
                                append(0x4ea7a0 + 120 * 3, 240);
                                append(0x503f28 + 7 * 3, 14);
                                for (auto owner : {0, 1}) append(0x544134 + 257 * owner, 122);
                                for (auto id : {3, 6, 9, 84}) append(0x5044a0 + 124 * id + 55, 24);
                                for (int row = 137; row < 144; ++row) append(0x4f1f28 + 2 * (192 * row + 14), 28);
                            }
                            if (removal) {
                                append(0x545190, 0x480);
                                append(0x556410, 0x480);
                                const auto [x, y] = removal_site(removal);
                                for (auto row : {y, y + 1}) append(0x4f1f28 + 2 * (192 * row + x), 4);
                                append(0x4e9850, 40);
                                std::array<unsigned, 3> destroyed{};
                                for (const auto& call : calls.sounds)
                                    if (call[0] == 0x506fbc) destroyed = call;
                                for (auto value : destroyed) word(value);
                                append(0x54419d, 4);
                                append(0x4b274c, 2);
                            }
                            if (arrival >= 65) {
                                for (auto cell : {192 * 91 + 128, 192 * 174 + 156}) {
                                    append(0x4f1f28 + 2 * cell, 4);
                                    append(0x4f1f28 + 2 * (cell + 192), 4);
                                }
                            }
                            std::array<unsigned, 3> sound{};
                            for (const auto& call : calls.sounds)
                                if (call[2] == 0x8002008a) sound = call;
                            for (auto value : sound) word(value);
                            append(0x4ea818 + 16, 2);
                            append(0x4ea818 + 40, 1);
                            word(screen.rng.state());
                            for (auto cell : {192 * 137 + 14, 192 * 76 + 28}) {
                                append(0x4f1f28 + 2 * cell, 4);
                                append(0x4f1f28 + 2 * (cell + 192), 4);
                            }
                        }
                        if (queued_route && arrival >= 49) {
                            for (const auto value : {trace.solver.solver_result, trace.solver.vehicle_fallback})
                                for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(value >> shift);
                            if (arrival >= 57) {
                                append(0x4ea818 + 20, 2);
                                append(0x4ea818 + 35, 4);
                                append(0x4ea818 + 84, 4);
                                append(0x4ea818 + 97, 23);
                            }
                            append(0x612490, 17);
                        } else if (queued_route && arrival >= 43) {
                            append(0x4e9850, 40);
                            append(0x57f1a4, 4);
                        }
                        if (queued_route) {
                            const auto& request = trace.solver.request;
                            bytes.insert(bytes.end(), request.begin(), request.end());
                            append(0x5e1dc0, 4);
                        }
                        if ((arrival >= 37 && arrival <= 39) || arrival >= 68) {
                            const auto base = bytes.size();
                            append(0x4e9850, 40);
                            for (unsigned slot : {0x4e9828u, 0x4e9850u}) {
                                if (m.u32(slot + 4, 0) != m.u32(slot + 8, 0)) {
                                    suite.report("single vehicle waypoint", false);
                                    return;
                                }
                            }
                            for (unsigned offset : {4, 8}) {
                                bytes[base + offset] = m.u32(0x4e9850 + offset, 0) != 0;
                                std::fill_n(bytes.begin() + base + offset + 1, 3, 0);
                            }
                        } else if (arrival >= 33) {
                            auto node = m.u32(0x4e982c, 0);
                            unsigned last = 0;
                            for (unsigned i = 0; i < (idle_vehicle ? 6u : building ? 5u : queued_route ? 3u : 2u); ++i) {
                                if (node) {
                                    append(node, 4);
                                    last = node;
                                    node = m.u32(node + 8, 0);
                                    bytes.push_back(node != 0);
                                    bytes.insert(bytes.end(), 3, 0);
                                } else bytes.insert(bytes.end(), 8, 0);
                            }
                            if (node || last != m.u32(0x4e9830, 0)) {
                                suite.report("vehicle route tail", false);
                                return;
                            }
                        }
                    }
                }
            } else {
                append(0x4da4e8, 8);
                append(0x4da378, 360);
                append(thing + 4, 24);
                append(unit + 20, 22);
                append(0x5044a0 + 124 * 87, 25);
                append(0x503f28 + 7 * 3, 7);
                append(0x556980, 4);
            }
            const auto crc = crc32(screen.front().pixels);
            const bool ok = !result.unported && crc32(bytes) == state && crc == frame;
            suite.report((building ? "level 22 vehicle building goal " : removal ? "level 22 vehicle removal " : variant && idle_vehicle ? "level 22 vehicle order 11 retry state " : training ? "level 22 training event case " : (spell_walk == 3 || spell_walk >= 21) ? "level 22 in-range spell case " : spell_walk >= 14 ? "level 22 timed spell case " : spell_walk >= 4 ? "level 22 live spell case " : spell_walk ? "level 22 walking spell case " : variant ? "level 22 vehicle order 11 state " : "level 22 construction arrival ") +
                         std::to_string(scenario) + " tick " + std::to_string(tick), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                               << " state " << crc32(bytes) << std::dec << '\n';
            if (result.unported) return;
        }
        return;
    }
    if (site != 3) return;
    unsigned tick = 21;
    for (auto [end, state, frame] : command_refs::construction_refs) {
        bytes.clear();
        while (tick < end) {
            ++tick;
            result = screen.idle(80 * (tick + 6));
            if (result.unported) break;
            append(0x503f28 + 7 * 3, 7);
            append(0x5568a0, 4);
            append(thing + 4, 24);
            append(unit + 2, 2);
            append(unit + 20, 22);
            append(unit + 97, 4);
            append(0x5044a0 + 124 * 87, 25);
            append(0x544124, 8);
            append(0x544134, 6);
            append(0x5441e1, 4);
            append(0x4b264c, 1);
        }
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && crc32(bytes) == state && crc == frame;
        suite.report("level 22 construction through tick " + std::to_string(tick), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << crc32(bytes) << std::dec << '\n';
        if (result.unported) return;
    }
}

void message_keys(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(260 | (252 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    unsigned step = 0;
    for (auto [key, state, frame] : command_refs::message_key_refs) {
        if (step == 2) {
            for (unsigned i = 0; i < 8; ++i) {
                const auto name = 0x5440f8 + 257 * i;
                m.w8(name, 'P', 0);
                m.w8(name + 1, '1' + i, 0);
                m.w8(name + 2, 0, 0);
                const auto flags = 0x544194 + 257 * i;
                m.w8(flags, 4, 0);
            }
        }
        if (!result.unported) result = screen.input(0x100, key, [](unsigned) {}, {key >= 0x70});
        if (!result.unported) result = screen.idle(240 + 80 * step);
        std::vector<std::uint8_t> bytes;
        for (auto [addr, size] : {std::pair{0x4da378, 360}, {0x4da4e8, 8}, {0x556980, 4}})
            for (int i = 0; i < size; ++i) bytes.push_back(m.u8(addr + i, 0));
        for (unsigned i = 0; i < 8; ++i) bytes.push_back(m.u8(0x544194 + 257 * i, 0));
        constexpr unsigned actor = 0x5044a0 + 124 * 676, unit = 0x4ea7a0 + 120 * 76;
        for (unsigned i = 0; i < 28; ++i) bytes.push_back(m.u8(actor + i, 0));
        for (unsigned i = 0; i < 4; ++i) bytes.push_back(m.u8(unit + i, 0));
        for (unsigned i = 20; i < 42; ++i) bytes.push_back(m.u8(unit + i, 0));
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && crc32(bytes) == state && crc == frame;
        suite.report("level 1 message keys " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << crc32(bytes) << std::dec << '\n';
        if (result.unported) return;
    }
}

void carrier_camera(Suite& suite, MainMenu& screen) {
    constexpr unsigned refs[][4] = {
#include "carrier_camera_refs.inc"
    };
    static_assert(std::size(refs) == 6);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    if (screen.pointer(260 | (252 << 16)).unported || screen.idle(80).unported || screen.idle(160).unported) {
        suite.report("level 1 carrier setup", false);
        return;
    }
    m.w32(0x4b99e0 + 36, 1, 0);
    m.w8(0x50452e, m.u8(0x50452e, 0) | 32, 0);
    for (unsigned i = 0; i < 2; ++i) {
        const auto t = 0x5044a0 + 124 * (1900 + i);
        m.w8(t + 1, 3, 0);
        m.w16(t + 2, 90 + i, 0);
        m.w32(t + 4, i ? 20 | (51 << 16) : 31 | (63 << 16), 0);
        m.w16(t + 61, i ? 0 : 1901, 0);
    }
    constexpr unsigned seats = 0x4e980c + 40 * 90;
    unsigned tick = 2;
    for (auto [car, seat, camera, frame] : refs) {
        m.w16(0x54419d, car == 3 ? 0 : 1900, 0);
        for (unsigned offset : {0, 4, 40, 44}) m.w32(seats + offset, 0, 0);
        if (car < 2) m.w16(seats + 40 * car + 2 * seat, 1, 0);
        auto result = screen.input(0x100, '1', [](unsigned) {});
        const auto origin = m.u32(0x5440e2, 0);
        const bool selected = m.u16(0x4b2640, 0) == 1 && m.u16(0x4b274c, 0) == 1;
        if (!result.unported) result = screen.idle(80 * ++tick);
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && selected && origin == camera && crc == frame;
        suite.report("level 1 carrier camera " + std::to_string(car) + " seat " + std::to_string(seat), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " camera " << origin << std::dec << '\n';
        if (result.unported) return;
    }
}

void menu_groups(Suite& suite, MainMenu& screen) {
    constexpr unsigned refs[][5] = {
#include "menu_group_refs.inc"
    };
    static_assert(std::size(refs) == 24);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    constexpr unsigned point = 228 | (300 << 16);
    if (screen.pointer(point).unported || screen.idle(80).unported || screen.idle(160).unported ||
        screen.input(0x201, point, sleep).unported || screen.input(0x202, point, sleep).unported) {
        suite.report("level 22 menu group setup", false);
        return;
    }
    unsigned tick = 2;
    for (auto [key, mod, handled, state, frame] : refs) {
        auto result = screen.input(0x100, key, sleep, {mod == 1, mod == 2});
        const auto returned = result.value;
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        append(0x4b6168, 12);
        append(0x4b60ec, 36);
        append(0x4b6156, 2);
        append(0x4b2640, 2);
        append(0x4b274c, 2);
        append(0x5440e2, 4);
        append(0x4b99e0, 360);
        append(0x4b2748, 4);
        if (!result.unported) result = screen.idle(80 * ++tick);
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && returned == handled && crc32(bytes) == state && crc == frame;
        suite.report("level 22 open menu key " + std::to_string(key) + " modifier " + std::to_string(mod), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << crc32(bytes) << " returned " << returned << std::dec << '\n';
        if (result.unported) return;
    }
}

void control_groups(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    auto result = screen.pointer(260 | (252 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    constexpr std::string_view actions[] = {"drag", "S1", "second", "S0", "C1", "1", "0", "2",
                                             "B", "1", "off", "0", "S9", "S1", "1", "2", "9", "gauge", "minimum"};
    static_assert(std::size(actions) == std::size(command_refs::slot_refs));
    unsigned stage = 0;
    for (auto action : actions) {
        if (action == "gauge" || action == "minimum") {
            const unsigned count = m.u32(0x4b3ae4, 0) + (action == "gauge");
            m.w32(0x4b3ae4, count, 0);
            const auto event = 0x5425b8 + 9 * count;
            m.w16(event, 2, 0);
            m.w8(event + 7, 28, 0);
            m.w16(event + 3, 37, 0);
            m.w16(event + 5, action == "gauge" ? 101 : 10000, 0);
            m.w8(0x4b264c, m.u8(0x4b264c, 0) | 4, 0);
        } else if (action == "drag" || action == "second") {
            const unsigned down = action == "drag" ? 191 | (234 << 16) : 226 | (274 << 16);
            const unsigned up = action == "drag" ? 376 | (374 << 16) : down;
            if (!result.unported) result = screen.pointer(down);
            if (!result.unported) result = screen.input(0x201, down, sleep);
            if (!result.unported) result = screen.pointer(up);
            if (!result.unported) result = screen.input(0x202, up, sleep);
        } else if (!result.unported) {
            if (action == "off") {
                const auto flags = 0x5044b0 + 3 * 124;
                m.w8(flags, m.u8(flags, 0) | 32, 0);
                action = "1";
            }
            const unsigned key = action == "B" ? 8 : action.back();
            result = screen.input(0x100, key, sleep, {action.front() == 'C', action.front() == 'S'});
        }
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned addr, unsigned size) {
            for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(addr + j, 0));
        };
        append(0x4b2640, 2);
        append(0x4b274c, 2);
        append(0x5440e2, 4);
        append(0x4b2704, 4);
        append(0x4b99e0, 360);
        for (unsigned id : {1, 2, 3, 4, 5, 6, 681, 682}) {
            append(0x5044b0 + 124 * id, 4);
            append(0x5044e3 + 124 * id, 4);
        }
        if (!result.unported) result = screen.idle(240 + 80 * stage);
        const auto crc = crc32(screen.front().pixels);
        const auto& ref = command_refs::slot_refs[stage];
        const bool ok = !result.unported && crc32(bytes) == ref[0] && crc == ref[1];
        suite.report("level 1 control group " + std::to_string(stage++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << crc32(bytes) << " head " << m.u16(0x4b2640, 0) << std::dec << '\n';
        if (result.unported) return;
    }
}

struct FormationCase {
    unsigned setup[3];
    unsigned refs[2][4];
};
constexpr FormationCase formation_cases[] = {
#include "formation_case_refs.inc"
};

void group_orders(Suite& suite, MainMenu& screen, bool formation, unsigned keyboard = 0,
                  const FormationCase* prepared = nullptr) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    auto result = screen.pointer(260 | (252 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    unsigned stage = 0;
    bool refreshes = true;
    const auto tick = [&](unsigned i) {
        if (formation) return screen.idle(240 + 80 * i);
        MainMenu::AiTrace trace;
        screen.ai_trace = &trace;
        const auto step = screen.idle(240 + 80 * i);
        screen.ai_trace = nullptr;
        std::vector<unsigned> cells;
        for (auto [map, cell] : trace.retry_refreshes)
            if (map == 0x57cd90) cells.push_back(cell);
        std::vector<unsigned> expected;
        if (i == 23) expected = {0x37001b, 0x38001b, 0x37001c, 0x36001b};
        if (i == 25) expected = {0x37001c, 0x37001b, 0x36001b, 0x36001b};
        if (i == 42) expected = {0x36001b};
        if (cells != expected) {
            refreshes = false;
            suite.out << "  group retry refresh mismatch at step " << i << '\n';
        }
        return step;
    };
    static constexpr unsigned key_refs[][4] = {
#include "formation_key_refs.inc"
    };
    constexpr auto stages = std::size(command_refs::formation_refs);
    static_assert(std::size(key_refs) == 3 * stages);
    const auto refs = prepared ? std::span(prepared->refs).subspan(0)
                               : keyboard ? std::span(key_refs).subspan((keyboard - 1) * stages, stages)
                               : formation ? std::span(command_refs::formation_refs)
                                           : std::span(command_refs::group_refs);
    for (auto [checkpoint, state, maps, frame] : refs) {
        while (!result.unported && stage < checkpoint) result = tick(stage++);
        if (keyboard && stage == 1 && !result.unported) {
            result = screen.input(0x100, 'G', sleep);
        } else if ((stage == 0 || stage == (keyboard ? 2u : 1u)) && !result.unported) {
            if (keyboard >= 2 && stage == 2) {
                for (unsigned member : {1, 6, 681}) {
                    const auto flags = 0x5044b0 + 124 * member;
                    const auto value = m.u8(flags, 0);
                    m.w8(flags, keyboard == 3 && member != 1 ? value | 8 : value & ~8, 0);
                }
            }
            unsigned down = stage ? 365 | (195 << 16) : 191 | (234 << 16);
            const auto camera = m.u16(0x5440e4, 0);
            constexpr unsigned category = 0x4b3c38 + 32 * 12;
            if (prepared && stage) {
                const auto [leader, x, y] = prepared->setup;
                const unsigned left = std::clamp(int(x) - 15, 0, 170);
                const unsigned top = std::clamp(int(y) - 8, 0, 172);
                m.w8(category, leader, 0);
                m.w16(0x5440e4, top | (left << 8), 0);
                down = (24 * (x - left) + 5) | ((24 * (y - top) + 3) << 16);
            }
            const unsigned up = stage ? down : 376 | (374 << 16);
            result = screen.pointer(down);
            if (!result.unported) result = screen.input(0x201, down, sleep, {formation && stage == 1});
            if (!result.unported) result = screen.pointer(up);
            if (!result.unported) result = screen.input(0x202, up, sleep, {formation && stage == 1});
            if (prepared && stage) {
                m.w8(category, 1, 0);
                m.w16(0x5440e4, camera, 0);
            }
        }
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned addr, unsigned size) {
            for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(addr + j, 0));
        };
        if (formation) {
            append(0x4b2640, 2);
            append(0x4b274c, 2);
        }
        append(0x4b33b8, 4);
        append(0x5424b8, 4);
        for (unsigned id : {1, 2, 3, 4, 5, 6, 681}) {
            const unsigned t = 0x5044a0 + 124 * id;
            if (formation) {
                append(t + 69, 2);
                append(0x4ea7a0 + 120 * m.u16(t + 2, 0) + 21, 1);
            }
            append(t + 4, 4);
            append(t + 25, 2);
            append(t + 16, 4);
            append(t + 71, 4);
            append(0x4ea7a0 + 120 * m.u16(t + 2, 0) + 84, 4);
        }
        if (keyboard) append(0x4b60ec, 6);
        const auto observed = crc32(bytes);
        bytes.clear();
        append(kPassMaps, kPassMapsSize);
        const auto passability = crc32(bytes);
        if (!result.unported) result = tick(stage);
        const auto crc = crc32(screen.front().pixels);
        const bool ok = !result.unported && observed == state && passability == maps && crc == frame;
        suite.report((prepared ? "level 1 formation case " + std::to_string(prepared - formation_cases) + " step " :
                      keyboard ? "level 1 G formation " + std::to_string(keyboard) + " step " : formation ? "level 1 formation " : "level 1 group order ") + std::to_string(stage++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " state " << observed << " maps " << passability << std::dec << '\n';
        if (result.unported) return;
    }
    if (!formation) suite.report("level 1 group retry refresh sequence", refreshes);
}

unsigned vehicle_click_state(const Memory& m, bool group, bool hit = false) {
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b2659, 5);
    add(0x4b33b8, 4); add(0x5424b8, 4); add(0x50451c, 124);
    // Skip the two process-specific route pointers.
    add(0x4ea818, 4); add(0x4ea824, 108); add(0x4e9828, 40);
    add(0x5044a0 + 124 * 671, 124); add(0x544199, 8); add(0x5440e2, 4); add(0x544124, 4);
    if (group) {
        for (auto [id, slot] : {std::pair{3, 24}, {4, 25}, {6, 28}}) {
            const auto unit = 0x4ea7a0 + 120 * slot;
            add(0x5044a0 + 124 * id, 124);
            add(unit, 4);
            add(unit + 12, 108);
        }
        add(0x4b264c, 1); add(0x4b33f8, 4); add(0x556980, 4);
    }
    if (hit) {
        add(0x4b26d0, 2); add(0x542530, 4); add(0x544190, 2); add(0x4b264c, 1);
        for (unsigned y = 52; y < 60; ++y) add(0x4f1f28 + 2 * (192 * y + 25), 18);
    }
    return crc32(bytes);
}

#include "vehicle_formation_checks.inc"

void group_boarding(Suite& suite, MainMenu& screen, unsigned subtype) {
    static constexpr struct { unsigned state, frame; } refs[] = {
#include "core/group_boarding_refs.inc"
    };
    static_assert(std::size(refs) == 4 * 38);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    if (subtype == 3) m.w32(0x544124, 400, 0);
    auto result = screen.pointer(260 | (252 << 16));
    const auto gesture = [&](unsigned down, unsigned up) {
        const auto sleep = [](unsigned) {};
        if (!result.unported) result = screen.pointer(down);
        if (!result.unported) result = screen.input(0x201, down, sleep);
        if (!result.unported && up != down) result = screen.pointer(up);
        if (!result.unported) result = screen.input(0x202, up, sleep);
    };
    unsigned timer = 0;
    const auto advance = [&] {
        if (!result.unported) result = screen.idle(80 * ++timer);
    };
    advance();
    advance();
    if (!result.unported) screen.place_vehicle_command(subtype, 55 * 192 + 28);
    constexpr unsigned bottom[] = {342, 302, 332, 342};
    gesture(254 | (231 << 16), 370 | (bottom[subtype] << 16));
    advance();
    advance();
    constexpr unsigned vehicle = 396 | (192 << 16);
    for (unsigned step = 0; step < 38; ++step) {
        const bool release = step == 0 || step == 33;
        if (!release) advance();
        const auto frame = crc32(screen.front().pixels);
        if (release) gesture(vehicle, vehicle);
        const auto state = vehicle_click_state(m, true);
        const auto ref = refs[38 * subtype + step];
        const bool ok = !result.unported && state == ref.state && frame == ref.frame;
        suite.report("level 1 group boarding " + std::to_string(subtype) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

void vehicle_clicks(Suite& suite, MainMenu& screen, unsigned variant) {
    const bool owned = variant >= 11;
    const bool direct = variant >= 5;
    const auto subtype = owned ? variant - 11 : direct ? (variant - 5) % 4 : std::min(variant, 3u);
    const auto first = direct ? 5 * 25 + (variant - 5) * 7 : variant * 25;
    static constexpr struct { unsigned state, frame; } refs[] = {
#include "core/vehicle_click_refs.inc"
    };
    static_assert(std::size(refs) == 5 * 25 + 10 * 7);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    if (variant == 4 || variant == 14) m.w32(0x544124, 100, 0);
    auto result = screen.pointer(260 | (252 << 16));
    const auto click = [&](unsigned point) {
        const auto sleep = [](unsigned) {};
        if (!result.unported) result = screen.pointer(point);
        if (!result.unported) result = screen.input(0x201, point, sleep);
        if (!result.unported) result = screen.input(0x202, point, sleep);
    };
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    if (!result.unported) screen.place_vehicle_command(subtype, 55 * 192 + 28);
    if (variant == 9) m.w8(0x4e9828 + 21, 1, 0);
    if (!direct || owned) click(276 | (264 << 16));
    if (!result.unported) result = screen.idle(240);
    if (!result.unported) result = screen.idle(320);
    if (owned) {
        click(396 | (192 << 16));
        for (unsigned i = 5; i <= 28 && !result.unported; ++i) result = screen.idle(80 * i);
    }
    // Release still displays the preceding timer until the next presentation.
    const auto presented = crc32(screen.front().pixels);
    click(396 | (192 << 16));
    for (unsigned step = 0; step <= (direct ? 6u : 24u); ++step) {
        if (variant == 10 && step == 3) {
            for (unsigned slot : {1, 23, 24, 25, 26, 28, 80, 90})
                m.w8(0x4ea7bc + 120 * slot, 1, 0);
            m.w32(0x5452d4, m.u32(0x5452d4, 0) | m.u32(0x4b3be4, 0), 0);
        }
        if (step && !result.unported) result = screen.idle((owned ? 2240 : 320) + 80 * step);
        const auto ref = refs[first + step];
        const auto state = vehicle_click_state(m, false), frame = step ? crc32(screen.front().pixels) : presented;
        const bool ok = !result.unported && state == ref.state && frame == ref.frame;
        suite.report((direct ? "level 1 select vehicle " : "level 1 board vehicle ") + std::to_string(subtype) +
                     (owned ? " occupied" : variant == 9 ? " damaged" : variant == 10 ? " fog" : "") +
                     (variant == 4 ? " paid tick " : " tick ") + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

constexpr unsigned vehicle_click_cases = 12, vehicle_order_click_cases = 13;
constexpr unsigned vehicle_right_cases = vehicle_click_cases + vehicle_order_click_cases;

void vehicle_right(Suite& suite, MainMenu& screen, unsigned variant) {
    struct Ref { unsigned variant, index, state, rng, front, back; };
    static constexpr Ref refs[]{
#include "vehicle_right_refs.inc"
    };
    static constexpr Ref commands[]{
#include "vehicle_order_click_refs.inc"
    };
    constexpr unsigned t = 0x5044a0 + 124 * 671, c = 0x4e9828;
    static_assert(std::size(refs) == vehicle_click_cases * 14);
    static_assert(std::size(commands) == vehicle_order_click_cases * 42);
    const bool order = variant >= vehicle_click_cases;
    if (order) variant -= vehicle_click_cases;
    auto& m = screen.memory;
    const auto label = (order ? "level 1 vehicle key " : "level 1 vehicle right click ") + std::to_string(variant);
    unsigned timer = 0, step = 0;
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    std::array<bool, 4> keys{};
    const auto tick = [&] { check(screen.idle(80 * ++timer, keys)); };
    const auto snapshot = [&] {
        const auto& ref = order ? commands[variant * 42 + step] : refs[variant * 14 + step];
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned at, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(at + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(t + 16, 1); add(t + 24, 1); add(c + 12, 2); add(c + 20, 5);
        add(0x4b60ee, 2); add(0x4b60f6, 4); add(0x4b6168, 2); add(0x4da4e8, 8); add(0x4da378, 360);
        add(0x4b60ec, 8); add(0x4b60f4, 28);
        add(0x4b264c, 1); add(0x4b2658, 1); add(0x4b2704, 4); add(0x4b271c, 12); add(0x4b2744, 4);
        add(0x4b33c4, 8); add(0x4b33f8, 4); add(0x542530, 4); add(0x556980, 4); add(t, 124);
        if (!order) add(c, 40);
        add(0x50451c, 124); add(0x4ea818, 4); add(0x4ea824, 108); add(0x544199, 8); add(0x544124, 4);
        add(0x4b276e, 1); add(0x4b60fe, 2);
        if (order) {
            add(c, 4); add(c + 12, 28); add(0x4b2659, 5); add(0x4b33b8, 4); add(0x5424b8, 4);
            add(0x4b616a, 8); add(0x4c2c2d, 4);
            for (auto link : {c + 4, c + 8}) {
                if (const auto node = m.u32(link, 0)) add(node, 4);
                else bytes.insert(bytes.end(), 4, 0);
            }
            std::array<std::uint8_t, kPassMapsSize> pass{};
            for (unsigned i = 0; i < pass.size(); ++i) pass[i] = m.u8(kPassMaps + i, 0);
            const auto maps = crc32(pass);
            for (unsigned i = 0; i < 4; ++i) bytes.push_back(maps >> (8 * i));
        }
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = variant == ref.variant && step == ref.index && state == ref.state &&
                        rng == ref.rng && front == ref.front && back == ref.back;
        suite.report(label + " step " + std::to_string(step++), ok);
        if (!ok) suite.out << "  state " << std::hex << state << " expected " << ref.state
                           << " rng " << rng << " pages " << front << " " << back << std::dec << '\n';
    };
    const auto input = [&](unsigned message, unsigned point) {
        check(message == 0x200 ? screen.pointer(point) : screen.input(message, point, [](unsigned) {}, keys));
    };
    const auto click = [&](unsigned point) {
        for (auto message : {0x200, 0x201, 0x202}) input(message, point);
    };
    const auto right = [&](unsigned point, bool move) {
        if (move) { input(0x200, point); snapshot(); }
        input(0x204, point); snapshot();
        input(0x205, point); snapshot();
    };
    const auto frame = [&] { tick(); snapshot(); };
    constexpr unsigned vehicle = 396 | (192 << 16), empty = 125 | (40 << 16);
    const auto first = variant == 9 ? empty : vehicle;
    const auto subtype = order ? (variant < 9 ? variant / 3 : 0) : variant == 11 ? 2 : variant % 4;
    const bool occupied = order || variant >= 4;
    try {
        m.w32(0x4b2744, 0, 0);
        if (subtype == 3) m.w32(0x544124, 100, 0);
        input(0x200, 260 | (252 << 16));
        tick();
        tick();
        screen.place_vehicle_command(subtype, 55 * 192 + 28);
        if (occupied) click(276 | (264 << 16));
        tick();
        tick();
        if (occupied) {
            click(vehicle);
            for (unsigned i = 0; i < 24; ++i) tick();
        }
        if (order) {
            tick();
            if (variant == 12) click(vehicle);
            else {
                input(0x200, vehicle);
                input(0x204, vehicle);
                input(0x205, vehicle);
            }
            frame();
            if (variant == 12) input(0x200, vehicle);
            else input(0x100, variant == 11 ? 'M' : "MAU"[variant % 3]);
            snapshot();
            frame();
            // Explicit M and a direct click on the same terrain give orders 0 and 7.
            const auto point = variant < 9 ? 348 | (168 << 16) :
                               variant < 11 ? 245 | (275 << 16) : 372 | (132 << 16);
            for (auto message : {0x200, 0x201, 0x202}) {
                input(message, point);
                snapshot();
            }
            for (unsigned i = 0; i < 36; ++i) frame();
            return;
        }
        if (variant != 8) click(vehicle);
        frame();
        right(first, true);
        frame();
        frame();
        // A second click reuses the row only with Shift. Check both
        // the offset and the focus marker even for one vehicle.
        if (variant >= 10) m.w16(0x4b60fe, 1, 0);
        keys[1] = variant == 10;
        right(first, false);
        frame();
        keys[1] = false;
        right(empty, true);
        frame();
        frame();
    } catch (Unmapped stop) {
        suite.report(label + " unported step " + std::to_string(step), false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
    }
}

constexpr unsigned vehicle_effect_offsets[]{2, 3, 5, 6, 2};

// Observe the vehicle consumer of the list that 0x42bfb4 rebuilds.
void vehicle_effect(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr struct { unsigned variant, tick, distance, state, queue, rng, maps, frame; } refs[] = {
#include "vehicle_effect_refs.inc"
    };
    constexpr unsigned count = 33, vehicle = 0x5044a0 + 124 * 671, car = 0x4e9828;
    static_assert(std::size(refs) == std::size(vehicle_effect_offsets) * count);
    auto& m = screen.memory;
    const auto x = 42 + vehicle_effect_offsets[variant];
    const auto check = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto label = "level 1 vehicle effect " + std::to_string(variant);
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(260 | (252 << 16)));
        check(screen.idle(80));
        check(screen.idle(160));
        m.w8(0x5440e5, 32, 0);
        m.w8(0x5440e4, 28, 0);
        m.w8(0x4b266d, 1, 0);
        for (unsigned row = 15; row < 25; ++row) m.w32(0x545190 + 12 * row, 0, 0);
        screen.place_vehicle_command(1, 36 * 192 + x);
        screen.start_vehicle_route(671, {x | (48 << 16)});
        std::array<std::uint8_t, kPassMapsSize> pass{};
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned at, unsigned length) {
            for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
        };
        for (unsigned i = 0; i < count; ++i) {
            if (i == 1 && variant != 4) screen.apply_hit(1, 286, -1000, false);
            const auto tick = i + 3;
            check(screen.idle(80 * tick));
            const auto& ref = refs[variant * count + i];
            bytes.clear();
            add(vehicle, 38); add(car, 4); add(car + 12, 28);
            add(0x5044a0 + 124 * 286, 25); add(0x4ea7a0 + 120 * 49 + 16, 8);
            add(0x4b4800, 2); add(0x5044a0 + 124 * 287 + 53, 2); add(0x542530, 4); add(0x4b3ae4, 4);
            const auto state = crc32(bytes);
            bytes.clear();
            for (unsigned p = 0; p < m.u32(0x5425a0, 0); ++p) {
                const auto bucket = m.u32(0x5425ac, 0) + 8 * p;
                for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0)) {
                    if (m.u16(n + 4, 0) != 1 || m.u16(n + 26, 0) != 671) continue;
                    bytes.push_back(p);
                    bytes.push_back(p >> 8);
                    add(n + 4, 24);
                }
            }
            if (bytes.size() < 104) bytes.resize(104);
            const auto queue = crc32(bytes);
            const unsigned distance = nearest_effect_distance(m, vehicle);
            for (unsigned j = 0; j < pass.size(); ++j) pass[j] = m.u8(kPassMaps + j, 0);
            const auto maps = crc32(pass), frame = crc32(screen.front().pixels), rng = screen.rng.state();
            const bool ok = ref.variant == variant && ref.tick == tick && ref.distance == distance &&
                            ref.state == state && ref.queue == queue && ref.maps == maps &&
                            ref.frame == frame && ref.rng == rng;
            suite.report(label + " timer " + std::to_string(tick), ok);
            if (!ok) suite.out << "  distance " << distance << " state " << std::hex << state
                               << " queue " << queue << " rng " << rng << " maps " << maps
                               << " frame " << frame << std::dec << '\n';
        }
    } catch (Unmapped stop) {
        suite.report(label + " unported", false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
    }
}

constexpr struct HousePanel {
    unsigned level, first, x, y, other, x2, y2, slot, slot2;
} house_panels[]{
    {22, 1, 144, 218, 7, 324, 155, 1, 2},
    {22, 7, 324, 155, 9, 15, 300, 2, 5},
    {4, 345, 57, 180, 349, 180, 121, 20, 24},
    {3, 21, 180, 370, 22, 444, 207, 1, 2}
};
constexpr unsigned house_panel_count = 8;

constexpr const HousePanel& house_panel_case(unsigned variant) {
    return house_panels[variant < std::size(house_panels) ? variant : 0];
}

void house_panel(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr struct { unsigned variant, index, sound, state, rng, front, back; } refs[]{
#include "house_panel_refs.inc"
    };
    static_assert(std::size(refs) == 17 * house_panel_count);
    const auto [level, first, x, y, other, x2, y2, slot, slot2] = house_panel_case(variant);
    const unsigned t1 = 0x5044a0 + 124 * first, t2 = 0x5044a0 + 124 * other;
    const unsigned h1 = 0x503f28 + 7 * slot, h2 = 0x503f28 + 7 * slot2;
    auto& m = screen.memory;
    const auto label = "level " + std::to_string(level) + " house panel " + std::to_string(variant);
    unsigned timer = 0, step = 0;
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    const auto tick = [&] { check(screen.idle(80 * ++timer)); };
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    const auto snapshot = [&] {
        const auto& ref = refs[17 * variant + step];
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned at, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(at + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b2658, 1); add(0x4b264c, 1); add(0x4b60ec, 6);
        add(0x4b2704, 4); add(0x4b271c, 12); add(0x542530, 4); add(0x4b33c4, 8); add(0x4b33f8, 4);
        add(0x556980, 4); add(t1, 38); add(t2, 38); add(t1 + 67, 4); add(t2 + 67, 4); add(h1, 7); add(h2, 7);
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const auto& calls = trace.selection_sounds;
        const bool sound = ref.sound ? calls.size() == 1 && calls[0][0] == (step == 4 ? first : other) &&
                                       calls[0][1] == ref.sound : calls.empty();
        const bool ok = sound && variant == ref.variant && step == ref.index && state == ref.state &&
                        rng == ref.rng && front == ref.front && back == ref.back;
        suite.report(label + " step " + std::to_string(step++), ok);
        if (!ok) suite.out << "  state " << std::hex << state << " rng " << rng << " pages "
                           << front << " " << back << " sound " << (calls.empty() ? 0 : calls[0][1])
                           << std::dec << '\n';
        trace.selection_sounds.clear();
    };
    const auto input = [&](unsigned message, unsigned packed) {
        check(message == 0x200 ? screen.pointer(packed) : screen.input(message, packed, [](unsigned) {}));
        snapshot();
    };
    const auto frame = [&] { tick(); snapshot(); };
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(156 | (132 << 16)));
        for (unsigned i = 0; i < 4; ++i) tick();
        if (variant == 4) {
            m.w16(h1 + 2, 1, 0);
            m.w16(h1 + 5, 2, 0);
        } else if (variant == 5) {
            m.w16(h2 + 2, 200, 0);
            m.w16(h2 + 5, 200, 0);
        } else if (variant >= 6) m.w8(t2 + 24, variant == 6 ? 2 : 0, 0);
        screen.unit_trace = &trace;
        snapshot();
        const unsigned p = x | (y << 16), q = x2 | (y2 << 16), empty = 125 | (40 << 16);
        input(0x200, p);
        input(0x201, p);
        frame();
        input(0x202, p);
        frame();
        frame();
        input(0x200, q);
        input(0x201, q);
        input(0x202, q);
        frame();
        frame();
        input(0x200, empty);
        input(0x204, empty);
        input(0x205, empty);
        frame();
        frame();
    } catch (Unmapped stop) {
        suite.report(label + " unported step " + std::to_string(step), false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
    }
    screen.unit_trace = nullptr;
}

constexpr struct NeutralDeath {
    unsigned level, source, victim, slot, x, y;
} neutral_deaths[]{
    {1, 1, 286, 49, 42, 36}, {8, 17, 710, 35, 51, 100}, {7, 2, 135, 131, 162, 136},
    {1, 1, 294, 57, 23, 12}, {1, 1, 301, 64, 142, 189}
};

void neutral_camera(Memory& m, unsigned x, unsigned y) {
    m.w8(0x5440e5, x - 10, 0);
    m.w8(0x5440e4, std::min(170u, y - 8), 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = y / 2 - 2; row < std::min(96u, y / 2 + 3); ++row)
        m.w32(0x545190 + 12 * row + 4 * (x / 64), 0, 0);
}

constexpr NeutralDeath stationary_a{64, 0, 253, 16, 92, 109};
constexpr NeutralDeath stationary_b{64, 0, 266, 61, 91, 107};
constexpr struct NeutralPanel {
    NeutralDeath target;
    unsigned damage = 0;
    bool lethal = false;
    unsigned owner = 0, health = 0;
    bool denied = false;
} neutral_panels[]{
    {neutral_deaths[0]}, {neutral_deaths[1]}, {neutral_deaths[2]},
    {neutral_deaths[0], 40}, {neutral_deaths[2], 499}, {neutral_deaths[0], 0, true},
    {stationary_a}, {stationary_b}, {stationary_a, 0, false, 0, 40}, {stationary_b, 0, false, 0, 1},
    {stationary_a, 0, false, 1}, {stationary_b, 0, false, 9}, {stationary_b, 0, false, 10},
    {stationary_a, 0, false, 1, 0, true}, {{1, 0, 1, 1, 24, 57}, 0, false, 0, 0, true}
};

void neutral_panel(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr struct { unsigned variant, index, state, rng, front, back; } refs[]{
#include "neutral_panel_refs.inc"
    };
    static_assert(std::size(refs) == 16 * std::size(neutral_panels));
    const auto [target, damage, lethal, owner, health, denied] = neutral_panels[variant];
    const auto [level, source, victim, slot, x, y] = target;
    const auto t = 0x5044a0 + 124 * victim, u = 0x4ea7a0 + 120 * slot;
    auto& m = screen.memory;
    const auto label = "level " + std::to_string(level) +
        (denied ? " rejected command " : level == 64 ? " stationary panel " : " neutral panel ") + std::to_string(variant);
    unsigned timer = 0, step = 0;
    const auto check = [](Passage p) { if (p.unported) throw Unmapped{p.unported}; };
    const auto tick = [&] { check(screen.idle(80 * ++timer)); };
    const auto snapshot = [&] {
        const auto& ref = refs[16 * variant + step];
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned at, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(at + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(t + 16, 1); add(u + 16, 2); add(u + 21, 1);
        add(0x4b264c, 1); add(0x4b2658, 1); add(0x4b2704, 4); add(0x4b33c8, 4); add(0x4b33f8, 4);
        if (level == 64 || denied) add(0x4b271c, 12);
        else add(0x4b33d1 + m.u8(t, 0), 1);
        add(0x556980, 4); add(0x542530, 4);
        add(t, 38); add(t + 67, 4); add(u + 12, 108); add(0x4b60ec, 6); add(0x4b2744, 4);
        if (denied) {
            add(0x4da4e8, 8);
            add(0x4da378, 360);
        }
        const auto state = crc32(bytes), rng = screen.rng.state();
        const auto front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = variant == ref.variant && step == ref.index && state == ref.state &&
                        rng == ref.rng && front == ref.front && back == ref.back;
        suite.report(label + " step " + std::to_string(step++), ok);
        if (!ok) suite.out << "  state " << std::hex << state << " rng " << rng << " pages "
                           << front << " " << back << std::dec << '\n';
    };
    const auto input = [&](unsigned message, unsigned packed) {
        check(message == 0x200 ? screen.pointer(packed) : screen.input(message, packed, [](unsigned) {}));
        snapshot();
    };
    const auto frame = [&] { tick(); snapshot(); };
    try {
        m.w32(0x4b2744, 0, 0);
        check(screen.pointer(156 | (132 << 16)));
        tick();
        tick();
        neutral_camera(m, x, y);
        if (owner) m.w8(t + 24, owner, 0);
        if (health) m.w16(u + 16, health, 0);
        if (damage) screen.apply_hit(source, victim, -static_cast<int>(damage), false);
        tick();
        frame();
        constexpr unsigned hit = 256 | (208 << 16), empty = 124 | (96 << 16);
        input(0x200, hit);
        input(0x201, hit);
        frame();
        input(0x202, hit);
        frame();
        frame();
        if (lethal) screen.apply_hit(source, victim, -1000, false);
        frame();
        if (denied) m.w8(t + 22, m.u8(t + 22, 0) | 2, 0);
        input(owner == 10 ? 0x201 : 0x204, hit);
        input(owner == 10 ? 0x202 : 0x205, hit);
        frame();
        input(0x200, empty);
        input(0x204, empty);
        input(0x205, empty);
        frame();
        frame();
    } catch (Unmapped stop) {
        suite.report(label + " unported step " + std::to_string(step), false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
    }
}

// The mission replay has finished. Use a surviving Level 1 unit
// to compare direct calls, including subtypes converted at level startup.
void neutral_frame_controls(Suite& suite, Memory& m) {
    static constexpr struct {
        unsigned subtype, owner, action, phase, flags, hold, slow, timer, delay, direction;
        unsigned before, after, next, updated_flags;
    } refs[] = {
#include "unit_frame_refs.inc"
    };
    constexpr unsigned t = 0x5044a0 + 124 * 287, u = 0x4ea7a0 + 120 * 50;
    if (m.u16(u, 0) != 287 || m.u16(t + 2, 0) != 50) return suite.report("unit frame fixture", false);
    for (const auto& ref : refs) {
        m.w8(t, ref.subtype, 0);
        m.w8(t + 24, ref.owner, 0);
        m.w8(t + 8, ref.phase, 0);
        m.w8(t + 16, ref.flags, 0);
        m.w8(u + 20, ref.direction, 0);
        m.w8(u + 21, ref.action, 0);
        m.w8(u + 37, ref.hold, 0);
        m.w8(0x4b2672, ref.slow, 0);
        m.w8(0x542530, ref.timer, 0);
        m.w32(0x4b3ae4, 0, 0);
        const auto label = "unit frame " + std::to_string(&ref - refs);
        try {
            if (ref.delay) {
                const auto event = add_event(m, 287, 8, 0, [](int, std::uint32_t) { return false; });
                if (event.unported) throw Unmapped{event.unported};
            }
            const auto before = unit_frame(m, t);
            const auto step = advance_unit_frame(m, t);
            if (step.unported) throw Unmapped{step.unported};
            const auto after = unit_frame(m, t), phase = unsigned(m.u8(t + 8, 0)), flags = unsigned(m.u8(t + 16, 0));
            const bool ok = before == ref.before && after == ref.after && phase == ref.next && flags == ref.updated_flags;
            suite.report(label, ok);
            if (!ok) suite.out << "  before " << before << " after " << after
                               << " phase " << phase << " flags " << flags << '\n';
        } catch (Unmapped stop) {
            suite.report(label, false);
            suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        }
    }
}

void neutral_death(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr struct { unsigned variant, index, state, rng, maps, frame; } refs[] = {
#include "neutral_death_refs.inc"
    };
    constexpr unsigned steps = 34;
    static_assert(std::size(refs) == std::size(neutral_deaths) * steps);
    const auto [level, source, victim, slot, x, y] = neutral_deaths[variant];
    const auto t = 0x5044a0 + 124 * victim, u = 0x4ea7a0 + 120 * slot;
    auto& m = screen.memory;
    // The original probe starts below the second campaign name copy.
    for (unsigned j = 0; j < 21; ++j) m.w8(0x54410d + j, 0, 0);
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    unsigned timer = 0;
    const auto tick = [&] {
        if (!result.unported) result = screen.idle(80 * ++timer);
    };
    tick();
    tick();
    neutral_camera(m, x, y);
    tick();
    std::array<std::uint8_t, kPassMapsSize> pass{};
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned length) {
        for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    for (unsigned i = 0; i < steps; ++i) {
        if (i == 1 && !result.unported) {
            try {
                screen.apply_hit(source, victim, -1000, false);
            } catch (Unmapped stop) {
                result.unported = stop.address;
            }
        }
        if (i >= 2) tick();
        const auto& ref = refs[steps * variant + i];
        bytes.clear();
        add(t, 38); add(t + 71, 10); add(u, 4); add(u + 12, 108);
        add(0x542530, 4); add(0x4b264c, 1); add(0x4b3ae4, 4); add(0x5425b8, 0x1a5e);
        add(0x5440f8, 257); add(0x4f1f28 + 2 * (192 * y + x), 2); add(0x4b4800, 2);
        if (level == 1)
            for (unsigned id = 286; id <= 301; ++id) add(0x5044a0 + 124 * id + 53, 2);
        for (unsigned j = 0; j < pass.size(); ++j) pass[j] = m.u8(kPassMaps + j, 0);
        const auto state = crc32(bytes), maps = crc32(pass), frame = crc32(screen.front().pixels);
        const auto rng = screen.rng.state();
        const bool ok = !result.unported && ref.variant == variant && ref.index == i &&
                        ref.state == state && ref.rng == rng && ref.maps == maps && ref.frame == frame;
        suite.report("level " + std::to_string(level) + " neutral unit " + std::to_string(victim) +
                     " damage sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << rng << " maps " << maps << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
    if (variant == 0) neutral_frame_controls(suite, m);
}

#include "vehicle_loss_checks.inc"

constexpr unsigned vehicle_hit_types[]{0, 3, 4, 5, 3, 1, 2};

void vehicle_hit(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr struct { unsigned variant, index, state, sound, rng, maps, frame; } refs[] = {
#include "vehicle_hit_refs.inc"
    };
    constexpr unsigned steps = 22;
    static_assert(std::size(refs) == steps * std::size(vehicle_hit_types));
    const bool rider = variant == 4;
    const auto subtype = vehicle_hit_types[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    if (rider) m.w32(0x544124, 100, 0);
    auto result = screen.pointer(260 | (252 << 16));
    unsigned now = 0;
    const auto ticks = [&](unsigned count) {
        for (unsigned i = 0; i < count && !result.unported; ++i) result = screen.idle(now += 80);
    };
    const auto click = [&](unsigned x, unsigned y) {
        const auto point = x | (y << 16);
        if (!result.unported) result = screen.pointer(point);
        for (unsigned msg : {0x201, 0x202})
            if (!result.unported) result = screen.input(msg, point, [](unsigned) {});
    };
    ticks(2);
    if (!result.unported) screen.place_vehicle_command(subtype, 55 * 192 + 28);
    if (rider) click(276, 264);
    ticks(2);
    click(396, 192);
    if (rider) {
        ticks(24);
        click(396, 192);
    }
    ticks(1);
    unsigned sound = 0;
    std::array<std::uint8_t, kPassMapsSize> pass{};
    for (unsigned i = 0; i < steps; ++i) {
        if (i == 1 && !result.unported) {
            MainMenu::UnitTrace calls;
            auto* previous = screen.unit_trace;
            screen.unit_trace = &calls;
            try {
                screen.apply_hit(rider ? 4 : 1, 671, -1000, false);
            } catch (Unmapped stop) {
                result.unported = stop.address;
            }
            screen.unit_trace = previous;
            for (const auto& call : calls.sounds)
                if (call[0] == 0x5044a0 + 124 * 671 && !call[1]) sound = call[2];
        }
        if (i >= 2) ticks(1);
        const auto& ref = refs[steps * variant + i];
        const auto state = vehicle_click_state(m, false, true);
        for (unsigned j = 0; j < pass.size(); ++j) pass[j] = m.u8(kPassMaps + j, 0);
        const auto maps = crc32(pass), frame = crc32(screen.front().pixels), rng = screen.rng.state();
        const bool ok = !result.unported && ref.variant == variant && ref.index == i &&
                        ref.state == state && ref.sound == sound && ref.rng == rng &&
                        ref.maps == maps && ref.frame == frame;
        suite.report("level 1 damage to vehicle " + std::to_string(subtype) +
                     (rider ? " occupied sample " : " sample ") + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " sound " << sound << " rng " << rng << " maps " << maps
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

constexpr unsigned vehicle_map_cases = 13;

void vehicle_map_orders(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][4] = {
#include "vehicle_map_order_refs.inc"
    };
    constexpr unsigned steps = 22;
    static_assert(std::size(refs) == steps * vehicle_map_cases);
    constexpr unsigned car = 0x5044a0 + 124 * 671, item = 0x5044a0 + 124 * 662;
    constexpr unsigned other = 0x5044a0 + 124 * 682, unit = 0x4ea7a0 + 120 * 90;
    const unsigned subtype = variant <= 10 ? variant % 4 : 0;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    if (subtype == 3) m.w32(0x544124, 100, 0);
    auto result = screen.pointer(260 | (252 << 16));
    unsigned now = 0;
    const auto ticks = [&](unsigned count) {
        for (unsigned i = 0; i < count && !result.unported; ++i) result = screen.idle(now += 80);
    };
    const auto click = [&](unsigned x, unsigned y) {
        const auto point = x | (y << 16);
        if (!result.unported) result = screen.pointer(point);
        for (unsigned msg : {0x201, 0x202})
            if (!result.unported) result = screen.input(msg, point, [](unsigned) {});
    };
    ticks(2);
    if (!result.unported) screen.place_vehicle_command(subtype, 55 * 192 + 28);
    click(276, 264);
    ticks(2);
    click(396, 192);
    ticks(24);
    click(396, 192);
    ticks(1);
    if (variant >= 9) {
        if (variant == 9 || variant == 11) {
            screen.place_foundation(1, 30, 55, 2);
            m.w16(0x503f28 + 7 * 5 + 2, 300, 0);
        } else {
            screen.place_vehicle_command(2, 55 * 192 + 30);
            m.w8(0x5044a0 + 124 * 672 + 24, 2, 0);
            m.w8(0x4e9800 + 80 + 21, 80, 0);
        }
        ticks(2);
    }
    // Release changes the cursor buffer before the next presentation.
    const auto presented = crc32(screen.front().pixels);
    if (variant < 4) m.w8(item, 1, 0);
    else if (variant < 8) m.w8(other + 24, 2, 0);
    const bool enemy = variant >= 4 && variant < 8;
    if (variant >= 9) click(444, 204);
    else if (enemy) click(396, 372);
    else click(324, 288);
    for (unsigned stage = 0; stage < steps; ++stage) {
        if (stage) ticks(1);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b2659, 5); add(0x4b33b8, 4); add(0x5424b8, 4);
        add(car, 39); add(0x4e9828, 4); add(0x4e9834, 28); add(item, 27); add(other, 29);
        add(unit, 4); add(unit + 12, 108); add(0x5425b8, 0x1a5e);
        add(0x5044a0 + 124 * 672, 39); add(0x503f28 + 7 * 5, 7); add(0x4e9850, 4); add(0x4e985c, 28);
        const auto state = crc32(bytes);
        bytes.clear();
        add(kPassMaps, kPassMapsSize);
        const auto maps = crc32(bytes);
        bytes.clear();
        add(0x4f1f28, 0x12000);
        const unsigned actual[] = {state, maps, crc32(bytes), stage ? crc32(screen.front().pixels) : presented};
        const auto& expected = refs[variant * steps + stage];
        const bool ok = !result.unported && std::ranges::equal(actual, expected);
        suite.report("vehicle map order " + std::to_string(variant) + " step " + std::to_string(stage), ok);
        if (!ok) {
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            for (unsigned i = 0; i < 4; ++i)
                if (actual[i] != expected[i]) suite.out << "  [" << i << "] " << std::hex << actual[i]
                    << " expected " << expected[i] << std::dec << '\n';
        }
        if (result.unported) return;
    }
}

constexpr unsigned order_subtypes[] = {3, 1, 2};

void object_orders(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][3] = {
#include "object_order_refs.inc"
    };
    constexpr unsigned steps = 22, item = 0x5044a0 + 124 * 662;
    static_assert(std::size(refs) == steps * std::size(order_subtypes));
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(260 | (252 << 16));
    const auto click = [&](unsigned point) {
        if (!result.unported) result = screen.pointer(point);
        for (unsigned msg : {0x201, 0x202})
            if (!result.unported) result = screen.input(msg, point, [](unsigned) {});
    };
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    click(276 | (264 << 16));
    if (!result.unported) result = screen.idle(240);
    const auto sub = order_subtypes[variant];
    if (variant) m.w8(item, sub, 0);
    click(324 | (288 << 16));
    for (unsigned stage = 0; stage < steps; ++stage) {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x4b2659, 5); add(0x4b33b8, 4); add(0x5424b8, 4); add(0x50451c, 29);
        add(0x4ea818, 4); add(0x4ea818 + 12, 108); add(item, 27); add(0x5425b8, 0x1a5e);
        const auto state = crc32(bytes);
        bytes.clear();
        add(kPassMaps, kPassMapsSize);
        if (!result.unported) result = screen.idle(320 + 80 * stage);
        const unsigned actual[] = {state, crc32(bytes), crc32(screen.front().pixels)};
        const auto& expected = refs[variant * steps + stage];
        const bool ok = !result.unported && std::ranges::equal(actual, expected);
        suite.report("object order " + std::to_string(sub) + " step " + std::to_string(stage), ok);
        if (!ok) {
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            for (unsigned i = 0; i < 3; ++i)
                if (actual[i] != expected[i]) suite.out << "  [" << i << "] " << std::hex << actual[i]
                    << " expected " << expected[i] << std::dec << '\n';
        }
        if (result.unported) return;
    }
}

void ground_clicks(Suite& suite, MainMenu& screen, bool cancel) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    auto result = screen.pointer(260 | (252 << 16));
    if (!result.unported) result = screen.idle(80);
    if (!result.unported) result = screen.idle(160);
    constexpr unsigned points[] = {276 | (264 << 16), 365 | (195 << 16), 180 | (180 << 16)};
    constexpr unsigned frames[] = {0x08f02300, 0x0f8b5c20, 0x74f58792, 0x188b2540, 0x27d19ec9,
                                   0xb08bafc9, 0xb023cd63, 0x3c6a9543, 0x2939ed1c, 0x7aa9cfbb, 0x7e3821b4};
    for (unsigned stage = 0; stage < std::size(frames); ++stage) {
        if (stage < 3 && !result.unported) {
            if (cancel && stage) prepare_pending_order(m, 0x50451c, 0x4ea818, stage == 1 ? 11 : 0x100);
            result = screen.pointer(points[stage]);
            if (!result.unported) result = screen.input(0x201, points[stage], sleep);
            if (!result.unported) result = screen.input(0x202, points[stage], sleep);
        }
        const unsigned dest = stage == 0 ? 0 : stage == 1 ? 0x37001c : 0x360014;
        const unsigned count = stage < 2 ? stage : stage == 10 ? 0 : stage - 1;
        bool ok = m.u8(0x4b2659, 0) == (stage == 1) && m.u32(0x4b33b8, 0) == count &&
            m.u32(0x5424b8, 0) == dest && m.u32(0x4ea818 + 84, 0) == dest &&
            m.u16(0x50451c + 25, 0) == (stage == 0 ? 0 : stage == 1 ? 0x295c : 0x2894) &&
            m.u32(0x50451c + 4, 0) == (stage < 5 ? 0x390018 : 0x380019) && !m.u8(0x4ea818 + 21, 0);
        if (cancel) ok &= !m.u8(0x50451c + 18, 0) && !m.u8(0x4ea818 + 37, 0) && !m.u32(0x4ea818 + 97, 0);
        if (!result.unported) result = screen.idle(240 + 80 * stage);
        const auto crc = crc32(screen.front().pixels);
        ok &= !result.unported && crc == frames[stage];
        suite.report((cancel ? "level 1 cancel order " : "level 1 ground click ") + std::to_string(stage), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " dest " << m.u32(0x5424b8, 0) << std::dec << '\n';
        if (result.unported) return;
    }
}

void box_selection(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    const auto sleep = [](unsigned) {};
    if (screen.pointer(260 | (252 << 16)).unported || screen.idle(80).unported || screen.idle(160).unported) {
        suite.report("level 1 box setup", false);
        return;
    }
    constexpr unsigned ids[] = {0, 1, 2, 3, 4, 5, 6, 681, 0};
    constexpr unsigned a = 191 | (234 << 16), b = 376 | (374 << 16);
    constexpr unsigned gestures[][3] = {{a, b, 0x87eaae98}, {b, a, 0x8241474a},
                                       {100 | (100 << 16), 117 | (100 << 16), 0x12311c31},
                                       {a, b, 0xfe61f512}};
    unsigned stage = 0;
    for (auto [down, up, frame] : gestures) {
        auto result = screen.pointer(down);
        if (!result.unported) result = screen.input(0x201, down, sleep);
        if (!result.unported) result = screen.pointer(up);
        if (!result.unported) result = screen.input(0x202, up, sleep);
        const bool group = stage != 2;
        bool ok = m.u16(0x4b2640, 0) == group && m.u16(0x4b274c, 0) == (group ? 2049 : 0) &&
            m.u16(0x4b60ee, 0) == 1 && m.u32(0x4b33cc, 0) == 0xffffffff && !m.u32(0x4b2704, 0) &&
            m.u8(0x4b264c, 0) == (group ? 252 : 244) && !m.u32(0x4b271c, 0) && !m.u16(0x4b2720, 0);
        for (unsigned i = 1; i <= 7; ++i) {
            const auto t = 0x5044a0 + 124 * ids[i];
            ok &= m.u16(t + 67, 0) == (group ? ids[i - 1] : 0) &&
                  m.u16(t + 69, 0) == (group ? ids[i + 1] : 0) && (m.u8(t + 16, 0) & 1) == group;
        }
        if (!result.unported) result = screen.idle(240 + 80 * stage);
        const auto crc = crc32(screen.front().pixels);
        ok &= !result.unported && crc == frame;
        suite.report("level 1 box selection " + std::to_string(stage++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc
                           << " focus " << m.u16(0x4b274c, 0) << std::dec << '\n';
        if (result.unported) return;
    }
}

void click_commands(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    constexpr unsigned down = 260 | (252 << 16), up = 276 | (264 << 16);
    const auto sleep = [](unsigned) {};
    const auto observe = [&](unsigned stage, Passage result) {
        constexpr unsigned frames[] = {0x56a595c4, 0xaabc36fc, 0x62641783, 0x62641783,
                                       0x80e15d92, 0xfa3d6c17, 0xeb0af9a0, 0x59755f21};
        const bool selected = stage >= 3;
        const auto crc = crc32(screen.front().pixels);
        const unsigned mode = stage < 5 || stage == 7 ? 1 : 5;
        const bool ok = !result.unported && m.u16(0x4b2640, 0) == selected &&
            m.u16(0x4b274c, 0) == selected && m.u16(0x4b60ee, 0) == mode &&
            m.u32(0x4b33c4, 0) == !selected && m.u32(0x4b33cc, 0) == (selected ? 0xffffffff : down) &&
            m.u32(0x50451c + 16, 0) == 0x80000080u + selected && !m.u32(0x4b2704, 0) &&
            m.u8(0x4b264c, 0) == (stage == 3 ? 252 : 240) &&
            m.u32(0x4b271c, 0) == (stage == 3 || stage == 4 ? 0x800003dd : 0) &&
            m.u16(0x4b2720, 0) == (stage == 3 ? 160 : stage == 4 ? 159 : 0) &&
            m.u32(0x4c2db0, 0) == (stage ? 260 : 0) && m.u32(0x4c2db4, 0) == (stage ? 252 : 0) &&
            m.u32(0x4c2db8, 0) == (stage ? 276 : 0) && m.u32(0x4c2dbc, 0) == (stage ? 264 : 0) &&
            crc == frames[stage];
        suite.report("level 1 click to command " + std::to_string(stage), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " frame " << crc << " hint "
                           << m.u32(0x4b271c, 0) << " head " << m.u16(0x4b2640, 0) << std::dec << '\n';
    };
    if (screen.pointer(down).unported || screen.idle(80).unported || screen.idle(160).unported) {
        suite.report("level 1 click setup", false);
        return;
    }
    observe(0, screen.input(0x201, down, sleep));
    const auto move = screen.pointer(up);
    observe(1, move.unported ? move : screen.idle(240));
    observe(2, screen.idle(320));
    observe(3, screen.input(0x202, up, sleep));
    observe(4, screen.idle(400));
    for (unsigned i = 0; i < 3; ++i) {
        const auto key = screen.input(0x100, "MAZ"[i], sleep);
        observe(5 + i, key.unported ? key : screen.idle(480 + 80 * i));
    }
}

void command_variants(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    constexpr unsigned t = 0x5044a0 + 124, u = 0x4ea7a0 + 120;
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(t + 124, 5, 0);
    m.w8(t + 248, 14, 0);
    constexpr unsigned cases[][5] = {
        {0, 0, 1, 128, 0x75ba903e}, {7, 0x30002, 1, 130, 0x8dec025f},
        {3, 0, 1, 128, 0xc98ae7b3}, {0, 0, 11, 128, 0x77c1ea6b}, {0x55, 0, 1, 128, 0x7e84ae69}
    };
    unsigned index = 0;
    for (auto& [state, items, owner, flags, crc] : cases) {
        m.w8(u + 21, state, 0);
        m.w32(u + 22, items, 0);
        m.w8(t + 24, owner, 0);
        m.w8(t + 16, flags, 0);
        std::vector<std::uint8_t> bytes;
        for (unsigned sub = 0; sub < 68; ++sub) {
            m.w8(t, sub, 0);
            m.w8(u + 40, 0xaa, 0);
            bytes.push_back(build_command_row(m));
            for (unsigned i = 0; i < 4; ++i) bytes.push_back(m.u8(0x4b60f6 + i, 0));
            for (unsigned a : {0x4b60fc, 0x4b6168}) {
                bytes.push_back(m.u8(a, 0));
                bytes.push_back(m.u8(a + 1, 0));
            }
            bytes.push_back(m.u8(u + 40, 0));
        }
        suite.report("level 1 command subtype sweep " + std::to_string(++index), crc32(bytes) == crc);
    }
    // 0x4500b0 and the 0x44e7cc row consumer, in the same prepared level 1 state.
    static constexpr unsigned research[][14] = {
#include "research_refs.inc"
    };
    constexpr unsigned player = 0x5440f8;
    m.w8(t + 24, 1, 0);
    m.w8(t + 16, 128, 0);
    m.w32(t + 4, 104 | (163 << 16), 0);
    m.w8(u + 21, 0, 0);
    m.w32(u + 22, 0, 0);
    m.w16(player + 0xad, 1, 0);
    m.w16(t + 61, 2, 0);
    m.w16(t + 124 + 61, 0, 0);
    m.w16(0x5440a0, 0, 0);
    m.w16(0x5425c1, 0x801, 0);
    m.w8(0x5425c8, 11, 0);
    index = 0;
    for (const auto& [race, house, sub, category, known, enabled, mission, network, secondary,
                      funds, reserve, mask, row, count] : research) {
        m.w8(player + 42, race, 0);
        m.w8(0x5044a0 + 124 * 49, house, 0);
        m.w8(t, sub, 0);
        m.w32(player + 144, known, 0);
        for (unsigned offset : {63, 64, 65}) m.w8(player + offset, enabled, 0);
        m.w32(0x4b66e8, mission, 0);
        m.w32(0x4b66ec, network, 0);
        m.w32(player + 52, secondary, 0);
        m.w32(player + 44, funds, 0);
        m.w32(0x4b3ae4, reserve == 3, 0);
        m.w32(u + 97, reserve == 1 || reserve == 2 ? 21 : 0, 0);
        m.w32(0x4ea7a0 + 120 * 23 + 97, reserve == 2 ? 21 : 0, 0);
        const auto candidates = available_research(m, house, category, player);
        const bool ready = build_command_row(m);
        const auto actual = m.u32(0x4b60f6, 0);
        const bool ok = !candidates.unported && candidates.value == mask && ready &&
                        actual == row && m.u16(0x4b60fc, 0) == count;
        suite.report("level 1 research candidates and row " + std::to_string(++index), ok);
        if (!ok) suite.out << "  candidates " << std::hex << candidates.value << " want " << mask
                           << " row " << actual << " want " << row << std::dec << '\n';
    }
}

// 0x4248e4 with AX 1. Compare every water mask with the same chain
// at each of the four corners. No adjacent segment is present.
void order_targets(Suite& suite, Memory& m) {
    static constexpr struct {
        unsigned count, kind, sub, owner, head, subtype, flags, bridge_flags, dx;
        unsigned id, command, space_id, space_command;
    } cases[] = {
#include "order_target_refs.inc"
    };
    constexpr unsigned base = 0x5044a0;
    m.w32(0x4b33ac, 0, 0);
    m.w8(0x4b342c, 1, 0);
    unsigned rect = 0x4c2de8;
    for (unsigned id : {4u, 1u}) {
        for (unsigned word : {id, 240u, 264u, 252u, 276u}) {
            m.w16(rect, word, 0);
            rect += 2;
        }
    }
    m.w16(base + 4 * 124, 0x200, 0);
    m.w8(base + 4 * 124 + 24, 2, 0);
    for (unsigned i = 0; i < std::size(cases); ++i) {
        const auto& r = cases[i];
        m.w16(0x4b33b0, r.count, 0);
        m.w16(base + 124, r.sub | (r.kind << 8), 0);
        m.w8(base + 124 + 24, r.owner, 0);
        m.w16(0x4f1f28 + 384 * 57 + 48, 0xf800 | r.head, 0);
        for (unsigned id : {2u, 3u}) {
            const unsigned t = base + 124 * id;
            m.w16(t, id == 2 ? 0x500 + r.subtype : 0x400, 0);
            m.w16(t + 4, id == 2 ? 24 : 24 - r.dx, 0);
            m.w16(t + 6, 57, 0);
            m.w16(t + 14, id == 2 ? 3 : 0, 0);
            m.w32(t + 16, id == 2 ? r.flags : r.bridge_flags, 0);
        }
        for (unsigned space : {0u, 1u}) {
            m.w8(0x4b2770, space, 0);
            const auto result = order_target(m, 24, 57, 0xfc0114);
            suite.report("order target " + std::to_string(i) + (space ? " Space" : ""),
                         result.id == (space ? r.space_id : r.id) &&
                         result.command == (space ? r.space_command : r.command));
        }
    }
}

void bridge_obstacles(Suite& suite, Memory& m) {
    static constexpr struct {
        unsigned head, kind, subtype, state, flags;
        int dx, dy;
        unsigned link, allowed[4];
    } cases[] = {
#include "bridge_obstacle_refs.inc"
    };
    constexpr unsigned cell = 0x4f1f28 + 384 * 80 + 160;
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) m.w16(cell + 384 * y + 2 * x, 0x0800, 0);
    m.w32(0x4b5e4c + 3, 2 | (3 << 16), 0);
    m.w16(0x4b5e4c + 7, 0x0404, 0);
    m.w8(0x5044a0 + 3 * 124 + 1, 4, 0);
    m.w16(0x5044a0 + 3 * 124 + 14, 0, 0);
    for (unsigned index = 0; index < std::size(cases); ++index) {
        const auto& test = cases[index];
        const auto t = 0x5044a0 + 124 * (test.head ? test.head : 2);
        m.w32(t, test.subtype | (test.kind << 8) | (2 << 16), 0);
        m.w16(t + 14, test.link, 0);
        m.w32(t + 16, test.flags, 0);
        m.w8(0x4ea7a0 + 240 + 21, test.state, 0);
        for (int corner = 0; corner < 4; ++corner) {
            m.w16(t + 4, 80 + corner % 2 + test.dx, 0);
            m.w16(t + 6, 80 + corner / 2 + test.dy, 0);
            for (unsigned mask = 0; mask < 16; ++mask) {
                for (int i = 0; i < 4; ++i) {
                    const unsigned terrain = mask & (1u << i) ? 0xf000 : 0x0800;
                    m.w16(cell + 384 * (i / 2) + 2 * (i % 2), terrain | (i == corner ? test.head : 0), 0);
                }
                const auto result = bridge_site(m, 80, 80, 1);
                const unsigned expected = (test.allowed[corner] >> mask) & 1;
                suite.report("bridge obstacle " + std::to_string(index) + " corner " + std::to_string(corner) +
                             " mask " + std::to_string(mask), !result.unported && result.value == expected);
            }
        }
    }
}

void build_limits(Suite& suite, Memory& m) {
    static constexpr struct {
        unsigned race, sub, funds, tech, flags, count, limit, masks[11];
    } cases[] = {
#include "build_limit_refs.inc"
    };
    constexpr unsigned p = 0x5440f8;
    unsigned index = 0;
    for (const auto& test : cases) {
        m.w8(p + 42, test.race, 0);
        m.w32(p + 44, test.funds, 0);
        m.w32(p + 144, test.tech, 0);
        m.w32(p + 63, test.flags, 0);
        m.w8(p + 67, test.count, 0);
        m.w8(p + 106, test.limit, 0);
        for (unsigned action = 6; action <= 16; ++action) {
            const auto r = build_extra_blocked(m, 1, action, test.sub);
            const auto expected = test.masks[action - 6];
            const bool ok = !r.unported && r.value == expected;
            suite.report("build limits " + std::to_string(index) + " action " + std::to_string(action), ok);
            if (!ok) suite.out << "  stop " << std::hex << r.unported << " got " << r.value
                               << " want " << expected << std::dec << '\n';
        }
        ++index;
    }
    static constexpr struct { int dx, dy; unsigned allowed; } sites[] = {
#include "bridge_site_refs.inc"
    };
    constexpr unsigned t = 0x50451c;
    m.w8(t + 1, 4, 0);
    m.w8(t + 16, 0, 0);
    m.w16(t + 14, 0, 0);
    for (auto [dx, dy, allowed] : sites) {
        m.w16(t + 4, 80 + dx, 0);
        m.w16(t + 6, 80 + dy, 0);
        for (unsigned mask = 0; mask < 16; ++mask) {
            for (int y = -1; y <= 2; ++y) {
                for (int x = -1; x <= 2; ++x) {
                    const bool inside = dx <= x && x < dx + 2 && dy <= y && y < dy + 2;
                    const bool corner = x >= 0 && x < 2 && y >= 0 && y < 2;
                    const unsigned ground = corner ? (mask & (1u << (2 * y + x)) ? 0xf000 : 0x0800) : 0;
                    m.w16(0x4f1f28 + 384 * (80 + y) + 2 * (80 + x), ground | inside, 0);
                }
            }
            const auto r = bridge_site(m, 80, 80);
            suite.report("bridge site " + std::to_string(dx) + "," + std::to_string(dy) +
                         " corners " + std::to_string(mask), !r.unported && r.value == ((allowed >> mask) & 1));
        }
    }
    bridge_obstacles(suite, m);
    order_targets(suite, m);
}

struct Transformation {
    unsigned race, subtype, key, x, funds, end, site, advanced;
    unsigned samples[1929][2];
    unsigned remove = 0;
};
constexpr Transformation transformations[] = {
#include "transform_refs.inc"
};

void transformation_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = transformations[variant];
    auto& m = screen.memory;
    constexpr auto t = 0x50451c, u = 0x4ea818, h = 0x5044a0 + 124 * 49;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(t, test.subtype, 0);
    m.w8(0x544122, test.race, 0);
    m.w32(0x544188, 0xffffffff, 0);
    for (unsigned i = 0; i < 6; ++i) m.w8(0x544134 + i, 1, 0);
    for (unsigned i : {1, 4, 6, 8}) m.w8(0x544141 + 12 + 10 * test.race + i, 20, 0);
    if (test.advanced) {
        m.w32(0x4b66e8, 3, 0);
        m.w8(u + 35, 31, 0);
    }
    m.w32(0x544124, test.funds, 0);
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (!result.unported) result = unlink_house(m, maps, 49);
    m.w8(h, 6 * test.race + test.site, 0);
    m.w8(h + 24, 1, 0);
    m.w32(h + 4, test.x | (57 << 16), 0);
    m.w16(0x5441a1, 49, 0);
    m.w16(h + 61, 0, 0);
    if (!result.unported) result = link_house(m, maps, 49, test.x, 57);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    // checks/ww1/check-transform-stack.py observes the two zero dwords above
    // the guest stack. PUSH EAX around looped timers moves ESP by four.
    const bool wrapped = test.advanced && test.x == 29 && test.subtype == 17;
    static constexpr std::array<std::uint8_t, 8> stack_words{};
    if (wrapped) m.map(0x1ff21c, stack_words);
    MainMenu::AiTrace trace;
    if (!result.unported) result = screen.input(0x100, 'U', [](unsigned) {});
    for (unsigned i = 0; i <= test.end; ++i) {
        if (wrapped && i >= 533) {
            screen.profile2_search_esp = i >= 535 && i <= 554 ? 0x1fee24 : 0x1fee28;
            trace.candidate_tests.clear();
            screen.ai_trace = &trace;
        }
        constexpr unsigned ai = 0x587b0a + 0x7628;
        if (test.remove && i == test.remove && !result.unported) {
            for (unsigned j = 0; j < maps.size(); ++j) maps[j] = m.u8(kPassMaps + j, 0);
            result = unlink_house(m, maps, 49);
            for (unsigned j = 0; j < maps.size(); ++j) m.w8(kPassMaps + j, maps[j], 0);
            m.w16(0x5441a1, 0, 0);
            if (test.remove == 51) {
                m.w32(ai, 0xffffffff, 0);
                m.w16(ai + 74, 1, 0);
                m.w16(ai + 74 + 11 * 13, 2, 0);
                m.w16(ai + 74 + 11 * 38, 1, 0);
                m.w8(t + 21, m.u8(t + 21, 0) | 16, 0);
                for (unsigned delay : {20, 30})
                    if (!result.unported) result = add_event(m, 1, delay, 12, [](int, unsigned) { return false; });
            }
        }
        if (!result.unported) {
            if (i != 1) result = screen.idle(80 * (i ? i : 1));
            else if (test.key) result = screen.input(0x100, test.key, [](unsigned) {});
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x544124, 12); add(u + 12, 29); add(u + 84, 24); add(u, 4); add(t, 41);
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b264c, 1);
        add(0x4b271c, 12); add(0x544016, 90); add(0x4b3ae4, 4);
        add(0x5425b8, 9 * 16); add(0x4da378, 360); add(0x4da4e8, 8);
        add(t + 41, 83); add(u + 41, 43); add(u + 108, 12);
        add(0x544141, 71); add(0x5441a9, 13 * 4); add(0x57a990, 0x4800);
        const auto& pixels = screen.minimap().pixels;
        bytes.insert(bytes.end(), pixels.begin(), pixels.end());
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
        if (test.remove) {
            add(0x5441a1, 2); add(ai, 4); add(ai + 74, 39 * 11);
        }
        const auto [state, frame] = test.samples[i];
        const auto actual = crc32(bytes), presented = frame ? crc32(screen.front().pixels) : 0;
        const bool rejected = !screen.ai_trace ||
            std::find(trace.candidate_tests.begin(), trace.candidate_tests.end(),
                      std::array<unsigned, 3>{105, 1, 0}) != trace.candidate_tests.end();
        screen.ai_trace = nullptr;
        screen.profile2_search_esp = 0;
        const bool ok = !result.unported && actual == state && presented == frame && rejected;
        suite.report("transformation " + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << presented << std::dec << '\n';
        if (result.unported) break;
    }
}

struct AbilityPurchase {
    unsigned race, bit, key, x, funds, end;
    unsigned samples[964][2];
    unsigned remove = 0, replacement = 0, learned = 0;
};

constexpr AbilityPurchase purchases[] = {
#include "ability_purchase_refs.inc"
#include "ability_loss_refs.inc"
};

constexpr AbilityPurchase upgrade_purchases[] = {
#include "upgrade_refs.inc"
};

void ability_purchase(Suite& suite, MainMenu& screen, unsigned variant, bool upgrade = false) {
    const auto& test = upgrade ? upgrade_purchases[variant] : purchases[variant];
    auto& m = screen.memory;
    constexpr auto t = 0x50451c, u = 0x4ea818, h = 0x5044a0 + 124 * 49;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(t, (upgrade ? 14 : 21) + 10 * test.race, 0);
    m.w8(0x544122, test.race, 0);
    m.w32(0x544188, 0xffffffff, 0);
    if (upgrade) {
        m.w8(u + 35, test.learned, 0);
        m.w8(0x544137, 1, 0);
        m.w8(0x544138, 1, 0);
        m.w8(0x544159, 1, 0);
        m.w16(0x544192, 1, 0);
    } else {
        m.w8(0x544139, 1, 0);
        m.w8(0x544174, 1, 0);
    }
    m.w32(0x544124, test.funds, 0);
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (!result.unported) result = unlink_house(m, maps, 49);
    m.w8(h, 6 * test.race + (upgrade ? 4 : 5), 0);
    m.w8(h + 24, 1, 0);
    m.w32(h + 4, test.x | (57 << 16), 0);
    m.w16(0x5441a1, 49, 0);
    m.w16(h + 61, 0, 0);
    if (!result.unported) result = link_house(m, maps, 49, test.x, 57);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    if (!result.unported) result = screen.input(0x100, upgrade ? 'I' : 'L', [](unsigned) {});
    constexpr unsigned ai = 0x587b0a + 0x7628;
    for (unsigned i = 0; i <= test.end; ++i) {
        if (test.remove && i == test.remove && !result.unported) {
            for (unsigned j = 0; j < maps.size(); ++j) maps[j] = m.u8(kPassMaps + j, 0);
            result = unlink_house(m, maps, 49);
            m.w16(0x5441a1, 0, 0);
            if (test.replacement && !result.unported) {
                m.w32(h + 4, test.replacement | (57 << 16), 0);
                m.w16(0x5441a1, 49, 0);
                result = link_house(m, maps, 49, test.replacement, 57);
            }
            for (unsigned j = 0; j < maps.size(); ++j) m.w8(kPassMaps + j, maps[j], 0);
            if (test.remove == 51) {
                // Two matching assignments around one unrelated worker and two pending events.
                m.w32(ai, 0xffffffff, 0);
                m.w16(ai + 74, 1, 0);
                m.w16(ai + 74 + 11 * 13, 2, 0);
                m.w16(ai + 74 + 11 * 38, 1, 0);
                m.w8(t + 21, m.u8(t + 21, 0) | 64, 0);
                for (unsigned delay : {20, 30})
                    if (!result.unported) result = add_event(m, 1, delay, 14, [](int, unsigned) { return false; });
            }
        }
        if (!result.unported) {
            if (i == 1) result = screen.input(0x100, test.key, [](unsigned) {});
            else result = screen.idle(80 * (i ? i : 1));
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x544124, 12); add(u + 12, 29); add(u + 84, 24); add(u, 4); add(t, 41);
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b264c, 1);
        add(0x4b271c, 12); add(0x544016, 90); add(0x4b3ae4, 4);
        add(0x5425b8, 9 * 16); add(0x4da378, 360); add(0x4da4e8, 8);
        if (test.remove) {
            add(0x5441a1, 2);
            add(ai, 8);
            add(ai + 74, 39 * 11);
            for (unsigned y = 57; y <= 61; ++y) add(0x4f1f28 + 2 * (192 * y + 29), 16);
        }
        if (upgrade)
            for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
        const auto [state, pixels] = test.samples[i];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report((upgrade ? "upgrade purchase " : "ability purchase ") + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
}

void drop_unload(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][2] = {
#include "drop_unload_refs.inc"
    };
    static_assert(std::size(refs) == 10 * 28);
    auto& m = screen.memory;
    constexpr unsigned u = 0x4ea818, c = 0x4e9828;
    const bool vehicle = variant >= 4 && variant <= 6;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    unsigned timer = 0;
    const auto advance = [&] {
        if (!result.unported) result = screen.idle(80 * ++timer);
    };
    const auto sleep = [](unsigned) {};
    const auto click = [&](unsigned x, unsigned y) {
        const auto point = x | (y << 16);
        if (!result.unported) result = screen.pointer(point);
        if (!result.unported) result = screen.input(0x201, point, sleep);
        if (!result.unported) result = screen.input(0x202, point, sleep);
    };
    if (vehicle) {
        advance();
        advance();
        if (!result.unported) screen.place_vehicle_command(variant - 4, 55 * 192 + 28);
        click(276, 264);
        advance();
        advance();
        click(396, 192);
        for (unsigned i = 0; i < 24; ++i) advance();
        click(396, 192);
    } else {
        m.w16(0x4b2640, 1, 0);
        m.w16(0x4b274c, 1, 0);
        if (variant == 7) m.w8(0x50451c, 32, 0);
        const unsigned slots = variant == 3 || variant >= 7 ? 2 : 1;
        for (unsigned slot = variant == 7 ? 1 : 0; slot < slots && !result.unported; ++slot) {
            result = new_item(m, slot + 1, 0, 0, 37);
            if (!result.unported) {
                m.w16(u + 22 + 2 * slot, result.value, 0);
                const auto flags = 0x5044b0 + 124 * result.value;
                m.w8(flags, m.u8(flags, 0) | 32, 0);
            }
        }
    }
    for (unsigned step = 0; step < 28; ++step) {
        if (step == 1) {
            if (!result.unported) result = screen.input(0x100, vehicle ? 'U' : 'D', sleep);
        } else if (step == 3) {
            if (vehicle) click(444, 204);
            else click(variant == 1 ? 348 : variant == 2 || variant >= 8 ? 276 : 300, 252);
        } else {
            if (step == 4 && variant >= 8) {
                for (unsigned y = 56; y <= 58; ++y) {
                    for (unsigned x = 23; x <= 25; ++x) {
                        if (y == 57 && (x == 24 || (variant == 9 && x == 23))) continue;
                        const auto cell = 0x4f1f28 + 2 * (192 * y + x);
                        m.w16(cell, (m.u16(cell, 0) & 0x7ff) | 0x6000, 0);
                    }
                }
            }
            advance();
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2640, 2);
        add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b2659, 5); add(0x4b33b8, 4);
        add(0x5424b8, 4); add(0x4c2c2d, 4); add(0x50451c, 124); add(u, 4); add(u + 12, 108);
        add(c, 4); add(c + 12, 28); add(0x5044a0 + 671 * 124, 248); add(0x54413b, 4);
        add(0x544199, 8); add(0x4b3ae4, 4); add(0x5425b8, 9 * 16);
        for (unsigned y = 53; y <= 59; ++y) add(0x4f1f28 + 2 * (192 * y + 23), 22);
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
        const auto [state, pixels] = refs[variant * 28 + step];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == actual && frame == pixels;
        suite.report("drop or unload " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
}

struct HouseSpell {
    unsigned x, second, row, mana, cell, result;
    struct Sample { unsigned tick, state, pixels; } samples[10];
};
constexpr HouseSpell house_spells[] = {
#include "house_spell_refs.inc"
};

void house_spell(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = house_spells[variant];
    auto& m = screen.memory;
    constexpr unsigned t = 0x50451c, u = 0x4ea818;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w8(t, 31, 0);
    m.w8(u + 39, 2, 0);
    m.w8(u + 18, test.mana, 0);
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    for (unsigned id : {49u, 50u}) {
        if (id == 50 && !test.second) break;
        const auto x = id == 49 ? test.x : test.second, y = id == 49 ? 57 : test.row;
        if (!result.unported) result = unlink_house(m, maps, id);
        m.w32(0x5044a4 + 124 * id, x | (y << 16), 0);
        if (!result.unported) result = link_house(m, maps, id, x, y);
    }
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    MainMenu::AiTrace trace;
    unsigned response = 0, tick = 0;
    try {
        if (!result.unported) response = screen.ai_special_order(1, 49, &trace);
    } catch (const Unmapped& e) {
        result = {0, e.address};
    }
    for (auto [stop, state, pixels] : test.samples) {
        while (!result.unported && tick < stop) result = screen.idle(80 * ++tick);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(u, 4); add(u + 12, 108); add(t, 41);
        add(0x503f28 + 7, 14); add(0x5044a0 + 49 * 124, 248);
        add(0x5440f8 + 34, 223); add(0x5440f8 + 514, 257);
        add(0x4b26d0, 2); add(0x4b3ae4, 4); add(0x5425b8, 9 * 64);
        for (unsigned id = 671; id <= 728; ++id) {
            const auto a = 0x5044a0 + 124 * id;
            add(a, 49);
            for (unsigned offset : {49u, 81u}) {
                bytes.push_back(m.u32(a + offset, 0) != 0);
                bytes.insert(bytes.end(), 3, 0);
                add(a + offset + 4, offset == 49 ? 28 : 39);
            }
        }
        add(0x4b264c, 1);
        const auto actual = crc32(bytes), frame = stop ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && response == test.result && trace.spell_cell == test.cell &&
                        actual == state && frame == pixels;
        suite.report("house spell " + std::to_string(variant) + " tick " + std::to_string(stop), ok);
        if (!ok) suite.out << "  result " << response << " cell " << trace.spell_cell << " stop " << std::hex
                           << result.unported << " state " << actual << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
}

struct AbilityRow {
    unsigned race, sub, flags, extra;
    struct Sample { unsigned state, pixels; };
    std::array<Sample, 5> samples;
};

constexpr AbilityRow ability_rows[] = {
#include "ability_row_refs.inc"
};

constexpr AbilityRow spell_rows[] = {
#include "spell_row_refs.inc"
};

void ability_row(Suite& suite, MainMenu& screen, unsigned variant, bool spells = false) {
    const auto& test = spells ? spell_rows[variant] : ability_rows[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x50451c, test.sub, 0);
    m.w8(0x544122, test.race, 0);
    m.w32(0x544188, 0xffffffff, 0);
    m.w8(0x544139, 1, 0);
    m.w8(spells ? 0x4ea818 + 18 : 0x544174, test.extra, 0);
    m.w8(0x4ea818 + 39, test.flags, 0);
    const auto send = [&](unsigned message, unsigned param) {
        if (!result.unported) result = screen.input(message, param, [](unsigned) {});
    };
    constexpr unsigned hover = 340 | (264 << 16);
    for (unsigned i = 0; i < test.samples.size(); ++i) {
        switch (i) {
        case 0: send(0x100, spells ? 'C' : 'L'); break;
        case 1: result = screen.idle(80); break;
        case 2:
            result = screen.pointer(hover);
            if (!result.unported) result = screen.idle(160);
            break;
        case 3: send(0x204, hover); send(0x205, hover); break;
        case 4: result = screen.idle(240); break;
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x4b60ec, 36);
        add(0x4b6156, 2);
        add(0x4b6168, 12);
        add(0x4b2640, 2);
        add(0x4b274c, 2);
        add(0x4b264c, 1);
        add(0x4ea818 + 39, 2);
        add(0x4b271c, 12);
        const auto [state, pixels] = test.samples[i];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report((spells ? "spell row " : "ability row ") + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
}

struct LeaderKeys {
    unsigned funds, balance, sub, first, second, delay;
    struct Sample { unsigned timer, state, pixels; };
    std::array<Sample, 18> samples;
};
constexpr LeaderKeys leader_keys[] = {
#include "leader_key_refs.inc"
};

void leader_keys_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = leader_keys[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w32(0x4b263c, 1, 0);
    m.w8(0x4b76b4, 5, 0);
    m.w32(0x544124, test.funds, 0);
    m.w32(0x54412c, test.balance, 0);
    m.w8(0x50451c, test.sub, 0);
    if (test.delay != 480) m.w16(0x4b26ba, test.delay, 0);
    for (unsigned i = 23; i <= 25; ++i) m.w16(0x4ea7a0 + 120 * i + 16, i - 22, 0);
    unsigned timer = 0;
    for (auto [stage, state, pixels] : test.samples) {
        if (!stage) break;
        while (timer < stage && !result.unported) result = screen.idle(80 * ++timer);
        if (!pixels && !result.unported)
            result = screen.input(0x100, stage == 1 ? test.first : test.second, [](unsigned) {});
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2640, 2);
        add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b271c, 12); add(0x544016, 90);
        add(0x544124, 12); add(0x544194, 1); add(0x4b263c, 4); add(0x50451c, 124);
        add(0x4ea818, 4); add(0x4ea818 + 12, 108); add(0x4b3ae4, 4); add(0x5425b8, 16 * 16);
        for (unsigned i : {23, 24, 25, 26, 28, 80}) add(0x4ea7a0 + 120 * i + 16, 2);
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == actual && frame == pixels;
        suite.report("leader keys " + std::to_string(variant) + (pixels ? " timer " : " key ") +
                     std::to_string(stage), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct DismissCase {
    unsigned group, state;
    struct Sample { unsigned state, minimap, rng, pixels; };
    std::array<Sample, 4> samples;
};
constexpr DismissCase dismissals[] = {
#include "dismiss_refs.inc"
};

constexpr std::array<DismissCase::Sample, 15> inn_selections[] = {
#include "inn_selection_refs.inc"
};

struct SpecialInn {
    std::array<unsigned, 11> order;
    std::array<DismissCase::Sample, 15> samples;
};
constexpr SpecialInn special_inns[] = {
#include "special_inn_refs.inc"
};

void inn_selection_test(Suite& suite, MainMenu& screen, unsigned variant) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    const bool special = variant >= std::size(inn_selections);
    const auto index = special ? variant - std::size(inn_selections) : variant;
    const auto& samples = special ? special_inns[index].samples : inn_selections[index];
    const unsigned x = special ? 174 : 28, y = special ? 179 : 55;
    screen.place_foundation(1, x, y, 1);
    if (special) {
        m.w16(0x544192, 548, 0);
        result = release_player_thing(m, 1, {});
    }
    m.w16(0x503f28 + 7 * (special ? 25 : 5) + 2, 1000, 0);
    const unsigned point = special ? 136 | (256 << 16) : 400 | (232 << 16);
    constexpr unsigned timers[] = {1,383,384,385,767,768,769,785,786,786,787,787,788,789,790};
    constexpr unsigned special_timers[] = {1,380,381,382,383,384,385,387,388,388,389,389,390,391,392};
    unsigned now = 0;
    for (unsigned step = 0; step < std::size(timers); ++step) {
        if (step == 8) {
            if (!special && variant) {
                m.w32(0x544124, 5000, 0);
                m.w8(0x544136, 3, 0);
            }
            result = screen.pointer(point);
            if (!result.unported) result = screen.input(0x204, point, [](unsigned) {});
        }
        if (step == 9) result = screen.input(0x205, point, [](unsigned) {});
        if (step == 11) result = screen.input(0x100, 'H', [](unsigned) {});
        if (special && step == 5) {
            screen.rng.seed(475);
            MainMenu::UnitTrace trace;
            trace.checkpoint = 0;
            screen.unit_trace = &trace;
            result = screen.idle(80 * ++now);
            screen.unit_trace = nullptr;
            const auto& expected = special_inns[index].order;
            suite.report("scheduled special recruit order",
                         std::equal(trace.recruits.begin(), trace.recruits.end(), expected.begin(), expected.end()));
        }
        const auto target = special ? special_timers[step] : timers[step];
        while (!result.unported && now < target) result = screen.idle(80 * ++now);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        const unsigned t = 0x5044a0 + 124 * (special ? 438 : 7);
        const unsigned u = 0x4ea7a0 + 120 * (special ? 67 : 4);
        add(t, 40); add(t + 55, 24); add(u, 4); add(u + 12, 108);
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b60ec, 36); add(0x544124, 4);
        add(0x544136, 1); add(0x54418e, 8); add(0x57f1f0, 4); add(0x4b264c, 1);
        add(0x4b265a, 4); add(0x4b33ac, 16); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4da378, 368); add(0x57a990, 0x4800);
        for (unsigned row = y; row < y + 6; ++row) add(0x4f1f28 + 2 * (192 * row + x), 12);
        if (special) {
            add(0x4b6594, 140); add(0x544141 + 59, 1); add(0x5441e5, 2);
        }
        const auto [state, minimap, rng, pixels] = samples[step];
        const auto actual = crc32(bytes);
        const auto frame = step == 9 || step == 11 ? 0 : crc32(screen.front().pixels);
        const bool ok = !result.unported && state == actual && frame == pixels &&
                        rng == screen.rng.state() && minimap == crc32(screen.minimap().pixels);
        suite.report("inn selection " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  timer " << now << " stop " << std::hex << result.unported
                           << " state " << actual << " frame " << frame << " rng " << screen.rng.state()
                           << " map " << crc32(screen.minimap().pixels) << std::dec << '\n';
        if (result.unported) return;
    }
}

struct HireCase {
    unsigned owner, funds, group, state, capacity, obstacle, subtype, threshold, secondary;
    std::array<DismissCase::Sample, 4> samples;
};
constexpr HireCase hires[] = {
#include "hire_refs.inc"
};

void check_unit_command(Suite& suite, MainMenu& screen, Passage result, unsigned key,
                        std::span<const DismissCase::Sample> samples, std::string label,
                        unsigned variant, bool inn = false, bool special = false) {
    auto& m = screen.memory;
    for (unsigned step = 0; step < samples.size(); ++step) {
        if (!result.unported) {
            if (step) result = screen.idle(80 * step);
            else result = screen.input(0x100, key, [](unsigned) {});
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        if (special) add(0x4b6594, 140);
        if (inn || special) {
            add(0x4b48ac, 2);
            add(0x5568b0, 200);
            for (unsigned y = 56; y < 64; ++y) add(0x4f1f28 + 2 * (192 * y + 23), 16);
        }
        constexpr unsigned u4 = 0x4ea7a0 + 120 * 25;
        add(0x5044a0 + 124 * 4, 124); add(u4, 4); add(u4 + 12, 108);
        const unsigned u = key == 'W' ? 0x4ea7a0 + 120 * 23 : 0x4ea818;
        add(key == 'W' ? 0x5044a0 + 124 * 2 : 0x50451c, 124); add(u, 4); add(u + 12, 108);
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b2659, 5);
        add(0x4b33b8, 4); add(0x5424b8, 4); add(0x4da378, 368);
        add(0x544124, 257); add(0x544124 + 257, 8); add(0x4b271c, 12);
        add(0x544016, 90); add(0x4b3ae4, 4); add(0x5425b8, 9 * 32);
        add(0x4b26d0, 2); add(0x57a990, 0x4800);
        if (key == 'Q') { add(0x4b265e, 1); add(0x4b25a4, 4); }
        if (key == 'W') add(0x5044a0 + 124 * 3 + 63, 4);
        if (key == 'H') {
            add(0x5441a5 + 257 * 10, 64);
            add(0x5441a5 + 257 * 11, 64);
        }
        const auto [state, minimap, rng, pixels] = samples[step];
        const auto actual = crc32(bytes), frame = (step || key == 'Q') ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == actual && frame == pixels &&
                        rng == screen.rng.state() && minimap == crc32(screen.minimap().pixels);
        suite.report(label + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct PauseMenuCase {
    unsigned delay, x, y, cancel, palette_request, state, rng, first, second;
    struct Sample { unsigned state, rng, frame, palette; };
    std::array<Sample, 7> resume;
};
constexpr PauseMenuCase pause_menus[] = {
#include "pause_menu_refs.inc"
};

Passage request_pause(MainMenu& screen, unsigned delay, unsigned selected = 1) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, selected, 0);
    m.w16(0x4b274c, selected, 0);
    const auto flags = 0x5044a0 + 124 * selected + 16;
    m.w8(flags, m.u8(flags, 0) | 1, 0);
    for (unsigned i = 1; i <= delay && !result.unported; ++i) result = screen.idle(80 * i);
    if (!result.unported) result = screen.input(0x100, 'Q', [](unsigned) {});
    return result;
}

struct PreviewCall {
    unsigned method, object;
    int argument;
    bool operator==(const PreviewCall&) const = default;
};
struct PreviewCase {
    unsigned occupied, matching, playing, sweep;
    int fail;
    std::vector<PreviewCall> calls;
    unsigned state, rng, front, back, pcm;
};
const PreviewCase previews[] = {
#include "pause_preview_refs.inc"
};

struct PreviewDevice final : EffectsIO {
    Memory& m;
    unsigned playing = 0, active_flags = 2;
    bool collect_all = false;
    int fail = 0;
    std::vector<PreviewCall> calls;
    std::vector<std::uint8_t> samples;
    explicit PreviewDevice(Memory& memory) : m(memory) {}
    PreviewDevice(const PreviewCase& t, Memory& memory) : m(memory), playing(t.playing), fail(t.fail) {
        m.w32(0x4b2600, 0x388b00, 0);
        m.w32(0x4c2c1c, 42, 0);
        m.w32(0x4c29e4, 1000, 0);
        m.w32(0x4b2634, t.sweep ? 1000 : 1001, 0);
        for (unsigned i = 0; i <= 10; ++i) {
            if (!(t.occupied & (1u << i))) continue;
            const auto at = 0x4c2960 + i * 12;
            m.w32(at, t.matching & (1u << i) ? 0x800201e6 : 0x80020001, 0);
            m.w32(at + 4, 0x388b08 + i * 8, 0);
            m.w32(at + 8, i + 10, 0);
        }
    }
    int status(unsigned object, unsigned& flags) override {
        const unsigned slot = (object - 0x388b08) / 8;
        flags = slot <= 10 && (playing & (1u << slot)) ? 3 : 2;
        if (object == 0x388bf0) flags = active_flags;
        calls.push_back({0x24, object, int(flags)});
        return -7;
    }
    int stop(unsigned object) override {
        calls.push_back({0x48, object, int(m.u32(0x4c2c1c, 0))});
        return object == 0x388bf0 ? -6 : -int((object - 0x388d00) / 8);
    }
    void release(unsigned object) override {
        calls.push_back({8, object, int(m.u32(0x4c29e4, 0))});
    }
    int duplicate(unsigned device, unsigned source, unsigned& buffer) override {
        calls.push_back({0x14, device, int(source)});
        if (fail == -1) return -1;
        buffer = 0x388bf0;
        return 0;
    }
    int create(unsigned device, unsigned flags, unsigned size, std::span<const std::uint8_t> format,
               unsigned& buffer) override {
        calls.push_back({0xc, device, int(size)});
        if (fail == -1 || flags != 0xc2 || (format.size() != 18 && format.size() != 16)) return -1;
        buffer = 0x388bf0;
        return 0;
    }
    int lock(unsigned object, unsigned size, EffectLock& spans) override {
        calls.push_back({0x2c, object, int(size)});
        if (fail == -2 || size < 7) return -2;
        const auto offset = collect_all ? samples.size() : 0;
        samples.resize(offset + size + 16);
        spans = {std::span(samples).subspan(offset, size - 7), std::span(samples).last(7)};
        return 0;
    }
    void unlock(unsigned object, const EffectLock& spans) override {
        calls.push_back({0x4c, object, int(spans.second.size())});
        samples.erase(samples.end() - 23, samples.end() - 7);
    }
    int position(unsigned object, unsigned offset) override {
        calls.push_back({0x34, object, int(offset)});
        return -3;
    }
    int volume(unsigned object, int value) override {
        calls.push_back({0x3c, object, value});
        return -4;
    }
    int play(unsigned object, unsigned flags) override {
        calls.push_back({0x30, object, int(flags)});
        return fail == -3 ? -3 : 0;
    }
};

#include "group_effects_checks.inc"

constexpr unsigned water_route_refs[][14] = {
#include "water_route_refs.inc"
};

void check_water_route(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto mode = water_route_refs[variant][0];
    const auto ref = water_route_refs[variant] + 1;
    const bool vehicle = mode == 1 || mode == 2 || mode == 4;
    unsigned ready = 0;
    const auto label = "water route " + std::to_string(variant);
    auto& m = screen.memory;
    const unsigned t = 0x5044a0 + 124 * (vehicle ? 671 : 1);
    const unsigned u = vehicle ? 0x4e9828 : 0x4ea7a0 + 120;
    const auto state = [&] {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned a, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(a + i, 0));
        };
        add(t, 38); add(t + 71, 4); add(u, 4); add(u + 12, vehicle ? 28 : 108); add(0x57f1ac, 3);
        add(kPassMaps, kPassMapsSize); add(0x4f1f28, 0x12000); add(0x4b3ae4, 4); add(0x5425b8, 0x1a5e);
        const auto base = bytes.size();
        if (const auto request = m.u32(0x5e1dc0, 0)) add(request, 26);
        bytes.resize(base + 32);
        for (auto p = m.u32(u + 4, 0); p; p = m.u32(p + 8, 0)) {
            if (bytes.size() >= base + 368) throw Unmapped{0x42df78};
            add(p, 4);
        }
        bytes.resize(base + 368);
        if (const auto tail = m.u32(u + 8, 0)) add(tail, 4);
        bytes.resize(base + 384);
        if (vehicle)
            for (unsigned i = 0; i < 32; i += 8) bytes.push_back(ready >> i);
        return crc32(bytes);
    };
    const auto take = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    try {
        m.w32(0x4b2744, 0, 0);
        m.w32(0x4ba4b4, 1, 0);
        take(screen.pointer(260 | (252 << 16)));
        take(screen.idle(80));
        take(screen.idle(160));
        if (mode != 3) {
            m.w8(0x5440e5, 96, 0);
            m.w8(0x5440e4, 61, 0);
            m.w8(0x4b266d, 1, 0);
        }
        const unsigned start = ref[0] | (ref[1] << 16), goal = ref[2] | (ref[3] << 16);
        const auto block_goal = [&] {
            const auto addr = 0x57df90 + 24 * ref[3] + ref[2] / 8;
            m.w8(addr, m.u8(addr, 0) & ~(128u >> (ref[2] % 8)), 0);
        };
        if (vehicle) {
            screen.place_vehicle_command(1, 66 * 192 + 106);
            if (mode == 2) screen.start_vehicle_route(671, {start});
            if (mode == 4) block_goal();
            const auto result = screen.request_vehicle_route(671, start, goal, 0x43c838);
            take(result);
            ready = result.value;
        } else if (mode == 3) {
            screen.move_to_cell(1, 0, ref[0], ref[1]);
            m.w32(u + 84, goal, 0);
        } else {
            std::vector<std::uint8_t> maps(kPassMapsSize);
            for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
            take(unlink(m, maps, 1, 24, 57));
            m.w8(t, 4, 0);
            m.w32(t + 4, ref[0] | (ref[1] << 16), 0);
            take(link(m, maps, 1, ref[0], ref[1]));
            for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
            screen.move_to_cell(1, 0, ref[2], ref[3]);
            if (variant == 4 || variant == 5) block_goal();
            if (variant == 6) screen.start_unit_route(1, 107 | (67 << 16));
            if (variant == 7) m.w32(0x4e9828 + 8, u + 84, 0);
        }
        const auto initial = state();
        suite.report(label + " request", initial == ref[4]);
        if (initial != ref[4]) suite.out << "  state " << std::hex << initial << std::dec << '\n';
        if (vehicle && ready) screen.start_vehicle_route(671, {});
        unsigned step = 0, index = 5;
        for (unsigned stage : {1, 8, 32, 80}) {
            while (step < stage) take(screen.idle(160 + 80 * ++step));
            const auto actual = state(), page = crc32(screen.front().pixels);
            const bool ok = actual == ref[index] && page == ref[index + 1];
            suite.report(label + " timer " + std::to_string(stage), ok);
            if (!ok) suite.out << "  state " << std::hex << actual << " expected " << ref[index]
                               << " frame " << page << " expected " << ref[index + 1] << std::dec << '\n';
            index += 2;
        }
    } catch (Unmapped error) {
        suite.report(label, false);
        suite.out << "  unmapped " << std::hex << error.address << std::dec << '\n';
    }
}

constexpr unsigned damage_source_refs[][4] = {
#include "damage_source_refs.inc"
};

void check_damage_source(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& ref = damage_source_refs[variant];
    const auto mode = ref[0];
    const auto label = "damage source " + std::to_string(mode);
    auto& m = screen.memory;
    const auto thing = [](unsigned n) { return 0x5044a0 + 124 * n; };
    const auto unit = [](unsigned n) { return 0x4ea7a0 + 120 * n; };
    const auto state = [&] {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x4b264c, 1); add(0x4b3ae4, 4); add(0x5425b8, 0x1a5e); add(0x57a990, 0x4800);
        add(0x4f1f28, 0x12000); add(0x5440f8, 514); add(0x4b6594, 140);
        constexpr unsigned actors[][2] = {{1,1}, {2,23}, {3,24}, {4,25}, {5,26}, {6,28}, {681,80}};
        for (auto& [n, slot] : actors) {
            add(thing(n), 29); add(thing(n) + 37, 1); add(unit(slot), 4); add(unit(slot) + 12, 108);
        }
        for (unsigned n : {671, 672, 673}) { add(thing(n), 29); add(thing(n) + 77, 4); }
        for (unsigned i = 0; i < 32; i += 8) bytes.push_back(screen.rng.state() >> i);
        if (mode >= 25) {
            add(thing(1) + 29, 8);
            add(0x4b2640, 2);
            add(0x4b274c, 2);
        }
        return crc32(bytes);
    };
    const auto take = [](Passage result) {
        if (result.unported) throw Unmapped{result.unported};
        return result.value;
    };
    try {
        // The original opening probe starts with an empty second campaign name.
        for (unsigned i = 0; i < 21; ++i) m.w8(0x54410d + i, 0, 0);
        m.w32(0x4b2744, 0, 0);
        m.w32(0x4ba4b4, 1, 0);
        take(screen.pointer(260 | (252 << 16)));
        take(screen.idle(80));
        take(screen.idle(160));
        if (mode < 4) {
            for (unsigned n : {671, 672}) {
                const auto made = take(new_thing(m, 7));
                if (made != n) return suite.report(label + " allocation", false);
                m.w8(thing(n), n == 671 ? 3 : 1, 0);
                m.w16(thing(n) + 25, n == 671 ? 1 : 671, 0);
                m.w32(thing(n) + 4, 27 | (58 << 16), 0);
            }
            m.w32(thing(672) + 20, 2, 0);
            if (mode & 1) m.w8(0x544194, m.u8(0x544194, 0) | 8, 0);
            if (mode & 2) m.w16(unit(25) + 16, 1, 0);
        } else if (mode < 13) {
            constexpr unsigned types[] = {0, 5, 2, 1, 63, 63, 63, 0, 5};
            m.w8(thing(4), types[mode - 4], 0);
            m.w8(thing(4) + 8, 2, 0);
            if (mode == 7) {
                m.w16(unit(25) + 2, 1, 0);
                for (unsigned n : {2, 3}) {
                    const auto v = unit(n + 21);
                    m.w8(thing(n), 0, 0);
                    m.w8(v + 21, 1, 0);
                    m.w16(v + 2, n == 2 ? 1 : 6, 0);
                    m.w8(v + 36, m.u8(v + 36, 0) | 16, 0);
                }
            }
            if (mode == 9 || mode == 10) m.w32(thing(4) + 4, 26 | (60 << 16), 0);
            if (mode == 10) m.w16(unit(28) + 16, 1, 0);
            if (mode >= 11) m.w8(thing(4) + 16, m.u8(thing(4) + 16, 0) | 32, 0);
            screen.apply_hit(1, 4, -1000, false);
        } else if (mode < 23) {
            screen.rng.seed(mode == 14 ? 15 : mode == 20 ? 2 : 0);
            if (mode < 17 || mode >= 21) {
                m.w8(thing(4), 1, 0);
                if (mode == 15) {
                    for (unsigned n : {4, 3, 4, 2052})
                        take(add_event(m, n, 35, 7, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
                }
            } else {
                constexpr unsigned hp[] = {119, 1, 10, 81};
                m.w8(thing(1), 4, 0);
                m.w16(unit(1) + 16, hp[mode - 17], 0);
                if (mode == 19) m.w8(thing(1) + 16, m.u8(thing(1) + 16, 0) | 1, 0);
            }
            if (mode >= 16 && mode <= 20) m.w16(unit(25) + 16, 1, 0);
            screen.resolve_pursuit(1, 4, mode == 14);
        } else if (mode < 25) {
            const auto flags = unit(25) + 35;
            m.w32(flags, m.u32(flags, 0) | (mode == 24 ? 0x140000 : 0x100000), 0);
            for (unsigned kind : {8, 9})
                take(add_event(m, 4, 1, kind, [](int, std::uint32_t) -> bool { throw Unmapped{0x41094c}; }));
        } else {
            constexpr unsigned kinds[] = {0, 4, 6, 7, 9, 8, 8, 8, 8, 4, 4, 5, 8, 2, 2, 2, 3, 3, 8, 8, 4, 6};
            const auto a = thing(671), t = thing(1), u = unit(1);
            const unsigned x = mode == 32 || mode == 34 || mode == 38 || mode == 39 || mode == 41 ? 35 : 25;
            m.w8(a + 1, kinds[mode - 25], 0);
            m.w16(a + 2, 25, 0);
            m.w32(a + 4, x | (57 << 16), 0);
            m.w16(u + 2, 671, 0);
            m.w8(u + 21, 1, 0);
            m.w8(u + 36, m.u8(u + 36, 0) | 16, 0);
            if (mode >= 43) {
                m.w8(t + 16, m.u8(t + 16, 0) | 2, 0);
                if (mode == 44) m.w8(t + 20, m.u8(t + 20, 0) | 2, 0);
            }
            if (mode == 41 || mode == 42) m.w8(0x4e9800 + 40 * 25 + 21, 1, 0);
            if (mode >= 38 && mode <= 42) {
                m.w8(t, 4, 0);
                if (mode == 39) {
                    m.w16(0x4b2640, 1, 0);
                    m.w16(0x4b274c, 1, 0);
                    m.w8(t + 16, m.u8(t + 16, 0) | 5, 0);
                }
            }
            if (mode == 35 || mode == 36) {
                const auto radius = m.u8(0x4b3c45 + 32 * 12, 0);
                m.w16(a + 4, 23 - radius, 0);
                m.w16(a + 6, 56 - radius, 0);
            }
            if (mode == 31 || mode == 33 || mode == 37) {
                std::vector<std::uint8_t> maps(kPassMapsSize);
                for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
                take(link(m, maps, 671, x, 57));
                for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
            }
            if (mode == 33 || mode == 37) {
                m.w8(t + 37, 3, 0);
                m.w8(t + 20, m.u8(t + 20, 0) | 2, 0);
                screen.rng.seed(mode == 37);
            }
        }
        const auto immediate = state();
        const unsigned elapsed = mode == 21 ? 79 : mode == 22 ? 80 : (mode == 23 || mode == 24) ? 2 : 1;
        for (unsigned step = 1; step <= elapsed; ++step) take(screen.idle(160 + step * 80));
        const auto next = state(), page = crc32(screen.front().pixels);
        const bool ok = immediate == ref[1] && next == ref[2] && page == ref[3];
        suite.report(label, ok);
        if (!ok) suite.out << "  state " << std::hex << immediate << " next " << next
                           << " frame " << page << std::dec << '\n';
    } catch (Unmapped error) {
        suite.report(label, false);
        suite.out << "  unmapped " << std::hex << error.address << std::dec << '\n';
    }
}

constexpr unsigned pursuit_queue_refs[][15] = {
#include "pursuit_queue_refs.inc"
};

void check_pursuit_queue(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& ref = pursuit_queue_refs[variant];
    const unsigned vehicle = ref[0], mode = ref[1];
    const auto label = "pursuit queue " + std::to_string(variant);
    auto& m = screen.memory;
    const auto t = 0x5044a0 + 124 * (vehicle ? 671 : 4);
    const auto u = 0x4ea7a0 + 120 * (vehicle ? 1 : 25);
    constexpr unsigned c = 0x4e9828;
    constexpr unsigned recipient = 0x5044a0 + 124 * 6, slot = 0x4ea7a0 + 120 * 28;
    const auto state = [&] {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x4b2640, 2); add(0x4b265a, 4); add(0x4b33b8, 4); add(0x5424b8, 4);
        add(t, 29); add(t + 37, 1); add(t + 69, 6); add(t + 85, 6);
        add(u, 4); add(u + 12, 108); add(0x5425b8, 0x1a5e); add(kPassMaps, kPassMapsSize);
        if (vehicle) { add(c, 4); add(c + 12, 28); }
        if (mode == 4) { add(recipient, 29); add(slot, 4); add(slot + 12, 108); }
        return crc32(bytes);
    };
    const auto take = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    try {
        m.w32(0x4b2744, 0, 0);
        m.w32(0x4ba4b4, 1, 0);
        take(screen.pointer(260 | (252 << 16)));
        take(screen.idle(80));
        take(screen.idle(160));
        if (vehicle) screen.place_vehicle_command(1, 55 * 192 + 28);
        m.w16(0x4b2640, 1, 0);
        m.w16(t + 69, 6, 0);
        m.w16((vehicle ? c : u) + 2, 2, 0);
        m.w8(vehicle ? c + 20 : u + 21, 1, 0);
        m.w8(t + 18, m.u8(t + 18, 0) | 6, 0);
        m.w8(u + 37, m.u8(u + 37, 0) | 6, 0);
        constexpr unsigned points[][5] = {{30,55,255}, {30,55,254}, {255}, {30,55,32,54,255}, {255}, {30,55,255}};
        m.w8(t + 85, mode == 1 ? 2 : 0, 0);
        for (unsigned i = 0; i < 5 && points[mode][i]; ++i) m.w8(t + 86 + i, points[mode][i], 0);
        if (mode == 5) {
            m.w32(0x4b66ec, 1, 0);
            m.w8(t + 18, m.u8(t + 18, 0) | 16, 0);
        }
        screen.detach_pursuers(2);
        if (mode == 5) m.w32(0x4b66ec, 0, 0);
        if (mode == 4) {
            m.w8(recipient, 0, 0);
            m.w8(slot + 21, 0, 0);
            m.w16(slot + 2, 4, 0);
            m.w16(u + 2, 2, 0);
            take(add_event(m, 6, 160, 31, [](int, std::uint32_t) { return false; }));
        }
        suite.report(label + " detached", state() == ref[2]);
        unsigned step = 0, index = 3;
        constexpr unsigned stages[] = {1, 12, 24, 48, 96, 160};
        for (unsigned n = 0; n < std::size(stages); ++n) {
            const auto stage = mode == 4 ? n + 1 : stages[n];
            while (step < stage) take(screen.idle(160 + 80 * ++step));
            const auto next = state(), page = crc32(screen.front().pixels);
            const bool ok = next == ref[index] && page == ref[index + 1];
            suite.report(label + " timer " + std::to_string(stage), ok);
            if (!ok) suite.out << "  state " << std::hex << next << " expected " << ref[index]
                              << " frame " << page << " expected " << ref[index + 1] << std::dec << '\n';
            index += 2;
        }
    } catch (Unmapped error) {
        suite.report(label, false);
        suite.out << "  unmapped " << std::hex << error.address << std::dec << '\n';
    }
}

constexpr unsigned nearby_score_refs[][20] = {
#include "nearby_score_refs.inc"
};

void check_nearby_score(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& ref = nearby_score_refs[variant];
    const auto label = "nearby score " + std::to_string(variant);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    const auto take = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto state = [&] {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x5044a0 + 124 * 671, 29); add(0x4e9828, 4); add(0x4e9834, 28); add(0x5425b8, 0x1a5e);
        constexpr unsigned members[][2] = {{1,1}, {2,23}, {3,24}, {4,25}, {5,26}, {6,28}, {681,80}};
        for (auto [id, slot] : members) {
            const auto u = 0x4ea7a0 + 120 * slot;
            add(0x5044a0 + 124 * id, 29); add(u, 4); add(u + 12, 108);
        }
        if (ref[7]) add(0x4c2960, 136);
        return crc32(bytes);
    };
    PreviewDevice device(m);
    const auto saved_effects = screen.effects;
    try {
        take(screen.pointer(260 | (252 << 16)));
        take(screen.idle(80));
        take(screen.idle(160));
        screen.place_vehicle_command(ref[1], ref[9]);
        m.w8(0x5044a0 + 124 * 671 + 24, ref[2], 0);
        m.w8(0x4e9828 + 20, ref[3], 0);
        if (ref[7]) {
            device.active_flags = 0;
            device.device_table = 0x388a00;
            device.fail = -int(ref[8]);
            screen.effects = &device;
            m.w32(0x4b2600, 0x388b00, 0);
            for (unsigned n : {1, 2, 3, 4, 5, 6, 681}) {
                const auto flags = 0x5044b0 + 124 * n;
                m.w8(flags, m.u8(flags, 0) | 4, 0);
            }
            for (unsigned i = 1; i < ref[7]; ++i) {
                m.w32(0x4c2960 + 12 * i, 0x80020001, 0);
                m.w32(0x4c2964 + 12 * i, 0x388b08 + 8 * i, 0);
                device.playing |= 1u << i;
            }
        }
        MainMenu::AiTrace trace;
        if (ref[4]) {
            m.w32(0x580a80 + 0x7628, 2, 0);
            screen.ai_trace = &trace;
            m.w8(0x4b6d84, ref[5], 0);
            if (ref[6]) m.w8(0x4b3c38 + 32 * ref[1] + 12, 255, 0);
            if (ref[6] >= 3 && ref[6] <= 7) {
                static constexpr unsigned contacts[][3] = {
                    {2719}, {2052}, {2719, 2052}, {4, 2052}, {2052, 2719, 2052}
                };
                for (unsigned n : contacts[ref[6] - 3])
                    if (n) take(add_event(m, n, 160, 31, [](int, std::uint32_t) { return false; }));
            }
            if (ref[6] == 2 || ref[6] == 8) m.w8(0x4ea7a0 + 120 + 30, 0, 0);
            if (ref[6] == 8) {
                if (ref[9] != 55 * 192 + 28)
                    m.w16(0x4b6d92 + 2 * m.u8(0x4b76b6, 0), 0xff00, 0);
                constexpr unsigned car = 0x5044a0 + 124 * 671;
                m.w8(car + 37, 3, 0);
                m.w8(car + 8, 0, 0);
                m.w16(0x4e982a, ref[0], 0);
                m.w8(car + 20, m.u8(car + 20, 0) | 2, 0);
                m.w8(0x4b4804 + 28 * ref[1] + 26, 10, 0);
                screen.vehicle_pursuit(671, car, 0x4e9828, {777, 888});
            } else screen.resolve_pursuit(671, ref[0], ref[4] == 2, MainMenu::HitStack{654, 987});
            screen.ai_trace = nullptr;
        } else {
            screen.ai_first_order(ref[0], 671, MainMenu::HitStack{17, 31}, &trace);
        }
        const auto before = state();
        take(screen.idle(240));
        const auto& scores = trace.nearby_scores;
        const unsigned actual[] = {scores[0], scores[1], scores[2], scores[3], trace.decision,
                                   trace.prior_adjustments[0], trace.prior_adjustments[1],
                                   before, state(), crc32(screen.front().pixels)};
        const bool ok = std::ranges::equal(actual, std::span(ref).subspan(10));
        suite.report(label, ok);
        if (!ok) {
            for (unsigned i = 0; i < std::size(actual); ++i)
                if (actual[i] != ref[10 + i]) suite.out << "  [" << i << "] " << std::hex << actual[i]
                    << " expected " << ref[10 + i] << std::dec << '\n';
        }
    } catch (Unmapped error) {
        screen.ai_trace = nullptr;
        suite.report(label, false);
        suite.out << "  unmapped " << std::hex << error.address << std::dec << '\n';
    }
    screen.effects = saved_effects;
}

// Match checks/ww1/check-menu.py movie_channel. Seed after any result-screen
// stop and remove the synthetic channel before the destination timer.
void movie_channel(MainMenu& screen, EffectsIO* device) {
    screen.effects = device;
    screen.memory.w32(0x4c29d8, device ? 0x80020064 : 0, 0);
    screen.memory.w32(0x4c29dc, device ? 0x388d50 : 0, 0);
}

struct InputEffect {
    unsigned mode, x, y, end_x, end_y, press_calls;
    std::vector<PreviewCall> calls;
    unsigned state, pcm, pixels;
};
const InputEffect input_effects[] = {
#include "input_effects_refs.inc"
};

void input_effect_test(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = input_effects[index];
    auto& m = screen.memory;
    Passage result{};
    if (test.mode == 2) {
        constexpr unsigned start = 375 | (420 << 16);
        result = screen.pointer(start);
        for (unsigned message : {0x201, 0x202})
            if (!result.unported) result = screen.input(message, start, [](unsigned) {});
        if (!result.unported) result = screen.idle(124);
    } else {
        m.w32(0x4b2744, 0, 0);
        result = screen.pointer(300 | (240 << 16));
        for (unsigned now : {80, 160})
            if (!result.unported) result = screen.idle(now);
    }
    PreviewDevice device(m);
    screen.effects = &device;
    m.w32(0x4b2600, 0x388b00, 0);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 32, 0);
    if (test.mode == 4) {
        m.w16(0x503f31, 1, 0);
        m.w16(0x503f34, 2, 0);
    }
    if (test.mode == 1) {
        m.w32(0x4b2648, 1, 0);
        m.w32(0x4ba514, 60, 0);
        m.w32(0x4ba520, 1, 0);
        screen.save_tips = [](unsigned) { return true; };
    }
    const auto start = test.x | test.y << 16, end = test.end_x | test.end_y << 16;
    if (!result.unported) result = screen.pointer(start);
    if (!result.unported) result = screen.input(0x201, start, [](unsigned) {});
    const auto pressed = device.calls.size();
    if (!result.unported) result = screen.pointer(end);
    if (!result.unported) result = screen.input(0x202, end, [](unsigned) {});
    std::vector<std::uint8_t> bytes;
    auto append = [&](unsigned at, unsigned length) {
        for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    append(0x4c2960, 136);
    append(0x4c2c1c, 4);
    append(0x4b2704, 4);
    append(0x4b274c, 2);
    const auto pcm = crc32(device.samples);
    const bool audio = pressed == test.press_calls && device.calls == test.calls &&
                       crc32(bytes) == test.state && pcm == test.pcm;
    if (!result.unported) result = screen.idle(test.mode == 2 ? 186 : 240);
    const auto pixels = crc32(screen.front().pixels);
    const bool ok = !result.unported && audio && pixels == test.pixels;
    if (!ok) for (auto c : device.calls) suite.out << std::hex << c.method << " " << c.object << std::dec << " " << c.argument << "\n";
    suite.report("input effect " + std::to_string(index), ok);
    if (!ok) suite.out << "  stop " << std::hex << result.unported << " calls " << pressed << '/'
                       << device.calls.size() << " state " << crc32(bytes) << " PCM " << pcm
                       << " frame " << pixels << std::dec << '\n';
    screen.effects = nullptr;
    screen.save_tips = {};
}

struct MissionEffect {
    const char* name;
    struct Patch { unsigned address, value, width; };
    std::vector<Patch> patches;
    bool redraw, spell_key;
    std::vector<PreviewCall> calls;
    unsigned state, pcm, pixels;
};
const MissionEffect mission_effects[] = {
#include "mission_effects_refs.inc"
};

void mission_effect_test(Suite& suite, MainMenu& screen, unsigned index) {
    const auto& test = mission_effects[index];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    for (auto [address, value, width] : test.patches)
        for (unsigned i = 0; i < width; ++i) m.w8(address + i, value >> (8 * i), 0);
    if (test.redraw && !result.unported) result = screen.redraw_terrain();
    if (test.spell_key) {
        if (!result.unported) result = screen.input(0x100, 'C', [](unsigned) {});
        if (!result.unported) result = screen.idle(80);
    }
    PreviewDevice device(m);
    device.active_flags = 0;
    screen.effects = &device;
    m.w32(0x4b2600, 0x388b00, 0);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 32, 0);
    if (test.spell_key && !result.unported) result = screen.input(0x100, 'L', [](unsigned) {});
    if (!result.unported) result = screen.idle(test.spell_key ? 160 : 80);
    screen.effects = nullptr;
    std::vector<std::uint8_t> bytes;
    auto append = [&](unsigned at, unsigned length) {
        for (unsigned i = 0; i < length; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    append(0x4c2960, 136);
    append(0x4c2c1c, 4);
    append(0x4b6d84, 1);
    append(0x5e0ad0, 4);
    append(0x503f31, 2);
    append(0x4ea818 + 21, 1);
    append(0x50451c + 37, 1);
    const auto pixels = crc32(screen.front().pixels), pcm = crc32(device.samples);
    const bool ok = !result.unported && device.calls == test.calls && crc32(bytes) == test.state &&
                    pcm == test.pcm && pixels == test.pixels;
    suite.report(std::string("mission effect ") + test.name, ok);
    if (!ok) suite.out << "  calls " << device.calls.size() << " stop " << std::hex << result.unported
                       << " state " << crc32(bytes) << " PCM " << pcm << " frame " << pixels << std::dec << '\n';
}

struct EffectSample {
    std::vector<PreviewCall> calls;
    unsigned state;
    int result;
    unsigned mask, pixels;
};
const EffectSample loop_samples[] = {
#include "loop_effects_refs.inc"
};
const EffectSample stop_samples[] = {
#include "stop_effects_refs.inc"
};

void voice_requests_test(Suite& suite, Memory& m) {
    struct Request { unsigned entry, id, subtype, command, toggle, resource, after; };
    constexpr Request cases[] = {
#include "voice_requests.inc"
    };
    unsigned index = 0;
    for (const auto& c : cases) {
        m.w16(0x4b274c, c.id, 0);
        m.w8(0x50451c, c.subtype, 0);
        m.w16(0x4b60f0, c.command, 0);
        m.w8(0x4b2659, c.toggle, 0);
        m.w8(0x4b342e, 2, 0);
        const auto id = c.entry == 0x41d0c6 ? command_voice(m) : order_voice(m, c.entry == 0x41dfe4);
        suite.report("voice request " + std::to_string(index++), id == c.resource && m.u8(0x4b2659, 0) == c.after);
    }
}

void timer_effects_test(Suite& suite, MainMenu& screen, bool loop) {
    const std::span<const EffectSample> samples = loop ? std::span<const EffectSample>(loop_samples)
                                                       : std::span<const EffectSample>(stop_samples);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x50451c + 16, m.u8(0x50451c + 16, 0) | 1, 0);
    PreviewDevice device(m);
    screen.effects = &device;
    constexpr unsigned ids[] = {0x56, 0x6a, 0, 0x6b, 0x56, 0, 0x61, 0, 0, 0, 0x56};
    for (unsigned i = 0; !loop && i < std::size(ids); ++i) {
        if (!ids[i]) continue;
        const auto slot = 0x4c2960 + 12 * i;
        m.w32(slot, 0x80020000 + ids[i], 0);
        m.w32(slot + 4, 0x388d00 + i * 8, 0);
        m.w32(slot + 8, i + 10, 0);
    }
    auto& calls = device.calls;
    if (loop) m.w32(0x4b2600, 0x388b00, 0);
    for (unsigned step = 0; step < std::size(samples); ++step) {
        calls.clear();
        if (loop) {
            m.w8(0x5044a0 + 124 * 2, step < 2 || step == 4 ? 5 : 18, 0);
            device.active_flags = step == 1 || step == 2 ? 5 : 0;
            if (step == 4) m.w8(0x4b76b0, 0, 0);
        } else if (step == 2) m.w16(0x4b26ca, 1, 0);
        if (!result.unported) result = screen.idle(80 * (step + 1));
        const auto& expected = samples[step];
        std::array<std::uint8_t, 136> channels{};
        for (unsigned i = 0; i < channels.size(); ++i) channels[i] = m.u8(0x4c2960 + i, 0);
        const auto pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && calls == expected.calls && crc32(channels) == expected.state &&
                        int(m.u32(0x4c2c1c, 0)) == expected.result && m.u32(0x5e1db0, 0) == expected.mask &&
                        pixels == expected.pixels;
        suite.report((loop ? "loop effects " : "stop effects ") + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " calls " << calls.size()
                          << " state " << crc32(channels) << " front " << pixels << std::dec << '\n';
    }
    screen.effects = nullptr;
}

void pause_preview_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = previews[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    constexpr unsigned sound = 300 | (170 << 16), arrow = 340 | (65 << 16);
    if (!result.unported) result = screen.pointer(sound);
    for (unsigned message : {0x201, 0x202})
        if (!result.unported) result = screen.input(message, sound, [](unsigned) {});
    for (unsigned i = 0; i < 2 && !result.unported; ++i) result = screen.idle(now += 80);
    m.w8(0x4b76b0, 1, 0);
    m.w8(0x4b76b2, 32, 0);
    if (!result.unported) result = screen.pointer(arrow);
    if (!result.unported) result = screen.input(0x201, arrow, [](unsigned) {});
    PreviewDevice device(test, m);
    screen.effects = &device;
    if (!result.unported) result = screen.idle(now += 80);
    screen.effects = nullptr;
    std::vector<std::uint8_t> bytes;
    for (unsigned i = 0; i < 136; ++i) bytes.push_back(m.u8(0x4c2960 + i, 0));
    for (unsigned i = 0; i < 4; ++i) bytes.push_back(m.u8(0x4c2c1c + i, 0));
    bytes.push_back(m.u8(0x4b76b2, 0));
    const bool ok = !result.unported && device.calls == test.calls && crc32(bytes) == test.state &&
                    crc32(device.samples) == test.pcm && screen.rng.state() == test.rng &&
                    crc32(screen.front().pixels) == test.front && crc32(screen.back().pixels) == test.back;
    suite.report("pause preview " + std::to_string(variant), ok);
    if (!ok) suite.out << "  stop " << std::hex << result.unported << " calls " << device.calls.size()
                      << " state " << crc32(bytes) << " pcm " << crc32(device.samples)
                      << " rng " << screen.rng.state() << " front " << crc32(screen.front().pixels)
                      << " back " << crc32(screen.back().pixels) << std::dec << '\n';
}

struct VolumeCall {
    unsigned object;
    int volume, previous;
    bool operator==(const VolumeCall&) const = default;
};

struct PauseVolumeCase {
    unsigned mask, enabled, level;
    struct Sample { std::vector<VolumeCall> calls; int result; unsigned pixels; };
    std::array<Sample, 2> samples;
};
const PauseVolumeCase pause_volumes[] = {
#include "pause_volume_refs.inc"
};

// Only SetVolume is reached on the injected buffers in this fixture.
struct VolumeDevice final : StreamIO {
    Memory* memory = nullptr;
    std::vector<VolumeCall> calls;
    int volume(unsigned object, int value) override {
        calls.push_back({object, value, static_cast<int>(memory->u32(0x4c2c1c, 0))});
        return -static_cast<int>((object - 0x388c00) / 8);
    }
    void sleep_ms(unsigned) override { throw Unmapped{0x41147c}; }
    unsigned play_cursor(unsigned) override { throw Unmapped{0x41147c}; }
    int lock(unsigned, unsigned, unsigned, StreamLock&, unsigned) override { throw Unmapped{0x41147c}; }
    void read_file(unsigned, unsigned, unsigned) override { throw Unmapped{0x41147c}; }
    void unlock(unsigned, const StreamLock&) override { throw Unmapped{0x41147c}; }
    void post(unsigned, unsigned, unsigned, unsigned) override { throw Unmapped{0x41147c}; }
    int create(unsigned, unsigned, unsigned, unsigned) override { throw Unmapped{0x41147c}; }
    void stop(unsigned) override { throw Unmapped{0x41147c}; }
    void release(unsigned) override { throw Unmapped{0x41147c}; }
    void seek(unsigned, unsigned) override { throw Unmapped{0x41147c}; }
    unsigned status(unsigned) override { throw Unmapped{0x41147c}; }
    int play(unsigned, unsigned, unsigned, unsigned) override { throw Unmapped{0x41147c}; }
};

void pause_volume_test(Suite& suite, MainMenu& screen, VolumeDevice& device, unsigned variant) {
    const auto& test = pause_volumes[variant];
    auto& m = screen.memory;
    device.memory = &m;
    auto result = request_pause(screen, 1);
    m.w8(0x4b76b0, test.enabled, 0);
    m.w8(0x4b76b2, test.level, 0);
    for (unsigned slot = 0; slot <= 10; ++slot)
        m.w32(0x4c2964 + slot * 12, test.mask & (1u << slot) ? 0x388c00 + slot * 8 : 0, 0);
    for (unsigned step = 0; step < 2; ++step) {
        if (!step && !result.unported) result = screen.idle(160);
        if (step && !result.unported) result = screen.idle(240);
        if (step && !result.unported) result = screen.idle(320);
        if (step && !result.unported) result = screen.input(0x100, 0x1b, [](unsigned) {});
        const auto& expected = test.samples[step];
        const bool ok = !result.unported && device.calls == expected.calls &&
                        static_cast<int>(m.u32(0x4c2c1c, 0)) == expected.result &&
                        crc32(screen.front().pixels) == expected.pixels;
        suite.report("pause volume " + std::to_string(variant) + " step " + std::to_string(step), ok);
        device.calls.clear();
    }
}

struct PauseConfirmCase {
    unsigned action, y;
    struct Sample { unsigned state, rng, frame; };
    std::array<Sample, 13> samples;
};
constexpr PauseConfirmCase pause_confirmations[] = {
#include "pause_confirm_refs.inc"
};

std::vector<std::uint8_t> confirmation_bytes(const Memory& m) {
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    add(0x4b25a4, 4); add(0x4b6e84, 8); add(0x4b76f4, 12); add(0x4b7708, 4);
    add(0x4b7744, 4); add(0x4b33c4, 4); add(0x5e1d10, 104); add(0x5e1d94, 4);
    add(0x542530, 4); add(0x4b264c, 1);
    return bytes;
}

struct PauseSoundCase {
    unsigned y, settings, track;
    struct Sample { unsigned state, rng, front, back; };
    std::array<Sample, 5> samples;
};
constexpr PauseSoundCase pause_sounds[] = {
#include "pause_sound_refs.inc"
};

struct SoundEvent {
    unsigned message, x, y, state, rng, front, back;
    std::vector<unsigned> music, saved;
};
const SoundEvent sound_events[] = {
#include "pause_sound_controls.inc"
};

void pause_sound_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const bool controls = variant == std::size(pause_sounds);
    const auto& test = pause_sounds[controls ? 0 : variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    m.w32(0x4b76b0, controls ? 0x3f010101 : test.settings, 0);
    m.w8(0x4b76b4, test.track, 0);
    constexpr unsigned sound = 300 | (170 << 16);
    if (!result.unported) result = screen.pointer(sound);
    MainMenu::UnitTrace trace{};
    std::vector<unsigned> saved;
    const auto count = controls ? 4 + std::size(sound_events) : test.samples.size();
    for (unsigned step = 0; step < count; ++step) {
        const auto* event = controls && step >= 4 ? &sound_events[step - 4] : nullptr;
        if (event) {
            const unsigned point = event->x | (event->y << 16);
            trace.music_requests.clear();
            saved.clear();
            screen.write_setting = [&](const char* name, unsigned value) {
                constexpr std::string_view keys[] = {
                    "Sound FX Status", "Music Status", "Sound FX Volume", "Music Volume", "Music Selection"
                };
                saved.push_back(saved.size() < std::size(keys) && keys[saved.size()] == name ? value : 0xffffffff);
            };
            screen.unit_trace = &trace;
            if (!result.unported) result = screen.pointer(point);
            if (!result.unported) {
                if (event->message) result = screen.input(event->message, point, [](unsigned) {});
                else result = screen.idle(now += 80);
            }
            screen.unit_trace = nullptr;
            screen.write_setting = {};
        } else {
            const unsigned packed = step ? 300 | (test.y << 16) : sound;
            if (step == 1 && !result.unported) result = screen.pointer(packed);
            if (!result.unported) {
                if (step < 2) result = screen.input(0x201 + step, packed, [](unsigned) {});
                else result = screen.idle(now += 80);
            }
            if (controls) {
                if (result.unported) {
                    suite.report("pause sound controls setup", false);
                    return;
                }
                continue;
            }
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b25a4, 4); add(0x4b6e84, 4); add(0x4b76f4, 12); add(0x4b7708, 28); add(0x4b7744, 4);
        add(0x4b33c4, 4); add(0x5e1d97, 1); add(0x542530, 4); add(0x4b264c, 1); add(0x4b76b0, 5);
        unsigned node = m.u32(0x4b7700, 0);
        for (unsigned n = 0; node && n < 22; ++n) {
            add(node, 14);
            node = m.u32(node + 14, 0);
        }
        const auto expected = event ? PauseSoundCase::Sample{event->state, event->rng, event->front, event->back}
                                    : test.samples[step];
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool calls = !event || (trace.music_requests == event->music && saved == event->saved);
        const bool ok = calls && !node && !result.unported && expected.state == state &&
                        expected.rng == screen.rng.state() &&
                        expected.front == front && expected.back == back;
        suite.report("pause sound " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pages " << front << " " << back << std::dec << '\n';
        if (result.unported) return;
    }
}

struct PauseFileCase {
    unsigned y;
    bool accept;
    unsigned bitmap, dialog;
    struct Sample { unsigned state, rng, front, back; };
    std::array<Sample, 5> samples;
};
constexpr PauseFileCase pause_files[] = {
#include "pause_file_refs.inc"
};

void pause_file_test(Suite& suite, MainMenu& screen, const PauseFileCase& test) {
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80, calls = 0;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    bool dialog_ok = true;
    unsigned writes = 0, checksum = 0;
    screen.choose_file = [&](const MainMenu::FileDialog& dialog) {
        ++calls;
        std::vector<std::uint8_t> bytes;
        for (const auto* field : {&dialog.filters, &dialog.title, &dialog.directory, &dialog.extension}) {
            bytes.insert(bytes.end(), field->begin(), field->end());
            if (field != &dialog.filters) bytes.push_back(0);
        }
        dialog_ok = dialog.save == (test.y == 130) && crc32(dialog.background) == test.bitmap &&
                    crc32(bytes) == test.dialog && m.u8(0x4b76bb, 0) == 1 && m.u32(0x61a1e0, 0) == 1;
        if (!dialog_ok) suite.out << "  dialog " << std::hex << crc32(bytes) << " image "
                                  << crc32(dialog.background) << std::dec << " bytes " << bytes.size() << '\n';
        return std::string(test.accept ? "SAVES\\LEVEL1.SAV" : "");
    };
    std::vector<std::uint8_t> saved;
    screen.open_save = [&](const std::string& path) -> MainMenu::SaveSink {
        ++writes;
        if (path != "SAVES\\LEVEL1.SAV") return {};
        saved.clear();
        return [&](std::span<const std::uint8_t> bytes) {
            saved.insert(saved.end(), bytes.begin(), bytes.end());
            checksum = saved.size() == 889643 ? crc32(saved) : 0;
            return bytes.size();
        };
    };
    const unsigned packed = 300 | (test.y << 16);
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        const auto& sample = test.samples[step];
        if (!result.unported) {
            if (!step) result = screen.pointer(packed);
            else if (step <= 2) result = screen.input(0x200 + step, packed, [](unsigned) {});
            else result = screen.idle(now += 80);
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b6e84, 4); add(0x4b76f4, 12); add(0x4b7708, 4); add(0x4b76bb, 1);
        add(0x61a1e0, 4); add(0x4c2c24, 1); add(0x5e1d97, 1); add(0x542530, 4); add(0x4b33c4, 4);
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && dialog_ok && calls == unsigned(step >= 2) &&
                        writes == unsigned(test.accept && step >= 2) && (!writes || checksum == 0x10b2b696) &&
                        state == sample.state &&
                        screen.rng.state() == sample.rng && front == sample.front && back == sample.back;
        suite.report(std::string(test.accept ? "save current game " : test.y == 130 ? "cancel save " : "cancel load ") + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " save " << checksum << " state " << state << " rng "
                           << screen.rng.state() << " pages " << front << " " << back << std::dec << '\n';
        if (result.unported) break;
    }
    screen.choose_file = {};
    screen.open_save = {};
}

struct PerimeterVehicles {
    unsigned x;
    struct { unsigned state, pixels; } ticks[4];
};
constexpr PerimeterVehicles perimeter_vehicles[] = {
#include "perimeter_vehicle_refs.inc"
};

constexpr unsigned level1_targets[] = {
    7, 8, 101, 102, 103, 104, 105, 106, 107, 117, 218, 219, 220, 221, 263, 266, 275, 283, 650, 651,
    669, 670, 673, 674, 675, 676, 677, 678, 680};

// check-campaign-results.py. The order of removals comes from the original
// elimination scan. Level 73 has a prepared off-map leader position.
struct CampaignResult {
    unsigned level;
    std::vector<unsigned> removals;
    std::vector<std::array<unsigned, 3>> moves;
    std::vector<unsigned> counts;
    unsigned state, pixels, palette;
};
const CampaignResult campaign_results[] = {
#include "campaign_result_refs.inc"
};
static_assert(std::size(campaign_results) == 40);

template <typename Fixture>
bool prepare_campaign_poll(Suite& suite, MainMenu& screen, const Fixture& test,
                           const std::string& label, bool partial) {
    auto& m = screen.memory;
    if (m.u32(0x4b2774 + 44 * m.u8(0x544122, 0) + 4 * m.u32(0x4b66e8, 0), 0) != test.level) {
        suite.report(label + " entry", false);
        return false;
    }
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    try {
        for (auto id : test.removals) screen.remove_unit(id);
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        for (const auto& [id, x, y] : test.moves) {
            const auto t = 0x5044a0 + 124 * id;
            commit_step(m, maps, t, id, m.u32(t + 4, 0), x, y);
        }
        for (unsigned i = 0; i < test.counts.size(); ++i) m.w8(0x544134 + i, test.counts[i], 0);
        if (test.level == 8) {
            m.w8(0x544153, 2, 0);
            m.w8(0x54415d, 2, 0);
        }
        if (test.level == 17) m.w32(0x544124, partial ? 9999 : 10000, 0);
        if (test.level == 73) m.w32(0x5044a4 + 124 * 2, 198 | (198 << 16), 0);
        if (test.level == 28) {
            for (unsigned i = 0; i < (partial ? 8u : 9u); ++i) {
                const auto made = create_thing(m, maps, 51, 2, 0, 63 + i % 3, 30 + i / 3, 0, 1);
                if (made.unported || !made.value) {
                    suite.report(label + " delivery", false);
                    return false;
                }
            }
        }
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    } catch (Unmapped stop) {
        suite.report(label + " preparation", false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        return false;
    }
    m.w32(0x542530, 159, 0);
    return true;
}

void campaign_result_test(Suite& suite, MainMenu& screen, unsigned campaign,
                          const std::function<void(unsigned)>& observe = {}) {
    const auto& test = campaign_results[campaign];
    const auto label = "campaign victory level " + std::to_string(test.level) + (observe ? " with effects" : "");
    auto& m = screen.memory;
    if (!prepare_campaign_poll(suite, screen, test, label, false)) return;
    auto clock = screen.world_clock;
    auto present = screen.sequence_present;
    unsigned now = 80;
    if (test.level == 28) {
        screen.world_clock = [&] { return now + 80; };
        screen.sequence_present = [&] {
            if (present) present();
            now += 80;
        };
    }
    const auto poll = screen.idle(80);
    if (observe) observe(0);
    screen.world_clock = clock;
    screen.sequence_present = present;
    std::vector<std::uint8_t> bytes;
    const auto sample = [&] {
        constexpr unsigned fields[][2] = {
            {0x542530,4}, {0x4b274e,6}, {0x4b26ca,2}, {0x544192,2}, {0x4b66e8,4},
            {0x4b3ae4,4}, {0x5e0ae0,200}, {0x544124,4}, {0x54418e,4}, {0x5441e1,2}, {0x544130,2}
        };
        for (const auto& [address, size] : fields)
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    sample();
    const auto display = poll.unported ? poll : screen.idle(now + 80);
    if (observe) observe(1);
    sample();
    const auto state = crc32(bytes), pixels = crc32(screen.front().pixels), palette = crc32(screen.palette().entries());
    const bool ok = !display.unported && state == test.state && pixels == test.pixels && palette == test.palette;
    suite.report(label, ok);
    if (!ok) suite.out << "  stop " << std::hex << display.unported << " state " << state << '/' << test.state
                       << " pixels " << pixels << '/' << test.pixels << " palette " << palette << '/'
                       << test.palette << std::dec << '\n';
}

#include "result_effects_checks.inc"
#include "later_music_checks.inc"
#include "partial_objective_checks.inc"

// check-objectives.py, check_special_casualties.
struct Casualty {
    unsigned campaign, id, subtype, leader, loss, completion, events;
    bool create;
    unsigned attacker, removal, sound, recruits, frames;
};
constexpr Casualty casualties[] = {
    {3,350,7,344,1,0,0,false, 548,118,0x80020084,0xc99e4fe1,0x29e5786c},
    {4,48,7,8,0,0,11,false, 9,120,0x80020084,0xc99e4fe1,0x19fa37e1},
    {6,36,54,2,0,2,0,true, 3,120,0x80020032,0x76fd8bef,0xc9229313},
    {9,5,54,4,1,0,0,false, 17,117,0x80020032,0xe1413f15,0x3e54277},
    {16,469,54,6,0,0,12,false, 15,117,0x80020032,0x789f6caa,0x1b1433a5},
    {19,36,64,823,1,0,0,false, 825,120,0x8002003c,0x6076effc,0x9a22c12c},
    {32,21,64,1,1,0,0,false, 2,117,0x8002003c,0xd35c7fdf,0xcabcd6f5},
    {33,72,65,4,1,0,0,false, 77,120,0x8002003d,0x624eb0d2,0xd168c895},
    {37,264,64,1236,1,0,0,true, 1201,120,0x8002003c,0xe519838a,0x4163412b},
    {37,808,54,1236,0,0,4,false, 1201,120,0x80020032,0x6ab9774f,0x293e1a9d},
};

// check-objectives.py, rendered_visibility. Both searches see the clipping
// scratch dword left by the last edge of the minimap outline.
bool minimap_visibility_tick(MainMenu& screen, unsigned now, unsigned tick) {
    MainMenu::AiTrace trace;
    auto* previous = screen.ai_trace;
    screen.ai_trace = &trace;
    const auto result = screen.idle(now);
    screen.ai_trace = previous;
    constexpr std::array<unsigned, 3> first{0x50587c, 0x513e90, 0};
    constexpr std::array<unsigned, 3> second{0x513d1c, 0x513e90, 0};
    return !result.unported && screen.memory.u32(0x542530, 0) == tick &&
           trace.tier5_tests.size() == 2 && trace.tier5_tests[0] == first && trace.tier5_tests[1] == second;
}

void level66_visibility_test(Suite& suite, MainMenu& screen) {
    screen.memory.w32(0x4b2744, 0, 0);
    for (unsigned tick = 1; tick <= 22; ++tick) {
        if (!minimap_visibility_tick(screen, 80 * tick, tick)) {
            suite.report("level 66 minimap visibility timer " + std::to_string(tick), false);
            return;
        }
    }
    suite.report("level 66 minimap visibility timers 1 through 22", true);
}

void special_hit_test(Suite& suite, MainMenu& screen, Casualty test) {
    auto& m = screen.memory;
    const auto label = "campaign lethal hit " + std::to_string(test.campaign) +
                       " thing " + std::to_string(test.id);
    const auto t = 0x5044a0 + 124 * test.id;
    const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
    MainMenu::UnitTrace trace;
    auto* previous = screen.unit_trace;
    screen.unit_trace = &trace;
    try {
        screen.apply_hit(test.attacker, test.id, -1000);
    } catch (Unmapped stop) {
        screen.unit_trace = previous;
        suite.report(label, false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        return;
    }
    screen.unit_trace = previous;
    const auto sound = trace.sounds.empty() ? 0 : trace.sounds.back()[2];
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    add(0x4b6594, 140);
    const auto recruits = crc32(bytes);
    bytes.clear();
    for (unsigned tick = 96; tick <= test.removal + 1; ++tick) {
        const auto now = 80 * (tick - 96);
        Passage result{};
        if (test.campaign == 9 && tick > 96 && tick <= test.removal) {
            if (!minimap_visibility_tick(screen, now, tick)) {
                suite.report(label + " visibility timer " + std::to_string(tick), false);
                return;
            }
        } else if (tick != 96) result = screen.idle(now);
        if (result.unported) {
            suite.report(label + " timer " + std::to_string(tick), false);
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            return;
        }
        add(0x542530, 4); add(t, 4); add(t + 8, 1); add(u + 16, 2); add(u + 21, 1); add(u + 37, 1);
        add(0x4b274e, 6); add(0x4b26ca, 2); add(0x54412c, 6);
    }
    const auto frames = crc32(bytes);
    const bool ok = sound == test.sound && recruits == test.recruits && frames == test.frames;
    suite.report(label, ok);
    if (!ok) suite.out << "  sound, recruits, frames " << std::hex << sound << ' ' << recruits
                       << ' ' << frames << std::dec << '\n';
}

void special_casualty_test(Suite& suite, MainMenu& screen, Casualty test, bool hit) {
    auto& m = screen.memory;
    const auto label = "campaign casualty " + std::to_string(test.campaign) +
                       " thing " + std::to_string(test.id);
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    m.w32(0x542530, hit ? 96 : 158, 0);
    if (test.create) {
        std::array<std::uint8_t, kPassMapsSize> maps;
        for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
        const auto made = create_thing(m, maps, test.subtype, 2, 0, 131, 123, 0, 2);
        if (made.unported || made.value != test.id) {
            suite.report(label + " creation", false);
            return;
        }
        for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    }
    const auto t = 0x5044a0 + 124 * test.id;
    if (m.u8(t, 0) != test.subtype || m.u8(t + 1, 0) != 2) {
        suite.report(label + " setup", false);
        return;
    }
    if (hit) return special_hit_test(suite, screen, test);
    try {
        screen.remove_unit(test.id);
    } catch (Unmapped stop) {
        suite.report(label + " removal", false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        return;
    }
    const auto matches = [&](bool phase) {
        return !m.u16(0x4b274e, 0) && m.u16(0x4b2750, 0) == test.loss &&
               m.u16(0x4b2752, 0) == test.completion && m.u16(0x4b26ca, 0) == phase &&
               m.u16(0x544192, 0) == test.leader;
    };
    const bool immediate = !m.u16(t, 0) && matches(false);
    const auto tick = screen.idle(80);
    const bool ok = immediate && !tick.unported && matches(test.loss || test.completion) &&
                    m.u32(0x542530, 0) == 159 && m.u32(0x4b3ae4, 0) == test.events;
    suite.report(label, ok);
    if (!ok) suite.out << "  immediate " << immediate << " stop " << std::hex << tick.unported
                       << std::dec << " events " << m.u32(0x4b3ae4, 0) << '\n';
}

// checks/ww1/check-combat.py. Drive the real mouse handlers before applying
// the hit so the selection chain and command row come from the game.
constexpr const char* combat_cases[] = {"attack", "panel", "group"};

constexpr unsigned target_campaigns[] = {0, 18, 2, 2, 2, 2};

void combat_targets(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][5] = {
#include "combat_target_refs.inc"
    };
    constexpr unsigned bridge = 0x5044a0 + 124 * 39;
    const std::string label = "combat target ";
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    constexpr unsigned starts[] = {0, 11, 17, 21, 25, 29};
    constexpr unsigned house = 0x5044a0 + 124 * 702, occupant = 0x5044a0 + 124 * 728;
    unsigned now = 0, index = starts[variant];
    const auto take = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto tick = [&] { take(screen.idle(now += 80)); };
    const auto sample = [&](unsigned result) {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        constexpr unsigned unit = 0x4ea7a0 + 120;
        if (variant >= 2) {
            add(0x4b274c, 2); add(0x4b264c, 1); add(0x5425b8, 0x1a5e);
            add(house, 29); add(house + 59, 20); add(0x503f28 + 7 * 16, 7);
            add(occupant, 25); add(occupant + 59, 20);
            add(0x4ea7a0 + 120 * 53, 4); add(0x4ea7a0 + 120 * 53 + 12, 108);
            add(0x54412c + 257 * 4, 192);
            add(0x5044a0, 25); add(0x4ea7a0, 120);
        } else if (variant == 1) {
            add(0x4b274c, 2);
            add(0x4b264c, 1);
            add(0x5425b8, 0x1a5e);
            constexpr unsigned members[][2] = {{23, 1}, {24, 2}, {253, 16}, {263, 54}};
            for (auto [n, slot] : members) {
                const auto t = 0x5044a0 + 124 * n, u = 0x4ea7a0 + 120 * slot;
                add(t, 25); add(t + 37, 1); add(t + 59, 20); add(u, 4); add(u + 12, 108);
            }
        } else {
            add(0x5044a0 + 124, 25);
            add(unit, 4);
            add(unit + 12, 108);
            add(bridge, 124);
            add(0x5044a0 + 124 * 264, 27);
            add(0x5425b8, 0x1a5e);
        }
        const auto state = crc32(bytes);
        bytes.clear();
        add(kPassMaps, kPassMapsSize);
        const auto maps = crc32(bytes);
        bytes.clear();
        add(0x4f1f28, 0x12000);
        const unsigned actual[] = {result, state, maps, crc32(bytes), crc32(screen.front().pixels)};
        const auto& expected = refs[index];
        const bool ok = std::ranges::equal(actual, expected);
        suite.report(label + std::to_string(index++), ok);
        if (!ok) {
            for (unsigned i = 0; i < 5; ++i)
                if (actual[i] != expected[i]) suite.out << "  [" << i << "] " << std::hex << actual[i]
                    << " expected " << expected[i] << std::dec << '\n';
        }
    };
    try {
        take(screen.pointer(260 | (252 << 16)));
        tick();
        tick();
        sample(0);
        if (variant >= 2) {
            sample(screen.apply_hit(17, 702, -1));
            m.w16(0x4b274c, 728, 0);
            if (variant >= 4) {
                const unsigned x = variant == 4 ? 139 : 140;
                std::array<std::uint8_t, kPassMapsSize> maps;
                for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
                take(unlink(m, maps, 728, 137, 126));
                m.w32(occupant + 4, x | (129 << 16), 0);
                take(link(m, maps, 728, x, 129));
                for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
            }
            if (variant >= 3) m.w8(occupant + 16, m.u8(occupant + 16, 0) & 0x7f, 0);
            sample(screen.apply_hit(17, 702, -1000));
        } else if (variant == 1) {
            constexpr unsigned worker = 0x5044a0 + 124 * 24;
            for (unsigned id : {253, 263}) {
                m.w16(0x4b274c, id, 0);
                m.w8(0x4b264c, 0, 0);
                sample(screen.apply_hit(23, id, -1));
                if (id == 263) {
                    m.w8(worker, 0, 0);
                    for (unsigned slot : {2, 54}) m.w16(0x4ea7a0 + 120 * slot + 2, 91, 0);
                    m.w8(0x4ea7a0 + 240 + 21, 1, 0);
                    m.w8(0x4ea7a0 + 240 + 36, 16, 0);
                }
                sample(screen.apply_hit(23, id, id == 253 ? -79 : -81));
            }
            m.w8(worker, 26, 0);
        } else {
            for (unsigned tag : {0x118, 0x11a, 0x11b, 0x700, 0x809, 0x900, 0x400}) {
                m.w16(bridge, tag, 0);
                sample(screen.apply_hit(1, 39, -1));
            }
            sample(screen.apply_hit(1, 264, -1));
            sample(screen.apply_hit(1, 39, -49));
        }
        tick();
        sample(0);
    } catch (Unmapped error) {
        suite.report(label + std::to_string(index), false);
        suite.out << "  unmapped " << std::hex << error.address << std::dec << '\n';
    }
}

void selected_combat(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][4] = {
#include "selected_combat_refs.inc"
    };
    constexpr unsigned group[] = {3, 681, 1, 2, 5, 4, 6};
    constexpr unsigned single[] = {1};
    constexpr unsigned singles = 29;
    static_assert(std::size(refs) == 2 * singles + 27 + 2 * std::size(group));
    const auto label = std::string("selected combat ") + combat_cases[variant] + " ";
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    unsigned now = 0, index = 0;
    const auto take = [](Passage result) { if (result.unported) throw Unmapped{result.unported}; };
    const auto tick = [&] { take(screen.idle(now += 80)); };
    const auto input = [&](unsigned msg, unsigned point) {
        take(screen.input(msg, point, [](unsigned) {}));
    };
    const auto sample = [&] {
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned addr, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(addr + i, 0));
        };
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4b264c, 1); add(0x4b2658, 1); add(0x4b271c, 6); add(0x544192, 2); add(0x4b274e, 6);
        add(0x542530, 4); add(0x4b3ae4, 4); add(0x5425b8, 0x1a5e);
        constexpr unsigned members[][2] = {{1,1}, {2,23}, {3,24}, {4,25}, {5,26}, {6,28}, {681,80}};
        for (auto [id, slot] : members) {
            const auto t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * slot;
            add(t, 25); add(t + 67, 12); add(u, 4); add(u + 12, 108);
        }
        const auto state = crc32(bytes);
        bytes.clear();
        add(kPassMaps, kPassMapsSize);
        const auto maps = crc32(bytes);
        bytes.clear();
        add(0x4f1f28, 0x12000);
        const unsigned actual[] = {state, maps, crc32(bytes), crc32(screen.front().pixels)};
        const auto& expected = refs[variant * singles + index];
        const bool ok = std::ranges::equal(actual, expected);
        suite.report(label + std::to_string(index++), ok);
        if (!ok) {
            for (unsigned i = 0; i < 4; ++i)
                if (actual[i] != expected[i]) suite.out << "  [" << i << "] " << std::hex << actual[i]
                    << " expected " << expected[i] << std::dec << '\n';
        }
    };
    try {
        constexpr unsigned start = 260 | (252 << 16), end = 276 | (264 << 16);
        take(screen.pointer(start));
        tick();
        tick();
        if (variant == 0) {
            input(0x201, start);
            take(screen.pointer(end));
            tick();
            tick();
            input(0x202, end);
            tick();
            input(0x100, 'A');
        } else if (variant == 1) {
            take(screen.pointer(end));
            tick();
            input(0x204, end);
            input(0x205, end);
        } else {
            constexpr unsigned down = 191 | (234 << 16), up = 376 | (374 << 16);
            take(screen.pointer(down));
            input(0x201, down);
            take(screen.pointer(up));
            input(0x202, up);
        }
        tick();
        sample();
        std::span<const unsigned> victims = single;
        if (variant == 2) victims = group;
        for (const auto id : victims) {
            screen.apply_hit(7, id, -1000);
            sample();
            tick();
            sample();
        }
        for (unsigned i = 0; i < 26; ++i) {
            tick();
            sample();
        }
    } catch (Unmapped stop) {
        suite.report(label + std::to_string(index), false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
    }
}

struct RevealHit { unsigned campaign, actor, victim, slot; };
constexpr RevealHit reveal_hits[] = {{2,17,124,99}, {3,344,350,20}};

void reveal_hit(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][3] = {
#include "reveal_hit_refs.inc"
    };
    static_assert(std::size(refs) == 19 * std::size(reveal_hits));
    const auto [campaign, actor, victim, slot] = reveal_hits[variant];
    const auto label = "level " + std::to_string(campaign + 1) + " reveal hit ";
    auto& m = screen.memory;
    const unsigned t = 0x5044a0 + victim * 124, u = 0x4ea7a0 + slot * 120;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    auto result = screen.pointer(320 | (240 << 16));
    unsigned now = 0;
    for (unsigned step = 0; step < 19; ++step) {
        MainMenu::UnitTrace trace;
        if (!result.unported && (step == 1 || step == 3)) {
            auto* previous = screen.unit_trace;
            screen.unit_trace = &trace;
            try {
                screen.apply_hit(actor, victim, -1);
            } catch (Unmapped stop) {
                result.unported = stop.address;
            }
            screen.unit_trace = previous;
        } else if (!result.unported) result = screen.idle(now += 80);
        if (result.unported) {
            suite.report(label + std::to_string(step), false);
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            return;
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(t, 25); add(u, 4); add(u + 12, 108);
        if (campaign == 2) {
            // Player 5 dispatches worker 729 for task 17 on timer 15.
            constexpr unsigned v = 0x4ea7a0 + 120 * 54;
            add(0x587b0a + 5 * 0x7628, 8); add(0x587b54 + 5 * 0x7628 + 11 * 17, 2);
            add(0x5044a0 + 124 * 729, 25); add(v, 4); add(v + 12, 108);
        }
        const auto [state, sound, pixels] = refs[19 * variant + step];
        const bool audio = sound ? trace.sounds.size() == 2 &&
            trace.sounds[0] == std::array<unsigned, 3>{0x5044a0 + actor * 124, 0, 0x800201ee} &&
            trace.sounds[1] == std::array<unsigned, 3>{t, 0, sound} : trace.sounds.empty();
        const auto actual = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = actual == state && audio && pixels == frame;
        suite.report(label + std::to_string(step), ok);
        if (!ok) suite.out << "  state " << std::hex << actual << " audio " << audio << " frame " << frame << std::dec << '\n';
    }
}

struct AiLeaderHit {
    unsigned campaign, owner, actor, victim, slot, block_crc, timers_crc, opening, final;
};

constexpr AiLeaderHit ai_leader_hits[] = {
    {2, 5, 17, 704, 29, 0x6d5ca7ca, 0x9f6c8c56, 0x2fa110db, 0xea94585a},
    {3, 3, 344, 435, 39, 0xa6ceee1e, 0x94841b25, 0xcef15a98, 0xcef15a98},
    {6, 5, 2, 72, 84, 0xe65babb2, 0xe50f07d1, 0x7ac2f1b7, 0x9e7e4450},
};

// check-ai-leader.py, check_ai_leader_hits. Include the whole AI block
// before the next timer can dispatch its newly selected profile.
void ai_leader_hit(Suite& suite, MainMenu& screen, AiLeaderHit test) {
    auto& m = screen.memory;
    const auto label = "AI leader death level " + std::to_string(test.campaign + 1);
    if (screen.pointer(320 | (240 << 16)).unported) {
        suite.report(label + " pointer", false);
        return;
    }
    const auto p = 0x5440f8 + 257 * (test.owner - 1), b = 0x580a80 + 0x7628 * test.owner;
    const auto t = 0x5044a0 + 124 * test.victim, u = 0x4ea7a0 + 120 * test.slot;
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    m.w32(0x542530, 96, 0);
    try {
        screen.apply_hit(test.actor, test.victim, -1000);
    } catch (Unmapped stop) {
        suite.report(label, false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        return;
    }
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    add(b, 0x7628);
    const auto block = crc32(bytes);
    bytes.clear();
    for (unsigned tick = 96; tick <= 122; ++tick) {
        if (tick != 96) {
            const auto result = screen.idle(80 * (tick - 96));
            if (result.unported) {
                suite.report(label + " timer " + std::to_string(tick), false);
                suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
                return;
            }
        }
        if (tick == 97 || tick == 122) {
            const auto pixels = crc32(screen.front().pixels);
            const bool match = pixels == (tick == 97 ? test.opening : test.final);
            suite.report(label + " pixels " + std::to_string(tick), match);
            if (!match) suite.out << "  pixels " << std::hex << pixels << std::dec << '\n';
        }
        add(0x542530, 4); add(p + 154, 3); add(p + 181, 2); add(t, 4);
        add(u + 21, 1); add(b, 9); add(0x4b274e, 6);
    }
    const auto timers = crc32(bytes);
    const bool ok = block == test.block_crc && timers == test.timers_crc;
    suite.report(label, ok);
    if (!ok) suite.out << "  block and timers " << std::hex << block << ' ' << timers << std::dec << '\n';
    if (test.campaign == 2) {
        // Match the ownerless frame probes on thing 124 after the replay.
        constexpr unsigned a = 0x5044a0 + 124 * 124, v = 0x4ea7a0 + 120 * 99;
        constexpr unsigned cases[][5] = {
            {10,82,1,4,44}, {10,82,0,4,13}, {10,82,0,3,47},
            {7,84,1,4,44}, {7,84,0,4,13}, {7,84,0,2,46},
            {10,82,3,0,8}, {10,82,2,1,44}, {7,3,3,0,43},
        };
        bool match = m.u16(a + 2, 0) == 99;
        for (auto [sub, state, flags, phase, expected] : cases) {
            m.w8(a, sub, 0); m.w8(a + 8, phase, 0); m.w8(v + 20, 6, 0);
            m.w8(v + 21, state, 0); m.w8(v + 37, flags, 0);
            match &= unit_frame(m, a) == expected;
        }
        suite.report("level 3 ownerless unit frames", match);
    }
}

// check-objectives.py, check_lethal_leader_hit.
struct LeaderHit { unsigned start, fallen, removed, defeat; };
constexpr LeaderHit leader_hits[] = {{136,145,157,160}, {159,169,181,320}};

void lethal_leader_hit(Suite& suite, MainMenu& screen, LeaderHit test) {
    auto& m = screen.memory;
    constexpr unsigned t = 0x5044a0 + 124, u = 0x4ea7a0 + 120;
    const auto label = "level 1 lethal hit at " + std::to_string(test.start);
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    m.w32(0x542530, test.start, 0);
    try {
        if (!screen.apply_hit(7, 1, -1000)) {
            suite.report(label + " damage", false);
            return;
        }
    } catch (Unmapped stop) {
        suite.report(label + " damage", false);
        suite.out << "  stop " << std::hex << stop.address << std::dec << '\n';
        return;
    }
    for (unsigned tick = test.start; tick <= test.defeat; ++tick) {
        const auto result = tick == test.start ? Passage{} : screen.idle(80 * (tick - test.start));
        const bool leader = tick < test.removed, loss = tick == test.defeat, reused = tick >= 311;
        const unsigned state = tick < test.fallen ? 2 : leader ? 3 : 0;
        const bool match = !result.unported && m.u32(0x542530, 0) == tick &&
            m.u16(0x544192, 0) == leader && !m.u16(0x4b274e, 0) && m.u16(0x4b2750, 0) == loss &&
            !m.u16(0x4b2752, 0) && m.u16(0x4b26ca, 0) == loss &&
            !m.u16(u + 16, 0) && m.u8(u + 21, 0) == state &&
            m.u8(t, 0) == (leader ? 12 : reused ? 5 : 0) &&
            m.u8(t + 1, 0) == (leader ? 2 : reused ? 6 : 0) && m.u16(t + 2, 0) == leader &&
            m.u32(0x54412c, 0) == (reused ? 4885u : 4500u) &&
            m.u32(0x54412c + 3 * 257, 0) == (reused ? 2425u : 2700u) &&
            m.u16(0x544130 + 3 * 257, 0) == 1;
        if (!match) {
            suite.report(label + " timer " + std::to_string(tick), false);
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            return;
        }
    }
    suite.report(label + " through defeat " + std::to_string(test.defeat), true);
}

// check-objectives.py, check_campaign_leaders. Remove the actual leader
// before timer 160 so triggers and queued events run before the defeat.
void leader_removal_test(Suite& suite, MainMenu& screen, unsigned campaign) {
    auto& m = screen.memory;
    const auto label = "campaign leader removal " + std::to_string(campaign);
    const auto leader = m.u16(0x544192, 0);
    if (!leader || m.u8(0x4b342e, 0) != campaign / 10 || m.u32(0x4b66e8, 0) != campaign % 10) {
        suite.report(label + " setup", false);
        return;
    }
    m.w32(0x4b2744, 0, 0);
    m.w32(0x4ba4b4, 1, 0);
    try {
        screen.remove_unit(leader);
    } catch (Unmapped u) {
        suite.report(label + " removal", false);
        suite.out << "  stop " << std::hex << u.address << std::dec << '\n';
        return;
    }
    m.w32(0x542530, 159, 0);
    const auto tick = screen.idle(80);
    suite.report(label, !tick.unported && m.u32(0x542530, 0) == 160 &&
                 !m.u16(0x4b274e, 0) && m.u16(0x4b2750, 0) == 1 && !m.u16(0x4b2752, 0) &&
                 m.u16(0x4b26ca, 0) == 1 && !m.u16(0x544192, 0) && !m.u32(0x4b3ae4, 0));
    if (tick.unported) suite.out << "  stop " << std::hex << tick.unported << std::dec << '\n';
}

// check-objectives.py, check_level_one_edges.
struct EdgeCase { unsigned x, y, hidden; };
constexpr EdgeCase edge_cases[] = {
    {80,191,0}, {80,191,32}, {80,0,0}, {80,0,32},
    {0,80,0}, {0,80,32}, {191,80,0}, {191,80,32}
};

void level1_edge_test(Suite& suite, MainMenu& screen, EdgeCase edge) {
    auto& m = screen.memory;
    for (auto id : level1_targets) {
        const auto at = 0x5044b0 + 124 * id;
        m.w8(at, m.u8(at, 0) & 127, 0);
    }
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    constexpr unsigned t = 0x5044a0 + 124 * 7;
    commit_step(m, maps, t, 7, m.u32(t + 4, 0), edge.x, edge.y);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w8(t + 16, edge.hidden, 0);
    m.w32(0x54412c, 500, 0);
    m.w32(0x4b2744, 0, 0);
    m.w32(0x542530, 159, 0);
    const auto tick = screen.idle(80);
    suite.report("level 1 edge " + std::to_string(edge.x) + "," + std::to_string(edge.y) +
                 (edge.hidden ? " hidden" : " visible"),
                 !tick.unported && m.u32(0x542530, 0) == 160 &&
                 m.u16(0x4b274e, 0) == bool(edge.hidden) && !m.u32(0x4b2750, 0) &&
                 m.u32(0x54412c, 0) == 500 && m.u8(t + 1, 0) == 2 &&
                 m.u16(t + 4, 0) == edge.x && m.u16(t + 6, 0) == edge.y &&
                 m.u8(t + 16, 0) == edge.hidden);
}

// check-objectives.py, check_level_twenty_eight.
constexpr unsigned delivery_counts[] = {8, 10, 9};

void level28_test(Suite& suite, MainMenu& screen, unsigned count) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    const auto move = [&](unsigned id, unsigned x, unsigned y) {
        const auto t = 0x5044a0 + 124 * id;
        commit_step(m, maps, t, id, m.u32(t + 4, 0), x, y);
    };
    move(1, 66, 32);
    move(40, 68, 31);
    std::array<unsigned, 10> ids{}, cells{};
    for (unsigned i = 0; i < count; ++i) {
        const auto x = i == 9 ? 67 : 63 + i % 3;
        const auto y = 30 + i / 3;
        const auto made = create_thing(m, maps, 51, 2, 0, x, y, 0, 1);
        if (made.unported || !made.value) {
            suite.report("level 28 delivery setup", false);
            return;
        }
        ids[i] = made.value;
        cells[i] = 0x4f1f28 + 2 * (192 * y + x);
    }
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w32(0x542530, 159, 0);
    unsigned pumps = 0;
    auto clock = screen.world_clock;
    auto present = screen.sequence_present;
    screen.world_clock = [&] { return 80 * (pumps + 2); };
    screen.sequence_present = [&] {
        if (present) present();
        constexpr unsigned refs[] = {
            0x4a3ef299, 0x6cf67000, 0x6cf67000, 0x6cf67000, 0x6cf67000,
            0x48144e2e, 0x48144e2e, 0x48144e2e, 0x48144e2e, 0xb59c5e50,
            0xb59c5e50, 0xb59c5e50, 0xb59c5e50, 0x1652399e, 0x1652399e,
            0x1652399e, 0x1652399e, 0x3ef3b013, 0x3ef3b013, 0x3ef3b013,
            0x3ef3b013, 0x18d44503, 0x18d44503, 0x18d44503, 0x18d44503,
        };
        const auto& pixels = screen.front().pixels;
        std::vector<std::uint8_t> view;
        for (unsigned y = 0; y < 453; ++y) {
            const auto row = pixels.begin() + y * 640;
            view.insert(view.end(), row, row + 518);
        }
        const auto t = 0x5044a0 + 124 * 37;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
        const auto frame = crc32(view);
        const bool ok = pumps < std::size(refs) && frame == refs[pumps] &&
            m.u32(0x542530, 0) == 161 + pumps && m.u32(0x5440e2, 0) == 0x37161b0b &&
            m.u8(t + 8, 0) == 1 + pumps / 4 && m.u8(u + 21, 0) == (pumps == 24 ? 0 : 81);
        suite.report("level 28 sequence frame " + std::to_string(pumps), ok);
        if (!ok) suite.out << "  viewport " << std::hex << frame << " camera " << m.u32(0x5440e2, 0) << std::dec << '\n';
        ++pumps;
    };
    const auto step = screen.idle(80);
    screen.world_clock = clock;
    screen.sequence_present = present;
    const bool win = count == 9;
    bool ok = !step.unported && pumps == (win ? 25u : 0u) && m.u32(0x542530, 0) == (win ? 185u : 160u) &&
        !m.u32(0x4b274e, 0) && m.u16(0x4b2752, 0) == win && m.u16(0x4b26ca, 0) == win &&
        m.u32(0x4b3ae4, 0) == (win ? 0u : 29u);
    for (unsigned i = 0; i < count; ++i) ok &= (m.u16(cells[i], 0) & 2047u) == ids[i];
    constexpr unsigned actor = 0x5044a0 + 124 * 142, unit = 0x4ea7a0 + 120 * 118;
    ok &= m.u32(actor, 0) == 0x0076020c && m.u32(actor + 4, 0) == (win ? 0x0043005cu : 0x0045005eu) &&
          m.u16(actor + 8, 0) == (win ? 0x0505 : 2) && m.u32(unit + 97, 0) == 16 &&
          m.u32(unit + 101, 0) == 72 * 192 + 97;
    if (win) {
        const auto t = 0x5044a0 + 124 * 37;
        ok &= (m.u16(0x4f1f28 + 2*(32*192+66), 0) & 2047) == 37 && m.u16(t, 0) == 0x023c &&
              m.u32(t + 4, 0) == (66 | 32 << 16) && m.u32(0x5440e2, 0) == 0x37161b0b;
    }
    suite.report("level 28 delivery count " + std::to_string(count), ok);
    if (!ok) suite.out << "  stop " << std::hex << step.unported << std::dec << " tick " << m.u32(0x542530, 0)
                       << " events " << m.u32(0x4b3ae4, 0) << '\n';
}

// checks/ww1/check-objectives.py, check_level_seven_occupants.
struct SpawnCase { unsigned kind, count; };
constexpr SpawnCase spawn_cases[] = {
    {0,0}, {1,1}, {2,1}, {3,1}, {4,1}, {5,1}, {6,1}, {8,1}, {6,2}
};

void reinforcement_test(Suite& suite, MainMenu& screen, SpawnCase test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    for (auto id : level7_targets) {
        const auto at = 0x5044b0 + 124 * id;
        m.w8(at, m.u8(at, 0) & 127, 0);
    }
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    const bool stacked = test.count == 2;
    const unsigned head = stacked ? 38 : 36;
    for (unsigned n = 0; n < test.count; ++n) {
        const auto id = n ? 38u : 36u;
        auto made = test.kind == 2 ? create_thing(m, maps, 12, 2, 0, 131, 123, 0, 1) : new_thing(m, test.kind);
        if (made.unported || made.value != id) {
            suite.report("level 7 occupant allocation", false);
            return;
        }
        if (test.kind == 2) continue;
        m.w32(0x5044a4 + 124 * id, 131 | (123 << 16), 0);
        if (test.kind == 1) made = link_house(m, maps, id, 131, 123);
        else {
            const unsigned size = test.kind == 3 ? 2 : 1;
            for (unsigned x = 131; x < 131 + size && !made.unported; ++x)
                for (unsigned y = 123; y < 123 + size && !made.unported; ++y)
                    made = link(m, maps, id, x, y);
        }
        if (made.unported) {
            suite.report("level 7 occupant link", false);
            return;
        }
    }
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    const auto before = m.u16(0x4fd8ae, 0);
    m.w16(0x544130, 40, 0);
    m.w32(0x542530, 159, 0);
    const auto tick = screen.idle(80);
    const auto hash = [&](unsigned a, unsigned size) {
        std::vector<std::uint8_t> bytes(size);
        for (unsigned i = 0; i < size; ++i) bytes[i] = m.u8(a + i, 0);
        return crc32(bytes);
    };
    const bool special = test.kind == 8;
    constexpr unsigned units = 0x4ea7a0 + 4 * 120;
    const unsigned u = units + (special ? 120 : 0);
    std::array<std::uint8_t, 240> records{};
    for (unsigned i = 0; i < records.size(); ++i)
        if (units + i < u + 4 || units + i >= u + 12) records[i] = m.u8(units + i, 0);
    // WW.EXE emitted two eight-byte waypoint payloads followed by a null link.
    std::array<std::uint8_t, 16> route{};
    unsigned node = m.u32(u + 4, 0), last = 0;
    for (unsigned i = 0; i < route.size() && node; i += 8) {
        for (unsigned j = 0; j < 8; ++j) route[i + j] = m.u8(node + j, 0);
        last = node;
        node = m.u32(node + 8, 0);
    }
    const unsigned actual[] = {
        before, m.u16(0x4fd8ae, 0), m.u32(0x596767, 0), m.u32(0x4b274e, 0), m.u16(0x4b2752, 0),
        m.u32(0x4b3ae4, 0), m.u32(0x542530, 0), hash(0x5044a0 + 36*124, 124),
        hash(0x5044a0 + 38*124, 124), crc32(records), hash(kPassMaps, kPassMapsSize),
        hash(0x4f1f28, 0x12000), hash(0x544122, 514), hash(0x503f28, 0x578), hash(0x4e9800, 0xfa0),
        crc32(route), node, unsigned(last == m.u32(u + 8, 0))
    };
    const unsigned expected[] = {
        0xf800 + (test.count ? head : 0), 0xf800 + head, 0, 0, 0, 10, 160,
        stacked ? 0x44e87a3bu : special ? 0x0bc12a78u : 0x9e929206u,
        stacked ? 0xbac675c2u : 0x15d70e0cu, stacked ? 0x4efcacc3u : special ? 0x2813bc80u : 0x4e134cd9u,
        0xb99d4ae3, stacked ? 0x131467b7u : 0x49d67330u, stacked ? 0x820d55bdu : 0x5a35e7bfu,
        0x3f89d636, 0x3a8b93be, 0xe6446ed8, 0, 1
    };
    static_assert(std::size(actual) == std::size(expected));
    const bool ok = !tick.unported && std::equal(std::begin(actual), std::end(actual), expected);
    suite.report("level 7 reinforcement kind " + std::to_string(test.kind) + " count " + std::to_string(test.count), ok);
    if (!ok) {
        suite.out << "  stop " << std::hex << tick.unported;
        for (unsigned i = 0; i < std::size(actual); ++i)
            if (actual[i] != expected[i]) suite.out << " field " << std::dec << i << " " << std::hex << actual[i];
        suite.out << std::dec << '\n';
    }
}

// check-objectives.py, check_loss_limit. The two sentinel words distinguish
// signed subtraction from both unsigned comparison and 16-bit wraparound.
struct LossCase { unsigned initial, remaining, x, won; };
constexpr LossCase loss_cases[] = {
    {10, 7, 174, 0}, {10, 7, 178, 1}, {10, 6, 174, 0}, {10, 6, 178, 0},
    {0xffff, 0, 178, 1}, {3, 0xffff, 178, 0}, {32767, 0xffff, 178, 0}
};

void loss_limit_test(Suite& suite, MainMenu& screen, const LossCase& test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    constexpr unsigned t = 0x5044a0 + 124 * 8;
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    commit_step(m, maps, t, 8, m.u32(t + 4, 0), test.x, 8);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w16(0x54418e, test.initial, 0);
    m.w16(0x544190, test.remaining, 0);
    m.w32(0x542530, 159, 0);
    const auto tick = screen.idle(80);
    const bool ok = !tick.unported && m.u32(0x542530, 0) == 160 &&
        m.u16(0x54418e, 0) == test.initial && m.u16(0x544190, 0) == test.remaining &&
        m.u16(0x544192, 0) == 3 && m.u16(0x4b274e, 0) == test.won &&
        !m.u32(0x4b2750, 0) && m.u16(0x4b26ca, 0) == test.won &&
        m.u32(0x4b3ae4, 0) == (test.won ? 0u : 5u);
    suite.report("level 11 loss counters " + std::to_string(test.initial) + "/" +
                 std::to_string(test.remaining) + " x=" + std::to_string(test.x), ok);
    if (!ok) suite.out << "  stop " << std::hex << tick.unported << std::dec
                       << " victory " << m.u16(0x4b274e, 0) << " events " << m.u32(0x4b3ae4, 0) << '\n';
}

void perimeter_vehicle_test(Suite& suite, MainMenu& screen, const PerimeterVehicles& test) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    constexpr unsigned leader = 0x5044a0 + 124 * 169;
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (!result.unported) result = unlink(m, maps, 169, 179, 171);
    m.w16(leader + 4, test.x, 0);
    m.w16(leader + 6, 101, 0);
    if (!result.unported) result = link(m, maps, 169, test.x, 101);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    unsigned tick = 0;
    for (const auto& expected : test.ticks) {
        ++tick;
        if (!result.unported) result = screen.idle(tick * 80);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned base, unsigned size) {
            for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(base + j, 0));
        };
        const auto word = [&](unsigned v) {
            for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(v >> shift);
        };
        add(0x542530, 4); add(0x4b2640, 2); add(0x4b264c, 1); add(0x4b26d0, 2);
        add(0x4e9828, 120); add(leader, 41);
        for (unsigned actor : {162, 163, 164, 612, 613, 616, 803}) {
            const auto t = 0x5044a0 + 124 * actor;
            add(t, 45); add(t + 67, 8);
        }
        for (unsigned slot : {153, 154, 157, 182}) {
            const auto u = 0x4ea7a0 + 120 * slot;
            add(u, 4); add(u + 12, 108);
        }
        bytes.push_back(m.u32(0x5e0af4, 0) != 0);
        word(screen.rng.state());
        for (auto base : {0x4f1f28, 0x57a990}) {
            std::vector<std::uint8_t> data(base == 0x4f1f28 ? 0x12000 : 0x4800);
            for (unsigned i = 0; i < data.size(); ++i) data[i] = m.u8(base + i, 0);
            word(crc32(data));
        }
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected.state && pixels == expected.pixels;
        suite.report("level 75 perimeter x=" + std::to_string(test.x) + " tick " + std::to_string(tick), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << "/" << expected.state << " pixels " << pixels << "/" << expected.pixels << std::dec << "\n";
        if (result.unported) break;
    }
}

struct RootCommandEvent { unsigned message, x, y, state, pixels; };
struct RootCommand { unsigned sub; std::vector<RootCommandEvent> samples; };
const RootCommand root_commands[] = {
#include "root_command_refs.inc"
};

void root_command_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = root_commands[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(276 | (252 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x544135, 1, 0);
    m.w8(0x50451c, test.sub, 0);
    unsigned timer = 0, index = 0;
    for (auto [msg, x, y, state, pixels] : test.samples) {
        if (!msg) result = screen.idle(80 * ++timer);
        else if (msg == 0x200) result = screen.pointer(x | (y << 16));
        else result = screen.input(msg, x | (y << 16), [](unsigned) {});
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        const auto word = [&](unsigned v) {
            for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(v >> shift);
        };
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2640, 2);
        add(0x4b274c, 2); add(0x544192, 2); add(0x4b6564, 4); add(0x4b264c, 1);
        add(0x4b271c, 12); add(0x544016, 90); add(0x50451c, 124);
        add(0x4ea818, 4); add(0x4ea824, 108); add(0x4b3ae4, 4);
        add(0x5425b8, 144); add(0x542530, 4);
        const auto head = m.u32(0x4ea81c, 0);
        bytes.push_back(head != 0);
        if (head) add(head, 8);
        else bytes.resize(bytes.size() + 8);
        word(screen.rng.state());
        const auto hash = [&](unsigned base, unsigned size) {
            std::vector<std::uint8_t> data(size);
            for (unsigned i = 0; i < size; ++i) data[i] = m.u8(base + i, 0);
            return crc32(data);
        };
        word(hash(0x57a990, 0x4800));
        word(hash(0x4f1f28, 0x12000));
        const auto actual = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report("root command " + std::to_string(variant) + " event " + std::to_string(index++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << "/" << state << " pixels " << frame << "/" << pixels << std::dec << "\n";
        if (result.unported) break;
    }
}

Passage open_first_briefing(MainMenu& screen) {
    const auto sleep = [](unsigned) {};
    auto result = screen.enter();
    if (!result.unported) result = screen.idle(0);
    if (!result.unported) result = screen.input(0x100, 0x70, sleep);
    if (!result.unported) result = screen.idle(62);
    constexpr unsigned play = 375 | 420 << 16;
    if (!result.unported) result = screen.pointer(play);
    if (!result.unported) result = screen.input(0x201, play, sleep);
    if (!result.unported) result = screen.input(0x202, play, sleep);
    if (!result.unported) result = screen.idle(124);
    return result;
}

enum class SaveRoute {
    pause, moving, cached, nested, pause_briefing, menu, queued, menu_briefing, briefing_game, briefing_briefing,
    campaign_game, campaign_briefing
};

void replay_save(Suite& suite, MainMenu& screen, const std::vector<std::uint8_t>& stream,
                 SaveRoute route, unsigned lists = 0, bool warnings = false, unsigned side = 0) {
    auto& m = screen.memory;
    const bool moving = route == SaveRoute::moving;
    const bool pause = moving || route == SaveRoute::cached || route == SaveRoute::nested || route == SaveRoute::pause ||
                       route == SaveRoute::pause_briefing;
    const bool from_briefing = route == SaveRoute::briefing_game || route == SaveRoute::briefing_briefing;
    const bool from_campaign = route == SaveRoute::campaign_game || route == SaveRoute::campaign_briefing;
    const bool to_briefing = route == SaveRoute::pause_briefing || route == SaveRoute::menu_briefing ||
                             route == SaveRoute::briefing_briefing || route == SaveRoute::campaign_briefing;
    Passage result{};
    const unsigned saved_clock = to_briefing ? 248 : moving ? 960 : 320;
    unsigned now = saved_clock;
    if (from_briefing) result = open_first_briefing(screen);
    else if (!pause) {
        result = screen.enter();
        if (from_campaign) {
            if (!result.unported) result = screen.idle(0);
            if (!result.unported) result = screen.input(0x100, 0x70, [](unsigned) {});
        } else if (!result.unported) result = screen.pointer(100 | 240 << 16);
        if (!result.unported) result = screen.idle(62);
    }
    screen.choose_file = [](const MainMenu::FileDialog& dialog) {
        return std::string(dialog.save ? "" : "SAVES\\LEVEL1.SAV");
    };
    unsigned dialogs = 0;
    bool messages = true;
    screen.file_message = [&](unsigned style, const std::string& caption, const std::string& body) {
        const char* expected = dialogs ? "Save versions do not sync.  Game may not operate properly."
                                      : "This is not a valid save game.";
        // 0x410492 redraws both pages through the opening handler.
        const auto page = !dialogs ? 0x82ecc096u : pause ? 0x0d11347bu :
                          from_briefing ? 0xa308a715u : from_campaign ? 0xdd365a7du : 0x8946d210u;
        messages &= crc32(screen.front().pixels) == page && crc32(screen.back().pixels) == page;
        messages &= style == 0x44 && caption == "Warning message" &&
                    body == std::string(expected) + "\n\nContinue game?" &&
                    m.u32(0x4c2b2c, 0) == 1 && m.u8(0x4c2c24, 0) == 255;
        ++dialogs;
        return 6u;
    };
    screen.read_game = [&](const std::string& path) -> std::optional<std::vector<std::uint8_t>> {
        if (path != "SAVES\\LEVEL1.SAV") return std::nullopt;
        auto bytes = stream;
        if (warnings && bytes.size() >= 10) {
            bytes[0] = 'B';
            bytes[6] = 2;
        }
        return bytes;
    };
    unsigned clock = 0;
    screen.restore_clock = [&](unsigned saved) { clock = saved; };
    const unsigned packed = from_briefing ? (580 | 355 << 16) : pause ? (300 | 150 << 16) :
                            from_campaign ? (501 | 85 << 16) : (100 | 240 << 16);
    if (!result.unported && (pause || from_briefing || from_campaign)) result = screen.pointer(packed);
    if (!result.unported) result = screen.input(0x201, packed, [](unsigned) {});
    if (pause && !warnings) {
        m.w32(0x542530, 0x12345678, 0);
        m.w32(0x5440e2, 0x12345678, 0);
        m.w16(0x50451c, 0x1010, 0);
    }
    if (!result.unported) result = screen.input(0x202, packed, [](unsigned) {});
    constexpr PauseFileCase::Sample menu_samples[] = {
#include "menu_resume_refs.inc"
    };
    constexpr PauseFileCase::Sample samples[] = {
#include "load_game_refs.inc"
    };
    static constexpr PauseFileCase::Sample moving_samples[] = {
#include "load_moving_refs.inc"
    };
    constexpr PauseFileCase::Sample cached_samples[] = {
#include "load_cache_refs.inc"
    };
    constexpr PauseFileCase::Sample pause_briefing[] = {
#include "pause_briefing_refs.inc"
    };
    constexpr PauseFileCase::Sample menu_briefing[] = {
#include "menu_briefing_refs.inc"
    };
    constexpr PauseFileCase::Sample briefing_game[] = {
#include "briefing_resume_refs.inc"
    };
    constexpr PauseFileCase::Sample briefing_warning[] = {
#include "briefing_warning_refs.inc"
    };
    constexpr PauseFileCase::Sample briefing_briefing[] = {
#include "briefing_briefing_refs.inc"
    };
    constexpr PauseFileCase::Sample campaign_game[] = {
#include "campaign_resume_refs.inc"
    };
    constexpr PauseFileCase::Sample campaign_briefing[] = {
#include "campaign_briefing_refs.inc"
    };
    std::string label;
    std::span<const PauseFileCase::Sample> expected;
    switch (route) {
    case SaveRoute::pause: {
        static constexpr PauseFileCase::Sample side_samples[] = {
#include "load_side_refs.inc"
        };
        static_assert(std::size(side_samples) == 3 * std::size(samples));
        label = side ? "F" + std::to_string(side + 1) + " reload " : "reload ";
        expected = samples;
        if (side) expected = std::span(side_samples).subspan((side - 1) * expected.size(), expected.size());
        break;
    }
    case SaveRoute::moving: label = "moving group reload "; expected = moving_samples; break;
    case SaveRoute::cached: label = "remembered sprite reload "; expected = cached_samples; break;
    case SaveRoute::nested: label = "nested parameter reload "; expected = samples; break;
    case SaveRoute::pause_briefing: label = "pause to briefing "; expected = pause_briefing; break;
    case SaveRoute::menu: label = "main menu load "; expected = menu_samples; break;
    case SaveRoute::queued: label = "queued main menu load "; expected = menu_samples; break;
    case SaveRoute::menu_briefing: label = "menu to briefing "; expected = menu_briefing; break;
    case SaveRoute::briefing_game: label = "briefing to game "; expected = briefing_game; break;
    case SaveRoute::briefing_briefing: label = "briefing to briefing "; expected = briefing_briefing; break;
    case SaveRoute::campaign_game: label = "campaign to game "; expected = campaign_game; break;
    case SaveRoute::campaign_briefing: label = "campaign to briefing "; expected = campaign_briefing; break;
    }
    if (warnings) {
        if (route == SaveRoute::briefing_briefing) expected = briefing_warning;
        label = "warning " + label;
        suite.report(label + "dialogs", messages && dialogs == 2 && !m.u32(0x4c2b2c, 0));
    }
    if (route == SaveRoute::queued)
        suite.report(label + "empty request head", !result.unported && !m.u32(0x5e1dc0, 0));
    if (route == SaveRoute::cached) {
        bool matches = !result.unported;
        auto node = m.u32(0x4b9c1c + 4 * 252, 0);
        for (unsigned key : {15 * 192 + 61, 17 * 192 + 49, 27 * 192 + 53}) {
            if (!matches || !node) { matches = false; break; }
            matches = m.u32(node, 0) == key && m.u16(node + 4, 0) == 5 && m.u16(node + 6, 0) == 3 &&
                      m.u16(node + 8, 0) == 0 && m.u16(node + 10, 0) == (key == 15 * 192 + 61 ? 5 : 1) &&
                      m.u32(node + 12, 0) == 0x80010108;
            node = m.u32(node + 16, 0);
        }
        suite.report(label + "bucket 252", matches && !node);
    }
    if (to_briefing) suite.report(label + "handler", !result.unported && screen.in_briefing());
    else suite.report(label + "unit paths and script lists", !result.unported && lists && live_lists(m) == lists);
    unsigned step = 0;
    for (const auto& sample : expected) {
        if (step && !result.unported) result = screen.idle(now += to_briefing ? 62 : 80);
        if (result.unported) {
            suite.report(label + "dispatch", false);
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            break;
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned size) {
            for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b25a4, 4); add(0x4b6e84, 8); add(0x4b7704, 4); add(pause ? 0x4b76f4 : 0x4b6e98, 12);
        if (!pause) add(0x556984, 5);
        add(0x4b76bb, 1);
        if (pause) add(0x61a1e0, 4);
        add(0x4c2c24, 1);
        if (pause) add(0x5e1d97, 1);
        add(0x542530, 4); add(0x4b33c4, 4); add(0x4b2744, 16); add(0x4b271c, 12);
        add(0x5440dd, 1); add(0x5440e2, 4); add(0x50451c, 2);
        add(0x57a990, 0x4800); add(0x545610, 0x10e00); add(0x61a150, 112); add(0x5425b8, 0x1a5e);
        add(0x5440f8, 3084); add(0x4d5b78, 0x4800); add(0x4f1f28, 0x12000);
        if (moving) {
            add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b33b8, 4); add(0x5424b8, 4);
            for (unsigned id : {1, 2, 3, 4, 5, 6, 681}) {
                const auto t = 0x5044a0 + 124 * id;
                const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
                add(t, 38); add(t + 67, 10); add(u, 4); add(u + 12, 108);
            }
        }
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && clock == saved_clock && state == sample.state &&
                        screen.rng.state() == sample.rng && front == sample.front && back == sample.back;
        suite.report(label + "saved game " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << " rng "
                           << screen.rng.state() << " pages " << front << " " << back << std::dec << '\n';
        if (result.unported) break;
    }
    screen.choose_file = {};
    screen.read_game = {};
    screen.restore_clock = {};
    screen.file_message = {};
}

// check-save.py --campaign --side 1..3. Each CRC covers every byte
// of an original save at the port's allocation addresses.
struct CampaignSave {
    unsigned side, leader, length, crc;
};
constexpr CampaignSave campaign_saves[] = {
    {1, 17, 880325, 0xdb3c5a61},
    {2, 315, 881217, 0x7fc7907a},
    {3, 2, 879475, 0x2cd020d0},
};

void campaign_save_test(Suite& suite, MainMenu& screen, const CampaignSave& test) {
    auto& m = screen.memory;
    auto result = request_pause(screen, 1, test.leader);
    for (unsigned now : {160, 240, 320})
        if (!result.unported) result = screen.idle(now);
    const auto label = "F" + std::to_string(test.side + 1) + " pause save";
    const bool paused = !result.unported && m.u32(0x4b25a4, 0) == 0x4713e8 &&
                        m.u16(0x544192, 0) == test.leader && m.u32(0x4b6e98, 0) == test.side;
    suite.report(label + " leader and menu", paused);
    if (!paused) return;
    const auto stream = save_game(m, screen.minimap().pixels);
    suite.report(label + " bytes", stream.size() == test.length && crc32(stream) == test.crc);
    replay_save(suite, screen, stream, SaveRoute::pause, live_lists(m), false, test.side);
}

#include "short_header_checks.inc"

void moving_save_test(Suite& suite, MainMenu& screen, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(260 | (252 << 16));
    unsigned now = 0;
    const auto tick = [&] {
        if (!result.unported) result = screen.idle(now += 80);
    };
    const auto input = [&](unsigned msg, unsigned value) {
        if (!result.unported) result = screen.input(msg, value, [](unsigned) {});
    };
    tick();
    tick();
    for (const auto& [start, end] : {std::pair{191 | (234 << 16), 376 | (374 << 16)},
                                     std::pair{365 | (195 << 16), 365 | (195 << 16)}}) {
        if (!result.unported) result = screen.pointer(start);
        input(0x201, start);
        if (!result.unported) result = screen.pointer(end);
        input(0x202, end);
        tick();
    }
    for (unsigned i = 0; i < 4; ++i) tick();
    constexpr unsigned marker = 365 | (195 << 16), leader = 276 | (264 << 16);
    input(0x204, marker);
    input(0x205, marker);
    if (!result.unported) result = screen.pointer(leader);
    input(0x201, leader);
    input(0x202, leader);
    tick();
    input(0x100, 'Q');
    for (unsigned i = 0; i < 3; ++i) tick();
    if (result.unported || m.u32(0x4b25a4, 0) != 0x4713e8 || m.u32(0x542530, 0) != 9) {
        suite.report("moving group pause", false);
        suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
        return;
    }
    const auto lists = live_lists(m);
    // Paired with WW.EXE using check-save.py --campaign --moving --compare.
    const auto stream = save_game(m, screen.minimap().pixels);
    suite.report("moving group save", stream.size() == 890079 && crc32(stream) == 0x52180138);
    short_header_checks(suite, resources, exe, midi, stream, SaveRoute::moving);
    replay_save(suite, screen, stream, SaveRoute::moving, lists);
}

// 0x47ba54 saves the last frame of each sprite. Prepare three positions
// in bucket 252, leaving the live things at their original coordinates.
void cached_save_test(Suite& suite, MainMenu& screen, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    auto result = request_pause(screen, 1);
    for (unsigned now : {160, 240, 320}) if (!result.unported) result = screen.idle(now);
    auto& m = screen.memory;
    if (result.unported || m.u32(0x4b25a4, 0) != 0x4713e8) {
        suite.report("remembered sprite pause", false);
        return;
    }
    constexpr unsigned sprites[][3]{{656, 15, 61}, {657, 17, 49}, {658, 27, 53}};
    for (const auto& [id, x, y] : sprites) {
        const auto at = 0x5044a0 + 124 * id + 4;
        const auto old = m.u32(at, 0);
        m.w32(at, x | (y << 16), 0);
        screen.remember_image(id);
        m.w32(at, old, 0);
    }
    const auto stream = save_game(m, screen.minimap().pixels);
    // Paired guest allocation addresses from check-save.py --campaign --cache --compare.
    suite.report("remembered sprite save", stream.size() == 889727 && crc32(stream) == 0xa25fc2c2);
    short_header_checks(suite, resources, exe, midi, stream, SaveRoute::cached);
    replay_save(suite, screen, stream, SaveRoute::cached, live_lists(m));
}

// Same prepared payload as checks/ww1/check-save.py --campaign --nested.
// Only the writer sees the temporary storage. Loading must rebuild all
// twelve allocations in the game's own heap.
void nested_save_test(Suite& suite, MainMenu& screen, const Resources& resources, const ExeImage& exe, MidiIO& midi) {
    auto result = request_pause(screen, 1);
    for (unsigned now : {160, 240, 320}) if (!result.unported) result = screen.idle(now);
    auto m = screen.memory;
    if (result.unported || m.u32(0x4b25a4, 0) != 0x4713e8) {
        suite.report("nested parameter pause", false);
        return;
    }
    auto link = m.u32(0x5e0ae0, 0) + 8;
    for (unsigned n = 0; n < 3; ++n) link = m.u32(link, 0) + 8;
    if (m.u32(link, 0)) {
        suite.report("first trigger parameter count", false);
        return;
    }
    constexpr unsigned base = Heap::kBase + Heap::kSize;
    std::array<std::uint8_t, 192> blocks{};
    m.map(base, std::span<std::uint8_t>(blocks));
    const auto node = [&](unsigned slot, unsigned a, unsigned b, unsigned next = 0) {
        const auto p = base + 16 * slot;
        m.w32(p, a, 0);
        m.w32(p + 4, b, 0);
        m.w32(p + 8, next, 0);
        return p;
    };
    const auto inner = node(0, 27, 2);
    const auto tail = node(2, inner, 5, node(1, 19, 0));
    const auto point = node(4, node(3, 15 | (61 << 16), 0), 4, tail);
    const auto pair = node(6, node(5, 0x10203040, 0x50607080), 3, point);
    const auto numbers = node(8, 101, node(7, 102, 0));
    const auto child = node(9, numbers, 1, pair);
    m.w32(link, node(11, child, 5, node(10, 21, 2)), 0);
    const auto lists = live_lists(m);
    const auto stream = save_game(m, screen.minimap().pixels);
    m.w32(link, 0, 0);
    suite.report("nested parameter save", stream.size() == 889899 && crc32(stream) == 0xcd4b45d0);
    short_header_checks(suite, resources, exe, midi, stream, SaveRoute::nested);
    replay_save(suite, screen, stream, SaveRoute::nested, lists);
}

// Use the two WW.EXE allocation addresses from check-save.py --campaign
// --requests so the link at +26 is included in the file comparison.
std::vector<std::uint8_t> queued_save(MainMenu& screen) {
    auto memory = screen.memory;
    constexpr unsigned first = 0x34af330, second = 0x34af350;
    std::array<std::uint8_t, 62> nodes{};
    memory.map(first, std::span<std::uint8_t>(nodes));
    const auto request = [&](unsigned node, unsigned id, std::array<unsigned, 7> fields) {
        memory.w16(node, id, 0);
        for (unsigned i = 0; i < fields.size(); ++i) memory.w32(node + 2 + 4 * i, fields[i], 0);
    };
    request(first, 1, {24,57,36,59,0,8,second});
    request(second, 2, {22,58,39,62,1,8,0});
    const auto previous = memory.u32(0x5e1dc0, 0);
    memory.w32(0x5e1dc0, first, 0);
    auto bytes = save_game(memory, screen.minimap().pixels);
    memory.w32(0x5e1dc0, previous, 0);
    return bytes;
}

void load_game_test(Suite& suite, MainMenu& screen, const Resources& resources, const ExeImage& exe, MidiIO& midi,
                    const std::vector<std::uint8_t>* briefing, bool warnings) {
    auto result = request_pause(screen, 1);
    unsigned now = 80;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    if (result.unported) {
        suite.report("save fixture pause", false);
        return;
    }
    if (briefing) {
        replay_save(suite, screen, *briefing, SaveRoute::pause_briefing);
        return;
    }
    const auto lists = live_lists(screen.memory);
    const auto stream = save_game(screen.memory, screen.minimap().pixels);
    if (warnings) {
        replay_save(suite, screen, stream, SaveRoute::pause, lists, true);
        return;
    }
    const auto queued = queued_save(screen);
    suite.report("save two pending route requests", queued.size() == 889719 && crc32(queued) == 0x1cceb90f);
    short_header_checks(suite, resources, exe, midi, queued, SaveRoute::queued);
    replay_save(suite, screen, stream, SaveRoute::pause, lists);
    for (auto route : {SaveRoute::menu, SaveRoute::briefing_game, SaveRoute::campaign_game}) {
        MainMenu fresh(resources, exe, nullptr, &midi);
        replay_save(suite, fresh, stream, route, lists, true);
    }
    for (auto route : {SaveRoute::menu, SaveRoute::queued, SaveRoute::briefing_game, SaveRoute::campaign_game}) {
        MainMenu fresh(resources, exe, nullptr, &midi);
        replay_save(suite, fresh, route == SaveRoute::queued ? queued : stream, route, lists);
    }
}

struct GameOptionEvent {
    unsigned message, x, y, reads;
    std::vector<unsigned> writes;
    unsigned state, rng, front, back;
};
const GameOptionEvent game_events[] = {
#include "pause_game_refs.inc"
};

void pause_game_test(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80, tip = 7, reads = 0;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    m.w32(0x4b76b5, 0x01030201, 0);
    m.w16(0x4b76b9, 0x0100, 0);
    std::vector<unsigned> writes;
    screen.read_tips = [&] { ++reads; return tip; };
    screen.save_tips = [&](unsigned value) {
        tip = value;
        writes.insert(writes.end(), {0x4b1fe8, value});
        return true;
    };
    screen.write_setting = [&](std::string_view name, unsigned value) {
        constexpr std::string_view keys[] = {"Game Speed", "Opponent Difficulty", "Screen Scroll Speed",
                                             "Cinematic Subtitles", "Enemy Health Bars", "Full Screen Cinematics"};
        constexpr unsigned addresses[] = {0x4b1504, 0x4b1510, 0x4b1524, 0x4b1538, 0x4b154c, 0x4b1560};
        const auto i = writes.size() / 2;
        writes.insert(writes.end(), {i < std::size(keys) && name == keys[i] ? addresses[i] : 0, value});
    };
    unsigned step = 0;
    for (const auto& test : game_events) {
        const bool audio = test.message == 0x202 && test.x == 375 && test.y == 195 && step > 90;
        if (audio) m.w32(0x4b2600, 1, 0);
        reads = 0;
        writes.clear();
        const auto packed = test.x | (test.y << 16);
        if (!result.unported) result = screen.pointer(packed);
        if (!result.unported) result = test.message ? screen.input(test.message, packed, [](unsigned) {})
                                                   : screen.idle(now += 80);
        if (audio) m.w32(0x4b2600, 0, 0);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b25a4, 4); add(0x4b6e84, 4); add(0x4b76f4, 12); add(0x4b7708, 28); add(0x4b33c4, 4);
        add(0x5e1d96, 2); add(0x542530, 4); add(0x4b76b5, 6); add(0x4ba514, 4); add(0x4b26a0, 40);
        add(0x5e1da0, 4);
        auto node = m.u32(0x4b7700, 0);
        for (unsigned n = 0; node && n < 19; ++n) {
            add(node, 14);
            node = m.u32(node + 14, 0);
        }
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && !node && reads == test.reads && writes == test.writes &&
                        state == test.state && screen.rng.state() == test.rng && front == test.front && back == test.back;
        suite.report("pause game options " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << " rng "
                           << screen.rng.state() << " pages " << front << " " << back << std::dec << " reads " << reads << '\n';
        if (result.unported) break;
    }
    constexpr unsigned resume = 300 | (270 << 16);
    if (!result.unported) result = screen.pointer(resume);
    for (unsigned msg : {0x201, 0x202})
        if (!result.unported) result = screen.input(msg, resume, [](unsigned) {});
    constexpr unsigned t = 0x50451c, u = 0x4ea818;
    m.w8(u + 21, 1, 0);
    m.w16(u + 2, 2, 0);
    m.w8(t + 124 + 24, 3, 0);
    m.w8(t + 20, 2, 0);
    m.w8(t + 37, 1, 0);
    m.w8(t + 8, 0, 0);
    struct Move { unsigned x, y, key, state, front, back; };
    constexpr Move moves[] = {
#include "pause_game_resume_refs.inc"
    };
    for (const auto& move : moves) {
        if (!result.unported) result = screen.pointer(move.x | (move.y << 16));
        if (!result.unported && move.key) result = screen.input(0x100, move.key, [](unsigned) {});
        if (!result.unported) result = screen.idle(now += 80);
        std::vector<std::uint8_t> bytes;
        for (unsigned base : {0x5440e2, 0x4b272a, 0x4b76b5})
            for (unsigned i = 0; i < (base == 0x4b76b5 ? 6u : 4u); ++i) bytes.push_back(m.u8(base + i, 0));
        bytes.push_back(m.u8(t + 37, 0));
        bytes.push_back(m.u8(u + 21, 0));
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && state == move.state && front == move.front && back == move.back;
        suite.report("resume game options " + std::to_string(step++), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " pages " << front << " " << back << std::dec << '\n';
        if (result.unported) break;
    }
    screen.save_tips = {};
    screen.read_tips = {};
    screen.write_setting = {};
}

struct PauseGoalCase {
    unsigned side, mission, x, y;
    struct Sample { unsigned state, rng, front, back; };
    std::array<Sample, 10> samples;
};
constexpr PauseGoalCase pause_goals[] = {
#include "pause_goal_refs.inc"
};

void pause_goal_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_goals[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    constexpr unsigned goal = 300 | (230 << 16);
    if (!result.unported) result = screen.pointer(goal);
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (step == 2) {
            m.w8(0x4b342e, test.side, 0);
            m.w32(0x4b66e8, test.mission, 0);
        }
        if (!result.unported) {
            if (step < 2) result = screen.input(0x201 + step, goal, [](unsigned) {});
            else if (step == 5 || step == 6) {
                if (test.x) {
                    const auto packed = test.x | (test.y << 16);
                    if (step == 5) result = screen.pointer(packed);
                    if (!result.unported) result = screen.input(step == 5 ? 0x201 : 0x202, packed, [](unsigned) {});
                } else result = screen.input(0x100, step == 5 ? 32 : 13, [](unsigned) {});
            } else result = screen.idle(now += 80);
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b25a4, 4); add(0x4b6e84, 4); add(0x4b76f4, 12); add(0x4b7708, 28); add(0x4b7744, 4);
        add(0x4b33c4, 4); add(0x5e1d97, 1); add(0x542530, 4); add(0x4b264c, 1);
        const auto& expected = test.samples[step];
        const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
        const bool ok = !result.unported && expected.state == state && expected.rng == screen.rng.state() &&
                        expected.front == front && expected.back == back;
        suite.report("pause goal " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pages " << front << " " << back << std::dec << '\n';
        if (result.unported) return;
    }
}

struct PauseRestartCase {
    unsigned delay;
    struct Sample { unsigned state, rng, frame, minimap; };
    std::array<Sample, 4> samples;
};
constexpr PauseRestartCase pause_restarts[] = {
#include "pause_restart_refs.inc"
};

void pause_restart_test(Suite& suite, MainMenu& screen, unsigned variant, std::span<const std::uint8_t> levels) {
    const auto& test = pause_restarts[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, test.delay);
    unsigned now = 80 * test.delay;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    constexpr unsigned restart = 300 | (210 << 16), yes = 280 | (260 << 16);
    if (!result.unported) result = screen.pointer(restart);
    for (unsigned message : {0x201, 0x202})
        if (!result.unported) result = screen.input(message, restart, [](unsigned) {});
    if (!result.unported) result = screen.idle(now += 80);
    if (!result.unported) result = screen.pointer(yes);
    if (!result.unported) result = screen.idle(now += 80);
    m.w32(0x544124, 12345, 0);
    if (test.delay == 10) {
        m.w32(0x4b659a, 0x00010201, 0);
        m.w32(0x4b659a + 130, 0x01010201, 0);
    }
    if (!result.unported) result = screen.input(0x201, yes, [](unsigned) {});
    MainMenu::UnitTrace trace{};
    screen.unit_trace = &trace;
    if (!result.unported) result = screen.input(0x202, yes, [](unsigned) {});
    const bool reload = screen.restart_pending() && !screen.movie_pending();
    if (reload && !result.unported) result = screen.enter_game(levels, now, {}, {}, 0);
    screen.unit_trace = nullptr;
    const bool ready = reload && !screen.restart_pending() && result.value &&
                       trace.music_requests == std::vector<unsigned>{0xffffffff, 5};
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (step && !result.unported) result = screen.idle(now += 80);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b25a4, 4); add(0x4b6e84, 4); add(0x4b7704, 4); add(0x4b76f4, 12); add(0x4b7744, 4);
        add(0x4b2744, 4); add(0x4b274c, 2); add(0x4b2640, 2); add(0x4b60ee, 2); add(0x4b6168, 2);
        add(0x4b26ca, 2); add(0x4b3ae4, 4); add(0x4b2648, 4); add(0x4b6594, 140); add(0x542530, 4);
        add(0x5440e2, 4); add(0x544124, 16); add(0x4c2c24, 1); add(0x4c2d57, 1); add(0x4b2638, 4);
        add(0x4d5b78, 0x4800); add(0x4f1f28, 0x12000);
        const auto& expected = test.samples[step];
        const auto state = crc32(bytes), frame = crc32(screen.front().pixels), map = crc32(screen.minimap().pixels);
        const bool ok = !result.unported && ready && !m.u32(0x4b7700, 0) && expected.state == state &&
                        expected.rng == screen.rng.state() && expected.frame == frame && expected.minimap == map;
        suite.report("pause restart " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " frame " << frame << " minimap " << map
                           << " ready " << ready << std::dec << '\n';
    }
}

struct PauseReturnCase {
    unsigned delay;
    std::array<PauseMenuCase::Sample, 4> samples;
};
constexpr PauseReturnCase pause_returns[] = {
#include "pause_return_refs.inc"
};

void pause_return_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_returns[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, test.delay);
    unsigned now = 80 * test.delay;
    for (unsigned i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    constexpr unsigned leave = 300 | (250 << 16), yes = 280 | (260 << 16);
    if (!result.unported) result = screen.pointer(leave);
    for (unsigned message : {0x201, 0x202})
        if (!result.unported) result = screen.input(message, leave, [](unsigned) {});
    if (!result.unported) result = screen.idle(now += 80);
    if (!result.unported) result = screen.pointer(yes);
    if (!result.unported) result = screen.idle(now += 80);
    if (!result.unported) result = screen.input(0x201, yes, [](unsigned) {});
    MainMenu::UnitTrace trace{};
    screen.unit_trace = &trace;
    if (!result.unported) result = screen.input(0x202, yes, [](unsigned) {});
    screen.unit_trace = nullptr;
    constexpr unsigned elapsed[] = {0, 20, 60, 100};
    const bool music = trace.music_requests == std::vector<unsigned>{0xffffffff, 1, 0xffffffff, 10};
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (step && !result.unported) result = screen.idle(now + elapsed[step]);
        auto bytes = confirmation_bytes(m);
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b7704, 4); add(0x4b6e98, 13); add(0x4b2744, 4); add(0x4b274c, 2);
        add(0x4b60ee, 2); add(0x4b6168, 2); add(0x4b26ca, 2); add(0x4b3ae4, 4);
        add(0x4b271c, 12); add(0x544016, 90); add(0x4c2c24, 1); add(0x4c2d57, 1);
        add(0x5e1dc0, 4); add(0x5425b8, 0x1a5e); add(0x5e0ae0, 200);
        const auto offset = bytes.size();
        add(0x580a80, 13 * 0x7628);
        const auto ai = crc32(std::span(bytes).subspan(offset));
        bytes.resize(offset);
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(ai >> shift);
        const auto& expected = test.samples[step];
        const auto state = crc32(bytes), frame = crc32(screen.front().pixels), palette = crc32(screen.palette().entries());
        const bool ok = !result.unported && music && !m.u32(0x4b7700, 0) && expected.state == state &&
                        expected.rng == screen.rng.state() && expected.frame == frame && expected.palette == palette;
        suite.report("return to menu " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " frame " << frame << " palette " << palette
                           << " music " << music << std::dec << '\n';
    }
}

struct PauseQuitCase {
    unsigned x, y, front, back;
    std::array<PauseConfirmCase::Sample, 3> samples;
};
constexpr PauseQuitCase pause_quits[] = {
#include "pause_quit_refs.inc"
};

void pause_quit_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_quits[variant];
    auto& m = screen.memory;
    unsigned posts = 0, front = 0, back = 0;
    screen.post_close = [&] {
        ++posts;
        front = crc32(screen.front().pixels);
        back = crc32(screen.back().pixels);
    };
    auto result = request_pause(screen, 1);
    for (unsigned now : {160, 240, 320})
        if (!result.unported) result = screen.idle(now);
    constexpr unsigned quit = 300 | (290 << 16);
    const unsigned yes = test.x | (test.y << 16);
    if (!result.unported) result = screen.pointer(quit);
    for (unsigned message : {0x201, 0x202})
        if (!result.unported) result = screen.input(message, quit, [](unsigned) {});
    if (!result.unported) result = screen.idle(400);
    if (!result.unported) result = screen.pointer(yes);
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (!result.unported) {
            if (!step) result = screen.idle(480);
            else result = screen.input(0x200 + step, yes, [](unsigned) {});
        }
        auto bytes = confirmation_bytes(m);
        bytes.push_back(m.u8(0x4c2c24, 0));
        bytes.push_back(m.u8(0x4c2dae, 0));
        for (unsigned i = 0; i < 4; ++i) bytes.push_back(m.u8(0x4c2c1c + i, 0));
        const auto& expected = test.samples[step];
        const auto state = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool posted = step == 2 ? posts == 1 && front == test.front && back == test.back : posts == 0;
        const bool ok = !result.unported && posted && expected.state == state && expected.frame == frame &&
                        expected.rng == screen.rng.state();
        suite.report("pause quit " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " frame " << frame << " posts " << posts << " pages " << front << " " << back
                           << std::dec << '\n';
    }
    screen.post_close = {};
}

void pause_confirmation_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_confirmations[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, 1);
    unsigned now = 80;
    for (int i = 0; i < 3 && !result.unported; ++i) result = screen.idle(now += 80);
    const unsigned points[][2] = {{300, test.y}, {265, 250}, {297, 270}, {298, 270},
                                  {349, 250}, {350, 250}, {374, 270}};
    for (unsigned step = 0; step < test.samples.size() && !result.unported; ++step) {
        if (step < 2 || step == 9 || step == 10) {
            const unsigned x = step < 2 ? 300 : step == 10 && test.action == 16 ? 375 : 374;
            const unsigned packed = x | ((step < 2 ? test.y : 270) << 16);
            if (step == 0 || step == 10) result = screen.pointer(packed);
            if (!result.unported)
                result = screen.input(step == 0 || step == 9 ? 0x201 : 0x202, packed, [](unsigned) {});
        } else {
            if (step <= 8) {
                const auto& point = points[step - 2];
                result = screen.pointer(point[0] | (point[1] << 16));
            }
            if (!result.unported) result = screen.idle(now += 80);
        }
        auto bytes = confirmation_bytes(m);
        const auto& expected = test.samples[step];
        const auto state = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = !result.unported && expected.state == state && expected.rng == screen.rng.state() &&
                        expected.frame == frame;
        suite.report("pause confirmation " + std::to_string(test.action) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " frame " << frame << std::dec << '\n';
    }
}

void pause_menu_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_menus[variant];
    auto& m = screen.memory;
    auto result = request_pause(screen, test.delay);
    MainMenu::UnitTrace trace{};
    screen.unit_trace = &trace;
    if (!result.unported) result = screen.idle(80 * (test.delay + 1));
    screen.unit_trace = nullptr;
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    const auto snapshot = [&] {
        bytes.clear();
        add(0x4b25a4, 4); add(0x4b2638, 4); add(0x4b6e84, 8); add(0x4b76f4, 12);
        add(0x4b7708, 4); add(0x4b7724, 16); add(0x5e1d78, 8); add(0x5e1d97, 1);
        add(0x4b265e, 1); add(0x4b264c, 1); add(0x542530, 4); add(0x4b33ac, 4);
        add(0x4c2c1c, 4); add(0x4b2744, 4); add(0x50451c, 124);
    };
    snapshot();
    auto node = m.u32(0x4b7700, 0);
    for (unsigned i = 0; node && i < 9; ++i) {
        add(node, 14);
        node = m.u32(node + 14, 0);
    }
    const auto state = crc32(bytes), first = crc32(trace.first_pause_frame), second = crc32(screen.front().pixels);
    const bool ok = !result.unported && !node && state == test.state && screen.rng.state() == test.rng &&
                    first == test.first && second == test.second;
    suite.report("pause menu variant " + std::to_string(variant), ok);
    if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                       << " rng " << screen.rng.state() << " flips " << first << " " << second << std::dec << '\n';
    unsigned now = 80 * (test.delay + 1);
    for (unsigned step = 0; step < test.resume.size() && !result.unported; ++step) {
        if (test.x && (step == 2 || step == 4)) {
            const unsigned packed = (step == 4 && test.cancel ? 465 : test.x) | (test.y << 16);
            result = screen.pointer(packed);
            screen.unit_trace = &trace;
            if (!result.unported) result = screen.input(step == 2 ? 0x201 : 0x202, packed, [](unsigned) {});
            screen.unit_trace = nullptr;
        } else if (step == 4) {
            result = screen.input(0x100, 0x1b, [](unsigned) {});
        } else {
            if (!test.x && step == 3) result = screen.pointer(120 | (240 << 16));
            if (!result.unported) result = screen.idle(now += 80);
        }
        snapshot();
        add(0x4b7704, 4); add(0x4b7744, 4); add(0x4b33c4, 4); add(0x4b770c, 24);
        const auto& expected = test.resume[step];
        const auto actual = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool match = !result.unported && expected.state == actual && expected.rng == screen.rng.state() &&
                           expected.frame == pixels && expected.palette == crc32(screen.palette().entries()) &&
                           trace.palette_request == (step < 4 ? 0 : test.palette_request) &&
                           bool(m.u32(0x4b7700, 0)) == (step < 4 || test.cancel);
        suite.report("pause and resume " + std::to_string(variant) + " step " + std::to_string(step), match);
        if (!match) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                              << " rng " << screen.rng.state() << " frame " << pixels << std::dec << '\n';
    }
}

struct PauseOrderCase {
    unsigned group, marked, actor;
    DismissCase::Sample sample;
};
constexpr PauseOrderCase pause_orders[] = {
#include "pause_order_refs.inc"
};

void pause_order_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pause_orders[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    constexpr unsigned t = 0x50451c, t4 = 0x5044a0 + 124 * 4;
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(t + 16, m.u8(t + 16, 0) | 1, 0);
    if (test.group) {
        m.w16(t + 69, 4, 0);
        m.w16(t4 + 67, 1, 0);
        if (test.group == 2) m.w8(t4 + 1, 1, 0);
        m.w8(t4 + 16, m.u8(t4 + 16, 0) | (test.marked ? 5 : 1), 0);
    }
    if (!result.unported) result = screen.idle(80);
    MainMenu::UnitTrace trace{};
    screen.unit_trace = &trace;
    check_unit_command(suite, screen, result, 'Q', {&test.sample, 1}, "pause order ", variant);
    screen.unit_trace = nullptr;
    suite.report("pause actor " + std::to_string(variant), trace.pause_actor == test.actor);
}

struct WorkerCase {
    unsigned other, actor, enabled, state;
    std::array<DismissCase::Sample, 4> samples;
};
constexpr WorkerCase worker_cases[] = {
#include "worker_refs.inc"
};

void worker_command_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = worker_cases[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    constexpr unsigned t = 0x5044a0 + 124 * 2, t4 = 0x5044a0 + 124 * 4;
    m.w16(0x4b2640, 2, 0);
    m.w16(0x4b274c, 2, 0);
    m.w8(0x544138, test.enabled, 0);
    m.w8(t + 37, 7, 0);
    m.w8(t + 16, m.u8(t + 16, 0) | (test.actor == 2 ? 5 : 1), 0);
    if (test.other) {
        m.w16(t + 69, 4, 0);
        m.w16(t4 + 67, 2, 0);
        m.w8(t4, test.other, 0);
        m.w8(t4 + 37, 7, 0);
        m.w8(t4 + 16, m.u8(t4 + 16, 0) | (test.actor == 4 ? 5 : 1), 0);
    }
    if (test.state) m.w8(0x4ea7a0 + 120 * 23 + 21, test.state, 0);
    check_unit_command(suite, screen, result, 'W', test.samples, "worker command ", variant);
}

void employment_test(Suite& suite, MainMenu& screen, unsigned variant, bool hire) {
    const auto group = hire ? hires[variant].group : dismissals[variant].group;
    const auto initial = hire ? hires[variant].state : dismissals[variant].state;
    const auto& samples = hire ? hires[variant].samples : dismissals[variant].samples;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    constexpr unsigned t = 0x50451c, t4 = 0x5044a0 + 124 * 4;
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    if (group) {
        m.w16(t + 69, 4, 0);
        m.w16(t4 + 67, 1, 0);
    }
    const bool inn = hire && hires[variant].capacity;
    const bool special = hire && hires[variant].subtype;
    if (special) m.w32(0x54412c, hires[variant].secondary, 0);
    if (inn) {
        const auto& test = hires[variant];
        m.w32(0x544124, test.funds, 0);
        screen.place_foundation(0, 24, 57, 1);
        if (test.obstacle) screen.place_foundation(0, 24, 61, test.obstacle);
        m.w8(0x544136, test.capacity, 0);
        m.w8(t + 37, 7, 0);
        m.w8(t + 16, (m.u8(t + 16, 0) | 37) & 127, 0);
    } else if (hire) {
        const auto& test = hires[variant];
        m.w32(0x544124, test.funds, 0);
        for (unsigned id : {1u, 4u}) {
            if (id == 4 && !group) break;
            const auto addr = 0x5044a0 + 124 * id;
            screen.transfer_unit(id, 1, test.owner);
            m.w8(addr + 24, test.owner, 0);
            m.w8(addr + 37, 7, 0);
            m.w8(addr + 16, m.u8(addr + 16, 0) | 5, 0);
        }
    } else {
        m.w8(t + 16, (m.u8(t + 16, 0) & 127) | 1, 0);
        if (group) {
            m.w8(t4 + 16, m.u8(t4 + 16, 0) | 1, 0);
            if (group == 1) m.w8(t4 + 16, m.u8(t4 + 16, 0) & 127, 0);
        }
    }
    if (special) {
        const auto& candidate = hires[variant];
        const auto value = candidate.threshold;
        m.w8(t, candidate.subtype, 0);
        if (inn) {
            switch (candidate.subtype) {
            case 53: m.w16(0x544130, value, 0); break;
            case 58:
                m.w16(0x544192, 2, 0);
                m.w8(0x544151, value, 0);
                break;
            case 62:
                m.w32(0x544128, value, 0);
                m.w8(0x544139, 1, 0);
                break;
            default:
                m.w16(0x544190, value, 0);
                m.w16(0x54418e, 25, 0);
            }
        }
    }
    if (initial) m.w8(0x4ea818 + 21, initial, 0);
    if (hire && !inn) {
        suite.report("hire row " + std::to_string(variant), build_command_row(m));
        m.w16(0x4b60ee, 2, 0);
    }
    check_unit_command(suite, screen, result, hire ? 'H' : 'S', samples,
                       hire ? "hire " : "dismiss ", variant, inn, special);
}

struct Withdrawal {
    unsigned owner, funds, hp, group, delivery;
    struct Sample { unsigned state, minimap, rng, pixels; };
    std::array<Sample, 87> samples;
};
constexpr Withdrawal withdrawals[] = {
#include "withdraw_refs.inc"
};

void withdraw_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = withdrawals[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w8(0x50451c, 14, 0);
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w32(0x544124 + 257 * (test.owner - 1), test.funds, 0);
    if (test.group) {
        m.w16(0x50451c + 69, 4, 0);
        m.w16(0x5044a0 + 124 * 4 + 67, 1, 0);
        m.w8(0x5044a0 + 124 * 4, 14, 0);
    }
    screen.place_foundation(0, 24, 57, test.owner);
    m.w16(0x503f28 + 7 * 5 + 2, test.hp, 0);
    if (test.delivery == 2) {
        screen.place_foundation(0, 28, 55, 1);
        m.w16(0x503f28 + 7 * 6 + 2, 1000, 0);
    }
    unsigned timer = 0;
    for (unsigned i = 0; i < 2 && !result.unported; ++i) result = screen.idle(80 * ++timer);
    for (unsigned step = 0; step < (test.delivery ? 87u : 9u); ++step) {
        const bool key = step == 0 || step == 3 || step == 6;
        if (!result.unported) {
            if (!key) result = screen.idle(80 * ++timer);
            else result = screen.input(0x100, step == 6 && test.delivery ? 'N' : 'T', [](unsigned) {});
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        constexpr unsigned u4 = 0x4ea7a0 + 120 * 25;
        add(0x5044a0 + 124 * 4, 124); add(u4, 4); add(u4 + 12, 108);
        add(0x50451c, 124); add(0x4ea818, 4); add(0x4ea824, 108);
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12);
        add(0x4b2640, 2); add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b2659, 5);
        add(0x4b33b8, 4); add(0x5424b8, 4); add(0x4da378, 368);
        add(0x544124, 8); add(0x544124 + 257, 8); add(0x4b271c, 12);
        add(0x544016, 90); add(0x4b3ae4, 4); add(0x5425b8, 9 * 32);
        for (unsigned unit : {0x4ea818u, u4})
            for (unsigned offset : {22, 24}) add(0x5044a0 + 124 * m.u16(unit + offset, 0), 124);
        const auto [state, minimap, rng, pixels] = test.samples[step];
        const auto actual = crc32(bytes), frame = !key ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == actual && frame == pixels &&
                        rng == screen.rng.state() && minimap == crc32(screen.minimap().pixels);
        suite.report("withdraw " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct RepairCase {
    unsigned kind, sub, hp, funds, end, owner;
    struct Sample { unsigned state, minimap, rng, pixels; };
    std::array<Sample, 340> samples;
};
constexpr RepairCase repairs[] = {
#include "repair_refs.inc"
};

void repair_test(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = repairs[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w8(0x50451c, 14, 0);
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w32(0x544124, test.funds, 0);
    for (unsigned i = 1; i <= 2 && !result.unported; ++i) result = screen.idle(80 * i);
    if (test.kind == 3) {
        screen.place_vehicle_command(test.sub, 10588);
        m.w8(0x4e9828 + 21, test.hp, 0);
    } else if (test.kind == 1) {
        screen.place_foundation(test.sub, 28, 55, test.owner);
        m.w16(0x503f28 + 7 * 5 + 2, test.hp, 0);
    }
    const auto send = [&](unsigned message, unsigned param) {
        if (!result.unported) result = screen.input(message, param, [](unsigned) {});
    };
    for (unsigned step = 1; step <= test.end; ++step) {
        if (step == 1) send(0x100, 'R');
        else if (step == 3) {
            constexpr unsigned point = 396 | (204 << 16);
            if (!result.unported) result = screen.pointer(point);
            send(0x201, point);
            send(0x202, point);
        } else if (!result.unported) result = screen.idle(80 * (step == 2 ? 3 : step));
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x50451c, 124); add(0x4ea818, 4); add(0x4ea824, 108); add(0x5044a0 + 124 * 671, 124);
        add(0x4e9828, 4); add(0x4e9834, 28); add(0x503f28 + 7 * 5, 7);
        add(0x4b60ec, 6); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2640, 2);
        add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b2659, 5); add(0x4b33b8, 4);
        add(0x5424b8, 4); add(0x4da378, 368); add(0x544124, 24); add(0x5441e1, 4);
        add(0x4b3ae4, 4); add(0x5425b8, 9 * 32); add(0x57a990, 0x4800);
        for (unsigned player = 0; player < 3; ++player) add(0x5441a1 + 257 * player, 4);
        for (unsigned id = 0; id <= 671; ++id) add(0x5044db + 124 * id, 4);
        const auto [state, minimap, rng, pixels] = test.samples[step - 1];
        const auto actual = crc32(bytes), frame = step == 1 || step == 3 ? 0 : crc32(screen.front().pixels);
        const bool ok = !result.unported && state == actual && frame == pixels &&
                        rng == screen.rng.state() && minimap == crc32(screen.minimap().pixels);
        suite.report("repair " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct SpellKey {
    unsigned race, mana, key, point;
    struct Sample { unsigned state, pixels; };
    std::array<Sample, 9> samples;
};
constexpr SpellKey spell_keys[] = {
#include "spell_key_refs.inc"
};

void spell_key(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = spell_keys[variant];
    auto& m = screen.memory;
    constexpr unsigned u = 0x4ea818;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(u + 39, 255, 0);
    m.w8(0x50451c, 21 + 10 * test.race, 0);
    m.w8(0x544122, test.race, 0);
    m.w8(u + 18, test.mana, 0);
    const auto send = [&](unsigned message, unsigned param) {
        if (!result.unported) result = screen.input(message, param, [](unsigned) {});
    };
    send(0x100, 'C');
    unsigned timer = 0;
    for (unsigned step = 0; step < test.samples.size(); ++step) {
        if (step == 1) send(0x100, test.key);
        else if (step == 3) {
            if (test.point && !result.unported) {
                result = screen.pointer(test.point);
                send(0x201, test.point);
                send(0x202, test.point);
            }
        } else if (!result.unported) result = screen.idle(80 * ++timer);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2640, 2);
        add(0x4b274c, 2); add(0x4b264c, 1); add(0x4b2659, 5); add(0x4b33b8, 4);
        add(0x5424b8, 4); add(0x4b271c, 12); add(0x4da378, 368); add(0x50451c, 124);
        add(u, 4); add(u + 12, 108); add(0x4b3ae4, 4); add(0x5425b8, 16 * 16);
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(screen.rng.state() >> shift);
        const auto [state, pixels] = test.samples[step];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && state == actual && frame == pixels;
        suite.report("spell key " + std::to_string(variant) + " step " + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
}

struct BuildKeys {
    unsigned race, sub, funds, key;
    struct Sample { unsigned command, mode, state, pixels; };
    std::array<Sample, 5> samples;
};
constexpr BuildKeys build_cases[] = {
#include "build_command_refs.inc"
};

#include "build_preview_checks.inc"
#include "preview_key_checks.inc"
#include "portrait_camera_checks.inc"
#include "escape_pause_checks.inc"
#include "setting_key_checks.inc"
#include "player_mode_key_checks.inc"
#include "help_checks.inc"
#include "activity_panel_checks.inc"

void level10_builder(Suite& suite, MainMenu& screen) {
    static constexpr unsigned refs[][2] = {
#include "level10_builder.inc"
    };
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    const auto send = [&](unsigned message, unsigned param) {
        if (!result.unported) result = screen.input(message, param, [](unsigned) {});
    };
    for (unsigned timer = 1; timer < std::size(refs); ++timer) {
        if (timer == 3 || timer == 7 || timer == 9) {
            const unsigned pt = timer == 3 ? 420 | (108 << 16) : 444 | (348 << 16);
            if (!result.unported) result = screen.pointer(pt);
            if (timer != 7) {
                send(0x201, pt);
                send(0x202, pt);
            }
        }
        if (timer == 4 || timer == 3050) send(0x100, 'B');
        if (timer == 5 || timer == 3051) send(0x100, 'G');
        if (timer == 6) send(0x100, 'C');
        if (!result.unported) result = screen.idle(80 * timer);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x4b2640, 2);
        add(0x4b60ec, 4);
        add(0x4b6104, 4);
        add(0x544124, 24);
        add(0x4ea7a0 + 120 * 92 + 12, 28);
        add(0x5044a0 + 124 * 197, 41);
        add(0x5044a0 + 124 * 167, 41);
        add(0x544188, 4);
        add(0x544072, 2);
        add(0x4c2db0, 16);
        for (unsigned y = 11; y <= 16; ++y) add(0x4f1f28 + 2 * (192 * y + 43), 8);
        const auto ai = 0x587b0a + 5 * 0x7628;
        add(ai, 8);
        add(ai + 74, 66);
        add(0x544124 + 4 * 257, 24);
        add(0x544188 + 4 * 257, 4);
        bytes.push_back(m.u32(0x5e0ae0, 0) != 0);
        const auto [state, pixels] = refs[timer - 1];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report("level 10 builder timer " + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) return;
    }
    // After the normal replay only, make two candidates match condition 6.
    for (unsigned id : {4u, 3u}) {
        const auto flags = 0x5044a0 + 124 * id + 16;
        m.w8(flags, m.u8(flags, 0) | 32, 0);
    }
    result = screen.evaluate_triggers();
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned address, unsigned count) {
        for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
    };
    add(0x5e0ae0, 4);
    add(0x5044a0 + 124 * 4 + 4, 4);
    bool complete = !result.unported;
    for (unsigned id : {21, 20, 14, 15, 16, 22, 13, 17, 11, 12, 23, 18, 19}) {
        const auto t = 0x5044a0 + 124 * id;
        const auto head = m.u32(t + 45, 0);
        if (!complete || !head || !m.u32(head, 0) || !m.u32(head + 8, 0)) {
            complete = false;
            break;
        }
        add(t + 16, 2);
        add(t + 41, 4);
        add(m.u32(head, 0), 4);
        add(head + 4, 4);
        add(m.u32(head + 8, 0), 12);
    }
    suite.report("level 10 condition 6 deferred positions", complete && crc32(bytes) == refs[std::size(refs)-1][0]);
}

// Level 17 and 28 use the dispatcher directly. In the remaining cases the unit
// update consumes the order. Each row in the references covers one timer.
constexpr unsigned order_campaigns[][2] = {
    {2,2}, {2,2}, {3,6}, {3,6},
    {0,2}, {0,5}, {1,1}, {1,3}, {1,3}, {3,4}, {0,6}, {1,5}, {1,0}, {2,0},
    {1,5}, {1,5}, {1,5}
};

void script_order(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr unsigned direct[][13] = {
#include "immediate_move_refs.inc"
    };
    constexpr unsigned deferred[][13] = {
#include "deferred_order_refs.inc"
    };
    static_assert(std::size(direct) == 20 && std::size(deferred) == 65);
    static_assert(5*std::size(order_campaigns) == std::size(direct) + std::size(deferred));
    const bool immediate = variant < 4;
    const unsigned test = immediate ? variant : variant - 4;
    const auto refs = immediate ? std::span<const unsigned[13]>(direct) : std::span<const unsigned[13]>(deferred);
    const bool level13 = test == 7 || test >= 10;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    if (variant < 2) {
        for (unsigned i = 29; i < 31 + test; ++i) m.w8(0x5044a0 + 124*i + 24, 1, 0);
    } else if (immediate) {
        constexpr unsigned ids[]{10,11,13,14,16,17,18,19,20};
        for (unsigned i = 0; i < 8 + (test & 1); ++i) m.w8(0x5044a0 + 124*ids[i], 51, 0);
    } else if (test == 0) {
        m.w16(0x503f2a + 7*17, 399, 0);
        m.w16(0x4ea7a0 + 120*25 + 2, 703, 0);
    } else if (test == 1 || test == 6) {
        const auto args = m.u32(m.u32(0x5e0ae0, 0) + 8, 0);
        const auto first = m.u32(args + 8, 0);
        const auto last = m.u32(first + 8, 0);
        if (test == 1) m.w32(args, 4, 0);
        m.w32(m.u32(first, 0), test == 1 ? 26 | (188 << 16) : 173 | (183 << 16), 0);
        m.w32(m.u32(last, 0), test == 1 ? 29 | (190 << 16) : 176 | (185 << 16), 0);
    } else if (test == 3 || test == 4) {
        const auto flags = 0x5044b0 + 124*(test == 3 ? 8 : 132);
        m.w8(flags, m.u8(flags, 0) | 32, 0);
    } else if (level13) {
        constexpr unsigned flags = 0x4ea7a0 + 120*33 + 36;
        m.w8(flags, m.u8(flags, 0) | 8, 0);
        if (test == 10) m.w8(0x54499c, m.u8(0x54499c, 0) | 4, 0);
        if (test == 11 || test == 12) {
            constexpr unsigned ai = 9 * 0x7628;
            m.w8(0x587b09 + ai, 1, 0);
            m.w8(0x58806f + ai, 1, 0);
            m.w32(0x588074 + ai + 4, 26923, 0);
            if (test == 12) m.w32(0x587b13 + ai + 4, 26924, 0);
        }
    } else if (test == 9) {
        m.w32(0x544124, m.u32(0x544124, 0) + 1, 0);
    }
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    auto* saved = screen.unit_trace;
    screen.unit_trace = &trace;
    const std::string label = immediate ? "immediate move " : "deferred order ";
    for (const auto& [index, timer, id, slot, calls, actor, x, y, mode, expected, seed, maps, pixels] : refs) {
        if (index != test) continue;
        const auto t = 0x5044a0u + 124*id, u = 0x4ea7a0u + 120*slot;
        const auto second = 0x5044a0u + 124*(test < 2 ? 50 : 117);
        if (!result.unported) result = screen.idle(80 * timer);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned at, unsigned count) {
            for (unsigned i = 0; i < count; ++i) bytes.push_back(m.u8(at+i, 0));
        };
        append(t, 45);
        append(t+67, 8);
        append(u, 4);
        append(u+12, 28);
        append(u+84, 5);
        append(u+97, 8);
        if (immediate) append(second, 45);
        append(0x4b2640, 2);
        append(0x4b2704, 4);
        if (!immediate) {
            append(0x4b3ae4, 4);
            append(0x542530, 4);
        }
        if (level13) {
            for (auto i : {8, 9}) append(0x5441a5 + 257*i, 60);
            append(0x587b0a + 0x7628*9, 8);
            constexpr unsigned responders[][2] = {
                {15,46}, {34,65}, {36,67}, {38,69}, {39,70}, {40,71}, {41,72},
                {42,73}, {44,75}, {45,76}, {46,77}, {47,78}, {48,79}, {51,82}
            };
            for (const auto& [member, index] : responders) {
                const auto a = 0x5044a0 + 124*member, b = 0x4ea7a0 + 120*index;
                append(a+16, 11);
                append(a+59, 8);
                append(b+2, 2);
                append(b+21, 1);
                append(b+35, 4);
                append(b+84, 4);
                append(b+97, 8);
            }
        }
        const std::array<unsigned, 7> links = immediate ?
            std::array{0x5e0ae0u, t+45, t+81, second+45, second+81, u+4, u+8} :
            std::array{0x5e0ae0u, 0x5e0ae4u, 0x5e0ae8u, t+45, t+81, u+4, u+8};
        for (auto link : links)
            bytes.push_back(m.u32(link, 0) != 0);
        const auto state = crc32(bytes);
        bytes.clear();
        append(kPassMaps, kPassMapsSize);
        const auto pass = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected && seed == screen.rng.state() &&
            maps == pass && pixels == frame && trace.script_moves == std::array<unsigned, 5>{calls, actor, x, y, mode};
        suite.report(label + std::to_string(test) + " timer " + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " calls " << trace.script_moves[0]
            << " actor " << trace.script_moves[1] << " state " << state << " rng " << screen.rng.state()
            << " map " << pass << " pixels " << frame << std::dec << '\n';
        if (result.unported) break;
    }
    screen.unit_trace = saved;
}

void structure_trigger(Suite& suite, MainMenu& screen, unsigned variant) {
    constexpr unsigned refs[][13] = {
#include "structure_trigger_refs.inc"
    };
    static_assert(std::size(refs) == 8*3);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    constexpr unsigned house = 0x503f2a + 7*4, kind5 = 0x5044a0 + 124*142 + 25;
    constexpr unsigned goal = 0x4ea7a0 + 120*16 + 2, first = 0x4ea7a0 + 2;
    MainMenu::UnitTrace trace;
    trace.checkpoint = 0;
    auto* saved = screen.unit_trace;
    screen.unit_trace = &trace;
    for (const auto& [test, timer, hp, value, sought, early, calls, target, xy, slots, state, seed, pixels] : refs) {
        if (test != variant) continue;
        if (timer == 1) {
            m.w16(house, hp, 0);
            m.w16(kind5, value, 0);
            m.w16(goal, sought, 0);
            m.w16(first, early, 0);
        }
        if (!result.unported) result = screen.idle(80 * timer);
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned at, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at+i, 0));
        };
        for (auto at : {house, kind5, goal, first}) append(at, 2);
        constexpr unsigned group[][2] = {{263,4}, {262,1}, {302,5}, {300,3}, {295,2}, {303,6}};
        for (auto [id, slot] : group) {
            const auto t = 0x5044a0 + 124*id, u = 0x4ea7a0 + 120*slot;
            append(t, 45);
            append(u, 4);
            append(u+12, 28);
        }
        const auto live = unsigned(m.u32(0x5e0ae0, 0) != 0) + 2u*(m.u32(0x5e0ae4, 0) != 0);
        const auto data = crc32(bytes), frame = crc32(screen.front().pixels);
        const bool ok = !result.unported && live == slots && data == state && frame == pixels &&
            screen.rng.state() == seed && trace.damage_selector == std::array<unsigned, 3>{calls, target, xy};
        suite.report("level 15 structure trigger " + std::to_string(test) + " timer " + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " slots " << live
            << " calls " << trace.damage_selector[0] << " target " << trace.damage_selector[1]
            << " point " << trace.damage_selector[2] << " state " << data << " rng " << screen.rng.state()
            << " pixels " << frame << std::dec << '\n';
        if (result.unported) break;
    }
    screen.unit_trace = saved;
}

void level15_builder(Suite& suite, MainMenu& screen, bool economy, bool delayed) {
    static constexpr unsigned direct[][2] = {
#include "level15_builder.inc"
    };
    static constexpr unsigned vehicle[][2] = {
#include "level15_vehicle.inc"
    };
    const auto refs = economy ? std::span<const unsigned[2]>(vehicle) : std::span<const unsigned[2]>(direct);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(156 | (132 << 16));
    const auto send = [&](unsigned message, unsigned param) {
        if (!result.unported) result = screen.input(message, param, [](unsigned) {});
    };
    const auto point = [](unsigned x, unsigned y) {
        return (24 * (x - 54) + 12) | ((24 * (y - 88) + 12) << 16);
    };
    const auto move = [&](unsigned pt) {
        if (!result.unported) result = screen.pointer(pt);
    };
    const auto click = [&](unsigned pt) {
        send(0x201, pt);
        send(0x202, pt);
    };
    for (unsigned timer = 1; timer <= refs.size(); ++timer) {
        if (timer == 3) {
            move(point(66, 99));
            click(point(66, 99));
        }
        if (timer == 4) send(0x100, 'B');
        if (timer == 5) send(0x100, economy ? 'C' : 'T');
        if (timer == 6) move(point(63, 94));
        if (timer == 8) click(point(63, 94));
        if (economy) {
            if (timer >= 1001 && timer <= 1012) {
                constexpr unsigned cells[][2] = {{55, 100}, {57, 101}, {55, 99}, {55, 90},
                                                  {56, 100}, {67, 101}, {63, 94}, {67, 89}};
                const auto step = timer - 1001;
                if (step % 3 == 0) {
                    send(0x204, 348 | (348 << 16));
                    send(0x205, 348 | (348 << 16));
                } else {
                    const auto [x, y] = cells[2 * (step / 3) + step % 3 - 1];
                    move(point(x, y));
                    click(point(x, y));
                }
            }
            if (timer == 3105) send(0x100, 'B');
            if (timer == 3106) send(0x100, 'T');
            if (timer == 3107) move(point(59, 95));
            if (timer == 3109) click(point(59, 95));
        }
        if (timer == (economy ? 5209u : 1849u)) send(0x100, 'B');
        if (timer == (economy ? 5210u : 1850u)) send(0x100, 'G');
        if (!result.unported) result = screen.idle(80 * timer);
        // The second sailing run repeats the same 5211 opening inputs.
        if (delayed && !result.unported) continue;
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x4b2640, 2);
        add(0x4b60ec, 16);
        add(0x544124, 24);
        if (economy) {
            constexpr unsigned units[][2] = {{326, 22}, {327, 23}, {271, 8}, {272, 9}, {304, 16}, {314, 19}};
            for (auto [actor, slot] : units) {
                const auto u = 0x4ea7a0 + 120 * slot;
                add(0x5044a0 + 124 * actor, 41);
                add(u, 4);
                add(u + 12, 28);
                add(u + 84, 28);
            }
            add(0x5044a0 + 124 * 302, 27);
            add(0x4f1f28 + 2 * (82 * 192 + 79), 2);
        } else {
            constexpr unsigned units[][2] = {{304, 16}, {262, 1}, {263, 4}, {295, 2}, {300, 3}, {302, 5}, {303, 6}, {314, 19}};
            for (auto [actor, slot] : units) {
                const auto u = 0x4ea7a0 + 120 * slot;
                add(0x5044a0 + 124 * actor, 45);
                add(u, 4);
                add(u + 12, 28);
            }
            add(0x5044a0 + 124 * 314 + 59, 8);
            add(0x54417a, 1);
            add(0x54418e, 4);
            add(0x5441e5, 2);
            add(0x5441a5, 44);
            add(0x5441a5 + 9 * 257, 44);
            for (unsigned i = 0; i < 4; ++i) bytes.push_back(m.u32(0x5e0ae0 + 4 * i, 0) != 0);
        }
        const auto [state, pixels] = refs[timer - 1];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report((economy ? "level 15 vehicle timer " : "level 15 builder timer ") + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
    if (!economy || result.unported) return;
    static constexpr unsigned sailing[][1139][2] = {
#include "level15_sailing.inc"
    };
    const unsigned delay = delayed ? 100 : 0;
    const unsigned v = 0x5044a0 + 124 * (delayed ? 311 : 308);
    constexpr unsigned t = 0x5044a0 + 124 * 304, u = 0x4ea7a0 + 120 * 16, c = 0x4e9828;
    constexpr unsigned pan = 569 | (173 << 16), site = 276 | (252 << 16);
    for (unsigned timer = 5212; timer <= (delayed ? 6350u : 6150u); ++timer) {
        if (timer == 5212 + delay) {
            move(pan);
            send(0x204, pan);
            send(0x205, pan);
        }
        if (timer == 5213 + delay) move(site);
        if (timer == 5216 + delay) click(site);
        if (timer == 6313 || timer == 6314 || timer == 6315) {
            const unsigned pt = timer == 6315 ? 324 | (156 << 16) : 288 | (264 << 16);
            move(pt);
            click(pt);
        }
        if (!result.unported) result = screen.idle(80 * timer);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x4b2640, 2); add(0x4b60ec, 4); add(0x544124, 4); add(0x5440e4, 2);
        add(t, 41); add(u, 4); add(u + 12, 28); add(u + 84, 28);
        add(v, 41); add(c, 4); add(c + 12, 28);
        add(0x544072, 2); add(0x54413c, 1); add(0x4b274c, 2); add(0x4b264c, 1);
        add(0x4c2db0, 16); add(0x5424b8, 4); add(0x4b33b8, 4);
        for (unsigned y = 70; y <= 76; ++y) add(0x4f1f28 + 2 * (192 * y + 78), 12);
        for (unsigned base : {0x57a990, 0x57bb90, 0x57cd90, 0x57df90})
            for (unsigned y = 69; y <= 77; ++y) add(base + y * 24 + 9, 2);
        const auto [state, pixels] = sailing[delayed][timer - 5212];
        const auto actual = crc32(bytes), frame = pixels ? crc32(screen.front().pixels) : 0;
        const bool ok = !result.unported && actual == state && frame == pixels;
        suite.report((delayed ? "level 15 sailing timer " : "level 15 interrupted timer ") + std::to_string(timer), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " frame " << frame << std::dec << '\n';
        if (result.unported) break;
    }
}

void build_keys(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = build_cases[variant];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x50451c, test.sub, 0);
    m.w8(0x544122, test.race, 0);
    m.w32(0x544124, test.funds, 0);
    m.w32(0x544188, 0xffffffff, 0);
    m.w32(0x544137, 0x10101, 0);
    unsigned timer = 0;
    for (unsigned i = 0; i < test.samples.size(); ++i) {
        const auto& ref = test.samples[i];
        if (!result.unported) {
            if (i == 0) result = screen.input(0x100, 'B', [](unsigned) {});
            else if (i == 2) {
                if (test.key) result = screen.input(0x100, test.key, [](unsigned) {});
            } else result = screen.idle(80 * ++timer);
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x4b60ec, 36); add(0x4b6156, 2); add(0x4b6168, 12); add(0x4b2748, 4);
        add(0x544070, 4); add(0x4c2db0, 16); add(0x4da378, 360); add(0x4da4e8, 8);
        const auto state = crc32(bytes), pixels = i == 0 || i == 2 ? 0u : crc32(screen.front().pixels);
        const auto command = m.u16(0x4b60ec, 0), mode = m.u16(0x4b60ee, 0);
        const bool ok = !result.unported && command == ref.command && mode == ref.mode &&
                        state == ref.state && pixels == ref.pixels;
        suite.report("build keys " + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  command " << command << " mode " << mode << " stop " << std::hex
                           << result.unported << " state " << state << " pixels " << pixels << std::dec << '\n';
    }
}

static constexpr struct UnitClick {
    unsigned actor;
    bool hotkey;
    unsigned height;
} unit_clicks[] = {
    {2, true, 0}, {3, true, 0}, {3, false, 0},
    {3, true, 2}, {3, true, 3}, {3, true, 5}, {3, true, 6}
};

void unit_click(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][3] = {
#include "unit_click_refs.inc"
    };
    static_assert(std::size(refs) == 86 * std::size(unit_clicks));
    const auto [actor, hotkey, height] = unit_clicks[variant / 2];
    constexpr unsigned radius = 0x4b3c45 + 32 * 18;
    const unsigned slot = 0x4ea7a0 + 120 * (21 + actor);
    const bool space = variant & 1;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, actor, 0);
    m.w16(0x4b274c, actor, 0);
    constexpr unsigned point = 276 | (252 << 16);
    if (!result.unported) result = screen.pointer(point);
    for (unsigned i = 1; i <= 3 && !result.unported; ++i) result = screen.idle(80 * i);
    for (unsigned i = 0; i < 43; ++i) {
        if (i == 1 || i == 2) {
            if (hotkey && !result.unported) result = screen.input(0x100, 'A', [](unsigned) {});
            if (actor == 3) m.w8(0x50451c + 24, 2, 0);
            if (height) {
                m.w16(0x50451c, 0x100, 0);
                m.w8(0x4b5e4c + 7, height, 0);
                m.w8(radius, 1, 0);
            }
            for (unsigned msg : {0x201, 0x202})
                if (!result.unported) result = screen.input(msg, point, [](unsigned) {}, {false, false, false, space});
        }
        if (i >= 3 && !result.unported) result = screen.idle(80 * (i + 1));
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned a, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(a + j, 0));
        };
        add(0x5044a0 + 124 * actor, 124);
        add(slot, 4);
        for (unsigned link : {4, 8}) {
            bytes.push_back(m.u32(slot + link, 0) != 0);
            bytes.insert(bytes.end(), 3, 0);
        }
        add(slot + 12, 108);
        add(0x50451c, 124);
        add(0x4ea818, 4);
        add(0x4ea824, 108);
        add(0x4b265a, 4);
        add(0x4b60ec, 4);
        const auto [expected, rng, frame] = refs[43 * variant + i];
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected && screen.rng.state() == rng && pixels == frame;
        suite.report("unit click " + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
        if (actor == 3 && (i == 1 || i == 2)) {
            m.w8(0x50451c + 24, 1, 0);
            if (height) {
                m.w16(0x50451c, 0x20c, 0);
                m.w8(0x4b5e4c + 7, 4, 0);
                m.w8(radius, 5, 0);
            }
        }
        if (result.unported) return;
    }
}

static constexpr struct GroupClick {
    bool hotkey, control;
    unsigned skip;
    bool ground = false, fallback = false;
} group_clicks[] = {
    {true, false, 0}, {true, false, 19}, {true, false, 85},
    {false, false, 0}, {false, true, 0},
    {true, false, 0, true}, {true, false, 19, true},
    {false, true, 0, false, true}
};

void group_click(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][3] = {
#include "group_click_refs.inc"
    };
    constexpr unsigned samples = 42;
    static_assert(std::size(refs) == 2 * samples * std::size(group_clicks));
    const auto [hotkey, control, skip, ground, fallback] = group_clicks[variant / 2];
    const bool space = variant & 1;
    constexpr unsigned slots[] = {0x4ea818, 0x4ea7a0 + 23 * 120, 0x4ea7a0 + 24 * 120};
    constexpr unsigned target = 0x5044a0 + 6 * 124, radius = 0x4b3c45 + 32 * 18;
    const unsigned point = ground ? 444 | (300 << 16) : 348 | (348 << 16);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 0x801, 0);
    for (unsigned id = 1; id <= 3; ++id) m.w16(0x5044e5 + 124 * id, id == 3 ? 0 : id + 1, 0);
    if (!result.unported) result = screen.pointer(point);
    for (unsigned i = 1; i <= 3 && !result.unported; ++i) result = screen.idle(80 * i);
    for (unsigned i = 0; i < samples; ++i) {
        if (i == 1) {
            if (hotkey && !result.unported) result = screen.input(0x100, 'A', [](unsigned) {});
            m.w8(target + 24, 2, 0);
            m.w8(slots[1] + 21, skip, 0);
            m.w8(radius, 1, 0);
            if (ground && !skip) m.w8(0x5045a8, 0, 0);
            if (fallback) m.w8(0x5044a0 + 2 * 124, 64, 0);
            for (unsigned msg : {0x201, 0x202})
                if (!result.unported) result = screen.input(msg, point, [](unsigned) {}, {control, false, false, space});
        }
        if (i >= 2 && !result.unported) result = screen.idle(80 * (i + 2));
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned a, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(a + j, 0));
        };
        for (unsigned id = 1; id <= 3; ++id) {
            add(0x5044a0 + 124 * id, 124);
            const auto u = slots[id - 1];
            add(u, 4);
            for (unsigned link : {4, 8}) {
                bytes.push_back(m.u32(u + link, 0) != 0);
                bytes.insert(bytes.end(), 3, 0);
            }
            add(u + 12, 108);
        }
        add(target, 124);
        add(0x4b265a, 4);
        add(0x4b60ec, 4);
        add(0x4b2640, 2);
        add(0x4b274c, 2);
        add(kPassMaps, kPassMapsSize);
        for (auto u : slots) {
            for (unsigned link : {4, 8}) {
                if (auto p = m.u32(u + link, 0)) add(p, 4);
                else bytes.insert(bytes.end(), 4, 0);
            }
        }
        const auto [expected, rng, frame] = refs[samples * variant + i];
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected && screen.rng.state() == rng && pixels == frame;
        suite.report("group click " + std::to_string(variant) + " sample " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
        if (i == 1) {
            m.w8(target + 24, 1, 0);
            m.w8(radius, 5, 0);
            if (ground && !skip) m.w8(0x5045a8, m.u8(0x5045a8, 0) | 128, 0);
            if (fallback) m.w8(0x5044a0 + 2 * 124, 18, 0);
            if (skip) m.w8(slots[1] + 21, 0, 0);
        }
        if (result.unported) return;
    }
}

void house_click(Suite& suite, MainMenu& screen, bool space) {
    static constexpr unsigned refs[][3] = {
#include "house_click_refs.inc"
    };
    constexpr unsigned samples = std::size(refs) / 2;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w8(0x5440e4, 90, 0);
    m.w8(0x5440e5, 92, 0);
    m.w16(0x4b2640, 117, 0);
    m.w16(0x4b274c, 117, 0);
    m.w8(0x4b266d, 1, 0);
    for (unsigned row = 44; row < 56; ++row) m.w32(0x545190 + 12 * row + 4, 0, 0);
    m.w16(0x5440e2, 45 | (46 << 8), 0);
    if (!result.unported) result = screen.redraw_terrain();
    for (unsigned i = 1; i <= 3 && !result.unported; ++i) result = screen.idle(80 * i);
    constexpr unsigned point = 252 | (348 << 16);
    if (!result.unported) result = screen.pointer(point);
    for (unsigned i = 0; i < samples; ++i) {
        if (i == 1 && !result.unported) {
            result = screen.input(0x100, 'A', [](unsigned) {});
            for (unsigned msg : {0x201, 0x202})
                if (!result.unported) result = screen.input(msg, point, [](unsigned) {}, {false, false, false, space});
        }
        if (i >= 2 && !result.unported) result = screen.idle(80 * (i + 2));
        constexpr unsigned actor = 0x5044a0 + 124 * 117, house = 0x5044a0 + 124 * 169, worker = 0x5044a0 + 124 * 23;
        constexpr unsigned u = 0x4ea7a0 + 60 * 120, w = 0x4ea7a0 + 18 * 120;
        constexpr unsigned ranges[][2] = {
            {actor,40}, {actor + 55,24}, {u,4}, {u + 12,108}, {house,40}, {0x503f28 + 12 * 7,7},
            {worker,40}, {w,4}, {w + 12,108}, {0x4b265a,4}, {0x4b60ec,4},
            {0x4b3ae4,4}, {0x5425b8,6750}, {kPassMaps,kPassMapsSize}
        };
        std::vector<std::uint8_t> bytes;
        for (auto [address, count] : ranges)
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        for (auto link : {u + 4, u + 8, w + 4, w + 8}) {
            auto p = m.u32(link, 0);
            for (unsigned j = 0; j < 4; ++j) bytes.push_back(p ? m.u8(p + j, 0) : 0);
        }
        const auto [expected, rng, frame] = refs[space * samples + i];
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected && screen.rng.state() == rng && pixels == frame;
        suite.report(std::string(space ? "house click Space " : "house click ") + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
        if (result.unported) return;
    }
}

void gather_click(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][4] = {
#include "gather_click_refs.inc"
    };
    static constexpr unsigned goals[][4] = {
#include "delivery_goal_refs.inc"
    };
    static constexpr unsigned stopped[][4] = {
#include "gather_stop_refs.inc"
    };
    static constexpr unsigned work_refs[][4] = {
#include "gather_work_refs.inc"
    };
    constexpr unsigned terrain[] = {0x800, 0x3000, 0x3800, 0x6000, 0x800, 0x3000};
    static_assert(std::size(work_refs) == std::size(terrain) * 337);
    const bool work = variant >= 7, stop = variant >= 5 && !work;
    const bool delivery = variant >= 2 && variant < 5, cliff = variant == 1 || variant == 6;
    const unsigned samples = work ? std::size(work_refs) / std::size(terrain) :
                             stop ? std::size(stopped) / 2 : delivery ? std::size(goals) / 3 : std::size(refs) / 2;
    const std::string label = work ? "W gather " + std::to_string(variant - 7) + " step " :
                              stop ? (cliff ? "stop cliff " : "stop tree ") :
                              delivery ? "delivery goal " + std::to_string(variant - 2) + " " :
                              cliff ? "gather cliff " : "gather tree ";
    constexpr unsigned t = 0x50451c, u = 0x4ea818, cell = 0x4f1f28 + 384 * 57 + 48;
    constexpr unsigned select = 276 | (252 << 16);
    const unsigned distance = variant >= 11 ? 3 : 1;
    const unsigned first = cell - 2 * distance, second = cell - 384 - 2 * (distance - 1);
    const unsigned point = (delivery ? 300 : 276 - 24 * distance) | (252 << 16);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w8(t, 14, 0);
    if (!delivery) {
        for (auto address : {first, second}) m.w16(address, work ? terrain[variant - 7] : cliff ? 0x3000 : 0x800, 0);
    }
    if (!result.unported) result = screen.redraw_terrain();
    if (!result.unported) result = screen.pointer(select);
    for (unsigned i = 1; i <= 3 && !result.unported; ++i) result = screen.idle(80 * i);
    const auto click = [&](unsigned pos) {
        for (unsigned msg : {0x201, 0x202})
            if (!result.unported) result = screen.input(msg, pos, [](unsigned) {});
    };
    click(select);
    if (!result.unported) result = screen.idle(320);
    if (work && !result.unported) result = screen.input(0x100, 'W', [](unsigned) {});
    if (!result.unported) result = screen.pointer(point);
    if (!result.unported) result = screen.idle(400);
    for (unsigned i = 0; i < samples; ++i) {
        if (i == 1) {
            click(point);
            if (delivery) {
                // Keep the eastward route. Prepare state 9 with a missing
                // column, missing row, or missing column under owner 2.
                m.w8(u + 21, 9, 0);
                m.w16(u + 2, 16, 0);
                m.w16(u + 84 + 2 * (variant % 2), 255, 0);
                if (variant == 4) m.w8(t + 24, 2, 0);
            }
        }
        // Timer seven discarded both goal coordinates with the last waypoint.
        if (delivery && i == 9) m.w32(u + 84, variant == 3 ? 0x00ff0019 : 0x003900ff, 0);
        if (stop && i == 161 && !result.unported) result = screen.input(0x100, 'S', [](unsigned) {});
        else if (i >= 2 && !result.unported) result = screen.idle(80 * (i + 4 - (stop && i > 161)));
        const unsigned ranges[][2] = {
            {t,124}, {u,120}, {delivery ? 0x4da378u : first, delivery ? 376u : 2u},
            {second, delivery ? 0u : 2u}, {0x4b2640,2}, {0x4b274c,2}, {0x4b264c,1},
            {0x4b3ae4,4}, {0x5425b8,6750}, {0x544d10,0x480}, {kPassMaps,kPassMapsSize},
            {0x5044a0 + 124 * 671,124}, {0x5044a0 + 124 * 7,124},
            {0x4b60ec, work ? 6u : 0u}, {0x4b6156, work ? 2u : 0u}, {0x4b6168, work ? 12u : 0u},
            {0x4b33b8, work ? 4u : 0u}, {0x5424b8, work ? 4u : 0u}
        };
        std::vector<std::uint8_t> bytes;
        for (auto [address, count] : ranges)
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        for (unsigned link : {4, 8}) {
            std::fill_n(bytes.begin() + 124 + link, 4, 0);
            bytes[124 + link] = m.u32(u + link, 0) != 0;
        }
        const auto [expected, minimap, rng, frame] =
            work ? work_refs[(variant - 7) * samples + i] :
            stop ? stopped[cliff * samples + i] :
            delivery ? goals[(variant - 2) * samples + i] : refs[variant * samples + i];
        const auto state = crc32(bytes), map = crc32(screen.minimap().pixels), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == expected && map == minimap &&
                        screen.rng.state() == rng && pixels == frame;
        suite.report(label + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " map " << map << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
        if (result.unported) return;
    }
}

void stop_construction(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][6] = {
#include "stop_construction.inc"
    };
    constexpr unsigned samples = 16;
    static_assert(std::size(refs) == 13 * samples);
    constexpr unsigned cell = 0x4f1f28 + 384 * 55 + 2 * 24, point = 276 | (204 << 16);
    const auto letter = refs[samples * variant][0];
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    const auto input = [&](unsigned msg, unsigned value) {
        if (!result.unported) result = screen.input(msg, value, [](unsigned) {});
    };
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x50451c, 14, 0);
    m.w32(0x544124, 10000, 0);
    m.w32(0x544188, 0xffffffff, 0);
    m.w32(0x544137, 0x10101, 0);
    m.w8(0x54414f, 1, 0);
    m.w16(0x544134, 0x101, 0);
    m.w32(0x4b66e8, 3, 0);
    input(0x100, 'B');
    m.w32(0x4b66e8, 0, 0);
    if (!result.unported) result = screen.idle(80);
    if (letter == 'G') m.w32(cell, 0xf000f000, 0);
    if (!result.unported) result = screen.pointer(point);
    input(0x100, letter);
    if (!result.unported) result = screen.idle(160);
    if (!result.unported) result = screen.idle(240);
    input(0x201, point);
    input(0x202, point);
    unsigned elapsed = 0;
    for (unsigned i = 0; i < samples; ++i) {
        const auto [key, tick, expected, rng, minimap, frame] = refs[samples * variant + i];
        if (!tick) {
            if (variant >= 11) {
                const auto slot = m.u16(0x5044a0 + 124 * 671 + 2, 0);
                m.w8(letter == 'C' ? 0x503f2a + 7 * slot : 0x4e9815 + 40 * slot, 1, 0);
            }
            input(0x100, 'S');
        }
        while (elapsed < tick && !result.unported) result = screen.idle(80 * (3 + ++elapsed));
        constexpr unsigned ranges[][2] = {
            {0x50451c,124}, {0x4ea818,4}, {0x4ea824,108}, {0x5044a0 + 124*671,124},
            {0x544124,32}, {0x4b60ec,8}, {0x4b2640,2}, {0x4b264c,1}, {0x4b26d0,2},
            {0x4b3ae4,4}, {0x5425b8,6750}, {kPassMaps,kPassMapsSize}, {0x503f28,7*32}, {0x4e9800,40*4}
        };
        std::vector<std::uint8_t> bytes;
        const auto append = [&](unsigned address, unsigned size) {
            for (unsigned j = 0; j < size; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        for (auto [address, size] : ranges) append(address, size);
        for (int y = -4; y <= 5; ++y) append(cell + 384*y - 8, 20);
        const bool ok = !result.unported && key == letter && crc32(bytes) == expected &&
                        screen.rng.state() == rng && crc32(screen.minimap().pixels) == minimap &&
                        crc32(screen.front().pixels) == frame;
        suite.report(std::string("level 1 stop construction ") + char(letter) +
                     (variant >= 11 ? " retained " : variant >= 9 ? " early " : " paid ") + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << crc32(bytes)
                           << " map " << crc32(screen.minimap().pixels) << " rng " << screen.rng.state()
                           << " pixels " << crc32(screen.front().pixels) << std::dec << '\n';
        if (result.unported) return;
    }
}

struct BuildRelease {
    unsigned start, letter, x, y, object;
    int offset; // byte offset to the automatic second segment
    unsigned invalidate = 0, replacement = 0;
    unsigned destination = 0; // injected single waypoint
    unsigned goal = 0; // mouse coordinates for a player-issued order
    bool shift = false, foreign = false;
    enum Target { normal, space_sprite, space_tile, space_house } target = normal;
};
constexpr BuildRelease releases[] = {
    {0,    'B', 24, 55,   3,    0},
    {739,  'D', 25, 57, 219,    0},
    {990,  'N', 25, 57,   3,    0},
    {1721, 'B', 24, 55, 672, -768},
    {1752, 'B', 23, 58, 672,  768},
    {1789, 'B', 25, 56, 672,    4},
    {1826, 'B', 22, 56, 672,   -4},
    {1863, 'B', 24, 55, 671,    0, 7, 0xf800f800},
    {1900, 'B', 24, 55, 671,    0, 9, 0xf800f800},
    {1937, 'B', 24, 55, 671,    0, 7, 0xf800f002},
    {1974, 'D', 25, 57, 671,    0},
    {2011, 'N', 25, 57, 671,    0},
    {2048, 'D', 25, 57, 671,    0, 0, 0, (58 << 16) | 22},
    {2085, 'N', 25, 57, 671,    0, 0, 0, (60 << 16) | 25},
    {2122, 'D', 25, 57, 671,    0, 0, 0, 0, 444 | (300 << 16)},
    {2411, 'N', 25, 57, 671,    0, 0, 0, 0, 444 | (300 << 16)},
    {2454, 'D', 25, 57, 671,    0, 0, 0, 0, 530 | (136 << 16)},
    {2839, 'N', 25, 57, 671,    0, 0, 0, 0, 530 | (136 << 16)},
    {2964, 'D', 25, 57, 671,    0, 0, 0, 0, 625 | (136 << 16)},
    {3565, 'N', 25, 57, 671,    0, 0, 0, 0, 625 | (136 << 16)},
    {3690, 'D', 25, 57, 671,    0, 0, 0, 0, 530 | (231 << 16)},
    {4275, 'N', 25, 57, 671,    0, 0, 0, 0, 530 | (231 << 16)},
    {4400, 'D', 25, 57, 671,    0, 0, 0, 0, 625 | (231 << 16)},
    {5269, 'N', 25, 57, 671,    0, 0, 0, 0, 625 | (231 << 16)},
    {5394, 'D', 25, 57, 671,    0, 0, 0, 0, 444 | (300 << 16), true},
    {5411, 'N', 25, 57, 671,    0, 0, 0, 0, 444 | (300 << 16), true},
    {5428, 'D', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16)},
    {5717, 'N', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16)},
    {5760, 'N', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16), false, true},
    {5803, 'N', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16), false, false, BuildRelease::space_sprite},
    {5846, 'N', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16), false, false, BuildRelease::space_tile},
    {5889, 'N', 25, 57, 671,    0, 0, 0, 0, 276 | (252 << 16), false, true, BuildRelease::space_house},
};

void build_release(Suite& suite, MainMenu& screen, unsigned variant) {
    static constexpr unsigned refs[][4] = {
#include "build_release_refs.inc"
    };
    const auto [start, letter, x, y, made, offset, invalidate, replacement, destination, goal, shift, foreign, target] = releases[variant];
    const bool space = target != BuildRelease::normal;
    const bool overlap = target == BuildRelease::space_tile;
    const bool excluded = target == BuildRelease::space_house;
    const auto end = variant + 1 < std::size(releases) ? releases[variant + 1].start : std::size(refs);
    const bool bridge = letter == 'B';
    const unsigned cell = 0x4f1f28 + 384 * y + 2 * x, pt = (x - 13) * 24 + 12 + (((y - 47) * 24 + 12) << 16);
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    m.w8(0x50451c, 14, 0);
    m.w32(0x544124, 10000, 0);
    m.w32(0x544188, 0xffffffff, 0);
    m.w32(0x544137, 0x10101, 0);
    const auto input = [&](unsigned msg, unsigned value, bool with_shift = false, bool with_space = false) {
        if (!result.unported) result = screen.input(msg, value, [](unsigned) {}, {false, with_shift, false, with_space});
    };
    input(0x100, 'B');
    if (!result.unported) result = screen.idle(80);
    const bool active = !bridge && made == 671;
    if (offset || invalidate || active) m.w8(0x4b2660, 1, 0);
    if (bridge) {
        const auto edge = cell + (offset == 768 ? 384 : offset == 4 ? 2 : 0);
        m.w16(edge, 0xf000, 0);
        m.w16(edge + (offset == 4 || offset == -4 ? 384 : 2), 0xf000, 0);
    }
    if (offset) {
        m.w32(cell + offset, 0xf000f000, 0);
        m.w32(cell + offset + 384, 0xf000f000, 0);
    }
    if (!result.unported) result = screen.pointer(pt);
    input(0x100, letter);
    if (!result.unported) result = screen.idle(160);
    if (!result.unported) result = screen.idle(240);
    input(0x201, pt);
    input(0x202, pt);
    for (unsigned n = start; n < end; ++n) {
        const unsigned i = n - start;
        if (goal) {
            if (i == 9) {
                input(0x204, pt, shift);
                input(0x205, pt, shift);
            }
            if ((i == 10 || (!shift && i == 12)) && !result.unported)
                result = screen.pointer(i == 10 && !shift ? pt : goal);
            if (shift && i == 11) {
                input(0x204, goal);
                input(0x205, goal);
            } else if (!shift && i == 11) {
                input(0x201, pt);
                input(0x202, pt);
            } else if (!shift && i == 13) {
                constexpr unsigned tile = 0x5044a0 + 124 * 672;
                if (space) m.w8(0x5044a0 + 124 * made + 37, 90, 0);
                if (overlap) {
                    m.w16(cell - 2, 0xf800 | 672, 0);
                    m.w16(tile, 0x501, 0);
                    m.w16(tile + 14, 1, 0);
                    m.w8(tile + 24, 2, 0);
                }
                if (excluded) m.w16(0x50451c, 0x118, 0);
                if (foreign) m.w8(0x50451c + 24, 2, 0);
                input(0x201, goal, false, space);
                input(0x202, goal, false, space);
                if (foreign) m.w8(0x50451c + 24, 1, 0);
                if (excluded) m.w16(0x50451c, 0x20e, 0);
                if (overlap) {
                    m.w16(cell - 2, 0xf801, 0);
                    m.w16(tile, 0, 0);
                    m.w16(tile + 14, 0, 0);
                    m.w8(tile + 24, 0, 0);
                }
            }
        } else if (active && i == 9 && !result.unported) {
            m.w16(0x4b26b8, 5, 0);
            result.unported = set_unit_state(m, made, 1).unported;
            if (destination && !result.unported) screen.start_unit_route(made, destination);
        }
        if (invalidate && i == invalidate) m.w32(cell, replacement, 0);
        if (i && !result.unported) result = screen.idle(240 + 80 * i);
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned count) {
            for (unsigned j = 0; j < count; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x50451c, 124); add(0x4ea818, 4); add(0x4ea824, 108); add(0x4b60ec, 8);
        add(0x4b2748, 4); add(0x544124, 12); add(0x4b26d0, 2); add(cell, 4); add(cell + 384, 4);
        add(0x4b3ae4, 4); add(0x5425b8, 6750); add(kPassMaps, kPassMapsSize);
        if (goal == (276 | (252 << 16))) add(0x4b265a, 4);
        if (active) {
            add(0x5044a0 + 124 * made, 124);
            constexpr unsigned slot = 0x4ea7a0 + 4 * 120;
            if (destination || goal) {
                add(slot, 4);
                for (unsigned link : {4u, 8u}) {
                    bytes.push_back(m.u32(slot + link, 0) != 0);
                    bytes.insert(bytes.end(), 3, 0);
                }
                add(slot + 12, 108);
            } else add(slot, 120);
            for (unsigned actor : {2u, 3u}) {
                const unsigned address = 0x4ea7a0 + 120 * (actor == 2 ? 23 : 24);
                add(0x5044a0 + 124 * actor, 124);
                add(address, 4);
                add(address + 12, 108);
            }
        }
        if (goal) {
            add(0x4b2640, 2);
            add(0x4b274c, 2);
            for (unsigned row = 55; row <= 61; ++row) add(0x4f1f28 + row * 384 + 50, 14);
        }
        if (offset) { add(cell + offset, 4); add(cell + offset + 384, 4); }
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        bytes.clear();
        if (n + 1 == end) {
            const unsigned obj = 0x5044a0 + 124 * made;
            add(obj, 124);
            if (offset) add(obj - 124, 124);
            if (!bridge) add(0x4ea7a0 + 120 * m.u16(obj + 2, 0), 120);
        }
        const auto [expected, rng, frame, object] = refs[n];
        const bool ok = !result.unported && state == expected && screen.rng.state() == rng &&
                        pixels == frame && crc32(bytes) == object;
        suite.report("build release " + std::to_string(variant) + " timer " + std::to_string(i), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pixels " << pixels << " object "
                           << crc32(bytes) << std::dec << '\n';
        if (result.unported) return;
    }
}


struct PickupCase {
    unsigned kind, race, known, mission, mode;
    struct Frame { unsigned state, rng, pixels; };
    std::array<Frame, 2> frames;
};
constexpr PickupCase pickup_cases[] = {
#include "item_pickup_refs.inc"
};

void item_pickup(Suite& suite, MainMenu& screen, unsigned variant) {
    const auto& test = pickup_cases[variant];
    auto& m = screen.memory;
    constexpr unsigned item = 0x5044a0 + 124 * 264;
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(300 | (240 << 16));
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (!result.unported) result = unlink(m, maps, 264, 22, 142);
    m.w8(item, test.kind, 0);
    m.w32(item + 4, 24 | (57 << 16), 0);
    if (!result.unported) result = link(m, maps, 264, 24, 57);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w8(0x544122, test.race, 0);
    m.w32(0x544188, test.known, 0);
    m.w32(0x4b66e8, test.mission, 0);
    constexpr unsigned record = 0x4b3c38 + 32 * 12, unit = 0x4ea818;
    const auto mode = test.mode;
    if (mode == 1) m.w8(record + 18, 0, 0);
    if (mode == 2)
        for (unsigned i = 0; i < 6; ++i) m.w16(0x4b6314 + 9 * i, 0, 0);
    if (mode == 3) m.w8(unit + 39, 0x80, 0);
    if (mode == 17) {
        m.w8(0x50451c + 18, m.u8(0x50451c + 18, 0) | 48, 0);
        m.w8(unit + 37, m.u8(unit + 37, 0) | 128, 0);
    }
    if (mode >= 11 && mode <= 16) {
        for (unsigned i = 0; i < 6; ++i)
            if (i != mode - 11) m.w16(0x4b6314 + 54 * test.race + 9 * i, 0, 0);
    }
    if (mode >= 4 && mode <= 10) {
        m.w16(unit + 22, 652, 0);
        if (mode == 5 || mode == 6) m.w8(record, mode - 3, 0);
        if (mode == 7 || mode == 8) m.w8(0x50451c, mode == 7 ? 32 : 57, 0);
        if (mode >= 9) m.w8(unit + 35, 1, 0);
        if (mode == 10) m.w16(unit + 24, 652, 0);
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (!result.unported) result = screen.idle(80 * (i + 1));
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned j = 0; j < n; ++j) bytes.push_back(m.u8(address + j, 0));
        };
        add(0x544188, 4); add(0x4ea818 + 22, 4); add(item, 124);
        add(item - 47, 2); add(item + 199, 2); add(0x4f1f28 + 384 * 57 + 48, 2);
        add(kPassMaps, kPassMapsSize); add(0x4b271c, 6); add(0x4da378, 360); add(0x4da4e8, 8);
        add(unit + 39, 1); add(0x4b264c, 1);
        add(0x50451c + 18, 1); add(unit + 37, 1);
        const auto& ref = test.frames[i];
        const auto state = crc32(bytes), pixels = crc32(screen.front().pixels);
        const bool ok = !result.unported && state == ref.state && screen.rng.state() == ref.rng && pixels == ref.pixels;
        suite.report("level 1 item pickup " + std::to_string(variant) + " timer " + std::to_string(i + 1), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state
                           << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
    }
}

enum class ResearchCase { single, vehicle, interrupted };

constexpr const char* pursuit_cases[] = {"equal", "far", "disconnected"};

void research_key(Suite& suite, MainMenu& screen, ResearchCase scenario, unsigned pursuit_index = std::size(pursuit_cases)) {
    const bool pursuit = pursuit_index < std::size(pursuit_cases);
    const bool vehicle = scenario == ResearchCase::vehicle;
    const bool interrupted = scenario == ResearchCase::interrupted;
    static constexpr unsigned single[][3] = {
#include "research_key_refs.inc"
    };
    static constexpr unsigned upgrades[][3] = {
#include "vehicle_research_refs.inc"
    };
    static constexpr unsigned loss[][3] = {
#include "interrupted_research_refs.inc"
    };
    static constexpr unsigned pursuit_rows[][3] = {
#include "pursuit_refs.inc"
    };
    constexpr unsigned first = 637, count = 15;
    static_assert(std::size(pursuit_rows) == std::size(pursuit_cases) * count);
    static_assert(std::size(upgrades) == 764 && std::size(loss) == 2164);
    std::span<const unsigned[3]> refs = single;
    if (vehicle) refs = upgrades;
    if (interrupted) refs = loss;
    const std::string label = pursuit ? std::string("level 1 pursuit ") + pursuit_cases[pursuit_index] + " timer "
        : interrupted ? "level 1 interrupted research timer "
        : vehicle ? "level 1 vehicle research timer " : "level 1 research H timer ";
    auto& m = screen.memory;
    constexpr unsigned p = 0x5440f8, h = 0x5044a0 + 124 * 49;
    m.w32(0x4b2744, 0, 0);
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    auto result = screen.pointer(300 | (240 << 16));
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    if (!result.unported) result = unlink_house(m, maps, 49);
    m.w8(h, 4, 0);
    m.w8(h + 24, 1, 0);
    m.w32(h + 4, 24 | (57 << 16), 0);
    if (vehicle || interrupted) m.w8(0x50451c, 14, 0);
    m.w32(p + 44, vehicle || interrupted ? 10000 : 1000, 0);
    m.w32(p + 52, interrupted ? 7500 : 2500, 0);
    if (!result.unported) result = link_house(m, maps, 49, 24, 57);
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    // The original startup probe skips the briefing artwork. Compare the live
    // front page change during the first key, then absolute frames from the first flip.
    const auto presented = crc32(screen.front().pixels);
    const auto sleep = [](unsigned) {};
    if (!result.unported) result = screen.input(0x100, vehicle ? 'B' : 'H', sleep);
    for (unsigned step = 0; step < (pursuit ? first + count : refs.size()); ++step) {
        if (interrupted && !result.unported) {
            if (step == 722 || step == 1442) result = screen.input(0x100, 'H', sleep);
            if (step == 2162) result = screen.input(0x100, 'B', sleep);
            if (step == 2163) result = screen.input(0x100, 'G', sleep);
        }
        if (vehicle && !result.unported) {
            if (step == 2 || step == 763) result = screen.input(0x100, 'G', sleep);
            if (step == 3) {
                result = screen.input(0x204, 300 | (240 << 16), sleep);
                if (!result.unported) result = screen.input(0x205, 300 | (240 << 16), sleep);
            }
            if (step == 41) result = screen.input(0x100, 'H', sleep);
            if (step == 762) result = screen.input(0x100, 'B', sleep);
        }
        if (scenario == ResearchCase::single && step == first) {
            // 0x45d13a must restart thing 2 and clear this bit at 0x43a850.
            constexpr auto flags = 0x5044a0 + 2 * 124 + 16;
            m.w8(flags, m.u8(flags, 0) | 0x40, 0);
            if (pursuit_index == 2) {
                constexpr unsigned cell = 61 * 192 + 25;
                m.w8(0x605dd0 + cell, 0, 0);
                m.w32(0x5e1dd0 + 4 * cell, 1, 0);
            } else if (pursuit) {
                m.w32(0x4ea7a0 + 120 * 23 + 84, (30 + pursuit_index) | (61 << 16), 0);
            }
        }
        if (step && !result.unported) result = screen.idle(80 * step);
        if (pursuit && step < first) {
            if (!result.unported) continue;
            suite.report(label + std::to_string(step), false);
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            return;
        }
        std::vector<std::uint8_t> bytes;
        const auto add = [&](unsigned address, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(address + i, 0));
        };
        add(0x4b60ec, 18); add(0x4b6168, 6); add(p + 44, 12); add(p + 144, 4);
        add(0x50451c, 124); add(0x4ea818, 120); add(0x4b3ae4, 4); add(0x4b271c, 6);
        add(0x4da378, 360); add(0x4da4e8, 8); add(0x5425b8, 0x1a5e);
        for (auto [id, slot] : {std::pair{2, 23}, {4, 25}, {8, 35}}) {
            const auto unit = 0x4ea7a0 + 120 * slot;
            add(0x5044a0 + 124 * id, 124); add(unit, 4); add(unit + 12, 108);
        }
        if (vehicle || interrupted) add(0x4b6104, 4);
        if (interrupted) {
            add(h, 81);
            add(0x503f2f, 7);
        }
        if (pursuit) add(kPassMaps, kPassMapsSize);
        const auto [state, rng, frame] = pursuit
            ? pursuit_rows[pursuit_index * count + step - first] : refs[step];
        const auto actual = crc32(bytes), pixels = crc32(screen.front().pixels) ^ (step ? 0u : presented);
        const bool ok = !result.unported && actual == state && screen.rng.state() == rng && pixels == frame;
        suite.report(label + std::to_string(step), ok);
        if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << actual
                           << " rng " << screen.rng.state() << " pixels " << pixels << std::dec << '\n';
        if (result.unported) return;
    }
}

void command_keys(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    const auto move = screen.pointer(300 | (240 << 16));
    constexpr unsigned frames[] = {0xe694c255, 0x9a652ad4, 0x9a652ad4, 0x7bbb227d, 0xe694c255};
    for (unsigned i = 0; i < 5; ++i) {
        const auto key = "ZMAMZ"[i];
        const auto press = screen.input(0x100, key, [](unsigned) {});
        const bool matched = key != 'Z';
        const bool ok = !move.unported && !press.unported && press.value == matched &&
            m.u16(0x4b60ec, 0) == (key == 'A') && m.u16(0x4b60ee, 0) == (matched ? 5 : 1) &&
            m.u16(0x4b60f0, 0) == (i == 0 ? 0 : key == 'A' ? 1 : 2) &&
            m.u32(0x4b60f6, 0) == 0x200143 && m.u16(0x4b60fa, 0) == (key == 'A') &&
            m.u16(0x4b60fc, 0) == 5 && !m.u16(0x4b6156, 0) && !m.u16(0x4b6168, 0) &&
            m.u16(0x4b616a, 0) == (i == 0 ? 0 : key == 'A' ? 316 : 292) &&
            m.u16(0x4b616c, 0) == (i == 0 ? 0 : 240) && !m.u32(0x4b616e, 0) &&
            !m.u16(0x4b6172, 0) && m.u8(0x4b264c, 0) == 255;
        const auto tick = screen.idle((i + 1) * 80);
        suite.report("level 1 command key " + std::to_string(i + 1) + " " + key,
                     ok && !tick.unported && m.u32(0x4c2c2d, 0) == (matched ? 0x80010114 : 0x800100be) &&
                     crc32(screen.front().pixels) == frames[i]);
        if (!ok || tick.unported) suite.out << "  key " << std::hex << press.unported << " tick " << tick.unported << std::dec << '\n';
    }
}

void selection_commands(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    constexpr struct {
        unsigned ids[3], mask, count;
        bool accepted;
    } cases[] = {
        {{1}, 0x200143, 5, true}, {{2}, 3, 2, true}, {{3}, 3, 2, true},
        {{1, 2}, 0x43, 3, true}, {{2, 1}, 0x43, 3, true}, {{1, 2, 3}, 0x43, 3, true},
        {{2, 3}, 3, 2, true}, {{1, 8}, 0x200143, 5, false}, {{8}, 0, 5, false}, {{}, 0, 5, false},
    };
    unsigned index = 0;
    for (auto& c : cases) {
        m.w16(0x4b2640, c.ids[0], 0);
        for (unsigned i = 0; i < 3 && c.ids[i]; ++i)
            m.w16(0x5044a0 + 124 * c.ids[i] + 69, i == 2 ? 0 : c.ids[i+1], 0);
        const auto ok = build_command_row(m);
        suite.report("level 1 command selection " + std::to_string(++index),
                     ok == c.accepted && m.u16(0x4b6168, 0) == c.accepted &&
                     m.u32(0x4b60f6, 0) == c.mask && m.u16(0x4b60fc, 0) == c.count &&
                     !m.u16(0x4b60f4, 0) && !m.u16(0x4b60fa, 0) && !m.u32(0x4b60fe, 0) &&
                     !m.u16(0x4b6156, 0));
    }
}

void generated_commands(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w16(0x4b2640, 1, 0);
    m.w16(0x4b274c, 1, 0);
    const auto ready = build_command_row(m);
    suite.report("level 1 first unit command row", ready && m.u32(0x4b60f6, 0) == 0x200143 &&
                 m.u16(0x4b60fc, 0) == 5 && m.u16(0x4b6168, 0) == 1);
    if (!ready) return;
    m.w16(0x4b60ee, 2, 0);
    constexpr unsigned hints[] = {2, 3, 8, 10, 23};
    constexpr unsigned frames[] = {0xe4b3d1f9, 0x19b95091, 0xee805ef9, 0x849d48df, 0x68545772};
    for (unsigned i = 0; i < 5; ++i) {
        const auto move = screen.pointer((300 + 24 * i) | (240 << 16));
        const auto result = screen.idle((i + 1) * 80);
        suite.report("level 1 generated command button " + std::to_string(i),
                     !move.unported && !result.unported && m.u16(0x4b60fa, 0) == i &&
                     m.u32(0x4b271c, 0) == 0x80000000 + hints[i] && crc32(screen.front().pixels) == frames[i]);
    }
}

void command_overlay_frames(Suite& suite, MainMenu& screen) {
    using namespace command_refs;
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w16(0x4b60ee, 2, 0);
    m.w16(0x4b2640, 1, 0);
    for (unsigned i : {0, 1}) {
        const auto base = 0x4b60f4 + 14 * i;
        m.w16(base, i, 0);
        m.w32(base + 2, i ? 0x15 : 0x40005, 0);
        m.w16(base + 6, 0, 0);
        m.w16(base + 8, 3, 0);
    }
    unsigned tick = 0;
    for (const auto& row : rows) {
        if (tick == 13) {
            unsigned name = 0x4ea7cb + 120;
            for (auto c : "Arin") m.w8(name++, c, 0);
        }
        m.w8(0x5440e5, row[0], 0);
        m.w16(0x4b6156, row[1], 0);
        m.w16(0x4b6168, row[2], 0);
        const auto move = screen.pointer(row[3] | (240 << 16));
        const auto result = screen.idle(++tick * 80);
        std::array<std::uint8_t, 90> text{};
        for (unsigned i = 0; i < text.size(); ++i) text[i] = m.u8(0x544016 + i, 0);
        const unsigned actual[] = {
            m.u16(0x4b60fa, 0), m.u16(0x4b6108, 0), m.u16(0x4b616a, 0), m.u16(0x4b616c, 0),
            m.u16(0x4b616e, 0), m.u16(0x4b6170, 0), m.u16(0x4b6172, 0), m.u32(0x4b271c, 0),
            m.u16(0x4b2720, 0), m.u16(0x4b2722, 0), m.u32(0x4b2724, 0), m.u8(0x4b264c, 0),
            crc32(text), crc32(screen.front().pixels)};
        const bool ok = !move.unported && !result.unported && std::equal(std::begin(actual), std::end(actual), row + 4);
        suite.report("level 1 command overlay timer " + std::to_string(tick), ok);
        if (!ok) {
            suite.out << "  stop " << std::hex << result.unported << " observed";
            for (auto v : actual) suite.out << ' ' << v;
            suite.out << std::dec << '\n';
            if (result.unported) break;
        }
    }
    std::vector<std::uint8_t> prices;
    const auto append = [&](unsigned subtype) {
        m.w8(0x5044a0 + 124, subtype, 0);
        const auto cost = hire_cost(m, 1);
        for (unsigned shift = 0; shift < 32; shift += 8) prices.push_back(cost >> shift);
    };
    for (unsigned side = 0; side < 4; ++side) {
        m.w8(0x4b342e, side, 0);
        for (unsigned sub = 0; sub < 67; ++sub) append(sub);
    }
    for (unsigned sub = 51; sub <= 67; ++sub) {
        m.w8(0x4b3c38 + 32 * sub, 12, 0);
        append(sub);
    }
    suite.report("command hire prices for four factions and class 12", crc32(prices) == price_crc);
}

void command_cursor(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    m.w16(0x4b60ee, 2, 0);
    const auto move = screen.pointer(80 | (80 << 16));
    for (unsigned tick : {1, 2}) {
        const auto result = screen.idle(tick * 80);
        suite.report("level 1 mode 2 cursor frame " + std::to_string(tick),
                     !move.unported && !result.unported && m.u32(0x542530, 0) == tick &&
                     !m.u16(0x4b2640, 0) && m.u16(0x4b60ee, 0) == 2 &&
                     m.u32(0x4c2c2d, 0) == 0x800100b9 && !m.u8(0x4c2d65, 0) &&
                     m.u8(0x5440d9, 0) == tick && crc32(screen.front().pixels) == 0x72b3bd7a);
    }
    constexpr unsigned first = 0x5044a0 + 124, second = first + 124;
    m.w16(first + 69, 2, 0);
    m.w16(second + 69, 0, 0);
    constexpr unsigned cases[][5] = {{0,1,0,0,0}, {1,1,0,0,1}, {1,4,0,0,0}, {1,4,0,4,2}, {1,4,4,4,1}};
    unsigned test = 0;
    for (auto& [head, owner, f1, f2, expected] : cases) {
        m.w16(0x4b2640, head, 0);
        m.w8(first + 24, owner, 0);
        m.w8(first + 16, f1, 0);
        m.w8(second + 16, f2, 0);
        suite.report("command member " + std::to_string(++test),
                     command_member(m) == expected && m.u16(0x4b2640, 0) == head);
    }
}

void panel_hints(Suite& suite, MainMenu& screen) {
#include "panel_hint_refs.inc"
    auto& m = screen.memory;
    m.w32(0x4b2744, 0, 0);
    unsigned tick = 0;
    for (const auto& row : hover) {
        ++tick;
        if (tick == 22) {
            unsigned addr = 0x544016;
            for (auto c : "Ready") m.w8(addr++, c, 0);
            m.w16(0x4b2720, 2, 0);
            m.w32(0x4b2724, 0, 0);
            m.w8(0x4b264c, 0xf8, 0);
        }
        const auto move = screen.pointer(row[0] | (row[1] << 16));
        const auto result = screen.idle(tick * 80);
        std::array<std::uint8_t, 90> message{};
        for (unsigned i = 0; i < message.size(); ++i) message[i] = m.u8(0x544016 + i, 0);
        const auto strip = std::span(screen.front().pixels).subspan(453 * 640, 27 * 640);
        const unsigned actual[] = {m.u32(0x4b271c, 0), m.u16(0x4b2720, 0), m.u32(0x4b2724, 0),
                                   m.u8(0x4b264c, 0), m.u8(0x4b33fb, 0), m.u32(0x556980, 0),
                                   crc32(message), crc32(strip)};
        const bool ok = !move.unported && !result.unported && std::equal(std::begin(actual), std::end(actual), row + 2);
        if (!ok) {
            suite.out << "  stop " << std::hex << (move.unported ? move.unported : result.unported);
            for (auto value : actual) suite.out << ' ' << value;
            suite.out << std::dec << '\n';
        }
        suite.report("level 1 panel hint timer " + std::to_string(tick), ok);
        if (move.unported || result.unported) return;
    }

    // Isolate 0x457f40 after the final tick. No selection, then each
    // race's layout and finally both occupied inventory slots.
    constexpr unsigned t = 0x5044a0 + 124, u = 0x4ea7a0 + 120;
    m.w8(t + 1, 2, 0);
    m.w16(t + 2, 1, 0);
    m.w8(t + 124, 5, 0);
    m.w8(t + 248, 12, 0);
    for (unsigned i = 0; i < std::size(grid); ++i) {
        m.w16(0x4b274c, i != 0, 0);
        m.w8(t, 12 + 10 * ((i + 3) % 4), 0);
        m.w32(u + 22, i == 5 ? 0x30002 : 0, 0);
        std::vector<std::uint8_t> bytes;
        for (unsigned y = 0; y < 480; ++y)
            for (unsigned x = 517; x < 640; ++x) {
                m.w32(0x4c2c25, x | (y << 16), 0);
                m.w32(0x4b271c, 0, 0);
                update_panel_hint(m);
                const auto hint = m.u32(0x4b271c, 0);
                for (unsigned shift = 0; shift < 32; shift += 8)
                    bytes.push_back(static_cast<std::uint8_t>(hint >> shift));
            }
        suite.report("panel hint map " + std::to_string(i), crc32(bytes) == grid[i]);
    }
}

void campaign_opening(Suite& suite, MainMenu& screen, unsigned faction) {
    constexpr unsigned expected[] = {0x4b394681, 0x2ca67b57, 0xb3356293, 0x34febf46};
    constexpr unsigned lengths[] = {14130, 2000, 18549, 18612};
    const unsigned timers = lengths[faction];
    MainMenu::UnitTrace requests;
    requests.checkpoint = 0;
    const auto label = "level " + std::to_string(1 + 7 * faction) + " mode 5 ";
    auto& m = screen.memory;
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    std::vector<std::uint8_t> records, bytes;
    const auto append = [&](unsigned value) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            records.push_back(static_cast<std::uint8_t>(value >> shift));
    };
    const auto capture = [&](unsigned address, unsigned size) {
        bytes.resize(size);
        for (unsigned i = 0; i < size; ++i) bytes[i] = m.u8(address + i, 0);
        append(crc32(bytes));
    };
    for (unsigned frame = 1; frame <= timers; ++frame) {
        if ((faction == 2 && frame == 18527) || (faction == 3 && frame == 18612))
            screen.unit_trace = &requests;
        const auto result = screen.idle(80 * frame);
        screen.unit_trace = nullptr;
        if (result.unported) {
            suite.out << "  stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + "timer " + std::to_string(frame), false);
            return;
        }
        append(m.u32(0x542530, 0));
        append(screen.rng.state());
        capture(0x57a990, 0x4800);
        capture(0x4f1f28, 0x12000);
        capture(0x545190, 0x480);
        capture(0x5425b8, 0x1a5e);
        if (frame == 1) {
            constexpr unsigned first_flip[] = {0x2b37f8d9, 0xd7e8cfad, 0x97dcac66, 0x13159847};
            suite.report(label + "first frame with HUD and cursor", crc32(screen.front().pixels) == first_flip[faction]);
        }
        if (faction == 1 && (frame == 1119 || frame == 1120 || frame == 1121 || frame == timers)) {
            suite.report(label + "loss state timer " + std::to_string(frame),
                         m.u32(0x542530, 0) == std::min(frame, 1120u) && !m.u16(0x4b274e, 0) &&
                         m.u16(0x4b2750, 0) == (frame >= 1120) && !m.u16(0x4b2752, 0));
        }
        if (faction == 3 && frame == 1450) {
            constexpr unsigned actor = 0x5044a0 + 124 * 13;
            suite.report(label + "actor 13 pursuit offsets", m.u32(actor + 29, 0) == 24 &&
                         m.u32(actor + 33, 0) == 36 && m.u8(actor + 37, 0) == 1);
        }
        if (faction == 2 && frame == 1) {
            unsigned hits = 0;
            const auto bucket = m.u32(0x5425ac, 0) + 8 * 346;
            for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0))
                if (m.u16(n + 4, 0) == 1 && m.u16(n + 26, 0) == 304 &&
                    m.u32(n + 10, 0) == 0x8001010f && m.u16(n + 14, 0) == 2 &&
                    m.u16(n + 6, 0) == 141 && m.u16(n + 8, 0) == 176)
                    ++hits;
            suite.report(label + "thing 304 race overlay", hits == 1);
            bytes.clear();
            for (unsigned y = 120; y < 230; ++y) {
                const auto row = screen.front().pixels.begin() + 640 * y + 90;
                bytes.insert(bytes.end(), row, row + 110);
            }
            suite.report(label + "thing 304 viewport", crc32(bytes) == 0xa545ad67);
        }
        if (faction == 2 && frame == 18451) {
            unsigned hits = 0;
            const auto bucket = m.u32(0x5425ac, 0) + 8 * 489;
            for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0))
                if (m.u16(n + 4, 0) == 1 && m.u16(n + 26, 0) == 337 &&
                    m.u32(n + 10, 0) == 0x80010027 && m.u16(n + 14, 0) == 18 &&
                    m.u16(n + 6, 0) == 405 && m.u16(n + 8, 0) == 0xfffc && m.u16(n + 16, 0) == 2)
                    ++hits;
            suite.report(label + "ownerless thing 337 frame", hits == 1);
        }
        if (faction == 2 && frame == 18474) {
            constexpr unsigned actor = 0x5044a0 + 124 * 337;
            const auto unit = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            suite.report(label + "neutral order against 305", m.u16(unit + 2, 0) == 305 &&
                         m.u8(unit + 21, 0) == 1 && m.u16(actor + 25, 0) == 18122);
        }
        if (faction == 2 && frame == 18494) {
            constexpr unsigned actor = 0x5044a0 + 124 * 337;
            const auto unit = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            suite.report(label + "thing 337 adjacent maneuver", m.u32(actor + 4, 0) == 0x5d004e &&
                         m.u32(actor + 16, 0) == 0x80001092 && m.u32(actor + 20, 0) == 2 &&
                         m.u32(unit + 35, 0) == 0x100000);
        }
        if (faction == 2 && frame == 18527) {
            constexpr unsigned actor = 0x5044a0 + 124 * 337;
            constexpr unsigned unit = 0x4ea7a0 + 120 * 28;
            constexpr std::array<unsigned, 3> request{actor, 0, 0x80020088};
            suite.report(label + "thing 337 death", m.u16(unit + 16, 0) == 0 && m.u8(unit + 21, 0) == 2 &&
                         !m.u8(actor + 8, 0) && !m.u32(actor + 20, 0));
            suite.report(label + "thing 337 death sound", std::count(requests.sounds.begin(), requests.sounds.end(), request) == 1);
        }
        if (faction == 2 && frame == 18549) {
            constexpr unsigned actor = 0x5044a0 + 124 * 337;
            constexpr unsigned unit = 0x4ea7a0 + 120 * 28;
            suite.report(label + "thing 337 removal", !m.u32(actor, 0) && !m.u32(actor + 4, 0) &&
                         !m.u32(unit, 0) && !m.u8(unit + 21, 0));
        }
        if (faction == 3 && frame == 18612) {
            constexpr unsigned actor = 0x5044a0 + 124 * 4, item = 0x5044a0 + 124 * 87;
            const auto unit = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            suite.report(label + "actor 4 picks up item 87", m.u32(unit + 22, 0) == 87 &&
                         m.u32(item + 16, 0) == 32 && m.u32(item + 4, 0) == (90 | (129 << 16)));
            constexpr std::array<unsigned, 3> request{actor, 0, 0x800201cc};
            suite.report(label + "item pickup sound", std::count(requests.sounds.begin(), requests.sounds.end(), request) == 1);
        }
        if ((faction == 2 || faction == 3) && frame == 2000)
            suite.report(label + "world through timer 2000", crc32(records) == expected[faction]);
        if (faction || frame < 14126) continue;
        if (frame == 14128) {
            // The entity update has already advanced thing +8. Read
            // the frame queued by 0x4206ba before that update.
            unsigned hits = 0;
            for (unsigned i = 0; i < m.u32(0x5425a0, 0); ++i) {
                const auto bucket = m.u32(0x5425ac, 0) + 8 * i;
                for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0))
                    if (m.u16(n + 4, 0) == 1 && m.u16(n + 26, 0) == 292 && m.u16(n + 14, 0) == 4)
                        ++hits;
            }
            suite.report("level 1 ownerless thing 292 frame", hits == 1);
        }
        bytes.clear();
        for (unsigned y = 136; y < 232; ++y) {
            const auto row = screen.front().pixels.begin() + 640 * y + 530;
            bytes.insert(bytes.end(), row, row + 96);
        }
        suite.report("level 1 mode 5 minimap timer " + std::to_string(frame),
                     crc32(bytes) == (frame < 14128 ? 0xfbe4830d : 0xd9484a1c));
    }
    const auto reference = faction == 2 ? 0xc0b4592e : faction == 3 ? 0xa7c0c6fb : expected[faction];
    suite.report(label + "world through timer " + std::to_string(timers), crc32(records) == reference);
}

void first_campaign_tick(Suite& suite, MainMenu& screen, unsigned scenario, bool returned = false) {
    const auto row = scenario + (returned ? 8 : 0);
    const std::string prefix = returned ? "after briefing return " : "";
    auto& state = screen.memory;
    const unsigned health = scenario >= 4 && scenario < 7 ? 25 - scenario : 0;
    // Restore the original missing-key tips state for all four first ticks.
    state.w32(0x4b2648, 1, 0);
    state.w32(0x4ba514, 1, 0);
    if (health) {
        state.w16(0x4ea7a0 + 37 * 120 + 16, health, 0);
        state.w32(0x61a1ec, 256, 0);
        state.w32(0x4b33ac, 1, 0);
        state.w32(0x4b33b0, 5, 0);
        state.w32(0x4b33b4, 9, 0);
        for (auto a : {0x4c2de8, 0x4c37e8}) state.w32(a, 0x12345678, 0);
        for (unsigned i = 0; i < 8; ++i)
            state.w32(0x580a80 + 0xbe31 + i * 0x7628, 0x12345678, 0);
    }
    if (health == 19) {
        state.w8(0x4b33d0, 1, 0);
        for (unsigned i = 0; i < 288; ++i) state.w32(0x545190 + 4 * i, 0x1db51db5, 0);
    }
    if (health == 19 || health == 20)
        state.w32(0x4c2c25, (230u << 16) | (health == 19 ? 145 : 374), 0);
    MainMenu::AiTrace trace;
    screen.ai_trace = &trace;
    const auto previous = screen.front().pixels.data();
    auto tick = screen.idle(scenario == 7 ? 1216 : 1136);
    std::vector<std::uint8_t> pending;
    bool waited = true;
    if (scenario != 7 && !tick.unported) {
        waited = state.u8(0x5440dd, 0) == 1 && screen.front().pixels.data() == previous;
        pending = screen.back().pixels;
        tick = screen.idle(1178);
    }
    screen.ai_trace = nullptr;
    constexpr unsigned snapshots[][24] = {
#include "game_tick_refs.inc"
    };
    bool equal = waited && !tick.unported && tick.value == 1 && screen.front().pixels.data() != previous;
    if (!equal) suite.out << "  timer stopped at " << std::hex << tick.unported << std::dec << '\n';
    unsigned field = 0;
    std::vector<std::uint8_t> bytes;
    const auto check_field = [&] {
        const auto actual = crc32(bytes);
        if (actual != snapshots[row][field]) {
            equal = false;
            suite.out << "  tick field " << field << " got " << std::hex << actual
                      << " expected " << snapshots[row][field] << std::dec << '\n';
        }
        ++field;
        bytes.clear();
    };
    const auto append = [&](unsigned a, unsigned n) {
        for (unsigned j = 0; j < n; ++j) bytes.push_back(state.u8(a + j, 0));
    };
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>(screen.rng.state() >> shift));
    check_field();
    append(0x4b271c, 6);
    check_field();
    append(0x544016, 90);
    check_field();
    for (unsigned i = 0; i < 50; ++i) {
        const auto record = state.u32(0x5e0ae0 + 4*i, 0);
        bytes.push_back(record ? state.u8(record, 0) : 255);
    }
    check_field();
    for (unsigned t = 0x5044a0; t < 0x5424a0; t += 124) {
        append(t + 16, 4);
        append(t + 41, 4);
        bytes.push_back(state.u32(t + 81, 0) != 0);
    }
    check_field();
    for (unsigned i : {73, 75, 7, 6, 72, 102}) {
        auto a = state.u32(0x5044cd + 124*i, 0);
        for (unsigned j = 0; j < 3; ++j) {
            if (a) {
                append(a, 8);
                a = state.u32(a + 8, 0);
            } else bytes.insert(bytes.end(), 8, 255);
        }
    }
    check_field();
    for (auto [a, n] : {std::pair{0x4b33ac,12}, {0x4c2de8,0x1400}, {0x4ba488,1},
                        {0x556890,2}, {0x4b2648,5}, {0x542530,4}}) {
        append(a, n);
        check_field();
    }
    for (unsigned i = 0; i < 8; ++i) append(0x580a80 + 0xbe31 + i * 0x7628, 0x2400);
    check_field();
    for (auto [a, n] : {std::pair{0x4b33f4, 8}, {0x4b264c, 1}, {0x556980, 9}, {0x4c2120, 16}, {0x4b33d0, 1}}) {
        append(a, n);
        check_field();
    }
    bytes = screen.front().pixels;
    check_field();
    const auto dword = [&](unsigned v) {
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(v >> shift));
    };
    for (auto cell : trace.cells) dword(cell);
    check_field();
    for (const auto& route : trace.routes) {
        for (auto arg : route) dword(arg);
        const auto t = 0x5044a0 + 124 * route[0];
        const auto u = 0x4ea7a0 + 120 * state.u16(t + 2, 0);
        append(t + 16, 8);
        append(t + 9, 1);
        append(t + 0x25, 1);
        append(u + 0x14, 2);
        append(u + 0x23, 4);
        append(u + 0x54, 4);
        const auto head = state.u32(u + 4, 0);
        bytes.push_back(head == state.u32(u + 8, 0));
        bytes.push_back(head != 0);
        if (head) {
            append(head, 8);
            bytes.push_back(state.u32(head + 8, 0) != 0);
        } else bytes.insert(bytes.end(), 9, 0);
    }
    check_field();
    append(0x57a990, 0x4800);
    check_field();
    bytes = std::move(pending);
    check_field();
    append(0x4b2744, 4);
    append(0x5440dd, 1);
    append(0x4c2dae, 1);
    append(0x4c2d55, 2);
    check_field();
    if (!equal) suite.out << "  cells " << trace.cells.size() << " routes " << trace.routes.size() << '\n';
    if (scenario < 4) {
        constexpr unsigned panels[][6] = {
#include "hud_refs.inc"
        };
        for (unsigned y = 0; y < 131; ++y) {
            const auto row = screen.front().pixels.begin() + 640 * y;
            bytes.insert(bytes.end(), row + 518, row + 640);
        }
        const auto panel = crc32(bytes);
        suite.report(prefix + "upper HUD faction " + std::to_string(scenario), panel == panels[scenario + (returned ? 4 : 0)][5]);
        if (panel != panels[scenario + (returned ? 4 : 0)][5]) suite.out << "  upper HUD " << std::hex << panel << std::dec << '\n';
    }
    suite.report(scenario == 7 ? "level 1 first tick at clock 1216" :
                 health ? "level 1 first tick at HP " + std::to_string(health)
                        : prefix + "campaign first tick faction " + std::to_string(scenario), equal);
}

// Repeat the controlled 0x429134 calls in check-level4-ai.py without
// appending to the live renderer's buckets or replacing its sprites.
bool check_house_queue(Memory m) {
    constexpr unsigned buckets = 0x30000000, nodes = buckets + 8192;
    constexpr unsigned fog = 0x545190 + 12 * 86 + 8, phase = 0x503f28 + 7 * 24 + 4;
    std::array<std::uint8_t, 8192 + 36 * 4> scratch{};
    m.map(buckets, std::span<std::uint8_t>(scratch));
    const auto saved_count = m.u32(0x5425a8, 0), saved_buckets = m.u32(0x5425ac, 0);
    const auto saved_nodes = m.u32(0x5425b0, 0), saved_fog = m.u32(fog, 0);
    const auto saved_tick = m.u32(0x542530, 0);
    const auto saved_phase = m.u8(phase, 0);
    m.w32(0x5425ac, buckets, 0);
    m.w32(0x5425b0, nodes, 0);
    bool ok = true;
    for (unsigned test : {0, 1, 2}) {
        scratch.fill(0);
        m.w32(0x5425a8, 0, 0);
        m.w32(0x542530, test == 2 ? 4147 : 4146, 0);
        m.w32(fog, test == 1 ? 128 : 0, 0);
        m.w8(phase, 3, 0);
        queue_thing(m, 1, 0x5044a0 + 124 * 349, 349);
        ok &= m.u8(phase, 0) == (test == 2 ? 3 : 0);
        const auto node = m.u32(buckets + 8 * 4, 0);
        if (test == 1) {
            ok &= !node && m.u32(0x5425a8, 0) == 2;
        } else {
            ok &= m.u32(0x5425a8, 0) == 3 && node == nodes + 72 && m.u16(node + 4, 0) == 1 &&
                m.u16(node + 6, 0) == 0xfffd && m.u16(node + 8, 0) == 0xfff0 &&
                m.u32(node + 10, 0) == 0x80010107 && m.u16(node + 14, 0) == 3 &&
                !m.u16(node + 16, 0) && m.u16(node + 18, 0) == 1 && m.u32(node + 20, 0) == 0x84ad &&
                m.u16(node + 24, 0) == 1 && m.u16(node + 26, 0) == 349;
        }
    }
    m.w32(0x5425a8, saved_count, 0);
    m.w32(0x5425ac, saved_buckets, 0);
    m.w32(0x5425b0, saved_nodes, 0);
    m.w32(fog, saved_fog, 0);
    m.w32(0x542530, saved_tick, 0);
    m.w8(phase, saved_phase, 0);
    return ok;
}

// check-special-recruits.py calls 0x4563b8 directly after level 4 startup.
void special_recruits(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    constexpr unsigned p = 257 * 2;
    const auto setup = [&] {
        m.w32(0x4b6596, 0xffffffff, 0);
        m.w16(0x4b659a, 0, 0);
        for (unsigned i = 1; i < 14; ++i) m.w8(0x4b659a + 10 * i, 1, 0);
    };
    const auto choose = [&] {
        screen.rng.seed(4);
        return screen.release_special(16, 1, 2);
    };
    setup();
    m.w16(0x544190 + p, 9, 0);
    m.w16(0x4b6594, 59, 0);
    const bool created = choose();
    std::vector<std::uint8_t> bytes;
    for (unsigned i = 0; i < 28; ++i) bytes.push_back(m.u8(0x5044a0 + 124 * 437 + i, 0));
    for (unsigned i = 0; i < 42; ++i) bytes.push_back(m.u8(0x4ea7a0 + 120 * 67 + i, 0));
    suite.report("house 163 releases subtype 59", created && screen.rng.state() == 0x4a17ab46 &&
                 crc32(bytes) == 0x1fbc70cb);
    suite.report("duplicate subtype 59 rejected", !choose() && screen.rng.state() == 0x4a17ab46);

    // Prevent creation from changing the list between threshold cases.
    setup();
    m.w16(0x4b26d0, 0, 0);
    m.w8(0x5044a0 + 124 * 163 + 24, 0, 0);
    for (unsigned i = 0; i < 8; ++i) m.w32(0x54418e + 257 * i, 0, 0);
    constexpr unsigned cases[][12] = {
#include "recruit_refs.inc"
    };
    unsigned index = 0;
    for (const auto& [sub, funds, second, count, score, other, flag, amount, side, mission, rival, expected] : cases) {
        m.w16(0x4b6594, sub, 0);
        m.w32(0x544124 + p, funds, 0);
        m.w32(0x544128 + p, second, 0);
        m.w16(0x544130 + p, count, 0);
        m.w16(0x544190 + p, score, 0);
        m.w16(0x54418e + p, other, 0);
        m.w8(0x544139 + p, flag, 0);
        m.w8(0x54415b + p, amount, 0);
        m.w8(0x4b342e, side, 0);
        m.w32(0x4b66e8, mission, 0);
        m.w16(0x54418e, rival, 0);
        suite.report("campaign recruit case " + std::to_string(index++),
                     choose() == expected && screen.rng.state() == 0x4a17ab46);
    }
}

// checks/ww1/check-level4-ai.py captures the first timer before and after 0x499c70.
void start_cliff_search(MainMenu& screen) {
    auto& m = screen.memory;
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    constexpr unsigned cell = 193 * 68;
    m.w16(0x4f1f28 + 2 * cell, 0x31b4, 0);
    m.w32(0x5e1dd0 + 4 * cell, 0x10000, 0);
    screen.search_ground(436, 0x440043, 2);
}

void visible_harvest(Suite& suite, MainMenu& screen) {
    start_cliff_search(screen);
    auto& m = screen.memory;
    constexpr unsigned cell = 193 * 68;
    for (unsigned frame = 1; frame < 172; ++frame) {
        if (screen.idle(80 * frame).unported) {
            suite.report("visible harvest setup " + std::to_string(frame), false);
            return;
        }
    }
    m.w8(0x4c2c24, 0, 0);
    m.w32(0x5440e2, 0x3c3c1e1e, 0);
    m.w32(0x545190 + 4 * 103, 0, 0);
    const auto before = screen.redraw_terrain();
    suite.report("visible harvest before", !before.unported && crc32(screen.terrain().pixels) == 0xcd48fba1);
    // A changed base tile outside the clip must wait for the next full redraw.
    m.w16(0x4d5b78 + 2 * 97 * 31, 0x8001, 0);
    const auto step = screen.idle(80 * 172);
    suite.report("visible harvest clipped", !step.unported && m.u16(0x4f1f28 + 2 * cell, 0) == 0x4000 &&
                 crc32(screen.terrain().pixels) == 0xba142f99);
    std::vector<std::array<unsigned, 9>> sprites;
    for (auto i = m.u32(0x5425a0, 0); i; --i) {
        const auto bucket = m.u32(0x5425ac, 0) + 8 * (i - 1);
        for (auto n = m.u32(bucket, 0); n; n = m.u32(n, 0)) {
            if (m.u16(n + 4, 0) != 1) continue;
            const auto id = m.u16(n + 26, 0);
            if (id != 436 && id != 459) continue;
            sprites.push_back({m.u16(n + 6, 0), m.u16(n + 8, 0), m.u32(n + 10, 0),
                m.u16(n + 14, 0), m.u16(n + 16, 0), m.u16(n + 18, 0), m.u32(n + 20, 0),
                m.u16(n + 24, 0), id});
        }
    }
    suite.report("visible harvest sprites", sprites == std::vector<std::array<unsigned, 9>>{
        {21, 104, 0x8001002f, 29, 2, 2, 0x3284, 3, 436},
        {237, 104, 0x80010029, 1, 2, 2, 0x3944, 3, 459}});
    const auto viewport_crc = [&] {
        const auto& pixels = screen.front().pixels;
        std::vector<std::uint8_t> view;
        view.reserve(518 * 453);
        for (int y = 0; y < 453; ++y) {
            const auto row = pixels.begin() + 640 * y;
            view.insert(view.end(), row, row + 518);
        }
        return crc32(view);
    };
    suite.report("visible harvest presented at 172", viewport_crc() == 0x3cb96535);
    const auto next = screen.idle(80 * 173);
    suite.report("visible harvest presented at 173", !next.unported && viewport_crc() == 0xcd3d4e54);
    const auto after = screen.redraw_terrain();
    suite.report("visible harvest full", !after.unported && crc32(screen.terrain().pixels) == 0x1ae257e6);
}

void cliff_search(Suite& suite, MainMenu& screen, bool delivery) {
    start_cliff_search(screen);
    auto& m = screen.memory;
    constexpr unsigned cell = 193 * 68, component = 0x5e1dd0 + 4 * cell;
    constexpr unsigned expected[] = {
#include "cliff_search_refs.inc"
    };
    constexpr unsigned t = 0x5044a0 + 124 * 436, u = 0x4eba60;
    static_assert(std::size(expected) == 421 + 1041);
    const std::string name = delivery ? "cliff delivery" : "cliff search";
    for (unsigned frame = 0; frame < (delivery ? 1211u : 421u); ++frame) {
        if (delivery && frame == 170) {
            m.w8(0x4b2660, 1, 0);
            m.w16(0x4f1f28 + 2 * (cell + 192), 0x3000, 0);
        }
        const auto stop = frame ? screen.idle(frame * 80).unported : 0;
        std::vector<std::uint8_t> records;
        const auto append = [&](unsigned base, unsigned size) {
            for (unsigned i = 0; i < size; ++i) records.push_back(m.u8(base + i, 0));
        };
        append(t + 4, 20);
        const auto head = m.u32(u + 4, 0);
        records.insert(records.end(), {std::uint8_t(head != 0), 0, 0, 0,
                                       std::uint8_t(head == m.u32(u + 8, 0)), 0, 0, 0});
        append(u + 12, 14);
        append(u + 84, 8);
        append(0x4b3ae4, 4);
        const auto count = m.u32(0x4b3ae4, 0);
        if (count < 30) append(0x5425b8, 9 * (count + 1));
        append(0x4f1f28 + 2 * cell, 2);
        append(component, 4);
        append(0x544d10 + 4 * 103, 4);
        append(0x57cd90 + cell / 8, 1);
        append(0x5044a0 + 124 * 438, 29);
        append(0x5044a0 + 124 * 468, 29);
        append(0x4f1f28 + 2 * (cell + 192), 2);
        append(0x544124 + 2 * 257, 8);
        append(0x587b0a + 3 * 0x7628 + 0x1c0, 2);
        append(0x4ebd30 + 2, 2);
        append(0x4ebd30 + 84, 4);
        append(0x4ebd30 + 97, 8);
        append(0x5044a0 + 124 * 442 + 4, 20);
        append(0x4ebd30 + 20, 2);
        append(0x544124 + 514 + 8, 4);
        append(0x544188 + 514, 4);
        for (unsigned shift = 0; shift < 32; shift += 8)
            records.push_back(static_cast<std::uint8_t>(screen.rng.state() >> shift));
        const auto index = delivery && frame >= 170 ? 421 + frame - 170 : frame;
        const bool matched = !stop && count < 30 && crc32(records) == expected[index];
        suite.report(name + " timer " + std::to_string(frame), matched);
        if (!matched) return;
    }
    constexpr int offsets[] = {-192, 1, 192, -1, 2, 194, 0};
    constexpr unsigned labels[] = {400, 401, 402, 403, 401, 401, 0};
    m.w32(0x612488, 400, 0);
    for (int offset : offsets) m.w32(component + 4 * offset, 400, 0);
    bool split = !remove_obstacle(m, 68, 68).unported && m.u32(0x612488, 0) == 403;
    for (unsigned i = 0; i < std::size(offsets); ++i)
        split &= m.u32(component + 4 * offsets[i], 0) == labels[i];
    suite.report(name + " component split", split);
}

void level4_ai(Suite& suite, MainMenu& screen, bool returned = false) {
    auto& m = screen.memory;
    MainMenu::AiTrace trace;
    screen.ai_trace = &trace;
    m.w32(0x4b2648, 0, 0);
    m.w32(0x4c2c25, 320 + (240 << 16), 0);
    m.w32(0x4b2744, 0, 0);
    const auto step = screen.idle(80);
    screen.ai_trace = nullptr;
    constexpr unsigned a = 0x587b0a + 3 * 0x7628;
    const bool command = !step.unported && m.u32(0x542530, 0) == 1 &&
        screen.rng.state() == (returned ? 0x3a243062u : 0x37fab32du) && m.u32(a, 0) == 0x9a0e0 && m.u32(a + 4, 0) == 0x7808 &&
        m.u16(a + 0x60, 0) == 439 && trace.build_command == std::array<unsigned, 5>{1, 439, 13, 0, 0x25b6};
    suite.report(returned ? "level 4 first AI order after briefing return" : "level 4 first AI construction order", command);
    if (!command) suite.out << "  stop " << std::hex << step.unported << " rng " << screen.rng.state() << std::dec << '\n';
    std::vector<std::uint8_t> records;
    const auto capture = [&](unsigned base, unsigned size, std::initializer_list<unsigned> pointers) {
        const auto start = records.size();
        for (unsigned i = 0; i < size; ++i) records.push_back(m.u8(base + i, 0));
        for (auto offset : pointers) std::fill_n(records.begin() + start + offset, 4, 0);
    };
    if (returned) {
        // check_campaign_replay in check-level4-ai.py. Mode 5 draws an
        // extra HUD random number, so the later orders diverge from mode 4.
        constexpr unsigned worker = 0x5044a0 + 124 * 440;
        bool route = false;
        for (unsigned frame = 1; frame <= 2500; ++frame) {
            if (frame == 1121) {
                trace.routes.clear();
                screen.ai_trace = &trace;
            }
            const auto result = frame == 1 ? step : screen.idle(80 * frame);
            screen.ai_trace = nullptr;
            if (result.unported) {
                suite.out << "  mode 5 timer " << frame << " stop " << std::hex << result.unported << std::dec << '\n';
                break;
            }
            capture(0x542530, 4, {});
            for (unsigned shift = 0; shift < 32; shift += 8)
                records.push_back(static_cast<std::uint8_t>(screen.rng.state() >> shift));
            capture(a, 8, {});
            capture(worker, 124, {45, 49, 81});
            capture(0x4ea7a0 + 120 * m.u16(worker + 2, 0), 120, {4, 8});
            if (frame == 1121) {
                constexpr std::array<unsigned, 4> request{440, 0x005e0025, 0x0062001c, 0x42da38};
                route = std::count(trace.routes.begin(), trace.routes.end(), request) == 1 &&
                        crc32(std::span(records).last(260)) == 0xa0f22359;
            }
        }
        suite.report("level 4 mode 5 worker 440 training route at timer 1121", route);
        const bool trained = records.size() == 260 * 2500 && crc32(records) == 0x4026394d;
        suite.report("level 4 mode 5 worker 440 through timer 2500", trained);
        if (!trained) return;
        constexpr unsigned pixels[] = {0xd3a8525c, 0xd3a8525c, 0xd3a8525c, 0x028c24a3, 0xad05421a};
        for (unsigned frame = 2501; frame <= 3895; ++frame) {
            const auto step = screen.idle(80 * frame);
            if (step.unported) {
                suite.out << "  stop " << std::hex << step.unported << std::dec << '\n';
                suite.report("level 4 mode 5 timer " + std::to_string(frame), false);
                return;
            }
            if (frame < 3891) continue;
            records.clear();
            for (unsigned y = 0; y < 352; ++y) {
                const auto row = screen.front().pixels.begin() + 640 * y;
                records.insert(records.end(), row, row + 288);
            }
            const auto head = m.u32(0x4b9c1c + 4 * 247, 0);
            const auto actual = crc32(records);
            const bool matched = !head && actual == pixels[frame - 3891];
            suite.report("level 4 mode 5 remembered house timer " + std::to_string(frame), matched);
            if (!matched) suite.out << "  bucket " << std::hex << head << " pixels " << actual << std::dec << '\n';
        }
        return;
    }
    for (unsigned id : {388, 389, 390, 435, 439, 454, 455, 464, 465, 466, 467, 542, 544})
        capture(0x5044a0 + 124 * id, 124, {45, 49, 81});
    for (unsigned unit : {15, 16, 17, 39, 43, 58, 59}) capture(0x4ea7a0 + 120 * unit, 120, {4, 8});
    suite.report("level 4 profile 3 assignments and vehicle records",
                 m.u32(0x588070 + 3 * 0x7628, 0) == 3 && crc32(records) == 0xfbfc60e1);
    const std::vector<std::array<unsigned, 4>> routes = {
        {454, 0x33003b, 0x3a0034, 0x42da38}, {455, 0x38003b, 0x3a0034, 0x42da38}};
    const auto group = m.u32(0x5044d1 + 124 * 439, 0);
    bool follow = trace.routes == routes && group && m.u32(group, 0) == 439 && !m.u32(group + 4, 0);
    for (unsigned id : {454, 455}) {
        const unsigned t = 0x5044a0 + 124 * id, u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
        const unsigned head = m.u32(u + 4, 0);
        follow &= !m.u32(t + 49, 0) && m.u16(u + 2, 0) == 467 && m.u8(u + 21, 0) == 6 &&
                  head && head == m.u32(u + 8, 0) && m.u32(head, 0) == 0x390035 &&
                  !m.u32(head + 4, 0) && !m.u32(head + 8, 0);
    }
    suite.report("level 4 vehicle routes, waypoints and group removal", follow);
    const auto node = m.u32(0x4ea7a4 + 120 * 43, 0);
    suite.report("level 4 single worker waypoint", node && node == m.u32(0x4ea7a8 + 120 * 43, 0) &&
                 m.u32(node, 0) == 0x320036 && !m.u32(node + 4, 0) && !m.u32(node + 8, 0));

    // Timer two, including the route consumer after command 129.
    trace.routes.clear();
    screen.ai_trace = &trace;
    const auto second = screen.idle(160);
    screen.ai_trace = nullptr;
    const std::vector<std::array<unsigned, 4>> expected = {
        {386, 0xa30080, 0xa30076, 0x42da38}, {387, 0xa70081, 0xa70077, 0x42da38},
        {388, 0x6a00bb, 0x4d001c, 0x42da38}, {389, 0x4800b6, 0x4d001c, 0x42da38},
        {390, 0xa5007e, 0x4d001c, 0x42da38}, {425, 0x640037, 0x6e0037, 0x42da38},
        {426, 0x64003b, 0x640045, 0x42da38}, {427, 0x660039, 0x66002f, 0x42da38},
        {428, 0x580048, 0x4e0048, 0x42da38}, {429, 0x590047, 0x59003d, 0x42da38},
        {430, 0x59004b, 0x4f0055, 0x42da38}, {431, 0x55004b, 0x4b0055, 0x42da38},
        {432, 0x6c001d, 0x620013, 0x42da38}, {433, 0x6d0020, 0x77002a, 0x42da38},
        {434, 0x6b0022, 0x750022, 0x42da38},
        {436, 0x440044, 0x410047, 0x42da38}, {440, 0x49002a, 0x410047, 0x42da38},
        {441, 0x45002f, 0x3e0044, 0x42da38}, {442, 0x430025, 0x3a0042, 0x42da38},
        {436, 0x440044, 0x4d001c, 0x42da38}};
    suite.report("level 4 second timer route requests", trace.routes == expected &&
                 screen.rng.state() == 0x32c73704 && m.u32(0x542530, 0) == 2);
    const std::vector<std::array<unsigned, 4>> searches = {
        {43, 69, 436, 1}, {68, 68, 436, 1},
        {43, 69, 440, 1}, {42, 73, 440, 1}, {68, 68, 440, 1},
        {43, 69, 441, 1}, {47, 69, 441, 1}, {68, 68, 441, 1},
        {43, 69, 442, 1}, {37, 67, 442, 1}, {59, 51, 442, 1}};
    suite.report("level 4 order 40 ground searches", trace.ground_searches == searches);
    const std::vector<std::array<unsigned, 4>> vehicle_cells = {
        {454, 467, 60, 51}, {454, 467, 60, 52}, {454, 467, 59, 52}, {454, 467, 58, 52},
        {454, 467, 58, 51}, {454, 467, 58, 50}, {454, 467, 59, 50}, {454, 467, 60, 50},
        {455, 467, 60, 55}, {455, 467, 60, 56}, {455, 467, 60, 57}, {455, 467, 59, 57},
        {455, 467, 58, 57}, {455, 467, 58, 56}, {455, 467, 58, 55}, {455, 467, 59, 55}};
    suite.report("level 4 state 6 vehicle scans", trace.vehicle_cells == vehicle_cells);
    const std::vector<std::array<unsigned, 3>> selectors = {
        {0x490812, 0x980e1, 0x7800}, {0x490925, 0x9a0e1, 0x7808},
        {0x49073e, 0x9a0e1, 0x7808}, {0x490812, 0x9a0f1, 0x7808},
        {0x490925, 0x9a0f1, 0x7808}, {0x49097c, 0x1009a0f1, 0x780c}};
    suite.report("level 4 task 11 request words", trace.selectors == selectors &&
                 m.u32(a, 0) == 0x1009a071 && m.u32(a + 4, 0) == 0x780c);
    const std::vector<std::array<unsigned, 2>> distances = {
        {436, 202}, {440, 1261}, {441, 1000}, {442, 1744}};
    suite.report("level 4 task 11 worker and command 129", !second.unported &&
                 trace.worker_distances == distances && m.u16(a + 0xc3, 0) == 436 &&
                 trace.build_command == std::array<unsigned, 5>{1, 436, 129, 0, 0x39dc});
    records.clear();
    const auto capture_unit = [&](unsigned id) {
        const auto t = 0x5044a0 + 124 * id;
        const auto u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
        const auto start = records.size();
        capture(t, 124, {45, 49, 81});
        capture(u, 120, {4, 8});
        const auto head = m.u32(u + 4, 0);
        records[start + 128] = head != 0;
        records[start + 132] = head == m.u32(u + 8, 0);
        if (head) {
            capture(head, 12, {8});
            records[start + 252] = m.u32(head + 8, 0) != 0;
        } else records.resize(start + 256);
    };
    for (unsigned i = 0; i < 15; ++i) capture_unit(expected[i][0]);
    suite.report("level 4 second timer units and waypoints", crc32(records) == 0x73df1c09);
    records.clear();
    for (unsigned id : {436, 439, 440, 441, 442}) capture_unit(id);
    suite.report("level 4 orders 40 and 18 units and waypoints", crc32(records) == 0xc61a4ac2);
    records.clear();
    capture_unit(454);
    capture_unit(455);
    suite.report("level 4 state 6 units and waypoints", crc32(records) == 0x2711f738);
    records.clear();
    capture(0x57a990, 0x4800, {});
    suite.report("level 4 second timer pass maps", crc32(records) == 0x053f0050);

    // check-level4-ai.py captures these same 22 units and four maps
    // after each complete timer, including route consumption.
    constexpr std::array<unsigned, 4> replay[] = {
#include "level4_ai_refs.inc"
    };
    static_assert(std::size(replay) == 49998);
    struct RequestChange { unsigned timer, low, high; };
    constexpr RequestChange requests[] = {
#include "level4_ai_requests.inc"
    };
    static_assert(requests[0].timer == 3);
    unsigned change = 0;
    const auto slot = m.u32(0x5e0ae4, 0);
    const auto countdown = m.u32(slot + 8, 0);
    unsigned frame = 2;
    for (const auto& [rng, checksum, foundation, gathering] : replay) {
        ++frame;
        MainMenu::UnitTrace training;
        training.checkpoint = 0;
        const bool trace_unit = frame == 340 || frame == 866 || frame == 909 || frame == 4145 ||
                                frame == 4148 || frame == 4597 || frame == 4608 ||
                                (frame >= 33184 && frame <= 33186) || (frame >= 33728 && frame <= 33730);
        if (trace_unit) screen.unit_trace = &training;
        const bool trace_ai = frame == 569 || frame == 610 || frame == 626 || frame == 692 || frame == 776 ||
                              frame == 829 || frame == 866 || frame == 881 || frame == 909 || frame == 948 ||
                              frame == 1336 || frame == 1644 || frame == 1704 || frame == 1718 || frame == 1960 ||
                              frame == 1990 || frame == 1994 || frame == 2183 || frame == 2244 ||
                              frame == 2556 || frame == 2688 || frame == 2840 ||
                              frame == 4097 || frame == 4117 || frame == 4118 ||
                              frame == 5160 || frame == 5169 || frame == 9027 || frame == 21289 || frame == 24048 ||
                              frame == 31196 || frame == 31727 || frame == 31728 || frame == 32827 || frame == 32828 ||
                              frame == 33822 || frame == 34075;
        if (trace_ai) {
            trace.house_edge_cells.clear();
            trace.base_cells.clear();
            trace.follow = {};
            trace.house_lookups.clear();
            trace.order = {};
            trace.ground_searches.clear();
            trace.routes.clear();
            trace.training_checks.clear();
            trace.prerequisites.clear();
            trace.retry_refreshes.clear();
            trace.walks.clear();
            trace.staffing_cells.clear();
            trace.task6 = {};
            trace.task7 = {};
            trace.build_command = {};
            trace.research_mask = 0;
            screen.ai_trace = &trace;
        }
        const auto result = screen.idle(80 * frame);
        if (trace_unit) screen.unit_trace = nullptr;
        if (trace_ai) screen.ai_trace = nullptr;
        records.clear();
        for (unsigned i = 0; i < 15; ++i) capture_unit(expected[i][0]);
        for (unsigned id : {436, 439, 440, 441, 442, 454, 455}) capture_unit(id);
        if (frame >= 1381) {
            capture_unit(392);
            capture_unit(444);
        }
        capture(0x57a990, 0x4800, {});
        const auto units = crc32(records);
        records.clear();
        constexpr unsigned player = 0x544122 + 514;
        capture(player + 2, 4, {});
        capture(player + 129, 2, {});
        capture(0x5044a0 + 124 * 437, 124, {});
        capture(0x503f28 + 7 * 25, 7, {});
        capture(0x4b3ae4, 4, {});
        const auto events = m.u32(0x4b3ae4, 0);
        if (events < 30) capture(0x5425b8, 9 * (events + 1), {});
        capture(0x4b26d0, 2, {});
        capture(0x5044dd + 124 * 166, 2, {});
        for (unsigned x = 53; x <= 55; ++x)
            for (unsigned y = 49; y <= 51; ++y)
                capture(0x4f1f28 + 2 * (192 * y + x), 2, {});
        const auto construction = crc32(records);
        records.clear();
        if (frame >= 41) {
            capture(0x5044a0 + 124 * 467, 124, {});
            capture(0x4e9800 + 40 * 4, 40, {});
            capture(0x5440f8 + 514 + 67, 1, {});
            capture(0x5440f8 + 514 + 161, 8, {});
        }
        const auto vehicle_crc = crc32(records);
        records.clear();
        if (frame >= 280) {
            capture(0x4f1f28, 192 * 192 * 2, {});
            capture(0x544d10, 0x480, {});
            for (unsigned id : {438, 468, 469}) capture(0x5044a0 + 124 * id, 124, {});
        }
        if (frame >= 375) {
            capture(player + 18, 6, {});
            capture(player + 191, 4, {});
        }
        if (frame >= 384) {
            capture(0x5044a0 + 124 * 470, 124, {});
            capture(0x4ea7a0 + 120 * 67, 120, {});
            capture(player + 131, 56, {});
            capture(0x57f1f0, 48, {});
        }
        if (frame >= 441) {
            for (unsigned id : {543, 545, 547}) capture(0x5044a0 + 124 * id, 124, {});
            capture(player + 6, 4, {});
        }
        if (frame >= 569) capture(0x587b54 + 3 * 0x7628 + 14 * 11, 11, {});
        if (frame >= 829) {
            capture(0x588070 + 3 * 0x7628, 4, {});
            capture(0x587b54 + 3 * 0x7628, 39 * 11, {});
            capture(player + 73, 71, {});
            capture(0x5044a0 + 124 * 164, 124, {});
            capture(0x5044a0 + 124 * 166, 124, {});
        }
        const auto gathering_crc = crc32(records);
        bool exit_matched = true;
        if (frame == 339 || frame == 340) {
            records.clear();
            capture(player, 257, {});
            capture(0x5044a0 + 124 * 166, 124, {});
            capture(0x4b48ac, 2, {});
            capture(0x5568b0, 4, {});
            capture(0x587b54 + 3 * 0x7628, 39 * 11, {});
            capture(0x5044a0 + 124 * 439 + 63, 4, {});
            exit_matched = crc32(records) == (frame == 339 ? 0xe504fd73 : 0x3c3b12b5);
            if (frame == 340) {
                const std::array<unsigned, 3> sound{0x5117d0, 0, 0x800201ef};
                exit_matched &= std::find(training.sounds.begin(), training.sounds.end(), sound) != training.sounds.end();
            }
        }
        if (change + 1 < std::size(requests) && requests[change + 1].timer == frame) ++change;
        bool assignment_matched = true;
        if (frame == 1336) {
            std::vector<std::array<unsigned, 3>> checks;
            for (unsigned worker : {390, 435, 441, 443, 444}) {
                checks.push_back({worker, 3, 8});
                if (worker == 390 || worker == 443)
                    for (unsigned mask : {2, 4, 16, 1}) checks.push_back({worker, 3, mask});
            }
            assignment_matched = trace.training_checks == checks;
        }
        const auto has_route = [&](unsigned id, unsigned from, unsigned to, unsigned callback = 0x42da38) {
            const std::array<unsigned, 4> route{id, from, to, callback};
            return std::find(trace.routes.begin(), trace.routes.end(), route) != trace.routes.end();
        };
        if (frame == 866 || frame == 909) {
            const std::array<unsigned, 3> sound{frame == 866 ? 0x510188u : 0x511a3cu, 0, 0x800201ef};
            exit_matched = std::find(training.sounds.begin(), training.sounds.end(), sound) != training.sounds.end();
        }
        const auto vehicle = frame == 41 ? 0x969b1f1c : frame < 103 ? 0xf6b02bc5 :
                             frame < 28095 ? 0x2ea8f82c : 0xeb940e8b;
        bool contact_matched = true;
        if (frame >= 4138 && frame <= 4144) {
            const bool hit = frame >= 4142;
            constexpr auto house = 0x503f28 + 7 * 24;
            contact_matched = m.u16(house, 0) == 349 && m.u16(house + 2, 0) == (hit ? 544 : 550) &&
                !m.u8(house + 4, 0) && m.u16(house + 5, 0) == (hit ? 550 : 0) &&
                m.u32(0x5e0ad0, 0) == (hit ? 0xad00b0u : 0u) && m.u8(0x4b6d84, 0) == (hit ? 4146 - frame : 0);
            for (unsigned responder : {548, 549, 552}) {
                const auto u = 0x4ea7a0 + 120 * m.u16(0x5044a0 + 124 * responder + 2, 0);
                contact_matched &= m.u16(u + 2, 0) == (hit ? 425 : 0) && m.u8(u + 21, 0) == hit;
            }
        }
        if ((frame >= 4142 && frame <= 4144) || (frame >= 32931 && frame <= 32935) ||
            (frame >= 33411 && frame <= 33415)) {
            constexpr unsigned damage[] = {0xbac9058a, 0x922c745f, 0x2b566b99};
            constexpr unsigned loss[] = {0x70385bda, 0x70385bda, 0x77d06e34, 0x77d06e34, 0xc9ecaae7};
            constexpr unsigned removal[] = {0x173b2cac, 0xae3e31e6, 0x5bd768a6, 0x89e52dd7, 0x36404e2d};
            const auto expected_pixels = frame < 32931 ? damage[frame - 4142] :
                                         frame < 33411 ? loss[frame - 32931] : removal[frame - 33411];
            std::vector<std::uint8_t> crop;
            for (unsigned y = 0; y < 192; ++y) {
                const auto row = screen.front().pixels.begin() + 640 * y;
                crop.insert(crop.end(), row, row + 288);
            }
            suite.report("level 4 house pixels " + std::to_string(frame), crc32(crop) == expected_pixels);
            if (frame == 4144) suite.report("level 4 house damage queue, fog and wrap", check_house_queue(m));
        }
        if ((frame >= 33726 && frame <= 33730) || (frame >= 34205 && frame <= 34209)) {
            constexpr unsigned expected[] = {0x3646a724, 0x2a6755a9, 0xd08fa6fc, 0xd08fa6fc, 0xd08fa6fc};
            std::vector<std::uint8_t> crop;
            for (unsigned y = 310; y < 448; ++y) {
                const auto row = screen.front().pixels.begin() + 640 * y;
                crop.insert(crop.end(), row + 368, row + 518);
            }
            suite.report("level 4 remembered damage pixels " + std::to_string(frame),
                         crc32(crop) == (frame >= 34205 ? 0xd08fa6fcu : expected[frame - 33726]) &&
                         m.u16(0x503f28 + 7 * 22 + 2, 0) == (frame == 33726 ? 9 : 0));
            if (frame >= 34205) {
                suite.report("level 4 house 347 removal " + std::to_string(frame),
                             m.u16(0x5044a0 + 124 * 347 + 79, 0) == (frame < 34207 ? 3 : 0));
            } else if (frame >= 33728) {
                constexpr std::array<std::array<unsigned, 6>, 2> pair{{
                    {347, 0x80010072, 2, 261, 248, 0}, {347, 0x80010072, 3, 261, 248, 0}}};
                const auto& draws = training.overlays;
                suite.report("level 4 remembered damage overlays " + std::to_string(frame),
                             m.u16(0x5044a0 + 124 * 347 + 79, 0) == 3 &&
                             std::search(draws.begin(), draws.end(), pair.begin(), pair.end()) != draws.end());
            }
        }
        if (frame >= 33182 && frame <= 33186) {
            constexpr unsigned expected[] = {0xa8595d4f, 0x0897382e, 0x58658073, 0x58658073, 0x58658073};
            std::vector<std::uint8_t> crop;
            for (unsigned y = 320; y < 448; ++y) {
                const auto row = screen.front().pixels.begin() + 640 * y;
                crop.insert(crop.end(), row, row + 240);
            }
            suite.report("level 4 house fog pixels " + std::to_string(frame), crc32(crop) == expected[frame - 33182]);
            const auto bank = m.u32(0x4b33ac, 0) ^ 1;
            const auto count = m.u32(0x4b33b0 + bank * 4, 0);
            bool hit = false;
            for (unsigned j = 0; j < count; ++j)
                hit |= m.u16(0x4c2de8 + bank * 2560 + j * 10, 0) == 346;
            suite.report("level 4 house fog hit " + std::to_string(frame),
                         m.u16(0x5044a0 + 124 * 346 + 79, 0) == 5 && hit == (frame < 33184));
            if (frame >= 33184) {
                constexpr std::array<unsigned, 6> rubble{346, 0x800100a4, 0, unsigned(-51), 296, 0};
                suite.report("level 4 house fog overlay " + std::to_string(frame),
                             std::count(training.overlays.begin(), training.overlays.end(), rubble) == 1);
            }
        }
        bool leader_matched = true;
        if (frame >= 4595 && frame <= 4600) {
            constexpr unsigned leader = 0x5044a0 + 124 * 435;
            const auto u = 0x4ea7a0 + 120 * m.u16(leader + 2, 0);
            leader_matched = !m.u32(leader + 20, 0) && m.u16(u + 89, 0) == 0x0505;
            unsigned found = 0;
            for (unsigned i = 1; i <= events; ++i) {
                const auto entry = 0x5425b8 + 9 * i;
                if (m.u16(entry, 0) != 0x9b3) continue;
                const auto kind = m.u8(entry + 7, 0);
                leader_matched &= kind == (found ? 30 : 15) &&
                    m.u16(entry + 3, 0) == (found ? 4597 : 4608) - frame &&
                    m.u16(entry + 5, 0) == (found ? 480 : 384);
                ++found;
            }
            leader_matched &= found == (frame < 4597 ? 2 : 1);
        }
        bool direct_waypoint = true;
        if (frame == 4644) {
            constexpr auto actor = 0x5044a0 + 124 * 430;
            const auto u = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            const auto head = m.u32(u + 4, 0);
            direct_waypoint = head && head == m.u32(u + 8, 0) && m.u32(head, 0) == 0xbd009b &&
                !m.u32(head + 8, 0) && !(m.u32(actor + 16, 0) & 0x80000);
        }
        if (frame >= 5160 && frame <= 5169) {
            constexpr unsigned worker = 0x5044a0 + 124 * 436;
            const auto u = 0x4ea7a0 + 120 * m.u16(worker + 2, 0);
            const auto head = m.u32(u + 4, 0);
            const bool returning = frame == 5169;
            const unsigned from = returning ? 0x2f003a : 0x2f003b;
            const unsigned to = returning ? 0x2f003b : 0x2f003a;
            const bool route = frame == 5168 ? !head : head && m.u32(head, 0) == to;
            const bool search = (frame != 5160 && frame != 5169) ||
                (trace.ground_searches == std::vector<std::array<unsigned, 4>>{{from & 65535, 47, 436, 1}} &&
                 has_route(436, from, to));
            suite.report("level 4 ground search " + std::to_string(frame), route && search &&
                m.u32(worker + 4, 0) == (frame < 5165 ? 0x2f003bu : 0x2f003au) &&
                m.u8(u + 20, 0) == (returning ? 2 : 6) && m.u8(u + 21, 0) == (returning ? 7 : 0x6f));
        }
        if (frame == 7109) {
            const unsigned worker = 0x4ea7a0 + 43 * 120;
            const auto head = m.u32(worker + 4, 0);
            direct_waypoint = head && m.u32(head, 0) == 0x36003e && m.u8(worker + 20, 0) == 2;
        }
        if (frame == 9027) {
            constexpr unsigned worker = 0x4ea7a0 + 43 * 120;
            suite.report("level 4 task 34 command 135", m.u16(a + 0x1c0, 0) == 439 &&
                m.u16(worker + 2, 0) == 166 && m.u32(worker + 97, 0) == 21 && m.u32(worker + 101, 0) == 34 &&
                trace.build_command == std::array<unsigned, 5>{1, 439, 135, 0, 0x39dc} &&
                has_route(439, 0x42002d, 0x4d001c));
        }
        if ((frame >= 33821 && frame <= 33833) || (frame >= 34074 && frame <= 34086) || frame == 34309) {
            constexpr unsigned actor = 0x5044a0 + 124 * 439, unit = 0x4ea7a0 + 120 * 43;
            const unsigned start = frame < 34074 ? 33822 : 34075;
            const bool pending = frame >= start && frame < start + 10;
            const bool ready = !pending && frame != 33821 && frame != 34309;
            const unsigned flags = frame == 33821 ? 0x20 : frame == 34074 ? 0x60 : frame == 34309 ? 0 : 0x40;
            unsigned active = 0;
            bool valid = true;
            for (unsigned j = 1; j <= events; ++j) {
                const auto event = 0x5425b8 + 9 * j;
                if (m.u16(event, 0) != 439 || m.u8(event + 7, 0) != 6) continue;
                ++active;
                valid &= j == (start == 33822 ? 12u : 6u) && m.u16(event + 3, 0) == start + 10 - frame &&
                         m.u16(event + 5, 0) == 10;
            }
            suite.report("level 4 worker 439 event " + std::to_string(frame),
                         valid && active == unsigned(pending) && m.u8(actor + 20, 0) == (ready ? 0x60 : 0x20) &&
                         m.u8(unit + 37, 0) == flags && m.u8(unit + 21, 0) == (frame == 34309 ? 8 : 0) &&
                         m.u8(unit + 97, 0) == 40 &&
                         (frame != 33822 || trace.ground_searches == std::vector<std::array<unsigned, 4>>{
                             {43, 69, 439, 1}, {30, 79, 439, 1}, {134, 187, 439, 1}}) &&
                         (frame != 34075 || trace.ground_searches == std::vector<std::array<unsigned, 4>>{
                             {92, 138, 439, 1}}));
        }
        if (frame >= 33695 && frame <= 33697) {
            constexpr unsigned actor = 0x5044a0 + 124 * 429, unit = 0x4ea7a0 + 120 * 33;
            suite.report("level 4 tile hit " + std::to_string(frame),
                         m.u32(actor + 4, 0) == (frame == 33697 ? 0xb700a8u : 0xb600a7u) &&
                         m.u16(unit + 16, 0) == (frame == 33695 ? 50 : 44) &&
                         m.u8(actor + 28, 0) == frame - 33695 &&
                         (frame != 33696 || events == 17));
        }
        if (frame >= 33411 && frame <= 33413) {
            constexpr unsigned house = 0x5044a0 + 124 * 345, slot = 0x503f28 + 7 * 20;
            const auto node = m.u32(0x4b9c1c + 4 * ((29 * 0x80f0 + 431) % 2048 % 500), 0);
            const bool before = frame == 33411;
            bool cleared = true;
            if (!before) {
                for (unsigned j = 0; j < 124; ++j) cleared &= !m.u8(house + j, 0);
                for (unsigned j = 0; j < 7; ++j) cleared &= !m.u8(slot + j, 0);
            }
            suite.report("level 4 house 345 removal " + std::to_string(frame),
                         cleared && m.u16(0x5044ed + 124 * 343, 0) == (before ? 345 : 346) &&
                         m.u16(0x5044eb + 124 * 346, 0) == (before ? 345 : 343) &&
                         (before ? !node && m.u16(house + 79, 0) == 5 :
                          node && m.u32(node, 0) == 0x80f0 && m.u16(node + 4, 0) == 1 &&
                          m.u16(node + 6, 0) == 2 && !m.u16(node + 8, 0) && m.u16(node + 10, 0) == 4 &&
                          m.u32(node + 12, 0) == 0x80010072 && !m.u32(node + 16, 0)));
        }
        if (frame >= 32931 && frame <= 32933) {
            const bool before = frame == 32931;
            constexpr unsigned house = 0x5044a0 + 124 * 345, event = 0x5425b8 + 9 * 11;
            for (unsigned id : {433, 434}) {
                const auto unit = 0x4ea7a0 + 120 * m.u16(0x5044a0 + 124 * id + 2, 0);
                suite.report("level 4 house response " + std::to_string(id) + " timer " + std::to_string(frame),
                             m.u16(unit + 2, 0) == (before ? 345 : 346) && m.u8(unit + 21, 0) == 1);
            }
            suite.report("level 4 house 345 ownership and scores " + std::to_string(frame),
                         m.u16(0x503f28 + 7 * 20 + 2, 0) == (before ? 2 : 0) &&
                         m.u8(house + 24, 0) == before && m.u16(house + 61, 0) == (before ? 346 : 0) &&
                         m.u16(0x5441a1, 0) == (before ? 345 : 346) &&
                         m.u16(0x5441e3, 0) == (before ? 5 : 4) && m.u8(0x544136, 0) == (before ? 4 : 3) &&
                         m.u32(0x54412c, 0) == (before ? 1750u : 0u) &&
                         m.u32(0x54412c + 514, 0) == (before ? 4750u : 5000u) &&
                         m.u16(0x544132 + 514, 0) == (before ? 0 : 1));
            if (!before)
                suite.report("level 4 house 345 event " + std::to_string(frame),
                             m.u16(event, 0) == 345 && m.u16(event + 3, 0) == 480 - (frame - 32932) &&
                             m.u16(event + 5, 0) == 480 && m.u8(event + 7, 0) == 10);
        }
        if (frame >= 32826 && frame <= 32828) {
            constexpr unsigned actor = 0x5044a0 + 124 * 432, unit = 0x4ea7a0 + 120 * 36;
            const auto goal = frame == 32828 ? 0xb300b4u : 0xb000abu;
            suite.report("level 4 empty pursuit route " + std::to_string(frame),
                         m.u32(actor + 16, 0) == (frame == 32827 ? 0x80080080u : 0x80000082u) &&
                         m.u16(unit + 2, 0) == (frame == 32826 ? 345 : 549) &&
                         m.u32(unit + 84, 0) == goal && (m.u32(unit + 4, 0) != 0) == (frame == 32828) &&
                         (frame == 32826 || trace.follow == std::array<unsigned, 4>{432, 0xb400ad, goal, 0x42da38}));
        }
        if (frame == 31727 || frame == 31728) {
            const auto worker = 0x4ea7a0 + 120 * m.u16(0x5044a0 + 124 * 470 + 2, 0);
            const bool staffed_check = frame == 31727
                ? trace.staffing_cells == std::vector<std::array<int, 2>>{{46, 78}}
                : trace.staffing_cells.empty();
            suite.report("level 4 task 6 dispatch " + std::to_string(frame),
                         staffed_check && trace.task6 == std::array<unsigned, 3>{3, 23, 470} &&
                         (m.u8(worker + 37, 0) & 128) && m.u32(worker + 97, 0) == 0);
        }
        if (frame >= 31195 && frame <= 31197) {
            constexpr unsigned worker = 0x4eba60;
            suite.report("level 4 category 3 research " + std::to_string(frame),
                         m.u32(0x5442fa + 0x90, 0) == (frame == 31195 ? 0x3800u : 0x3808u) &&
                         m.u32(worker + 97, 0) == (frame == 31195 ? 21u : 43u) &&
                         (frame != 31196 || (trace.research_mask == 9 && has_route(436, 0x50001d, 0x4d0020))) &&
                         (frame == 31195 || m.u32(worker + 84, 0) == (frame == 31196 ? 0x4d0020u : 0x530020u)));
        }
        if (frame >= 30350 && frame <= 30352) {
            const bool before = frame == 30350;
            suite.report("level 4 research refund " + std::to_string(frame),
                         m.u32(0x544124 + 514, 0) == (before ? 400u : 1900u) &&
                         m.u32(0x544128 + 514, 0) == (before ? 33000u : 34500u) &&
                         m.u32(0x54412c + 514, 0) == 5000);
        }
        if (frame >= 23091 && frame <= 23093) {
            constexpr unsigned worker = 0x4eba60;
            suite.report("level 4 failed cell payment " + std::to_string(frame),
                         m.u32(worker + 97, 0) == (frame == 23091 ? 7u : 40u) &&
                         m.u8(worker + 21, 0) == (frame == 23093 ? 7 : 0) &&
                         m.u16(worker + 2, 0) == 0 && !(m.u16(worker + 35, 0) & 0x1000));
        }
        if (frame == 24048 || frame == 24077) {
            const bool first_exit = frame == 24048;
            const auto actor = 0x5044a0 + 124 * (first_exit ? 388 : 389);
            const auto unit = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            suite.report("level 4 state 22 exit " + std::to_string(frame),
                         m.u32(actor + 4, 0) == (first_exit ? 0x50001cu : 0x51001cu) &&
                         (!first_exit || has_route(388, 0x50001c, 0x4d0019)) &&
                         m.u8(unit + 28, 0) == 10 && m.u8(unit + 35, 0) == 31 &&
                         m.u32(unit + 97, 0) == 43);
        }
        if (frame == 21289)
            suite.report("level 4 blocked base approach",
                         trace.base_cells == std::vector<unsigned>{0x42002d, 0x42002d, 0x42002c} &&
                         has_route(436, 0x37003f, 0x42002c));
        if (frame == 18577 || frame == 18590) {
            const bool first_exit = frame == 18577;
            const auto actor = 0x5044a0 + 124 * (first_exit ? 389 : 442);
            const auto unit = 0x4ea7a0 + 120 * m.u16(actor + 2, 0);
            suite.report("level 4 state 23 exit " + std::to_string(frame),
                         m.u32(actor + 4, 0) == (first_exit ? 0x50001du : 0x50001cu) &&
                         m.u8(unit + 29, 0) == (first_exit ? 7 : 6) && m.u8(unit + 35, 0) == 27 &&
                         m.u32(unit + 97, 0) == 43);
        }
        if (frame == 16197) {
            const auto worker = 0x4ea7a0 + 120 * m.u16(0x5044a0 + 124 * 439 + 2, 0);
            suite.report("level 4 research route to house 166", m.u16(worker + 2, 0) == 166 &&
                         m.u32(worker + 84, 0) == 0x4d001c);
        }
        if (frame >= 14815 && frame <= 14817) {
            constexpr unsigned orders[] = {21, 40, 7};
            suite.report("level 4 research reassignment " + std::to_string(frame),
                         m.u32(0x4eba60 + 97, 0) == orders[frame - 14815] &&
                         m.u32(0x4eba60 + 101, 0) == (frame == 14817 ? 0x3c1bu : 34u));
        }
        if (frame == 13899)
            suite.report("level 4 mover advances after occupant exits",
                         m.u16(0x5044a0 + 124 * 442 + 8, 0) == 0x0102);
        if (frame == 13800) {
            constexpr unsigned actor = 0x5044a0 + 124 * 447;
            suite.report("level 4 house collision exit", m.u32(actor + 4, 0) == 0x50001c &&
                m.u8(actor + 16, 0) == 0x80 && m.u8(0x4ea7a0 + 120 * 51 + 20, 0) == 2);
        }
        if (frame == 12689 || frame == 12692) {
            constexpr unsigned unit = 0x4ea7a0 + 19 * 120;
            const bool pending = frame == 12689;
            suite.report(pending ? "level 4 event 13 pending" : "level 4 state 20 exit",
                m.u8(0x510280 + 21, 0) == (pending ? 32 : 0) &&
                m.u8(unit + 26, 0) == (pending ? 0 : 1) &&
                m.u8(unit + 35, 0) == (pending ? 30 : 31) &&
                m.u32(unit + 97, 0) == (pending ? 20 : 43));
        }
        if (frame == 10517) {
            constexpr unsigned worker = 0x4eba60;
            // State 9 is transient. The category 3 house-edge search reassigns the worker.
            suite.report("level 4 full load return and reassignment", m.u16(worker + 2, 0) == 29 &&
                !m.u8(worker + 21, 0) && m.u16(worker + 22, 0) && m.u16(worker + 24, 0) &&
                m.u32(worker + 84, 0) == 0x42002d && m.u32(worker + 97, 0) == 44 &&
                m.u32(worker + 101, 0) == 0x2736);
        }
        const bool matched = direct_waypoint && leader_matched && contact_matched &&
            (frame != 4597 || training.expired_leader == 435) &&
            (frame != 4608 || training.recruits == std::vector<unsigned>{
                52, 57, 59, 58, 55, 60, 61, 56, 62, 65, 63, 64, 54, 53}) &&
            !result.unported && m.u32(0x542530, 0) == frame &&
            (frame < 41 || vehicle_crc == vehicle) && gathering_crc == gathering &&
            m.u32(0x5e0ae4, 0) == slot && m.u32(slot + 8, 0) == countdown &&
            m.u32(countdown, 0) == 100 - (frame - 1) % 101 &&
            assignment_matched && exit_matched && events < 30 && construction == foundation &&
            screen.rng.state() == rng && units == checksum &&
            (frame < 4096 || frame > 4117 ||
                (m.u32(0x59e2f0, 0) == (frame == 4096 ? 0xffffffffu : 0x827au) &&
                 m.u32(0x54412c + 514, 0) == (frame < 4117 ? 5000u : 0u) &&
                 m.u8(0x544194 + 514, 0) == (frame < 4117 ? 8 : 10))) &&
            (frame != 4097 || (trace.house_lookups == std::vector<std::array<unsigned, 4>>{
                {425, 348, 0x59e2f0, 0x827a}, {425, 348, 0x59e2f0, 0x827a}} &&
                trace.decision == 2 && trace.order == std::array<unsigned, 18>{
                    425, 349, 0, 425, 349, 349, 0, 349, 425, 0, 21, 425, 349, 4, 0, 425, 349, 0})) &&
            (frame != 4117 || (trace.decision == 0 && trace.order == std::array<unsigned, 18>{
                425, 349, 0, 425, 349, 0, 4, 349, 425, 0, 25, 425, 349, 4, 0, 425, 349, 0})) &&
            (frame != 4145 || training.responses == std::vector<std::array<unsigned, 3>>{
                {425, 548, 0}, {425, 549, 0}, {425, 552, 0}}) &&
            (frame != 4148 || training.house_restart == std::array<unsigned, 3>{425, 8, 1}) &&
            (frame != 4118 || trace.follow == std::array<unsigned, 4>{425, 0xaa00b9, 0xad00b0, 0x42da38}) &&
            (frame != 2556 || (trace.ground_searches.size() == 1 &&
                trace.ground_searches.front() == std::array<unsigned, 4>{56, 45, 436, 1})) &&
            (frame != 2688 || trace.task7 == std::array<unsigned, 3>{3, 25, 0}) &&
            (frame != 2840 || trace.task7 == std::array<unsigned, 3>{3, 25, 553}) &&
            (frame != 2183 || has_route(436, 0x380033, 0x380032)) &&
            (frame != 2244 || has_route(388, 0x50001d, 0x530020)) &&
            (frame != 1990 || has_route(436, 0x3b0032, 0x380033)) &&
            (frame != 1994 || has_route(435, 0x5a0029, 0x520032)) &&
            (frame != 1960 || std::find(trace.walks.begin(), trace.walks.end(),
                std::array<unsigned, 3>{0x511754, 435, 0}) != trace.walks.end()) &&
            (frame != 1644 || has_route(444, 0x50001d, 0x53001a)) &&
            (frame != 1704 || (has_route(441, 0x4e001c, 0x4d001c, 0x42df78) &&
                trace.retry_refreshes == std::vector<std::array<unsigned, 2>>{
                    {0x57cd90, 0x4d001c}, {0x57a990, 0x4d001c}, {0x57df90, 0x4d001c}, {0x57bb90, 0x4d001c}})) &&
            (frame != 1718 || (!trace.prerequisites.empty() &&
                trace.prerequisites.front() == std::array<unsigned, 3>{3, 28, 0})) &&
            (frame != 569 || trace.build_command == std::array<unsigned, 5>{1, 441, 131, 0, 0x499c}) &&
            (frame != 948 || (trace.ground_searches.size() == 1 &&
                trace.ground_searches.front() == std::array<unsigned, 4>{70, 65, 440, 1})) &&
            (frame != 829 || trace.build_command == std::array<unsigned, 5>{1, 441, 98, 27, 7}) &&
            (frame != 866 || has_route(390, 0x50001c, 0x4d0019)) &&
            (frame != 881 || has_route(436, 0x3e0037, 0x3f0038)) &&
            (frame != 909 || has_route(441, 0x65001c, 0x68001f)) &&
            (frame != 776 || (has_route(439, 0x340036, 0x310039) &&
                !m.u16(0x587b54 + 3 * 0x7628 + 11 * 2, 0))) &&
            (frame != 692 || (trace.ground_searches.size() == 1 &&
                trace.ground_searches.front() == std::array<unsigned, 4>{58, 51, 442, 1})) &&
            (frame != 610 || (trace.house_edge_cells.size() == 384 && crc32(trace.house_edge_cells) == 0x4dabce0f)) &&
            (frame != 626 || trace.build_command == std::array<unsigned, 5>{1, 390, 97, 4, 0}) &&
            m.u32(a, 0) == requests[change].low && m.u32(a + 4, 0) == requests[change].high;
        suite.report("level 4 AI timer " + std::to_string(frame), matched);
        if (!matched) {
            suite.out << "  stop " << std::hex << result.unported << " rng " << screen.rng.state()
                      << " records " << units << " foundation " << construction
                      << " requests " << m.u32(a, 0) << " " << m.u32(a + 4, 0)
                      << " vehicle " << vehicle_crc << " gathering " << gathering_crc
                      << " exit " << crc32(records) << std::dec << '\n';
            break;
        }
    }
}

// check-trigger-dispatch.py checks the same slot during full WW.EXE timers.
// Exercise the evaluator independently of the subsequent AI updates.
void immediate_trigger(Suite& suite, MainMenu& screen) {
    auto& m = screen.memory;
    constexpr unsigned first = 0x5044a0 + 433 * 124, second = first - 124;
    constexpr unsigned flags = 0x4ea7a0 + 37 * 120 + 35;
    const auto slot = m.u32(0x5e0ae4, 0);
    const auto args = m.u32(slot + 8, 0);
    const auto reload = m.u32(args + 8, 0);
    const auto selector = m.u32(reload + 8, 0);
    const auto list = [&](unsigned n, std::initializer_list<unsigned> expected) {
        for (auto id : expected) {
            if (!n || m.u32(n, 0) != id) return false;
            n = m.u32(n + 4, 0);
        }
        return n == 0;
    };
    bool ok = m.u32(args, 0) == 0 && m.u16(first + 2, 0) == 37 && m.u16(second + 2, 0) == 36;
    for (unsigned tick = 1; tick <= 203; ++tick) {
        if (tick == 102) m.w32(flags, m.u32(flags, 0) & ~0x400u, 0);
        const auto step = screen.evaluate_triggers();
        ok &= !step.unported && m.u32(0x5e0ae4, 0) == slot && m.u32(slot, 0) == 5 &&
              m.u32(slot + 4, 0) == 4 && !m.u16(slot + 16, 0) && m.u32(slot + 8, 0) == args &&
              m.u32(args, 0) == 100 - (tick - 1) % 101 && !m.u32(args + 4, 0) &&
              m.u32(reload, 0) == 100 && !m.u32(reload + 4, 0) &&
              m.u32(selector, 0) == 3 && m.u32(selector + 4, 0) == 2 && !m.u32(selector + 8, 0) &&
              (m.u32(flags, 0) & 0x400) && !(m.u32(first + 16, 0) & 0x800) &&
              !m.u32(first + 41, 0) && !m.u32(first + 45, 0) &&
              m.u32(second + 41, 0) == 4 && !m.u32(second + 45, 0) &&
              list(m.u32(first + 81, 0), {1}) && list(m.u32(second + 81, 0), {1}) &&
              list(m.u32(first + 49, 0), {434, 432, 433}) && list(m.u32(second + 49, 0), {434, 432, 433}) &&
              list(m.u32(slot + 12, 0), {433,432,434,427,426,425,445,446,430,429,448,428,447,431,451,450,
                  453,449,440,452,443,441,459,436,444,435,442,455,458,439,454,456,457});
        if (!ok || tick == 1 || tick == 102 || tick == 203)
            suite.report("level 4 immediate trigger through tick " + std::to_string(tick), ok);
        if (!ok) {
            suite.out << "  evaluator stopped at " << std::hex << step.unported << std::dec << '\n';
            break;
        }
    }
}

struct CaptureFiles final : CaptureIO {
    unsigned taken = 0, probes = 0, closes = 0;
    bool fail = false;
    std::string name;
    std::vector<std::uint8_t> bytes;
    std::vector<std::size_t> sizes;
    bool exists(const char*) override { return probes++ < taken; }
    bool open(const char* path) override {
        name = path;
        return !fail;
    }
    void write(std::span<const std::uint8_t> data) override {
        sizes.push_back(data.size());
        bytes.insert(bytes.end(), data.begin(), data.end());
    }
    void close() override { ++closes; }
    bool valid(MainMenu& menu) const {
        if (sizes != std::vector<std::size_t>{824, 307200} || closes != 1) return false;
        const auto& b = bytes;
        std::vector<std::uint8_t> header(b.begin(), b.begin() + 48);
        header.insert(header.end(), b.begin() + 816, b.begin() + 824);
        const auto& colours = menu.palette().entries();
        for (unsigned i = 0; i < 256; ++i)
            if (!std::equal(b.begin() + 48 + 3*i, b.begin() + 51 + 3*i, colours.begin() + 4*i)) return false;
        return crc32(header) == 0x4ea5a369 &&
               std::equal(b.begin() + 824, b.end(), menu.front().pixels.begin());
    }
};

// checks/ww1/check-screen-capture.py drives the F9 and Ctrl+S handlers in WW.EXE.
void menu_captures(Suite& suite, MainMenu& menu) {
    CaptureFiles files;
    menu.capture_io = &files;
    auto& m = menu.memory;
    const auto previous = m.u32(0x4b25a4, 0);
    const auto press = [&](unsigned handler, unsigned taken, bool fail = false) {
        files = CaptureFiles{};
        files.taken = taken;
        files.fail = fail;
        m.w32(0x4b25a4, handler, 0);
        const auto result = menu.input(0x100, 0x78, [](unsigned) {});
        return result.value == 1 && !result.unported && !m.u32(0x4b4af8, 0) &&
               m.u32(0x4b25a4, 0) == handler && files.probes == std::min(100u, taken + 1);
    };
    suite.report("F9 all names taken", press(0x468bf0, 100) && files.name.empty() && files.bytes.empty());
    suite.report("F9 options open failure", press(0x4713e8, 0, true) && files.name == "WW00.lbm" &&
                 files.bytes.empty() && !files.closes);
    suite.report("F9 briefing capture", press(0x46c06c, 2) && files.name == "WW02.lbm" && files.valid(menu));
    suite.report("F9 repeated menu capture", press(0x468bf0, 99) && files.name == "WW99.lbm" && files.valid(menu));
    m.w32(0x4b25a4, previous, 0);
    menu.capture_io = nullptr;
}

// The same WW.EXE probe enters 0x41fd58 with no selected thing.
void gameplay_captures(Suite& suite, MainMenu& menu) {
    CaptureFiles files;
    menu.capture_io = &files;
    auto& m = menu.memory;
    m.w16(0x4b2640, 0, 0);
    m.w16(0x4b274c, 0, 0);
    const auto press = [&](bool ctrl, bool shift, bool alt, bool tips, unsigned taken, bool fail = false) {
        files = CaptureFiles{};
        files.taken = taken;
        files.fail = fail;
        m.w32(0x4b2648, tips, 0);
        const auto result = menu.input(0x100, 'S', [](unsigned) {}, {ctrl, shift, alt, false});
        const bool invoked = ctrl && !alt && !tips;
        return !result.unported && result.value == unsigned(invoked) && !m.u32(0x4b4af8, 0)
            && m.u32(0x4b25a4, 0) == 0x41fd58
            && files.probes == (invoked ? std::min(100u, taken + 1) : 0u);
    };
    suite.report("game S without Ctrl", press(false, false, false, false, 0) && files.name.empty());
    suite.report("game Ctrl+Alt+S", press(true, false, true, false, 0) && files.name.empty());
    suite.report("game Ctrl+S during tips", press(true, false, false, true, 0) && files.name.empty());
    suite.report("game Ctrl+S all names taken", press(true, false, false, false, 100) && files.name.empty());
    suite.report("game Ctrl+Shift+S open failure", press(true, true, false, false, 0, true) &&
                 files.name == "WW00.lbm" && files.bytes.empty() && !files.closes);
    suite.report("game Ctrl+S capture", press(true, false, false, false, 1) &&
                 files.name == "WW01.lbm" && files.valid(menu));
    suite.report("game Ctrl+Shift+S capture", press(true, true, false, false, 3) &&
                 files.name == "WW03.lbm" && files.valid(menu));
    menu.capture_io = nullptr;
}

void level2_approach(Suite& suite, MainMenu& screen, unsigned funds) {
    static constexpr unsigned refs[][12] = {
#include "result_approach_refs.inc"
    };
    static_assert(std::size(refs) == 2 * 160);
    auto& m = screen.memory;
    constexpr unsigned vehicle = 0x5044a0 + 124 * 33;
    constexpr unsigned actor = 0x5044a0 + 124 * 4, unit = 0x4ea7a0 + 120 * 36;
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    auto result = unlink(m, maps, 4, 4, 4);
    if (result.unported) throw Unmapped{result.unported};
    m.w32(actor + 4, 66 | (39 << 16), 0);
    result = link(m, maps, 4, 66, 39);
    if (result.unported) throw Unmapped{result.unported};
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    m.w32(0x544124, funds, 0);
    m.w32(0x5440e2, 0x321d190e, 0);
    result = screen.redraw_terrain();
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned address, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(address + i, 0));
    };
    const auto hash = [&](unsigned address, unsigned size) {
        bytes.clear();
        append(address, size);
        return crc32(bytes);
    };
    for (unsigned at = 1; at <= 160; ++at) {
        if (!result.unported && (at == 11 || at == 13)) {
            const unsigned point = at == 11 ? 396 | (252 << 16) : 296 | (262 << 16);
            result = screen.pointer(point);
            for (unsigned message : {0x201, 0x202})
                if (!result.unported) result = screen.input(message, point, [](unsigned) {});
        }
        MainMenu::UnitTrace trace;
        trace.checkpoint = 0;
        screen.unit_trace = &trace;
        if (!result.unported) result = screen.idle(1200 + 80 * at);
        screen.unit_trace = nullptr;
        bytes.clear();
        append(0x544124, 4); append(0x4e9834, 8); append(0x4b2640, 2); append(0x4b274c, 2);
        append(actor, 124); append(unit, 4); append(unit + 12, 108);
        append(0x4b2659, 5); append(0x4b271c, 6); append(0x4da378, 360);
        append(0x4da4e8, 8); append(0x5440e2, 4);
        const auto passenger = crc32(bytes);
        const unsigned actual[] = {m.u32(0x542530, 0), screen.rng.state(), hash(vehicle, 124),
            hash(0x4e9828, 40), hash(0x57a990, 0x4800), hash(0x4f1f28, 0x12000),
            crc32(screen.front().pixels), hash(0x5425b8, 0x1a5e), hash(0x544098, 8),
            m.u32(0x4b3ae4, 0), m.u8(0x54403d, 0), passenger};
        const auto& expected = refs[(funds - 99) * 160 + at - 1];
        const std::array<unsigned, 3> loop{vehicle, 1, 0x80020063}, depart{vehicle, 0, 0x800200b8};
        const bool moving = at <= 8 || (at >= 121 && at <= 147);
        const bool sound = std::count(trace.sounds.begin(), trace.sounds.end(), loop) == moving &&
                           std::count(trace.sounds.begin(), trace.sounds.end(), depart) == (at == 121);
        const bool ok = !result.unported && sound && std::equal(std::begin(actual), std::end(actual), expected);
        suite.report("level 2 vehicle approach " + std::to_string(funds) + " timer " + std::to_string(at), ok);
        if (!ok) {
            suite.out << "  stop " << std::hex << result.unported << " sound " << sound;
            for (unsigned k = 0; k < std::size(actual); ++k)
                if (actual[k] != expected[k]) suite.out << " [" << k << "] " << actual[k] << " want " << expected[k];
            suite.out << std::dec << '\n';
            if (result.unported) return;
        }
    }
}

void prepare_level2_cargo(Memory& m, unsigned cargo) {
    constexpr unsigned vehicle = 0x5044a0 + 124 * 33;
    m.w8(vehicle + 16, m.u8(vehicle + 16, 0) & ~2, 0);
    std::array<std::uint8_t, kPassMapsSize> maps;
    for (unsigned i = 0; i < maps.size(); ++i) maps[i] = m.u8(kPassMaps + i, 0);
    constexpr unsigned positions[][2] = {{56,38}, {56,39}, {56,40}, {57,38}, {58,38}};
    constexpr unsigned riders[] = {1, 3, 3, 3, 5};
    for (unsigned id = 4; id < 4 + riders[cargo - 1]; ++id) {
        const unsigned t = 0x5044a0 + 124 * id;
        const unsigned u = 0x4ea7a0 + 120 * m.u16(t + 2, 0);
        const auto old = unlink(m, maps, id, m.u8(t + 4, 0), m.u8(t + 6, 0));
        if (old.unported) throw Unmapped{old.unported};
        if (id >= 7) m.w8(t + 24, 1, 0);
        const auto [x, y] = positions[id - 4];
        m.w16(t + 4, x, 0);
        m.w16(t + 6, y, 0);
        const auto placed = link(m, maps, id, x, y);
        if (placed.unported) throw Unmapped{placed.unported};
        m.w16(u + 2, 33, 0);
        m.w8(u + 21, 6, 0);
    }
    for (unsigned i = 0; i < maps.size(); ++i) m.w8(kPassMaps + i, maps[i], 0);
    constexpr unsigned funds[] = {100, 5000, 99, 200, 500};
    m.w32(0x544124, funds[cargo - 1], 0);
}

unsigned level2_cargo_crc(const Memory& m, unsigned cargo) {
    std::vector<std::uint8_t> bytes;
    const auto append = [&](unsigned addr, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(addr + i, 0));
    };
    append(0x544124, 4);
    append(0x4e9834, 8);
    append(0x5044a0 + 124 * 33 + 24, 1);
    append(0x5044a0 + 124 * 4, 372);
    append(0x4ea7a0 + 120 * 36, 360);
    append(0x54413e, 1);
    append(0x544199, 8);
    append(0x4b271c, 6);
    append(0x4da378, 360);
    append(0x4da4e8, 8);
    if (cargo == 5) {
        append(0x5044a0 + 124 * 7, 248);
        append(0x4ea7a0 + 120 * 4, 120);
        append(0x4ea7a0 + 120 * 11, 120);
    }
    return crc32(bytes);
}

std::vector<std::uint8_t> briefing_files(Suite& suite, MainMenu& screen, bool short_write = false, unsigned roster = 0) {
    struct Case {
        unsigned y, accept, bitmap, release, front, back, timer, next_front, next_back;
    };
    constexpr Case cases[] = {
#include "briefing_files_refs.inc"
    };
    constexpr Case failed[] = {
#include "briefing_short_refs.inc"
    };
    constexpr Case sparse[] = {
#include "briefing_roster2_refs.inc"
    };
    constexpr Case full[] = {
#include "briefing_roster6_refs.inc"
    };
    unsigned writes = 0, prompts = 0;
    if (short_write) {
        screen.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
            if (style == 0x14 && title == "An ERROR has occurred" &&
                body == "could not write base set array (03 1)\n\nAbort game?") ++prompts;
            return 7u;
        };
    }
    auto& m = screen.memory;
    const auto sleep = [](unsigned) {};
    auto result = open_first_briefing(screen);
    const auto tick = [&](unsigned now) {
        if (!result.unported) result = screen.idle(now);
    };
    const auto click = [&](unsigned point) {
        if (!result.unported) result = screen.pointer(point);
        if (!result.unported) result = screen.input(0x201, point, sleep);
        if (!result.unported) result = screen.input(0x202, point, sleep);
    };
    std::vector<std::uint8_t> stream;
    unsigned now = 124;
    std::span<const Case> route = cases;
    if (short_write) route = failed;
    constexpr unsigned roster_fields[][2] = {{0x4b66e8,4},{0x4b6f20,68},{0x5e14e0,960},{0x5e18a0,992}};
    if (roster) {
        if (roster == 2) route = sparse;
        else route = full;
        constexpr unsigned types[] = {12,22,32,42,52,55,58,61};
        m.w32(0x4b66e8, roster, 0);
        for (unsigned i = 0; i < 8; ++i) {
            m.w8(0x5e18a0 + 124*i, types[i], 0);
            m.w8(0x5e18a0 + 124*i + 1, 2, 0);
            m.w8(0x5e18a0 + 124*i + 24, 1, 0);
            m.w8(0x5e14e0 + 120*i + 43, 77 + i, 0);
            m.w32(0x4b6f20 + 4*i, roster == 6 || i == 0 || i == 7, 0);
            m.w32(0x4b6f40 + 4*i, roster == 6 || i == 7, 0);
        }
        tick(now += 62);
    }
    const std::string prefix = roster ? "roster " + std::to_string(roster) + " " :
                               short_write ? "continued save " : "briefing files ";
    for (const auto& c : route) {
        if (roster && c.y == 355) {
            for (auto [at, size] : roster_fields)
                for (unsigned i = 0; i < size; ++i) m.w8(at + i, 0, 0);
        }
        unsigned dialogs = 0, files = 0;
        bool valid = true;
        screen.choose_file = [&](const MainMenu::FileDialog& dialog) {
            ++dialogs;
            valid &= dialog.save == (c.y == 380) && crc32(dialog.background) == c.bitmap &&
                     m.u8(0x4b74bc, 0) == 1;
            return std::string(c.accept ? "BRIEF.SAV" : "");
        };
        screen.open_save = [&](const std::string& path) -> MainMenu::SaveSink {
            ++files;
            if (path != "BRIEF.SAV") return {};
            stream.clear();
            return [&](std::span<const std::uint8_t> bytes) {
                if (short_write && ++writes == 6) return std::size_t(0);
                stream.insert(stream.end(), bytes.begin(), bytes.end());
                return bytes.size();
            };
        };
        screen.read_game = [&](const std::string& path) {
            ++files;
            return path == "BRIEF.SAV" ? std::optional(stream) : std::nullopt;
        };
        click(580 | c.y << 16);
        if (short_write)
            suite.report("briefing continued save", prompts == 1 && stream.size() == 879168 &&
                         crc32(stream) == 0xc529afb7);
        else if (c.accept && c.y == 380)
            suite.report(prefix + "save stream", stream.size() == 879169 &&
                         crc32(stream) == (roster == 2 ? 0x0829ffa2u : roster == 6 ? 0xa6ad4580u : 0xf4427b46u));
        for (unsigned step = 0; step < 2; ++step) {
            if (step) tick(now += 62);
            constexpr unsigned fields[][2] = {{0x4b25a4,4},{0x4b6e84,8},{0x4b74b8,5},{0x4b6f1c,1},
                {0x4b2744,4},{0x4b33c4,4},{0x4c2c24,1},{0x5e1d02,1},{0x4b271c,6},{0x4c29ec,4}};
            std::vector<std::uint8_t> bytes;
            for (auto [at, size] : fields)
                for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at + i, 0));
            if (roster) {
                for (auto [at, size] : roster_fields)
                    for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at + i, 0));
            }
            const auto state = crc32(bytes), front = crc32(screen.front().pixels), back = crc32(screen.back().pixels);
            const bool ok = !result.unported && dialogs == 1 && files == c.accept && valid &&
                state == (step ? c.timer : c.release) && front == (step ? c.next_front : c.front) &&
                back == (step ? c.next_back : c.back);
            suite.report(prefix + std::to_string(now) + (step ? " timer" : " release"), ok);
            if (!ok) suite.out << "  stop " << std::hex << result.unported << " state " << state << " pages "
                               << front << " " << back << " file " << crc32(stream) << std::dec << '\n';
        }
        screen.choose_file = {};
        screen.open_save = {};
        screen.read_game = {};
        if (result.unported) break;
    }
    if (roster && !result.unported) {
        // Supply the mission placeholders after Load, before 0x447572.
        const unsigned count = roster == 2 ? 1 : 8;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned t = 0x5044a0 + 124 * (101 + i);
            m.w8(t + 1, 2, 0);
            m.w16(t + 2, 36 + i, 0);
            m.w16(t + 4, 30 + i, 0);
            m.w16(t + 6, 50 + i, 0);
            m.w16(t + 14, 201 + i, 0);
            m.w8(t + 24, 90 + i, 0);
        }
        const auto placed = place_carried(m, {});
        std::vector<std::uint8_t> records;
        const auto append = [&](unsigned at, unsigned size) {
            for (unsigned i = 0; i < size; ++i) records.push_back(m.u8(at + i, 0));
        };
        append(0x4b6f20, 68);
        append(0x5e14e0, 960);
        append(0x5e18a0, 992);
        for (unsigned i = 0; i < count; ++i) {
            append(0x5044a0 + 124 * (101 + i), 124);
            append(0x4ea7a0 + 120 * (36 + i), 120);
        }
        const bool match = !placed.unported && crc32(records) == (roster == 2 ? 0x0efbe342u : 0xdf6516a9u);
        suite.report(prefix + "placement after load", match);
        if (!match) suite.out << "  stop " << std::hex << placed.unported << " records "
                               << crc32(records) << std::dec << '\n';
    }
    if (short_write) screen.file_message = {};
    return stream;
}

#include "persistent_save_checks.inc"

void save_write_exit(Suite& suite, MainMenu& screen, unsigned fail) {
    bool ok = !open_first_briefing(screen).unported;
    unsigned writes = 0, dialogs = 0, exits = 0;
    screen.choose_file = [](const MainMenu::FileDialog&) { return std::string("FAIL.SAV"); };
    screen.open_save = [&](const std::string&) -> MainMenu::SaveSink {
        if (!fail) return {};
        return [&](std::span<const std::uint8_t> bytes) {
            ++writes;
            ok &= bytes.size() == (writes == 1 ? 6u : writes <= 4 ? 4u : 1u);
            if (writes == 2) screen.memory.w32(0x4da4e0, 0x00434241, 0x444b51);
            return bytes.size() - (writes == fail);
        };
    };
    screen.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
        constexpr const char* messages[] = {"Cannot write game data.", "Could not write save info (00)",
                                            "Could not write save info (01)",
                                            "could not write ABC info (00)", "could not write ABC info (01)",
                                            "could not write base set array (03 0)",
                                            "could not write base set array (03 1)"};
        ++dialogs;
        ok &= style == 0x14 && title == "An ERROR has occurred" &&
              body == std::string(messages[fail]) + "\n\nAbort game?";
        return 6u;
    };
    screen.post_close = [&] { ++exits; };
    constexpr unsigned point = 580 | (380 << 16);
    ok &= !screen.pointer(point).unported;
    for (auto event : {0x201, 0x202}) ok &= !screen.input(event, point, [](unsigned) {}).unported;
    suite.report("save write exit " + std::to_string(fail), ok && exits == 1 && dialogs == 1 && writes == fail);
}

void save_load_exit(Suite& suite, MainMenu& screen, unsigned which,
                    std::span<const std::uint8_t> saved = {}) {
    const auto sleep = [](unsigned) {};
    constexpr unsigned point = 100 | (240 << 16);
    bool ok = !screen.enter().unported && !screen.pointer(point).unported && !screen.idle(62).unported;
    unsigned calls = 0, exits = 0;
    if (which == 10) screen.load_pump = [&] { screen.memory.w16(0x4d5b78, 0xa5a5, 0x444c75); };
    screen.choose_file = [](const MainMenu::FileDialog&) { return std::string("HEADER.SAV"); };
    screen.read_game = [which, saved](const std::string&) {
        if (which >= 12) {
            std::size_t end = 10;
            if (which == 14) end = saved.empty() ? 0 : saved.size() - 1;
            else {
                // Skip the eleven tables, frame, time and player records.
                for (unsigned i = 0; i < 14 + which - 12; ++i) {
                    if (end + 8 > saved.size()) return std::optional<std::vector<std::uint8_t>>{};
                    const auto word = [&](std::size_t at) {
                        return unsigned(saved[at]) | unsigned(saved[at+1]) << 8 |
                               unsigned(saved[at+2]) << 16 | unsigned(saved[at+3]) << 24;
                    };
                    end += 8 + word(end) * word(end + 4);
                }
            }
            return std::optional(std::vector<std::uint8_t>(saved.begin(), saved.first(end).end()));
        }
        std::vector<std::uint8_t> file{'W','A','R','S','A','V',1,0,0,0};
        if (which == 0) file[0] = 'B';
        if (which == 1) file[6] = 2;
        if (which == 2) file.clear();
        if (which == 3) file.resize(6);
        if (which >= 5) file.insert(file.end(), {std::uint8_t(which == 5 ? 2 : 1), 0, 0, 0});
        if (which >= 7) file.insert(file.end(), {std::uint8_t(which == 7 ? 9 : 8), 0, 0, 0});
        if (which == 8) file.resize(25);
        if (which == 9) file.resize(26);
        if (which == 10) {
            file.resize(26);
            file.insert(file.end(), {1,0,0,0, 0,0,0,0, 2,0,0,0, 1,0,0,0, 0x37});
        }
        if (which == 11) file[10] = 0;
        return std::optional(file);
    };
    screen.file_message = [&](unsigned style, const std::string& title, const std::string& body) {
        ++calls;
        if (which < 2) {
            ok &= style == 0x44 && title == "Warning message" && body.ends_with("Continue game?");
            return 7u;
        }
        constexpr const char* errors[] = {
            "Could not read save info (00)", "Could not read save info (01)",
            "could not read base set array info (00)", "base set array size too large (00)",
            "could not read base set array info (01)", "base set array size too large (01)",
            "Could not read base set array (02\t7)", "could not read border set array info (00)",
            "Could not read terrain map (02\t0)", "Could not read base set array (02\t0)",
            "could not read rightclicked info (00)", "could not read selid info (00)",
            "Could not read inn packages (02\t44)"
        };
        if (which == 10) ok &= screen.memory.u16(0x4d5b78, 0x444caf) == 0xa537;
        ok &= style == 0x14 && title == "An ERROR has occurred" &&
              body == std::string(errors[which - 2]) + "\n\nAbort game?";
        return 6u;
    };
    screen.post_close = [&] { ++exits; };
    ok &= !screen.input(0x201, point, sleep).unported;
    const auto release = screen.input(0x202, point, sleep);
    ok &= !release.unported && !release.value;
    suite.report(std::string(which < 4 ? "save header exit " : "save record exit ") + std::to_string(which), ok && calls == 1 && exits == 1);
}

void menu_load(Suite& suite, MainMenu& screen, bool campaign) {
    struct LoadCase {
        unsigned restricted, accept, bitmap, strings, release, front, tick, after;
    };
    constexpr LoadCase main_cases[] = {
#include "menu_load_refs.inc"
    };
    constexpr LoadCase campaign_cases[] = {
#include "campaign_load_refs.inc"
    };
    const std::span<const LoadCase> cases = campaign ? std::span<const LoadCase>(campaign_cases)
                                                     : std::span<const LoadCase>(main_cases);
    auto& m = screen.memory;
    const unsigned point = campaign ? (501 | 85 << 16) : (100 | 240 << 16);
    const auto sleep = [](unsigned) {};
    bool ok = !campaign || (!screen.input(0x100, 0x70, sleep).unported && !screen.idle(0).unported);
    ok &= !screen.pointer(point).unported && !screen.idle(62).unported;
    unsigned now = 62;
    for (const auto& c : cases) {
        m.w32(0x4b6e90, c.restricted, 0);
        unsigned calls = 0, reads = 0;
        screen.choose_file = [&](const MainMenu::FileDialog& dialog) {
            ++calls;
            std::vector<std::uint8_t> bytes;
            for (const auto* field : {&dialog.filters, &dialog.title, &dialog.directory, &dialog.extension}) {
                bytes.insert(bytes.end(), field->begin(), field->end());
                if (field != &dialog.filters) bytes.push_back(0);
            }
            ok &= !dialog.save && crc32(bytes) == c.strings && crc32(dialog.background) == c.bitmap &&
                  m.u8(0x4b76bb, 0) == 1;
            if (campaign) ok &= m.u32(0x61a1e0, 0) == 1;
            return std::string(c.accept ? "SAV" : "");
        };
        screen.read_game = [&](const std::string& path) {
            ++reads;
            ok &= path == "SAV";
            return std::nullopt;
        };
        ok &= !screen.input(0x201, point, sleep).unported;
        const auto release = screen.input(0x202, point, sleep);
        ok &= !release.unported && calls == 1 - c.restricted && reads == c.accept;
        for (unsigned step = 0; step < 2; ++step) {
            if (step) ok &= !screen.idle(now += 62).unported;
            std::vector<std::uint8_t> bytes;
            constexpr unsigned fields[][2] = {{0x4b25a4,4},{0x4b6e84,4},{0x4b6e98,12},{0x4b33c4,4},
                {0x4b76bb,1},{0x4c2c24,1},{0x4b49e6,260},{0x4b2744,4},{0x4b6ea4,1}};
            const auto add = [&](unsigned at, unsigned size) {
                for (unsigned i = 0; i < size; ++i) bytes.push_back(m.u8(at + i, 0));
            };
            for (auto [at, size] : fields) add(at, size);
            if (campaign) {
                add(0x61a1e0, 4);
                add(0x4b76f4, 8);
                add(0x4b7704, 8);
            }
            ok &= crc32(bytes) == (step ? c.tick : c.release) &&
                  crc32(screen.front().pixels) == (step ? c.after : c.front);
            suite.report((campaign ? "campaign load " : "menu load ") + std::to_string(now) +
                         (step ? " timer" : " release"), ok);
            if (!ok) suite.out << "  state " << std::hex << crc32(bytes) << " pixels "
                               << crc32(screen.front().pixels) << " unported " << release.unported << std::dec << '\n';
            ok = true;
        }
        screen.choose_file = {};
        screen.read_game = {};
    }
}

#include "credits_checks.inc"
#include "intro_checks.inc"
#include "menu_quit_checks.inc"
#include "window_focus_checks.inc"
#include "menu_setup_checks.inc"
#include "campaign_settings_checks.inc"
#include "scenario_menu_checks.inc"
#include "campaign_replay_checks.inc"
#include "ai_sight_checks.inc"
#include "live_reveal_checks.inc"
#include "route_overlay_checks.inc"

// The 64-byte mciSendStringA record from checks/ww1/check-music.py.
struct MidiTrace final : MidiIO {
    Memory* memory = nullptr;
    unsigned status = 0;
    std::string data_directory() override { return memory ? "C:\\WW\\Data" : "Data"; }
    unsigned send(const std::string& command, unsigned window) override {
        if (!memory) return status;
        auto& m = *memory;
        const auto count = m.u32(0x38d110, 0);
        const auto at = 0x38d114 + count * 64;
        m.w32(0x38d110, count + 1, 0);
        m.w32(at + 8, window, 0);
        m.w32(at + 12, m.u32(0x4b263c, 0), 0);
        for (unsigned i = 0; i < command.size() && i < 48; ++i) m.w8(at + 16 + i, command[i], 0);
        return status;
    }
};

void menu_idle(Suite& suite) {
    panel_rating_test(suite);
    struct Case {
        unsigned x, y, clock, restricted, hint, duration, deadline, pending, layer, visible0, visible1,
                 counter, position, screen, pick, pressed, palette, pixels;
    };
    constexpr Case cases[] = {
#include "menu_idle_refs.inc"
    };
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "RES.004")) {
        suite.out << "SKIP main menu: missing installation\n";
        return;
    }
    Resources resources;
    for (int i : {0, 1, 2, 4}) resources.set(i, ResourceArchive(read_file(dir / ("RES.00" + std::to_string(i)))));
    MidiTrace midi;
    credits_checks(suite, resources, *exe, midi);
    intro_checks(suite, resources, *exe, midi);
    menu_quit_checks(suite, resources, *exe, midi);
    window_focus_checks(suite, resources, *exe, midi);
    menu_setup_checks(suite, resources, *exe, midi);
    campaign_settings_checks(suite, resources, *exe, midi);
    scenario_menu_checks(suite, resources, *exe, midi);
    campaign_replay_checks(suite, resources, *exe, midi);
    ai_sight_checks(suite, resources, *exe, midi);
    route_overlay_checks(suite, resources, *exe, midi);
    MainMenu menu(resources, *exe, nullptr, &midi);
    auto& m = menu.memory;
    const auto entry = menu.enter();
    for (const auto& c : cases) {
        m.w32(0x4b6e90, c.restricted, 0);
        const auto move = menu.pointer(c.x | c.y << 16);
        const auto tick = menu.idle(c.clock);
        const bool ok = !entry.unported && !move.unported && !tick.unported &&
            m.u32(0x4b271c, 0) == c.hint && m.u16(0x4b2720, 0) == c.duration &&
            m.u32(0x4b2744, 0) == c.deadline && m.u8(0x4b6ea4, 0) == c.pending &&
            m.u8(0x4c2dae, 0) == c.layer && m.u8(0x4c2d55, 0) == c.visible0 &&
            m.u8(0x4c2d56, 0) == c.visible1 && m.u8(0x4c2c24, 0) == c.counter &&
            m.u32(0x4c2c25, 0) == c.position && m.u32(0x4b6e84, 0) == c.screen &&
            m.u32(0x4b6e98, 0) == c.pick && m.u32(0x4b6e9c, 0) == c.pressed &&
            crc32(menu.palette().entries()) == c.palette && crc32(menu.front().pixels) == c.pixels;
        suite.report("menu idle clock " + std::to_string(c.clock), ok);
        if (!ok) suite.out << "  frame " << std::hex << crc32(menu.front().pixels) << " expected " << c.pixels
                           << " palette " << crc32(menu.palette().entries()) << " unported "
                           << (entry.unported | move.unported | tick.unported) << std::dec << '\n';
    }
    menu_captures(suite, menu);
    persistent_save_checks(suite, resources, *exe, midi);
    for (unsigned fail = 0; fail < 7; ++fail) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        save_write_exit(suite, screen, fail);
    }
    for (unsigned which = 0; which < 12; ++which) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        save_load_exit(suite, screen, which);
    }
    {
        MainMenu screen(resources, *exe, nullptr, &midi);
        briefing_files(suite, screen, true);
    }
    for (unsigned roster : {2u, 6u}) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        briefing_files(suite, screen, false, roster);
    }
    std::vector<std::uint8_t> briefing_stream;
    {
        MainMenu screen(resources, *exe, nullptr, &midi);
        briefing_stream = briefing_files(suite, screen);
        short_header_checks(suite, resources, *exe, midi, briefing_stream);
        for (unsigned which = 12; which <= 14; ++which) {
            MainMenu fresh(resources, *exe, nullptr, &midi);
            save_load_exit(suite, fresh, which, briefing_stream);
        }
        for (auto route : {SaveRoute::menu_briefing, SaveRoute::briefing_briefing, SaveRoute::campaign_briefing}) {
            for (bool warnings : {false, true}) {
                MainMenu fresh(resources, *exe, nullptr, &midi);
                replay_save(suite, fresh, briefing_stream, route, 0, warnings);
            }
        }
    }
    for (bool campaign : {false, true}) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        if (const auto entered = screen.enter(); entered.unported) suite.report("menu load entry", false);
        else menu_load(suite, screen, campaign);
    }
    struct Route {
        unsigned x, y, release_x, release_y, key, restricted, down, pressed, up, faction, handler,
                 switching, saved, mode, buttons, side, names, player;
    };
    constexpr Route routes[] = {
#include "menu_input_refs.inc"
    };
    unsigned index = 0;
    for (const auto& r : routes) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = !screen.enter().unported;
        state.w8(0x4b342e, 0, 0);  // check-menu-input.py initializes the side before dispatch.
        state.w32(0x4b6e90, r.restricted, 0);
        unsigned delay = 0;
        const auto sleep = [&](unsigned ms) { delay += ms; };
        if (!r.key) ok &= !screen.input(0x201, r.x | r.y << 16, sleep).unported;
        ok &= state.u32(0x4b33c4, 0) == r.down && state.u32(0x4b6e9c, 0) == r.pressed;
        const auto result = r.key ? screen.input(0x100, r.key, sleep)
                                  : screen.input(0x202, r.release_x | r.release_y << 16, sleep);
        std::array<std::uint8_t, 42> names{};
        for (unsigned i = 0; i < names.size(); ++i) names[i] = state.u8(0x5440f8 + i, 0);
        ok &= !result.unported && delay == (r.mode == 3 ? 20u : 0u) &&
              state.u32(0x4b33c4, 0) == r.up && state.u32(0x4b6e98, 0) == r.faction &&
              state.u32(0x4b25a4, 0) == r.handler && state.u32(0x4b2638, 0) == r.switching &&
              state.u32(0x4b6e84, 0) == r.mode && state.u32(0x4b76f8, 0) == r.buttons &&
              state.u32(0x4b6e9c, 0) == r.saved && state.u8(0x4b342e, 0) == r.side &&
              crc32(names) == r.names && state.u8(0x544122, 0) == r.player;
        suite.report("menu input route " + std::to_string(++index), ok);
        if (!ok) suite.out << "  handler " << std::hex << state.u32(0x4b25a4, 0) << " unported "
                           << result.unported << " names " << crc32(names) << " expected " << r.names << std::dec << '\n';
    }
    struct OptionFrame {
        unsigned faction, x, y, now, seed, hover, deadline, pending, pixels;
    };
    constexpr OptionFrame options[] = {
#include "options_display_refs.inc"
    };
    for (unsigned faction = 0; faction < 4; ++faction) {
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool entered = !screen.enter().unported && !screen.idle(0).unported &&
                       !screen.input(0x100, 0x70 + faction, [](unsigned) {}).unported;
        // checks/ww1/check-menu-options.py emits globals followed by each node without its link.
        std::vector<std::uint8_t> records;
        const auto append = [&](unsigned base, unsigned size) {
            for (unsigned i = 0; i < size; ++i) records.push_back(state.u8(base + i, 0));
        };
        append(0x4b6e84, 8);
        append(0x4b76f4, 12);
        append(0x4b7708, 4);
        append(0x4b7724, 16);
        append(0x5e1d78, 8);
        auto node = state.u32(0x4b7700, 0);
        for (unsigned i = 0; i < 12 && node; ++i) {
            append(node, 14);
            node = state.u32(node + 14, 0);
        }
        suite.report("options buttons faction " + std::to_string(faction),
                     entered && !node && crc32(records) == 0xb9504d9f);
        for (const auto& f : options) {
            if (f.faction != faction) continue;
            const auto move = screen.pointer(f.x | f.y << 16);
            const auto tick = screen.idle(f.now);
            const auto pixels = crc32(screen.front().pixels);
            const bool ok = entered && !move.unported && !tick.unported && screen.rng.state() == f.seed &&
                state.u32(0x4b76fc, 0) == f.hover && state.u32(0x4b2744, 0) == f.deadline &&
                state.u8(0x5e1d97, 0) == f.pending && pixels == f.pixels;
            suite.report("options faction " + std::to_string(faction) + " clock " + std::to_string(f.now), ok);
            if (!ok) suite.out << "  frame " << std::hex << pixels << " expected " << f.pixels << " unported "
                               << tick.unported << " seed " << screen.rng.state() << std::dec << '\n';
        }
        if (faction == 0) {
            struct OptionKey { unsigned mode, key, result, after, pending; };
            for (const auto test : {OptionKey{0, 27, 1, 0, 0}, {0, 65, 0, 0, 0}, {0, 112, 0, 0, 0},
                                    {5, 27, 1, 5, 0}, {5, 13, 0, 0, 2}, {1, 13, 0, 0, 0}, {2, 13, 0, 0, 0}}) {
                state.w32(0x4b7708, test.mode, 0);
                state.w8(0x5e1d97, 0, 0);
                const auto result = screen.input(0x100, test.key, [](unsigned) {});
                suite.report("options mode " + std::to_string(test.mode) + " key " + std::to_string(test.key),
                             !result.unported && result.value == test.result && state.u32(0x4b25a4, 0) == 0x4713e8 &&
                             state.u32(0x4b7708, 0) == test.after && state.u8(0x5e1d97, 0) == test.pending &&
                             !state.u16(0x4b276c, 0) && !state.u8(0x4b276e, 0) && !state.u8(0x4b2770, 0));
            }
            state.w8(0x4b342c, 1, 0);
            for (unsigned mode : {1u, 2u}) {
                const unsigned address = 0x5440f8 + 21 * (mode - 1);
                state.w32(0x4b7708, mode, 0);
                state.w32(address, 0x434241, 0);
                bool ok = true;
                for (unsigned expected : {0x4241u, 0x41u, 0u, 0u}) {
                    const auto result = screen.input(0x100, 8, [](unsigned) {});
                    ok &= !result.unported && !result.value && state.u32(address, 0) == expected;
                }
                suite.report("options Backspace field " + std::to_string(mode), ok);
            }
        }
    }
    {
        struct NameEvent { unsigned x, message, shift, field, names, pixels; };
        constexpr NameEvent edits[] = {
#include "option_name_refs.inc"
        };
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = !screen.enter().unported && !screen.idle(0).unported &&
                  !screen.input(0x100, 0x70, [](unsigned) {}).unported;
        unsigned now = 0;
        for (const auto& e : edits) {
            const unsigned pos = e.x | (30u << 16);
            if (e.message == 0x201) ok &= !screen.pointer(pos).unported;
            const bool mouse = e.message > 255;
            const auto input = screen.input(mouse ? e.message : 0x100, mouse ? pos : e.message,
                                            [](unsigned) {}, {false, bool(e.shift), false, false});
            now += 62;
            const auto tick = screen.idle(now);
            std::array<std::uint8_t, 42> names{};
            for (unsigned i = 0; i < names.size(); ++i) names[i] = state.u8(0x5440f8 + i, 0);
            const auto pixels = crc32(screen.front().pixels);
            const bool match = ok && !input.unported && !tick.unported && state.u32(0x4b7708, 0) == e.field &&
                               crc32(names) == e.names && pixels == e.pixels;
            suite.report("campaign name edit clock " + std::to_string(now), match);
            if (!match) {
                suite.out << "  input " << std::hex << input.unported << " timer " << tick.unported
                          << " names " << crc32(names) << " pixels " << pixels << std::dec << '\n';
                break;
            }
        }
    }
    const auto enter_briefing = [](MainMenu& screen) {
        constexpr unsigned pos = 375 | (420 << 16);
        return !screen.enter().unported && !screen.idle(0).unported &&
               !screen.input(0x100, 0x70, [](unsigned) {}).unported && !screen.idle(62).unported &&
               !screen.pointer(pos).unported && !screen.input(0x201, pos, [](unsigned) {}).unported &&
               !screen.input(0x202, pos, [](unsigned) {}).unported && screen.in_briefing();
    };
    {
        struct BriefKey {
            unsigned selected, page, flag, key, shift;
            const char* seed;
            unsigned result, checksum;
        };
        constexpr BriefKey keys[] = {
#include "briefing_key_refs.inc"
        };
        std::array<std::uint8_t, 124> thing{};
        std::array<std::uint8_t, 120> unit{};
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = enter_briefing(screen) && !screen.idle(124).unported;
        state.map(0x5044a0 + 124 * 101, std::span<std::uint8_t>(thing));
        state.map(0x4ea7a0 + 120 * 36, std::span<std::uint8_t>(unit));
        thing[2] = 36;
        auto name = std::span(unit).subspan(43, 40);
        unsigned step = 0;
        for (const auto& e : keys) {
            if (e.seed) {
                std::fill(name.begin(), name.end(), 0);
                const std::string_view seed(e.seed);
                std::copy(seed.begin(), seed.end(), name.begin());
            }
            state.w32(0x4b6f14, e.selected, 0);
            state.w8(0x4b6f1c, e.page, 0);
            state.w32(0x4b33c8, e.flag, 0);
            const auto input = screen.input(0x100, e.key, [](unsigned) {}, {false, bool(e.shift), false, false});
            const bool match = ok && !input.unported && input.value == e.result && crc32(name) == e.checksum;
            suite.report("briefing key step " + std::to_string(++step), match);
            if (!match) {
                suite.out << "  setup " << ok << " input " << std::hex << input.unported
                          << " name " << crc32(name) << std::dec << '\n';
                break;
            }
        }
    }
    {
        struct RosterFrame {
            unsigned mission, slots, marks;
            int pressed;
            unsigned x, y, event;
            int result;
            unsigned checksum, pixels;
        };
        constexpr RosterFrame roster[] = {
#include "briefing_roster_refs.inc"
        };
        constexpr unsigned types[] = {12, 22, 32, 42, 52, 55, 58, 61};
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = enter_briefing(screen);
        unsigned now = 124;
        bool clicking = false;
        for (const auto& e : roster) {
            if (e.mission && !clicking) {
                state.w32(0x4b66e8, e.mission, 0);
                state.w32(0x4b74b8, e.pressed, 0);
                for (unsigned i = 0; i < 8; ++i) {
                    state.w8(0x5e18a0 + 124 * i, types[i], 0);
                    state.w32(0x4b6f20 + 4 * i, (e.slots >> i) & 1, 0);
                    state.w32(0x4b6f40 + 4 * i, (e.marks >> i) & 1, 0);
                }
            }
            if (e.event) {
                if (!clicking) state.w32(0x4b6f18, 0xffffffff, 0);
                clicking = true;
                state.w32(0x4b66e8, e.mission, 0);
                const unsigned point = e.x | (e.y << 16);
                const auto input = e.event == 0x200 ? screen.pointer(point)
                                                    : screen.input(e.event, point, [](unsigned) {});
                ok &= !input.unported;
            }
            const auto tick = screen.idle(now);
            std::array<std::uint8_t, 133> bytes{};
            unsigned n = 0;
            for (auto [base, length] : {std::pair{0x4b6f18, 4}, {0x4b6f40, 36}, {0x544016, 90},
                                        {0x4b6f1c, 1}, {0x4b74ce, 2}})
                for (int i = 0; i < length; ++i) bytes[n++] = state.u8(base + i, 0);
            const auto checksum = crc32(bytes);
            const auto pixels = crc32(screen.front().pixels);
            const auto pressed = state.u32(0x4b74b8, 0);
            const bool match = ok && !tick.unported && pixels == e.pixels &&
                               checksum == e.checksum && pressed == unsigned(e.result);
            suite.report("briefing roster clock " + std::to_string(now), match);
            if (!match) {
                suite.out << "  setup " << ok << " timer " << std::hex << tick.unported
                          << " state " << checksum << " pressed " << pressed << " pixels " << pixels << std::dec << '\n';
                break;
            }
            now += 62;
        }
    }
    {
        struct DetailEvent {
            unsigned x, event, key;
            int right, target, selected, pressed;
            unsigned pixels;
        };
        constexpr DetailEvent events[] = {
#include "briefing_detail_refs.inc"
        };
        struct Hero { unsigned kind, health, magic, upgrades, skills, items; };
        constexpr Hero heroes[] = {{12,10,0,0,0,0}, {22,101,0,31,63,0}, {32,0,0,8,5,1},
                                   {47,22,31,16,34,2}, {21,60,121,23,51,3}, {52,20,0,0,2,0}};
        std::array<std::uint8_t, 124> thing{};
        std::array<std::uint8_t, 120> unit{};
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = enter_briefing(screen) && !screen.idle(124).unported;
        state.w32(0x4b66e8, 1, 0);
        for (unsigned i = 0; i < std::size(heroes); ++i) {
            const auto& h = heroes[i];
            const unsigned u = 0x5e14e0 + 120 * i;
            state.w32(0x4b6f20 + 4 * i, 1, 0);
            state.w8(0x5e18a0 + 124 * i, h.kind, 0);
            state.w16(u + 16, h.health, 0);
            state.w8(u + 18, h.magic, 0);
            state.w8(u + 35, h.upgrades, 0);
            state.w8(u + 39, h.skills, 0);
            if (i != 2) state.w32(u + 43, 0x00636261, 0);
            for (unsigned j = 0; j < 2; ++j) {
                if (!(h.items & (1 << j))) continue;
                const unsigned item = 0x5e0ca8 + 124 * (2 * i + j);
                state.w16(u + 22 + 2 * j, 1 + j, 0);
                state.w8(item + 8, 84 + 2 * j, 0);
                state.w32(item + 10, 0x800100ca, 0);
            }
        }
        state.map(0x5044a0 + 124 * 101, std::span<std::uint8_t>(thing));
        state.map(0x4ea7a0 + 120 * 36, std::span<std::uint8_t>(unit));
        thing[0] = 12;
        thing[2] = 36;
        unit[16] = 75;
        unsigned now = 124;
        for (const auto& e : events) {
            if (e.key == 'A') state.w32(0x4b6f14, 101, 0);
            const unsigned point = e.x | (400u << 16);
            const auto input = e.event == 0x200 ? screen.pointer(point)
                                                : screen.input(e.event, e.key ? e.key : point, [](unsigned) {});
            now += 62;
            const auto tick = screen.idle(now);
            const auto pixels = crc32(screen.front().pixels);
            const bool match = ok && !input.unported && !tick.unported && pixels == e.pixels &&
                state.u32(0x4b33c8, 0) == unsigned(e.right) && state.u32(0x4b6f74, 0) == unsigned(e.target) &&
                state.u32(0x4b6f18, 0) == unsigned(e.selected) && state.u32(0x4b74b8, 0) == unsigned(e.pressed);
            suite.report("briefing hero detail clock " + std::to_string(now), match);
            if (!match) {
                suite.out << "  input " << std::hex << input.unported << " timer " << tick.unported
                          << " pixels " << pixels << " expected " << e.pixels << std::dec << '\n';
                break;
            }
        }
    }
    constexpr unsigned T = 0x5044a0, U = 0x4ea7a0;
    const auto prepare_heroes = [&](Memory& state, bool returning) {
        constexpr unsigned candidates[] = {13, 12, 23, 14, 15, 16};
        constexpr unsigned survivors[] = {13, 14, 15, 12, 12, 16};
        const auto& kinds = returning ? survivors : candidates;
        for (unsigned i = 0; i < std::size(kinds); ++i) {
            const auto t = T + 124 * (101 + i), u = U + 120 * (36 + i);
            state.w8(t, kinds[i], 0);
            state.w8(t + 1, 2, 0);
            state.w16(t + 2, 36 + i, 0);
            state.w8(t + 16, !returning && i == 5 ? 0 : 128, 0);
            state.w8(t + 24, !returning && i == 4 ? 2 : 1, 0);
            state.w16(u, 101 + i, 0);
            state.w16(u + 16, 30 + i, 0);
            state.w8(u + 43, 65 + i, 0);
            if (returning) {
                if (i < 2) state.w8(u + 21, 2 + i, 0);
                if (i == 2 || i == 3) state.w8(u + 83, i, 0);
            } else state.w8(u + 83, 7, 0);
            for (unsigned j = 0; j < 2; ++j) {
                const auto item = 301 + 2 * i + j;
                state.w16(u + 22 + 2 * j, item, 0);
                state.w8(T + 124 * item + 1, 6, 0);
                state.w8(T + 124 * item + 8, 84 + 2 * j, 0);
                state.w32(T + 124 * item + 10, 0x800100ca, 0);
                state.w16(T + 124 * item + 25, item, 0);
            }
        }
    };
    {
        struct Placement { unsigned x, y, event, restore, hero; int slot; unsigned records, pixels; };
        constexpr Placement steps[] = {
#include "briefing_placement_refs.inc"
        };
        std::vector<std::uint8_t> things(2050 * 124), units(42 * 120);
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = enter_briefing(screen) && !screen.idle(124).unported;
        state.map(T, std::span<std::uint8_t>(things));
        state.map(U, std::span<std::uint8_t>(units));
        state.w32(0x4b66e8, 1, 0);
        state.w8(0x4b342c, 1, 0);
        state.w8(0x544122, 0, 0);
        prepare_heroes(state, false);
        constexpr std::pair<unsigned, unsigned> fields[] = {
            {0x4b6f14, 8}, {0x4b6f20, 64}, {0x4b26d0, 2}, {T, 124 * 3}, {T + 124 * 101, 124 * 6},
            {U + 120 * 36, 120 * 6}, {T + 124 * 301, 124 * 12}, {0x5e0ca8, 248 * 2},
            {0x5e14e0, 120 * 2}, {0x5e18a0, 124 * 2}};
        unsigned now = 124;
        for (const auto& e : steps) {
            if (e.restore) {
                state.w16(0x5e14e0 + 22, 0x801, 0);
                state.w16(0x5e14e0 + 24, 0x801, 0);
            }
            const unsigned point = e.x | (e.y << 16);
            const auto input = e.event == 0x200 ? screen.pointer(point)
                                                : screen.input(e.event, point, [](unsigned) {});
            now += 62;
            const auto tick = screen.idle(now);
            std::vector<std::uint8_t> bytes;
            for (auto [base, length] : fields)
                for (unsigned i = 0; i < length; ++i) bytes.push_back(state.u8(base + i, 0));
            const auto pixels = crc32(screen.front().pixels);
            const bool match = ok && !input.unported && !tick.unported && pixels == e.pixels &&
                state.u32(0x4b6f14, 0) == e.hero && state.u32(0x4b6f18, 0) == unsigned(e.slot) &&
                crc32(bytes) == e.records;
            suite.report("briefing placement clock " + std::to_string(now), match);
            if (!match) {
                suite.out << "  input " << std::hex << input.unported << " timer " << tick.unported
                          << " records " << crc32(bytes) << " expected " << e.records << " pixels " << pixels
                          << " expected " << e.pixels << std::dec << '\n';
                break;
            }
        }
    }
    {
        struct ReturnFrame { unsigned mode, skip, hero, flags, things, units, roster, pixels; };
        constexpr ReturnFrame returns[] = {
#include "briefing_return_refs.inc"
        };
        std::vector<std::uint8_t> things(2050 * 124), units(42 * 120);
        MainMenu screen(resources, *exe, nullptr, &midi);
        auto& state = screen.memory;
        bool ok = enter_briefing(screen) && !screen.idle(124).unported;
        state.map(T, std::span<std::uint8_t>(things));
        state.map(U, std::span<std::uint8_t>(units));
        state.w32(0x4b66e8, 1, 0);
        state.w8(0x4b342c, 1, 0);
        state.w8(0x544122, 0, 0);
        std::array<std::uint8_t, 2> leader{};
        state.map(0x544192, std::span<std::uint8_t>(leader));
        state.w16(0x544192, 105, 0);
        for (unsigned i = 0; i < 3; ++i) {
            state.w32(0x4b6f20 + 4 * i, 1, 0);
            state.w32(0x4b6f40 + 4 * i, i != 0, 0);
            state.w8(0x5e18a0 + 124 * i, 20, 0);
            state.w8(0x5e14e0 + 120 * i + 43, 77 + i, 0);
            state.w8(0x5e0ca8 + 248 * i, 99, 0);
        }
        prepare_heroes(state, true);
        const auto hash = [&](unsigned base, unsigned size) {
            std::vector<std::uint8_t> bytes(size);
            for (unsigned i = 0; i < size; ++i) bytes[i] = state.u8(base + i, 0);
            return crc32(bytes);
        };
        unsigned now = 124;
        for (const auto& e : returns) {
            state.w32(0x4b66ec, e.mode, 0);
            state.w32(0x61a1e0, e.skip, 0);
            if (!e.mode && !e.skip) {
                state.w32(0x4b6f44, 1, 0);
                state.w32(0x4b6f48, 1, 0);
            }
            const auto input = screen.input(0x1402, 0, [](unsigned) {});
            now += 62;
            const auto tick = screen.idle(now);
            const auto pixels = crc32(screen.front().pixels);
            const bool match = ok && !input.unported && !tick.unported && pixels == e.pixels &&
                state.u32(0x4b6f14, 0) == e.hero && hash(0x4b6f14, 80) == e.flags &&
                hash(T + 124 * 101, 124 * 6) == e.things && hash(U + 120 * 36, 120 * 6) == e.units &&
                hash(0x5e0bb0, 0x114c) == e.roster;
            suite.report("briefing return clock " + std::to_string(now), match);
            if (!match) {
                suite.out << "  input " << std::hex << input.unported << " timer " << tick.unported
                          << " pixels " << pixels << " flags " << hash(0x4b6f14, 80)
                          << " roster " << hash(0x5e0bb0, 0x114c) << std::dec << '\n';
                break;
            }
        }
    }
    struct BriefEvent {
        unsigned faction, message, x, y, handler, mode, previous, left, action, buttons, hover, destination,
                 mission, hint, deadline, pressed, duration, pending, cursor, page, lines, first, redraw, seed,
                 palette, pixels;
    };
    constexpr BriefEvent briefing[] = {
#include "briefing_display_refs.inc"
    };
    constexpr unsigned first_build = 255 + std::size(pickup_cases);
    constexpr unsigned first_build_preview = first_build + std::size(build_cases) + 1;
    constexpr unsigned first_preview_key = first_build_preview + preview_keys.size();
    constexpr unsigned first_portrait = first_preview_key + preview_key_runs;
    constexpr unsigned first_escape = first_portrait + std::size(portrait_runs);
    constexpr unsigned first_setting_key = first_escape + std::size(escape_cases);
    constexpr unsigned first_mode_key = first_setting_key + std::size(setting_keys);
    constexpr unsigned first_help = first_mode_key + std::size(player_mode_keys);
    constexpr unsigned first_activity = first_help + help_runs;
    constexpr unsigned first_release = first_activity + activity_panel_cases;
    constexpr unsigned first_click = first_release + std::size(releases);
    constexpr unsigned first_group = first_click + 2 * std::size(unit_clicks);
    constexpr unsigned first_stop_site = first_group + 2 * std::size(group_clicks);
    constexpr unsigned first_gather = first_stop_site + 13;
    constexpr unsigned first_house = first_gather + 7;
    constexpr unsigned first_construction = first_house + 2;
    constexpr unsigned first_worker_retry = first_construction + 2;
    constexpr unsigned first_idle_order = first_worker_retry + 4;
    constexpr unsigned idle_states[] = {0, 4, 6};
    constexpr unsigned first_moving_order = first_idle_order + std::size(idle_states);
    constexpr auto moving_states = [] {
        // Case 60 already covers 2 and the first four variants cover 0, 3, 4 and 107.
        std::array<unsigned, 110> states{};
        unsigned n = 0;
        for (unsigned state = 0; state <= 114; ++state)
            if (state != 0 && state != 2 && state != 3 && state != 4 && state != 107)
                states[n++] = state;
        return states;
    }();
    constexpr unsigned first_walking_spell = first_moving_order + std::size(moving_states);
    // Hundreds digit 1 changes the target, 2 starts movement with an empty route.
    constexpr unsigned walking_spells[] = {153, 154, 151, 160, 250, 251, 252, 258, 259, 265, 269, 267};
    constexpr unsigned first_in_range_spell = first_walking_spell + std::size(walking_spells);
    constexpr unsigned in_range_spells[] = {352, 353, 354, 355, 356, 357, 361, 362, 363, 364, 366, 368, 2152, 2263, 2264, 2364, 2464, 2561, 2661,
                                            2751, 2851, 2951, 3051, 3151, 3251, 3351, 3444, 3548, 3429, 3645,
                                            3725, 3825, 3925, 4025,
                                            4153, 4253, 4353, 4453, 4553, 4653, 4753, 4853,
                                            4957, 4959, 4962, 4968, 5051, 5151, 5251, 5351, 5451,
                                            5551, 5651, 5751, 5851, 5951, 6051, 6151, 6251, 6351, 6451, 6551, 6651, 6751, 6851};
    constexpr unsigned first_live_spell = first_in_range_spell + std::size(in_range_spells);
    constexpr unsigned live_spells[] = {451, 457, 462, 466, 468, 460, 560, 660, 760, 860, 960, 1060,
                                        1157, 1160, 1162, 1168, 1251, 1351, 1266, 1366};
    constexpr unsigned first_timed_spell = first_live_spell + std::size(live_spells);
    constexpr unsigned timed_spells[] = {1456, 1562, 1662, 1753, 1853, 1953, 2053};
    constexpr unsigned first_extra_entrance = first_timed_spell + std::size(timed_spells);
    constexpr unsigned vehicle_research = first_extra_entrance + 8;
    constexpr unsigned interrupted_research = vehicle_research + 1;
    constexpr unsigned last_tile = interrupted_research + std::size(tile_cases);
    constexpr unsigned reveal_run = last_tile + worker_replays + 3;
    constexpr unsigned stop_run = reveal_run + 4;
    constexpr unsigned heal_run = stop_run + 2;
    constexpr unsigned training_run = heal_run + 28;
    constexpr unsigned removal_run = training_run + 4;
    constexpr unsigned builder15_run = removal_run + 3;
    constexpr unsigned first_structure_trigger = builder15_run + 3;
    constexpr unsigned builder10_run = first_structure_trigger + 8;
    constexpr unsigned first_script_order = builder10_run + 1;
    constexpr unsigned first_ability = first_script_order + std::size(order_campaigns);
    constexpr unsigned first_purchase = first_ability + std::size(ability_rows);
    constexpr unsigned first_house_spell = first_purchase + std::size(purchases);
    constexpr unsigned first_drop = first_house_spell + std::size(house_spells);
    constexpr unsigned key_run = first_drop + 10;
    constexpr unsigned first_spell_row = key_run + 3;
    constexpr unsigned first_spell_key = first_spell_row + std::size(spell_rows);
    constexpr unsigned first_leader_key = first_spell_key + std::size(spell_keys);
    constexpr unsigned first_work = first_leader_key + std::size(leader_keys);
    constexpr unsigned first_repair = first_work + 6;
    constexpr unsigned first_withdraw = first_repair + std::size(repairs);
    constexpr unsigned first_upgrade = first_withdraw + std::size(withdrawals);
    constexpr unsigned first_transform = first_upgrade + std::size(upgrade_purchases);
    constexpr unsigned first_s17 = first_transform + std::size(transformations);
    constexpr unsigned first_hire = first_s17 + std::size(dismissals);
    constexpr unsigned first_inn = first_hire + std::size(hires);
    constexpr unsigned first_worker = first_inn + std::size(inn_selections) + std::size(special_inns);
    constexpr unsigned first_q = first_worker + std::size(worker_cases);
    constexpr unsigned first_pause = first_q + std::size(pause_orders);
    constexpr unsigned sight_run = first_pause + std::size(pause_menus);
    constexpr unsigned first_reveal = sight_run + 1;
    constexpr unsigned first_game_focus = first_reveal + 5;
    constexpr unsigned capture_run = first_game_focus + 2;
    constexpr unsigned first_waypoint = capture_run + 1;
    constexpr unsigned first_confirm = first_waypoint + std::size(waypoint_inputs);
    constexpr unsigned first_quit = first_confirm + std::size(pause_confirmations);
    constexpr unsigned first_return = first_quit + std::size(pause_quits);
    constexpr unsigned first_restart = first_return + std::size(pause_returns);
    constexpr unsigned first_goal = first_restart + std::size(pause_restarts);
    constexpr unsigned first_sound = first_goal + std::size(pause_goals);
    constexpr unsigned first_volume = first_sound + std::size(pause_sounds) + 1;
    constexpr unsigned help_volume_run = first_volume + std::size(pause_volumes);
    constexpr unsigned first_preview = help_volume_run + 1;
    constexpr unsigned stop_effects_run = first_preview + std::size(previews);
    constexpr unsigned loop_run = stop_effects_run + 1;
    constexpr unsigned first_input_effect = loop_run + 1;
    constexpr unsigned first_mission_effect = first_input_effect + std::size(input_effects);
    constexpr unsigned game_options_run = first_mission_effect + std::size(mission_effects);
    constexpr unsigned load_game_run = game_options_run + std::size(pause_files) + 1;
    constexpr unsigned load_briefing_run = load_game_run + 1;
    constexpr unsigned warning_run = load_briefing_run + 1;
    constexpr unsigned moving_run = warning_run + 1;
    constexpr unsigned cached_run = moving_run + 1;
    constexpr unsigned nested_run = cached_run + 1;
    constexpr unsigned first_root_command = nested_run + 1;
    constexpr unsigned first_perimeter = first_root_command + std::size(root_commands);
    constexpr unsigned first_loss = first_perimeter + std::size(perimeter_vehicles);
    constexpr unsigned first_spawn = first_loss + std::size(loss_cases);
    constexpr unsigned first_delivery = first_spawn + std::size(spawn_cases);
    constexpr unsigned first_edge = first_delivery + std::size(delivery_counts);
    constexpr unsigned first_leader = first_edge + std::size(edge_cases);
    constexpr unsigned first_hit = first_leader + 40;
    constexpr unsigned first_casualty = first_hit + std::size(leader_hits);
    constexpr unsigned first_fatal = first_casualty + std::size(casualties);
    constexpr unsigned visibility_run = first_fatal + std::size(casualties);
    constexpr unsigned first_result = visibility_run + 1;
    constexpr unsigned first_pursuit = first_result + std::size(campaign_results);
    constexpr unsigned first_ai_leader = first_pursuit + std::size(pursuit_cases);
    constexpr unsigned first_combat = first_ai_leader + std::size(ai_leader_hits);
    constexpr unsigned first_reveal_hit = first_combat + std::size(combat_cases);
    constexpr unsigned first_target = first_reveal_hit + std::size(reveal_hits);
    constexpr unsigned first_object_order = first_target + std::size(target_campaigns);
    constexpr unsigned first_vehicle_map = first_object_order + std::size(order_subtypes);
    constexpr unsigned first_score = first_vehicle_map + vehicle_map_cases;
    constexpr unsigned first_formation_case = first_score + std::size(nearby_score_refs);
    constexpr unsigned first_queue = first_formation_case + std::size(formation_cases);
    constexpr unsigned first_damage_source = first_queue + std::size(pursuit_queue_refs);
    constexpr unsigned first_water = first_damage_source + std::size(damage_source_refs);
    constexpr unsigned first_vehicle_hit = first_water + std::size(water_route_refs);
    constexpr unsigned first_vehicle_effect = first_vehicle_hit + std::size(vehicle_hit_types);
    constexpr unsigned first_vehicle_right = first_vehicle_effect + std::size(vehicle_effect_offsets);
    constexpr unsigned first_neutral_death = first_vehicle_right + vehicle_right_cases;
    constexpr unsigned first_neutral_panel = first_neutral_death + std::size(neutral_deaths);
    constexpr unsigned first_house_panel = first_neutral_panel + std::size(neutral_panels);
    constexpr unsigned first_vehicle_loss = first_house_panel + house_panel_count;
    constexpr unsigned first_ranking = first_vehicle_loss + std::size(vehicle_loss_damage);
    constexpr unsigned first_turn = first_ranking + std::size(target_rankings);
    constexpr unsigned first_house_move = first_turn + std::size(detour_turns);
    constexpr unsigned first_vehicle_formation = first_house_move + std::size(house_movements);
    constexpr unsigned first_vehicle_path = first_vehicle_formation + std::size(vehicle_formations);
    constexpr unsigned first_stationary = first_vehicle_path + std::size(vehicle_paths);
    constexpr unsigned first_group_effect = first_stationary + std::size(stationary_cases);
    constexpr unsigned first_result_effect = first_group_effect + std::size(group_effects);
    constexpr unsigned first_deposit = first_result_effect + std::size(result_effects);
    constexpr unsigned first_warning = first_deposit + std::size(deposits);
    constexpr unsigned first_later_music = first_warning + std::size(collection_warnings);
    constexpr unsigned first_ai_spell = first_later_music + std::size(later_music);
    constexpr unsigned first_training = first_ai_spell + ai_spell_replays;
    constexpr unsigned upgrade_run = first_training + ai_training_replays;
    constexpr unsigned first_group_reveal = upgrade_run + 1;
    constexpr unsigned first_ai_edge = first_group_reveal + 2;
    constexpr unsigned natural22 = first_ai_edge + 3;
    constexpr unsigned explore13 = natural22 + 1;
    constexpr unsigned contact64 = explore13 + 1;
    constexpr unsigned travel75 = contact64 + 1;
    constexpr unsigned vehicle23 = travel75 + 1;
    constexpr unsigned first_campaign_save = vehicle23 + 1;
    constexpr unsigned first_campaign_spell = first_campaign_save + std::size(campaign_saves);
    constexpr unsigned first_campaign_timer = first_campaign_spell + std::size(campaign_spells);
    constexpr unsigned first_ordered_timer = first_campaign_timer + std::size(campaign_timers);
    constexpr unsigned first_tile_release = first_ordered_timer + std::size(ordered_timers);
    constexpr unsigned first_partial = first_tile_release + std::size(tile_releases);
    constexpr unsigned hero_run = first_partial + std::size(partial_campaigns);
    for (unsigned iteration = 0; iteration <= hero_run + 1; ++iteration) {
        const bool carry_hero = iteration >= hero_run;
        const bool hero_save = iteration == hero_run + 1;
        const unsigned run = carry_hero ? 58 : iteration;
        const auto* ai_hit = run >= first_ai_leader && run < first_combat ? &ai_leader_hits[run - first_ai_leader] : nullptr;
        const auto* casualty = run >= first_casualty && run < visibility_run ? &casualties[(run - first_casualty) % std::size(casualties)] : nullptr;
        const bool removing_leader = run >= first_leader && run < first_hit;
        const bool reveal = run >= reveal_run;
        const bool travel64 = run >= reveal_run + 2 && run < stop_run;
        const unsigned worker_site = !reveal && run > last_tile ? run - last_tile : 0;
        const unsigned mixed = !reveal && !worker_site && run > interrupted_research ? run - interrupted_research : 0;
        const unsigned replay = run >= builder15_run ? 80 : run >= removal_run ? 182 : run >= training_run ? 200 : travel64 ? 180 : reveal ? 178 : worker_site ? 180 : mixed ? 163 + tile_cases[mixed - 1].shortcut : run >= vehicle_research ? 254 : run;
        const bool approach = replay >= 252 && replay < 254;
        const bool boarding = replay >= 233 && replay < 252;
        const unsigned cargo = replay >= 228 && replay < 233 ? replay - 227 : 0;
        const unsigned blocked = replay >= 225 && replay < 228 ? replay - 224 : 0;
        const unsigned scenario = replay >= first_idle_order ? 203 : replay >= first_construction ? 180 : replay >= 254 ? 80 : boarding ? 84 : (approach || cargo || blocked) ? 58 : replay == 224 ? 87 : replay == 221 ? 84 : replay == 222 ? 91 : replay;
        const bool opening = scenario >= 61 && scenario < 65;
        const bool outcome = scenario >= 58 && scenario < 61;
        const bool order_variant = scenario >= 203;
        const bool level4_exit = scenario >= 191 && !order_variant;
        const auto* music_case = run >= first_later_music && run < first_ai_spell ?
            &later_music[run - first_later_music] : nullptr;
        const auto* tile = run >= first_tile_release && run < first_partial ? &tile_releases[run - first_tile_release] : nullptr;
        const auto* timed = run >= first_ordered_timer && run < first_tile_release ? &ordered_timers[run - first_ordered_timer] :
            run >= first_campaign_timer && run < first_ordered_timer ? &campaign_timers[run - first_campaign_timer] : nullptr;
        const auto* spell = run >= first_campaign_spell && run < first_campaign_timer ?
            &campaign_spells[run - first_campaign_spell] : nullptr;
        const auto* save = run >= first_campaign_save && run < first_campaign_spell ?
            &campaign_saves[run - first_campaign_save] : nullptr;
        const auto* partial = run >= first_partial ? &partial_campaigns[run - first_partial] : nullptr;
        const auto test_level =
            partial ? partial->level :
            tile ? 22u :
            timed ? timed->level :
            spell ? spell->level :
            save ? 1 + 7 * save->side :
            run == natural22 || run == vehicle23 ? 22u :
            run == explore13 ? 13u :
            run == contact64 ? 64u :
            run == travel75 ? 75u :
            run >= first_ai_edge ? (run == first_ai_edge + 2 ? 3u : 72u) :
            run >= first_group_reveal ? 52u :
            run == upgrade_run ? 55u :
            run >= first_training ? 20u :
            run >= first_ai_spell ? 3u :
            music_case ? campaign_results[music_case->campaign].level :
            run >= first_deposit ? 1u :
            run >= first_result_effect ? campaign_results[result_effects[run - first_result_effect].campaign].level :
            run >= first_turn ? 1u :
            run >= first_ranking ? 64u :
            run >= first_vehicle_loss ? 19u :
            run >= first_house_panel ? house_panel_case(run - first_house_panel).level :
            run >= first_neutral_panel ? neutral_panels[run - first_neutral_panel].target.level :
            run >= first_neutral_death ? neutral_deaths[run - first_neutral_death].level : 1;
        const unsigned campaign = timed ? timed->campaign : partial ? partial->campaign :
            test_level == 72 ? 29 : test_level == 52 ? 37 : test_level == 55 ? 7 : test_level == 64 ? 18 :
            run == travel75 ? 19 :
            run >= first_neutral_death ? ((test_level - 1) / 7) * 10 + (test_level - 1) % 7 :
            run >= first_object_order ? 0 : run >= first_target ? target_campaigns[run - first_target] : run >= first_reveal_hit ? reveal_hits[run - first_reveal_hit].campaign : ai_hit ? ai_hit->campaign : run >= first_pursuit ? 0 : run >= first_result ? run - first_result : run == visibility_run ? 9 : casualty ? casualty->campaign : removing_leader ? run - first_leader : 0;
        const bool script_case = run >= first_script_order && run < first_ability;
        const bool house_sound = run >= first_input_effect && run < first_mission_effect &&
                                 input_effects[run - first_input_effect].mode >= 3;
        const unsigned faction = house_sound ? 3 : script_case ? order_campaigns[run - first_script_order][0] :
            run >= first_leader ? campaign / 10 : run >= first_edge ? 0 : run >= first_delivery ? 3 : run >= first_spawn ? 0 : run >= first_perimeter ? 1 : run >= first_ability ? 0 : run == builder10_run ? 1 : run >= builder15_run ? 2 : order_variant ? 3 : replay >= first_house ? 1 : level4_exit ? 0 : scenario >= 179 ? 1 : scenario >= 88 && scenario != 163 && scenario < 177 ? 3 : scenario >= 70 ? 0 : scenario >= 66 ? scenario - 66 : opening ? scenario - 61 : scenario < 4 ? scenario : scenario == 25 ? 1 : 0;
        const bool baseline = scenario < 4;
        VolumeDevice device;
        MidiTrace game_midi;
        std::vector<std::uint8_t> music_log;
        MainMenu screen(resources, *exe, run >= first_volume && run < first_preview ? &device : nullptr, &game_midi);
        if (run == natural22 || run == vehicle23) {
            screen.read_setting = [](const char* key, unsigned fallback) {
                return std::string_view(key) == "Opponent Difficulty" ? 0u : fallback;
            };
            screen.load_settings();
        }
        auto& state = screen.memory;
        const auto sleep = [](unsigned) {};
        const bool entered = !screen.enter().unported && !screen.idle(0).unported &&
                             !screen.input(0x100, 0x70 + faction, sleep).unported && !screen.idle(62).unported;
        if (run >= first_input_effect && run < first_mission_effect && input_effects[run - first_input_effect].mode == 2) {
            if (entered) input_effect_test(suite, screen, run - first_input_effect);
            else suite.report("briefing sound setup", false);
            continue;
        }
        unsigned step = 0;
        for (const auto& b : briefing) {
            if (b.faction != faction) continue;
            const auto packed = b.x | b.y << 16;
            const auto result = !b.message ? screen.idle(b.x) : b.message == 0x200 ? screen.pointer(packed)
                                            : screen.input(b.message, packed, sleep);
            const auto pixels = crc32(screen.front().pixels);
            const auto palette = crc32(screen.palette().entries());
            const bool ok = entered && !result.unported && screen.movie_pending() == (b.page == 3) &&
                state.u32(0x4b25a4, 0) == b.handler &&
                state.u32(0x4b6e84, 0) == b.mode && state.u32(0x4b6e88, 0) == b.previous &&
                state.u32(0x4b33c4, 0) == b.left && state.u32(0x4b76f4, 0) == b.action &&
                state.u32(0x4b76f8, 0) == b.buttons && state.u32(0x4b76fc, 0) == b.hover &&
                state.u32(0x4b7704, 0) == b.destination && state.u32(0x4b66e8, 0) == b.mission &&
                state.u32(0x4b271c, 0) == b.hint && state.u32(0x4b2744, 0) == b.deadline &&
                state.u32(0x4b74b8, 0) == b.pressed && state.u16(0x4b2720, 0) == b.duration &&
                state.u8(0x5e1d02, 0) == b.pending && state.u8(0x4c2c24, 0) == b.cursor &&
                state.u8(0x4b6f1c, 0) == b.page && state.u32(0x4b74c0, 0) == b.lines &&
                state.u32(0x4b74c4, 0) == b.first && state.u32(0x4b74c8, 0) == b.redraw &&
                screen.rng.state() == b.seed && palette == b.palette && pixels == b.pixels;
            ++step;
            if (baseline || !ok)
                suite.report("briefing faction " + std::to_string(faction) + " event " + std::to_string(step), ok);
            if (!ok) suite.out << "  frame " << std::hex << pixels << " expected " << b.pixels << " palette "
                               << palette << " unported " << result.unported << std::dec << '\n';
        }
        struct MovieRoute { std::string_view path; unsigned flags, handler, font; };
        constexpr MovieRoute movies[] = {
#include "mission_movie_refs.inc"
        };
        const auto& expected = movies[faction];
        unsigned calls = 0, pauses = 0;
        bool valid = true;
        state.w8(0x4b76b4, music_case ? music_case->track : 5, 0);
        const bool trace_music = music_case || iteration == 58 || iteration == 59;
        if (trace_music) {
            music_log.resize(4 + 72 * 64);
            state.map(0x38d110, std::span<std::uint8_t>(music_log));
            state.w32(0x4c2c20, 0x1234, 0);
            state.w8(0x4b76b1, 1, 0);
        }
        PreviewDevice movie_device(state);
        if (baseline) movie_channel(screen, &movie_device);
        const auto movie = screen.play_mission_movie([&](std::string_view path, unsigned flags) {
            ++calls;
            if (trace_music) game_midi.memory = &state;
            valid &= pauses == 1 && path == expected.path && flags == expected.flags &&
                     state.u32(0x4b25a4, 0) == 0x4786c4 && state.u32(0x5e1da4, 0) == expected.font &&
                     state.u8(0x4c2c24, 0) == 0 && state.u8(0x4c2d57, 0) == 1;
            return faction % 2 ? MainMenu::MovieResult::skipped : MainMenu::MovieResult::finished;
        }, [&](unsigned delay) { valid &= delay == 20; ++pauses; });
        if (baseline) {
            suite.report("briefing preserves effects faction " + std::to_string(faction),
                         movie_device.calls.empty() && state.u32(0x4c29dc, 0) == 0x388d50);
            movie_channel(screen, nullptr);
        }
        if (baseline) suite.report("mission cinematic faction " + std::to_string(faction),
                     valid && calls == 1 && pauses == 2 && !movie.unported &&
                     state.u32(0x4b25a4, 0) == expected.handler && state.u32(0x4c2950, 0) == faction % 2 &&
                     state.u8(0x4c2c24, 0) == 1 && !state.u8(0x4c2d57, 0));
        constexpr unsigned entries[][14] = {
#include "game_entry_refs.inc"
        };
        // check-game-tips.py covers missing, disabled, nonzero and sticky settings.
        constexpr std::optional<unsigned> tips[] = {std::nullopt, 0, 9, 0};
        constexpr unsigned flags[] = {1, 0, 1, 7};
        state.w32(0x4b2648, scenario < 66 && faction >= 2 ? 7 : 0, 0);
        if (run >= first_inn + std::size(inn_selections) && run < first_worker) state.w32(0x4b66e8, 3, 0);
        if (level4_exit || (scenario >= 52 && scenario < 58) || scenario == 65 || (scenario >= 71 && scenario <= 75)) state.w32(0x4b66e8, 3, 0);
        if (scenario == 60 || scenario == 177 || scenario == 178) state.w32(0x4b66e8, 6, 0);
        if (run >= first_leader) state.w32(0x4b66e8, campaign % 10, 0);
        else if (run >= first_perimeter) state.w32(0x4b66e8, run >= first_edge ? 0 : run >= first_spawn ? 6 : run >= first_loss ? 3 : 9, 0);
        if (run == builder10_run) state.w32(0x4b66e8, 2, 0);
        if (script_case) state.w32(0x4b66e8, order_campaigns[run - first_script_order][1], 0);
        if (scenario >= 179 && scenario < 191) state.w32(0x4b66e8, 8, 0);
        if ((replay >= first_house && replay < first_construction) || (scenario >= 174 && scenario <= 176)) state.w32(0x4b66e8, 1, 0);
        const auto game = screen.enter_game(read_file(dir / "SCENARIO/LEVELS.DAT"),
                                            scenario >= 53 && !opening ? 0 : 1116, {}, {},
                                            outcome || scenario >= 66 ? std::optional<unsigned>(0) : tips[faction]);
        bool matched = !game.unported && game.value == 1;
        if (tile) {
            if (matched) tile_release_test(suite, screen, *tile);
            else suite.report("Tile release entry", false);
            continue;
        }
        if (timed) {
            if (matched) campaign_timer_test(suite, screen, *timed);
            else suite.report("Campaign timer entry", false);
            continue;
        }
        if (spell) {
            if (matched) campaign_spell_test(suite, screen, *spell);
            else suite.report("Campaign spell entry", false);
            continue;
        }
        if (save) {
            if (matched) campaign_save_test(suite, screen, *save);
            else suite.report("Campaign save entry", false);
            continue;
        }
        if (partial) {
            if (matched) partial_objective_check(suite, screen, *partial);
            else suite.report("Partial campaign objective entry", false);
            continue;
        }
        if (run == natural22) {
            if (matched) level22_campaign_check(suite, screen);
            else suite.report("Level 22 campaign entry", false);
            continue;
        }
        if (run == vehicle23) {
            // Replay the same victory and save without counting those
            // comparisons twice. This opening takes input after timer 3.
            std::ostringstream log;
            Suite prefix{log, suite.data_directory};
            if (matched) level22_campaign_check(prefix, screen, false);
            const bool ready = matched && !prefix.failures && screen.in_game() &&
                               !state.u32(0x542530, 0) && state.u32(0x4b66e8, 0) == 1;
            suite.report("Level 23 vehicle campaign entry", ready);
            if (ready) level23_vehicle_check(suite, screen);
            else suite.out << log.str();
            continue;
        }
        if (run == travel75) {
            if (matched) level75_travel_check(suite, screen);
            else suite.report("Level 75 travel entry", false);
            continue;
        }
        if (run == explore13) {
            if (matched) level13_sight_check(suite, screen);
            else suite.report("Level 13 exploration entry", false);
            continue;
        }
        if (run == contact64) {
            if (matched) level64_contact_check(suite, screen);
            else suite.report("Level 64 contact entry", false);
            continue;
        }
        if (run >= first_ai_edge) {
            if (!matched) suite.report("AI construction entry", false);
            else if (run == first_ai_edge) edge_control_check(suite, screen);
            else ai_edge_check(suite, screen, test_level);
            continue;
        }
        if (run >= first_group_reveal) {
            if (matched) group_reveal_check(suite, screen, run - first_group_reveal);
            else suite.report("Level 52 group reveal entry", false);
            continue;
        }
        if (run == upgrade_run) {
            if (matched) ai_upgrade_check(suite, screen);
            else suite.report("Level 55 training entry", false);
            continue;
        }
        if (run >= first_training) {
            if (matched) ai_training_check(suite, screen, run - first_training);
            else suite.report("Level 20 AI training entry", false);
            continue;
        }
        if (run >= first_ai_spell) {
            if (matched) ai_spell_request_check(suite, screen, run - first_ai_spell);
            else suite.report("Level 3 AI spell entry", false);
            continue;
        }
        if (music_case) {
            if (matched) campaign_music_check(suite, screen, *music_case, music_log);
            else suite.report("Later campaign music entry", false);
            continue;
        }
        if (run >= first_warning) {
            if (matched) collection_warning_check(suite, screen, run - first_warning);
            else suite.report("Level 1 collection warning entry", false);
            continue;
        }
        if (run >= first_deposit) {
            if (matched) deposit_check(suite, screen, run - first_deposit);
            else suite.report("Level 1 deposit entry", false);
            continue;
        }
        if (run >= first_result_effect) {
            if (matched) result_effect(suite, screen, run - first_result_effect);
            else suite.report("Campaign result effects entry", false);
            continue;
        }
        if (run >= first_group_effect) {
            if (matched) group_effect(suite, screen, run - first_group_effect);
            else suite.report("Level 1 group effects entry", false);
            continue;
        }
        if (run >= first_stationary) {
            if (matched) stationary_unit(suite, screen, run - first_stationary);
            else suite.report("Level 1 stationary entry", false);
            continue;
        }
        if (run >= first_vehicle_path) {
            if (matched) vehicle_path(suite, screen, run - first_vehicle_path);
            else suite.report("Level 1 vehicle path entry", false);
            continue;
        }
        if (run >= first_vehicle_formation) {
            if (matched) vehicle_formation(suite, screen, run - first_vehicle_formation);
            else suite.report("Level 1 vehicle formation entry", false);
            continue;
        }
        if (run >= first_house_move) {
            if (matched) house_movement(suite, screen, run - first_house_move);
            else suite.report("Level 1 house movement entry", false);
            continue;
        }
        if (run >= first_turn) {
            if (matched) detour_turn(suite, screen, run - first_turn);
            else suite.report("Level 1 detour entry", false);
            continue;
        }
        if (run >= first_ranking) {
            if (matched) target_ranking(suite, screen, run - first_ranking);
            else suite.report("Level 64 target ranking entry", false);
            continue;
        }
        if (run >= first_vehicle_loss) {
            if (matched) vehicle_loss(suite, screen, run - first_vehicle_loss);
            else suite.report("Level 19 vehicle entry", false);
            continue;
        }
        if (run >= first_house_panel) {
            if (matched) house_panel(suite, screen, run - first_house_panel);
            else suite.report("house panel entry", false);
            continue;
        }
        if (run >= first_neutral_panel) {
            if (matched) neutral_panel(suite, screen, run - first_neutral_panel);
            else suite.report("neutral panel entry", false);
            continue;
        }
        if (run >= first_neutral_death) {
            if (matched) neutral_death(suite, screen, run - first_neutral_death);
            else suite.report("neutral damage entry", false);
            continue;
        }
        if (run >= first_vehicle_right) {
            if (matched) vehicle_right(suite, screen, run - first_vehicle_right);
            else suite.report("vehicle right-click entry", false);
            continue;
        }
        if (run >= first_vehicle_effect) {
            if (matched) vehicle_effect(suite, screen, run - first_vehicle_effect);
            else suite.report("vehicle effect entry", false);
            continue;
        }
        if (run >= first_vehicle_hit) {
            if (matched) vehicle_hit(suite, screen, run - first_vehicle_hit);
            else suite.report("vehicle hit entry", false);
            continue;
        }
        if (run >= first_water) {
            if (matched) check_water_route(suite, screen, run - first_water);
            else suite.report("water route entry", false);
            continue;
        }
        if (run >= first_damage_source) {
            if (matched) check_damage_source(suite, screen, run - first_damage_source);
            else suite.report("damage source entry", false);
            continue;
        }
        if (run >= first_queue) {
            if (matched) check_pursuit_queue(suite, screen, run - first_queue);
            else suite.report("pursuit queue entry", false);
            continue;
        }
        if (run >= first_formation_case) {
            if (matched) group_orders(suite, screen, true, 0, &formation_cases[run - first_formation_case]);
            else suite.report("formation case entry", false);
            continue;
        }
        if (run >= first_score) {
            if (matched) check_nearby_score(suite, screen, run - first_score);
            else suite.report("nearby score entry", false);
            continue;
        }
        if (run >= first_vehicle_map) {
            if (matched) vehicle_map_orders(suite, screen, run - first_vehicle_map);
            else suite.report("vehicle map order entry", false);
            continue;
        }
        if (run >= first_object_order) {
            if (matched) object_orders(suite, screen, run - first_object_order);
            else suite.report("object order entry", false);
            continue;
        }
        if (run >= first_target) {
            if (matched) combat_targets(suite, screen, run - first_target);
            else suite.report("combat target entry", false);
            continue;
        }
        if (run >= first_reveal_hit) {
            if (matched) reveal_hit(suite, screen, run - first_reveal_hit);
            else suite.report("reveal hit entry", false);
            continue;
        }
        if (run >= first_combat) {
            if (matched) selected_combat(suite, screen, run - first_combat);
            else suite.report("selected combat entry", false);
            continue;
        }
        if (ai_hit) {
            if (matched) ai_leader_hit(suite, screen, *ai_hit);
            else suite.report("AI leader mission entry", false);
            continue;
        }
        if (run >= first_pursuit) {
            if (matched) research_key(suite, screen, ResearchCase::single, run - first_pursuit);
            else suite.report("pursuit mission entry", false);
            continue;
        }
        if (run >= first_result) {
            if (matched) campaign_result_test(suite, screen, campaign);
            else suite.report("campaign result entry " + std::to_string(campaign), false);
            continue;
        }
        if (run == visibility_run) {
            if (matched) level66_visibility_test(suite, screen);
            else suite.report("level 66 visibility entry", false);
            continue;
        }
        if (casualty) {
            if (matched) special_casualty_test(suite, screen, *casualty, run >= first_fatal);
            else suite.report("campaign casualty entry " + std::to_string(campaign), false);
            continue;
        }
        if (run >= first_hit) {
            if (matched) lethal_leader_hit(suite, screen, leader_hits[run - first_hit]);
            else suite.report("level 1 lethal hit entry", false);
            continue;
        }
        if (removing_leader) {
            if (matched) leader_removal_test(suite, screen, run - first_leader);
            else suite.report("campaign leader removal entry " + std::to_string(run - first_leader), false);
            continue;
        }
        if (scenario >= 78) {
            if (!matched) suite.report(run >= first_edge ? "level 1 edge setup" : run >= first_delivery ? "level 28 setup" : run >= first_spawn ? "level 7 reinforcement setup" : run >= first_loss ? "level 11 loss setup" : run >= first_perimeter ? "level 75 perimeter setup" : "level 1 command selection setup", false);
            else if (run >= first_edge) level1_edge_test(suite, screen, edge_cases[run - first_edge]);
            else if (run >= first_delivery) level28_test(suite, screen, delivery_counts[run - first_delivery]);
            else if (run >= first_spawn) reinforcement_test(suite, screen, spawn_cases[run - first_spawn]);
            else if (run >= first_loss) loss_limit_test(suite, screen, loss_cases[run - first_loss]);
            else if (run >= first_perimeter) perimeter_vehicle_test(suite, screen, perimeter_vehicles[run - first_perimeter]);
            else if (run >= first_root_command) root_command_test(suite, screen, run - first_root_command);
            else if (run == moving_run) moving_save_test(suite, screen, resources, *exe, midi);
            else if (run == cached_run) cached_save_test(suite, screen, resources, *exe, midi);
            else if (run == nested_run) nested_save_test(suite, screen, resources, *exe, midi);
            else if (run >= load_game_run)
                load_game_test(suite, screen, resources, *exe, midi,
                               run == load_briefing_run ? &briefing_stream : nullptr, run == warning_run);
            else if (run > game_options_run) pause_file_test(suite, screen, pause_files[run - game_options_run - 1]);
            else if (run == game_options_run) pause_game_test(suite, screen);
            else if (run >= first_mission_effect) mission_effect_test(suite, screen, run - first_mission_effect);
            else if (run >= first_input_effect) input_effect_test(suite, screen, run - first_input_effect);
            else if (run == loop_run) timer_effects_test(suite, screen, true);
            else if (run == stop_effects_run) {
                timer_effects_test(suite, screen, false);
                voice_requests_test(suite, screen.memory);
            }
            else if (run >= first_preview) pause_preview_test(suite, screen, run - first_preview);
            else if (run == help_volume_run) help_volume_test(suite, screen, device);
            else if (run >= first_volume) pause_volume_test(suite, screen, device, run - first_volume);
            else if (run >= first_sound) pause_sound_test(suite, screen, run - first_sound);
            else if (run >= first_goal) pause_goal_test(suite, screen, run - first_goal);
            else if (run >= first_restart)
                pause_restart_test(suite, screen, run - first_restart, read_file(dir / "SCENARIO/LEVELS.DAT"));
            else if (run >= first_return) pause_return_test(suite, screen, run - first_return);
            else if (run >= first_quit) pause_quit_test(suite, screen, run - first_quit);
            else if (run >= first_confirm) pause_confirmation_test(suite, screen, run - first_confirm);
            else if (run >= first_waypoint) waypoint_input_test(suite, screen, run - first_waypoint);
            else if (run == capture_run) gameplay_captures(suite, screen);
            else if (run >= first_game_focus) game_focus_checks(suite, screen, run != first_game_focus);
            else if (run >= first_reveal) live_reveal(suite, screen, run - first_reveal);
            else if (run == sight_run) ai_sight_live(suite, screen);
            else if (run >= first_pause) pause_menu_test(suite, screen, run - first_pause);
            else if (run >= first_q) pause_order_test(suite, screen, run - first_q);
            else if (run >= first_worker) worker_command_test(suite, screen, run - first_worker);
            else if (run >= first_inn) inn_selection_test(suite, screen, run - first_inn);
            else if (run >= first_hire) employment_test(suite, screen, run - first_hire, true);
            else if (run >= first_s17) employment_test(suite, screen, run - first_s17, false);
            else if (run >= first_transform) transformation_test(suite, screen, run - first_transform);
            else if (run >= first_upgrade) ability_purchase(suite, screen, run - first_upgrade, true);
            else if (run >= first_withdraw) withdraw_test(suite, screen, run - first_withdraw);
            else if (run >= first_repair) repair_test(suite, screen, run - first_repair);
            else if (run >= first_work) gather_click(suite, screen, 7 + run - first_work);
            else if (run >= first_leader_key) leader_keys_test(suite, screen, run - first_leader_key);
            else if (run >= first_spell_key) spell_key(suite, screen, run - first_spell_key);
            else if (run >= first_spell_row) ability_row(suite, screen, run - first_spell_row, true);
            else if (run >= key_run) group_orders(suite, screen, true, run - key_run + 1);
            else if (run >= first_drop) drop_unload(suite, screen, run - first_drop);
            else if (run >= first_house_spell) house_spell(suite, screen, run - first_house_spell);
            else if (run >= first_purchase) ability_purchase(suite, screen, run - first_purchase);
            else if (run >= first_ability) ability_row(suite, screen, run - first_ability);
            else if (run >= first_script_order) script_order(suite, screen, run - first_script_order);
            else if (run == builder10_run) level10_builder(suite, screen);
            else if (run >= first_structure_trigger) structure_trigger(suite, screen, run - first_structure_trigger);
            else if (run >= builder15_run) level15_builder(suite, screen, run != builder15_run, run == builder15_run + 2);
            else if (scenario == 78) selection_commands(suite, screen);
            else if (scenario == 79) generated_commands(suite, screen);
            else if (replay >= first_extra_entrance)
                construction_preview(suite, screen, 3, 43, 0, 2, 0, replay - first_extra_entrance + 3);
            else if (replay >= first_live_spell) {
                const auto key = replay >= first_timed_spell ? timed_spells[replay - first_timed_spell]
                                                             : live_spells[replay - first_live_spell];
                construction_preview(suite, screen, 3, 60, 0, key % 100, 0, 0, false, 0, key / 100);
            } else if (replay >= first_in_range_spell) {
                const auto key = in_range_spells[replay - first_in_range_spell];
                construction_preview(suite, screen, 3, 60, 0, key % 100, 0, 0, false, 0, key / 100);
            } else if (replay >= first_walking_spell) {
                const auto key = walking_spells[replay - first_walking_spell];
                construction_preview(suite, screen, 3, 60, 0, key % 100, 0, 0, false, 0, key / 100);
            } else if (replay >= first_moving_order)
                construction_preview(suite, screen, 3, 60, 0, moving_states[replay - first_moving_order]);
            else if (replay >= first_idle_order)
                construction_preview(suite, screen, 3, 63, 0, idle_states[replay - first_idle_order]);
            else if (replay >= first_worker_retry) worker_retry(suite, screen, replay - first_worker_retry);
            else if (replay >= first_construction) house_construction(suite, screen, replay != first_construction);
            else if (replay >= first_house) house_click(suite, screen, replay != first_house);
            else if (replay >= first_gather) gather_click(suite, screen, replay - first_gather);
            else if (replay >= first_stop_site) stop_construction(suite, screen, replay - first_stop_site);
            else if (replay >= first_group) group_click(suite, screen, replay - first_group);
            else if (replay >= first_click) unit_click(suite, screen, replay - first_click);
            else if (replay >= first_release) build_release(suite, screen, replay - first_release);
            else if (replay >= first_activity) activity_panel_test(suite, screen, replay - first_activity);
            else if (replay >= first_help) help_test(suite, screen, replay - first_help);
            else if (replay >= first_mode_key) player_mode_keys_test(suite, screen, replay - first_mode_key);
            else if (replay >= first_setting_key) setting_keys_test(suite, screen, replay - first_setting_key);
            else if (replay >= first_escape) escape_test(suite, screen, replay - first_escape);
            else if (replay >= first_portrait) portrait_camera_test(suite, screen, replay - first_portrait);
            else if (replay >= first_preview_key) preview_key_test(suite, screen, replay - first_preview_key);
            else if (replay >= first_build_preview) build_previews(suite, screen, replay - first_build_preview);
            else if (replay == first_build + std::size(build_cases)) build_limits(suite, screen.memory);
            else if (replay >= first_build) build_keys(suite, screen, replay - first_build);
            else if (replay >= 255) item_pickup(suite, screen, replay - 255);
            else if (replay == 254)
                research_key(suite, screen, run == vehicle_research ? ResearchCase::vehicle :
                             run == interrupted_research ? ResearchCase::interrupted : ResearchCase::single);
            else if (scenario == 80) command_keys(suite, screen);
            else if (scenario == 81) command_variants(suite, screen);
            else if (scenario == 82) click_commands(suite, screen);
            else if (scenario == 83) box_selection(suite, screen);
            else if (boarding && replay >= 248) group_boarding(suite, screen, replay - 248);
            else if (boarding) vehicle_clicks(suite, screen, replay - 233);
            else if (scenario == 84) ground_clicks(suite, screen, replay == 221);
            else if (replay == 224) carrier_camera(suite, screen);
            else if (replay == 223) menu_groups(suite, screen);
            else if (replay == 222) construction_preview(suite, screen, 3, 71, 0, 2, 0, 0, true);
            else if (scenario >= 219) construction_preview(suite, screen, 3, 43, 0, 2, 0, scenario - 218);
            else if (scenario >= 207) construction_preview(suite, screen, 3, 67, 0, 2, scenario - 206);
            else if (order_variant) {
                constexpr unsigned states[] = {0, 3, 4, 107};
                construction_preview(suite, screen, 3, 60, 0, states[scenario - 203]);
            }
            else if (run >= removal_run) vehicle_target(suite, screen, 9 + run - removal_run);
            else if (run >= training_run) training_completion(suite, screen, 25 + run - training_run);
            else if (scenario >= 200) house_exit(suite, screen, scenario - 200);
            else if (level4_exit) vehicle_release(suite, screen, scenario - 191);
            else if (scenario >= 182) vehicle_target(suite, screen, scenario - 182);
            else if (scenario == 181) {
                cell_action(suite, screen);
                house_request(suite, screen.memory);
                connected_destinations(suite, screen.memory);
            }
            else if (run >= heal_run) level7_command(suite, screen, run - heal_run, true);
            else if (run >= stop_run) level7_command(suite, screen, run - stop_run, false);
            else if (reveal) player_reveal(suite, screen, static_cast<Reveal>(run - reveal_run));
            else if (worker_site) level64_worker_site(suite, screen, worker_site);
            else if (scenario == 179 || scenario == 180) level64(suite, screen, scenario == 180);
            else if (scenario == 178) neutral_scan(suite, screen);
            else if (scenario == 176 || scenario == 177) neutral_events(suite, screen, scenario == 177);
            else if (scenario == 175) neutral_frames(suite, screen);
            else if (mixed) construction_preview(suite, screen, 0, 71, scenario - 163, 2, 0, 0, false, mixed);
            else if (scenario >= 164) construction_preview(suite, screen, 0, 71, scenario - 163);
            else if (scenario == 163) message_keys(suite, screen);
            else if (scenario >= 92) construction_preview(suite, screen, 3, scenario - 92);
            else if (scenario >= 88) construction_preview(suite, screen, scenario - 88);
            else if (scenario == 87) control_groups(suite, screen);
            else group_orders(suite, screen, scenario == 86);
            continue;
        }
        if (scenario == 77) {
            if (matched) command_overlay_frames(suite, screen);
            else suite.report("level 1 command overlay setup", false);
            continue;
        }
        if (scenario == 76) {
            if (matched) command_cursor(suite, screen);
            else suite.report("level 1 mode 2 setup", false);
            continue;
        }
        if (scenario >= 71) {
            if (!matched) suite.report("level 4 house cursor setup", false);
            else if (scenario >= 74) generated_house_cursor(suite, screen, scenario == 74 ? 86 : 103);
            else house_cursor(suite, screen, scenario - 71);
            continue;
        }
        if (scenario == 70) {
            suite.report("level 1 HUD hint setup", matched && state.u32(0x4b6e84, 0) == 5);
            if (matched) panel_hints(suite, screen);
            continue;
        }
        if (scenario >= 66) {
            suite.report("level " + std::to_string(1 + 7 * faction) + " campaign startup without tips", matched && state.u32(0x4b6e84, 0) == 5);
            if (matched) campaign_opening(suite, screen, faction);
            continue;
        }
        if (scenario == 65) {
            suite.report("level 4 campaign startup after briefing", matched && state.u32(0x4b6e84, 0) == 5);
            if (matched) level4_ai(suite, screen, true);
            continue;
        }
        if (opening) {
            suite.report("briefing gameplay mode faction " + std::to_string(faction),
                         matched && state.u32(0x4b6e84, 0) == 5);
            if (matched) first_campaign_tick(suite, screen, faction, true);
            continue;
        }
        if (outcome) {
            const auto test = scenario - 58;
            const auto label = std::string("mission result ") + (test == 0 ? "victory" : test == 1 ? "defeat" : "completion");
            const auto music_point = [&](unsigned stage) {
                if (!trace_music) return;
                constexpr unsigned music[][3] = {
#include "result_music_refs.inc"
                };
                static_assert(std::size(music) == 8 + 5);
                const auto& [commands, opened, hash] = music[8 * test + stage];
                const auto n = state.u32(0x38d110, 0);
                const auto flag = state.u32(0x4b263c, 0);
                const bool ok = n == commands && flag == opened &&
                    crc32(std::span(music_log).subspan(4, n * 64)) == hash;
                suite.report(label + " MIDI stage " + std::to_string(stage), ok);
                if (!ok) suite.out << "  commands " << n << " open " << flag << '\n';
            };
            suite.report(label + " entry", matched);
            if (!matched) {
                suite.out << "  entry " << std::hex << game.unported << std::dec << '\n';
                continue;
            }
            if (test == 1) state.w16(0x544192, 0, 0);
            else {
                const std::span<const unsigned> ids = test == 0 ? std::span<const unsigned>(level1_targets)
                                                               : std::span<const unsigned>(level7_targets);
                for (auto id : ids) {
                    const auto at = 0x5044b0 + 124 * id;
                    state.w8(at, state.u8(at, 0) & 127, 0);
                }
            }
            // Match check-loaded-move.py's single-player timer setup.
            constexpr char leader_name[] = "Varan";
            for (unsigned i = 0; i < sizeof leader_name; ++i) state.w8(0x54410d + i, leader_name[i], 0);
            state.w32(0x4b2744, 0, 0);
            state.w16(0x4b60ee, 0, 0);
            state.w32(0x4ba4b4, 1, 0);
            state.w8(0x4b266f, 1, 0);
            state.w8(0x4b33c0, 0, 0);
            state.w32(0x542530, 159, 0);
            music_point(0);
            constexpr unsigned refs[][23] = {
#include "result_display_refs.inc"
            };
            for (unsigned i = 0; i < 3; ++i) {
                const auto tick = i ? screen.idle(80 * i) : Passage{};
                const unsigned actual[] = {
                    state.u8(0x4b2663, 0), state.u8(0x4b2664, 0), state.u8(0x4b2665, 0), state.u8(0x4b2666, 0),
                    state.u16(0x4b26ca, 0), state.u16(0x4b274e, 0), state.u16(0x4b2750, 0), state.u16(0x4b2752, 0),
                    state.u32(0x4b2744, 0), state.u32(0x542530, 0), state.u32(0x544124, 0), state.u16(0x54418e, 0),
                    state.u16(0x544190, 0), state.u16(0x5441e1, 0), state.u16(0x544130, 0), state.u32(0x4b3ae4, 0),
                    state.u16(0x4b60ee, 0), state.u16(0x4b274c, 0), state.u8(0x4c2d57, 0), state.u8(0x5440dd, 0),
                    state.u8(0x4b33ac, 0), crc32(screen.front().pixels), crc32(screen.palette().entries())};
                const auto& expected_result = refs[3 * test + i];
                // The original capture buffer is untouched until the first Flip.
                const bool match = !tick.unported && std::equal(actual, actual + 21, expected_result) &&
                    (!i || actual[21] == expected_result[21]) && actual[22] == expected_result[22];
                suite.report(label + " tick " + std::to_string(i), match);
                if (!match) {
                    suite.out << "  stop " << std::hex << tick.unported << " mode " << state.u32(0x4b6e84, 0);
                    for (unsigned k = 0; k < std::size(actual); ++k)
                        if (actual[k] != expected_result[k])
                            suite.out << " [" << k << "] " << actual[k] << " want " << expected_result[k];
                    suite.out << std::dec << '\n';
                    if (tick.unported) break;
                }
            }
            music_point(1);
            struct Destination {
                unsigned handler, mode, previous, mission, record, flags;
                std::string_view path;
                unsigned pixels, palette;
            };
            constexpr Destination destinations[] = {
#include "result_destination_refs.inc"
            };
            const auto& dest = destinations[test];
            unsigned reads = 0, writes = 0, record = 0;
            screen.read_victories = [&] { ++reads; return 0xa5200020u; };
            screen.write_victories = [&](unsigned v) { ++writes; record = v; };
            constexpr unsigned point = 280 | (240 << 16);
            screen.pointer(point);
            const auto key = screen.input(0x100, 13, sleep);
            const auto down = screen.input(0x201, point, sleep);
            suite.report(label + " waits for release", !key.unported && !down.unported &&
                !screen.movie_pending() && !reads && !writes && state.u16(0x4b26ca, 0) == 1 &&
                crc32(screen.front().pixels) == refs[3 * test + 2][21]);
            movie_channel(screen, &movie_device);
            const auto up = screen.input(0x202, point, sleep);
            bool stop_order = movie_device.calls.empty();
            pauses = calls = 0;
            valid = !up.unported && screen.movie_pending() && !screen.movie_starts_game();
            const auto playback = screen.play_mission_movie([&](std::string_view path, unsigned options) {
                ++calls;
                music_point(2);
                valid &= pauses == 1 && path == dest.path && options == dest.flags &&
                         state.u32(0x4b25a4, 0) == 0x4786c4;
                if (!valid) suite.out << "  movie " << path << " flags " << options << '\n';
                return MainMenu::MovieResult::finished;
            }, [&](unsigned delay) {
                if (!pauses) stop_order &= movie_device.calls.size() == 1 &&
                    movie_device.calls.front().method == 0x48 && movie_device.calls.front().object == 0x388d50 &&
                    int(state.u32(0x4c2c1c, 0)) == -10;
                valid &= delay == 20;
                ++pauses;
            });
            suite.report(label + " movie stop", stop_order && movie_device.calls.size() == 1);
            movie_channel(screen, nullptr);
            music_point(3);
            suite.report(label + " record and movie", valid && !playback.unported && reads == 1 &&
                writes == 1 && record == dest.record && calls == 1 && pauses == 2);
            const auto resumed = screen.idle(320);
            music_point(4);
            const unsigned got[] = {state.u32(0x4b25a4, 0), state.u32(0x4b6e84, 0),
                state.u32(0x4b6e88, 0), state.u32(0x4b66e8, 0), state.u16(0x4b26ca, 0),
                crc32(screen.front().pixels), crc32(screen.palette().entries())};
            const unsigned want[] = {dest.handler, dest.mode, dest.previous, dest.mission, 0, dest.pixels, dest.palette};
            const bool arrived = !resumed.unported && std::equal(std::begin(got), std::end(got), want);
            suite.report(label + " destination", arrived);
            if (!arrived) {
                suite.out << "  stops " << std::hex << up.unported << ' ' << playback.unported << ' ' << resumed.unported;
                for (unsigned k = 0; k < std::size(got); ++k)
                    if (got[k] != want[k]) suite.out << " [" << k << "] " << got[k] << " want " << want[k];
                suite.out << std::dec << '\n';
            }
            if (test == 0 && arrived) {
                constexpr unsigned prompts[][5] = {
#include "result_prompt_refs.inc"
                };
                constexpr unsigned positions[][2] = {{510,420},{510,420},{510,420},{510,420},
                    {350,250},{374,270},{374,270},{510,420},{375,270},{265,250},{297,270}};
                static_assert(std::size(positions) == std::size(prompts));
                constexpr unsigned hero[][6] = {
#include "result_hero_refs.inc"
                };
                constexpr unsigned clicks[][2] = {{520,350},{510,420},{510,420},{30,400},
                                                   {510,420},{510,420},{297,270}};
                static_assert(std::size(clicks) + 1 == std::size(hero));
                constexpr unsigned saved_hero[][6] = {
#include "result_hero_save_refs.inc"
                };
                constexpr unsigned file_clicks[][2] = {{520,350},{580,380},{580,355},{510,420},{510,420},
                                                        {30,400},{510,420},{510,420},{297,270}};
                static_assert(std::size(file_clicks) + 1 == std::size(saved_hero));
                std::vector<std::uint8_t> survivor;
                if (hero_save) {
                    screen.choose_file = [](const MainMenu::FileDialog&) { return std::string("HERO.SAV"); };
                    screen.open_save = [&](const std::string&) -> MainMenu::SaveSink {
                        return [&](std::span<const std::uint8_t> bytes) {
                            survivor.insert(survivor.end(), bytes.begin(), bytes.end());
                            return bytes.size();
                        };
                    };
                    screen.read_game = [&](const std::string&) { return std::optional(survivor); };
                }
                const auto steps = hero_save ? std::size(file_clicks) : carry_hero ? std::size(clicks) : std::size(prompts);
                for (unsigned i = 0; i < steps; ++i) {
                    if (hero_save && i == 2) {
                        state.w32(0x4b6f20, 0, 0);
                        state.w8(0x5e18a0, 0, 0);
                    }
                    const auto& [x,y] = hero_save ? file_clicks[i] : carry_hero ? clicks[i] : positions[i];
                    const auto xy = x | (y << 16);
                    auto action = screen.pointer(xy);
                    if (carry_hero ? i + 1 < steps : x == 510 || i == 6) {
                        if (!action.unported) action = screen.input(0x201, xy, sleep);
                        if (!action.unported) action = screen.input(0x202, xy, sleep);
                    }
                    if (!action.unported) action = screen.idle(400 + 80*i);
                    std::vector<std::uint8_t> roster;
                    if (carry_hero) {
                        constexpr unsigned fields[][2] = {{0x4b6f14,8},{0x4b6f20,68},{0x5e18a0,124}};
                        for (auto [at, size] : fields)
                            for (unsigned j = 0; j < size; ++j) roster.push_back(state.u8(at + j, 0));
                    }
                    const unsigned observed[] = {state.u8(0x4b6f1c, 0), state.u16(0x4b74cc, 0),
                        state.u16(0x4b74ce, 0), state.u16(0x5e1d00, 0), crc32(screen.front().pixels), crc32(roster)};
                    const unsigned* expected = hero_save ? saved_hero[i] : carry_hero ? hero[i] : prompts[i];
                    const unsigned count = carry_hero ? 6 : 5;
                    const bool ok = !action.unported && !screen.movie_pending() &&
                        std::equal(observed, observed + count, expected);
                    suite.report((hero_save ? "reloaded hero briefing " : carry_hero ? "hero briefing " : "next mission briefing ") + std::to_string(i), ok);
                    if (!ok) {
                        suite.out << "  stop " << std::hex << action.unported;
                        for (unsigned k = 0; k < count; ++k)
                            if (observed[k] != expected[k])
                                suite.out << " [" << k << "] " << observed[k] << " want " << expected[k];
                        suite.out << std::dec << '\n';
                    }
                }
                if (hero_save) {
                    suite.report("survivor save stream", survivor.size() == 879169 && crc32(survivor) == 0x13d3144a);
                    screen.choose_file = {};
                    screen.open_save = {};
                    screen.read_game = {};
                }
                const auto yes = 297 | (270 << 16);
                music_point(5);
                const auto press = screen.input(0x201, yes, sleep);
                const auto release = screen.input(0x202, yes, sleep);
                bool requested = false;
                const auto next_movie = screen.play_mission_movie([&](std::string_view path, unsigned options) {
                    music_point(6);
                    requested = path == R"(VIDS\TH\TH2MS.AVI)" && options == 320;
                    return MainMenu::MovieResult::finished;
                }, sleep);
                suite.report("next mission confirmation", !press.unported && !release.unported &&
                    !next_movie.unported && requested && state.u32(0x4b25a4, 0) == 0x41fd58);
                if (!requested) continue;
                const auto next = screen.enter_game(read_file(dir / "SCENARIO/LEVELS.DAT"), 1200, {}, {}, 0);
                music_point(7);
                const auto hash = [&](unsigned base, unsigned size) {
                    std::vector<std::uint8_t> bytes(size);
                    for (unsigned i = 0; i < size; ++i) bytes[i] = state.u8(base + i, 0);
                    return crc32(bytes);
                };
                const auto terrain = hash(0x4d5b78, 0x4800), occupancy = hash(0x4f1f28, 0x12000);
                if (carry_hero) {
                    const auto& [id, slot, ground, cells, thing, unit] = hero_save ? saved_hero[steps] : hero[steps];
                    const auto t = hash(0x5044a0 + 124 * id, 124), u = hash(0x4ea7a0 + 120 * slot, 120);
                    const bool ok = !next.unported && next.value && state.u32(0x4b6e84, 0) == 5 &&
                        !state.u32(0x542530, 0) && terrain == ground && occupancy == cells && t == thing && u == unit;
                    suite.report(hero_save ? "level 2 reloaded hero at startup" : "level 2 selected hero at startup", ok);
                    if (!ok) suite.out << "  stop " << std::hex << next.unported << " map " << occupancy
                                       << " thing " << t << " unit " << u << std::dec << '\n';
                    if (!ok) continue;
                    static constexpr unsigned hero_world[][13] = {
#include "result_hero_world_refs.inc"
                    };
                    static_assert(std::size(hero_world) == 124);
                    for (const auto& expected : hero_world) {
                        const auto tick = screen.idle(1200 + 80 * expected[0]);
                        const unsigned actual[] = {
                            state.u32(0x542530, 0), screen.rng.state(),
                            hash(0x5044a0 + 124 * 33, 124), hash(0x4e9800 + 40, 40),
                            hash(0x57a990, 0x4800), hash(0x4f1f28, 0x12000),
                            crc32(screen.front().pixels), hash(0x5425b8, 0x1a5e),
                            hash(0x544098, 8), state.u32(0x4b3ae4, 0), state.u8(0x54403d, 0),
                            hash(0x5044a0 + 124 * id, 124), hash(0x4ea7a0 + 120 * slot, 120)
                        };
                        const bool same = !tick.unported && std::equal(std::begin(actual), std::end(actual), expected);
                        suite.report((hero_save ? "reloaded hero timer " : "selected hero timer ") +
                                     std::to_string(expected[0]), same);
                        if (!same) {
                            suite.out << "  stop " << std::hex << tick.unported;
                            for (unsigned k = 0; k < std::size(actual); ++k)
                                if (actual[k] != expected[k])
                                    suite.out << " [" << k << "] " << actual[k] << " want " << expected[k];
                            suite.out << std::dec << '\n';
                            break;
                        }
                    }
                    continue;
                }
                const bool loaded = !next.unported && next.value && state.u32(0x4b6e84, 0) == 5 &&
                    !state.u32(0x542530, 0) && !state.u16(0x4b74cc, 0) && !state.u16(0x5e1d00, 0) &&
                    terrain == 0xc76b241b && occupancy == 0x7296f7aa;
                suite.report("next mission level 2 terrain and occupancy", loaded);
                if (!loaded) suite.out << "  stop " << std::hex << next.unported << " terrain " << terrain
                                       << " occupancy " << occupancy << std::dec << '\n';
                if (!loaded) continue;
                if (approach) {
                    level2_approach(suite, screen, 99 + replay - 252);
                    continue;
                }
                constexpr unsigned world[][11] = {
#include "result_world_refs.inc"
                };
                static constexpr unsigned blocked_world[][11] = {
#include "result_blocked_refs.inc"
                };
                static_assert(std::size(blocked_world) == 3 * std::size(world));
                const auto expected_world = blocked ? blocked_world + (blocked - 1) * std::size(world) : world;
                constexpr unsigned vehicle = 0x5044a0 + 124 * 33;
                static constexpr unsigned cargo_world[][12] = {
#include "result_cargo_refs.inc"
                };
                static_assert(std::size(cargo_world) == 5 * std::size(world));
                if (cargo) prepare_level2_cargo(state, cargo);
                constexpr unsigned forward = 0x4f1f28 + 2 * (192 * 39 + 59), reverse = forward - 6;
                const auto ahead = state.u16(forward, 0), behind = state.u16(reverse, 0);
                if (blocked) state.w16(forward, (ahead & 2047) | 0xe000, 0);
                if (blocked == 2) state.w8(vehicle + 9, 4, 0);
                if (blocked == 3) state.w16(reverse, (behind & 2047) | 0xe000, 0);
                // --tier5 original checks the entire sequence as little-endian dwords.
                std::vector<std::uint8_t> replay;
                bool complete = true;
                MainMenu::AiTrace ai;
                for (unsigned i = 0; i < (blocked || cargo ? std::size(world) : 8106); ++i) {
                    if (cargo && i == 1) screen.start_vehicle_route(33, {});
                    if (blocked == 3 && i == 115) {
                        state.w16(forward, ahead, 0);
                        state.w16(reverse, behind, 0);
                    }
                    if (i == 8105) screen.ai_trace = &ai;
                    MainMenu::UnitTrace trace;
                    trace.checkpoint = 0;
                    screen.unit_trace = &trace;
                    const auto tick = screen.idle(1200 + 80 * (i + 1));
                    screen.unit_trace = nullptr;
                    const unsigned actual[] = {state.u32(0x542530, 0), screen.rng.state(),
                        hash(vehicle, 124), hash(0x4e9800 + 40, 40), hash(0x57a990, 0x4800),
                        hash(0x4f1f28, 0x12000), crc32(screen.front().pixels),
                        hash(0x5425b8, 0x1a5e), hash(0x544098, 8), state.u32(0x4b3ae4, 0), state.u8(0x54403d, 0)};
                    for (unsigned value : actual)
                        for (unsigned shift = 0; shift < 32; shift += 8)
                            replay.push_back(static_cast<std::uint8_t>(value >> shift));
                    if (i >= std::size(world)) {
                        if (!tick.unported) continue;
                        suite.out << "  level 2 timer " << i + 1 << " stop " << std::hex
                                  << tick.unported << std::dec << '\n';
                        complete = false;
                        break;
                    }
                    const std::array<unsigned, 3> loop{vehicle, 1, 0x80020063};
                    const std::array<unsigned, 3> depart{vehicle, 0, 0x800200b8};
                    const auto* expected_tick = cargo ? cargo_world[(cargo - 1) * std::size(world) + i] : expected_world[i];
                    const auto cargo_crc = cargo ? level2_cargo_crc(state, cargo) : 0;
                    const bool moving = cargo ? (i >= 1 && i <= 8) || i >= 121 :
                                        blocked ? i >= (blocked == 3 ? 115u : 112u) : i < 8 || i >= 120;
                    const bool sound = std::count(trace.sounds.begin(), trace.sounds.end(), loop) == moving &&
                        std::count(trace.sounds.begin(), trace.sounds.end(), depart) == (!blocked && i == (cargo ? 121u : 120u));
                    const bool match = !tick.unported && sound &&
                        std::equal(std::begin(actual), std::end(actual), expected_tick) &&
                        (!cargo || cargo_crc == expected_tick[11]);
                    suite.report((cargo ? "level 2 cargo " + std::to_string(cargo) + " timer " :
                                  blocked ? "level 2 blocked " + std::to_string(blocked) + " timer " :
                                             "level 2 after victory timer ") + std::to_string(i + 1), match);
                    if (!match) {
                        complete = false;
                        suite.out << "  stop " << std::hex << tick.unported << " sound " << sound;
                        if (cargo) suite.out << " cargo " << cargo_crc << " want " << expected_tick[11];
                        for (unsigned k = 0; k < std::size(actual); ++k)
                            if (actual[k] != expected_tick[k])
                                suite.out << " [" << k << "] " << actual[k] << " want " << expected_tick[k];
                        suite.out << std::dec << '\n';
                        break;
                    }
                }
                screen.ai_trace = nullptr;
                if (blocked || cargo) continue;
                suite.report("level 2 after victory through timer 8106", complete && crc32(replay) == 0x25f3addb);
                suite.report("level 2 neutral tier 5 comparison at timer 8106",
                             ai.tier5_tests.size() == 1 &&
                             ai.tier5_tests.front() == std::array<unsigned, 3>{0x5053a4, 0x504e50, 1});
            }
            continue;
        }
        // The direct gameplay probes call 0x41fd58 without the return to
        // 0x46bd0a. Preserve their mode and RNG stream for those replays.
        state.w32(0x4b6e84, 4, 0);
        if (scenario == 57) {
            suite.report("visible harvest startup", matched);
            if (matched) visible_harvest(suite, screen);
            continue;
        }
        if (scenario == 55 || scenario == 56) {
            suite.report("cliff search startup", matched);
            if (matched) cliff_search(suite, screen, scenario == 56);
            continue;
        }
        if (scenario == 54) {
            suite.report("special recruitment startup", matched);
            if (matched) special_recruits(suite, screen);
            continue;
        }
        if (scenario == 53) {
            suite.report("level 4 AI startup", matched);
            if (matched) level4_ai(suite, screen);
            continue;
        }
        if (scenario == 52) {
            suite.report("level 4 immediate trigger setup", matched);
            if (matched) immediate_trigger(suite, screen);
            continue;
        }
        if (baseline) suite.report("campaign tips faction " + std::to_string(faction),
                     matched && state.u32(0x4ba514, 0) == tips[faction].value_or(1) &&
                     state.u32(0x4b2648, 0) == flags[faction] && !state.u32(0x4b2638, 0));
        if (matched) {
            const auto& row = entries[faction];
            unsigned index = 0;
            const auto compare = [&](unsigned value) {
                if (value != row[index]) {
                    matched = false;
                    suite.out << "  entry field " << index << " got " << std::hex << value
                              << " expected " << row[index] << std::dec << '\n';
                }
                ++index;
            };
            compare(screen.rng.state());
            for (auto [base, size] : {std::pair{state.u32(0x4c2b24, 0),65536}, {0x5424a4,20},
                    {0x5425a0,20}, {0x4b48c0,4}, {0x545190,0x480}, {0x545610,0xb400},
                    {0x556410,0x480}, {0x4d5b78,0x4800}, {0x4f1f28,0x12000}, {0x57a990,0x4800}}) {
                std::vector<std::uint8_t> bytes(size);
                for (auto& byte : bytes) byte = state.u8(base++, 0);
                compare(crc32(bytes));
            }
            compare(crc32(screen.minimap().pixels));
            std::array<std::uint8_t, 16> clip{};
            for (unsigned i = 0; i < clip.size(); ++i) clip[i] = state.u8(0x4c2120 + i, 0);
            compare(crc32(clip));
            compare(crc32(screen.terrain().pixels));
        } else suite.out << "  gameplay stopped at " << std::hex << game.unported << std::dec << '\n';
        if (baseline || !matched) suite.report("campaign terrain faction " + std::to_string(faction), matched);
        if (!matched) continue;
        if (scenario < 8) first_campaign_tick(suite, screen, scenario);
        else {
            state.w32(0x4b2648, 1, 0);
            state.w32(0x4ba514, 1, 0);
            screen.idle(1136);
            screen.idle(1178);
        }
        constexpr LiveVariant variants[] = {LiveVariant::fast_blocker, LiveVariant::slow_blocker,
            LiveVariant::radius_11, LiveVariant::radius_12, LiveVariant::queued_turn,
            LiveVariant::retry_direct, LiveVariant::retry_detour, LiveVariant::successive,
            LiveVariant::enclosed, LiveVariant::sealed, LiveVariant::limit, LiveVariant::moving, LiveVariant::fixed,
            LiveVariant::removed, LiveVariant::surviving, LiveVariant::perimeter, LiveVariant::exit_strip,
            LiveVariant::health, LiveVariant::selected};
        if (scenario >= 33) first_world(suite, screen, 25, variants[scenario - 33]);
        else if (scenario >= 8) first_world(suite, screen, scenario == 8 ? 0 : scenario - 5);
        if (scenario > 0 && scenario < 4) first_world(suite, screen, scenario);
        if (scenario == 0) {
            tips_frames(suite, screen);
            tip_buttons(suite, screen);
        }
    }
}

void midi_dispatch(Suite& suite) {
    struct Case { unsigned notify, arg, enabled, handled, status, crc; };
    constexpr Case cases[] = {
#include "music_dispatch_refs.inc"
    };
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP MIDI dispatch: no WW.EXE\n";
        return;
    }
    Memory m;
    std::vector<std::uint8_t> data(276), window(4), enabled(1), archive(4);
    auto bytes = std::span<std::uint8_t>(data);
    m.map(0x4b18c0, exe->bytes(0x4b18c0, 0x80));
    m.map(0x4ba3ec, exe->bytes(0x4ba3ec, 52));
    m.map(0x42da38, exe->bytes(0x42da38, 29));
    m.map(0x4b263c, bytes.subspan(12, 4));
    m.map(0x38d100, bytes.first(12));
    m.map(0x38d110, bytes.subspan(16));
    m.map(0x4c2c20, std::span<std::uint8_t>(window));
    m.map(0x4b76b1, std::span<std::uint8_t>(enabled));
    m.map(0x4c2a30, std::span<std::uint8_t>(archive));
    m.w32(0x4c2c20, 0x1234, 0);
    MidiTrace io;
    io.memory = &m;
    unsigned step = 0;
    for (const auto& c : cases) {
        std::fill_n(data.begin(), 12, 0);
        std::fill(data.begin() + 16, data.end(), 0);
        m.w8(0x4b76b1, c.enabled, 0);
        io.status = c.status;
        auto handler = [&](unsigned msg, unsigned wp, unsigned lp) {
            m.w32(0x38d100, msg, 0);
            m.w32(0x38d104, wp, 0);
            m.w32(0x38d108, lp, 0);
            return Passage{c.handled, 0};
        };
        const auto result = c.notify ? music_message(m, nullptr, &io, handler, 0x3b9, c.arg, 0x77)
                                     : mission_music(m, nullptr, &io, c.arg);
        suite.report("MIDI dispatch " + std::to_string(++step), !result.unported && crc32(data) == c.crc);
    }
}

void stream_start(Suite& suite) {
    struct Case { unsigned id; int volume, enabled, old, playing, create, play, mission; unsigned crc; };
    constexpr Case cases[] = {
#include "stream_start_refs.inc"
    };
    struct IO final : StreamIO {
        Memory& m;
        const Case& c;
        IO(Memory& memory, const Case& test) : m(memory), c(test) {}
        void event(unsigned tag) {
            const auto n = m.u32(0x380000, 0);
            m.w8(0x380004 + n, tag, 0);
            m.w32(0x380000, n + 1, 0);
        }
        void sleep_ms(unsigned) override { throw Unmapped{0x410b09}; }
        unsigned play_cursor(unsigned) override { throw Unmapped{0x410b39}; }
        int create(unsigned device, unsigned desc, unsigned out, unsigned outer) override {
            if (device != 0x390000 || desc != 0x4c2d78 || out != 0x4c2d74 || outer) throw Unmapped{0x4115ed};
            event(12);
            m.w32(out, 0x390004, 0);
            return c.create;
        }
        void stop(unsigned) override { event(0x48); }
        void release(unsigned) override { event(8); }
        void seek(unsigned, unsigned offset) override {
            event(1);
            m.w32(0x380024, offset, 0);
        }
        int volume(unsigned, int value) override {
            event(0x3c);
            m.w32(0x380014, value, 0);
            return -7;
        }
        unsigned status(unsigned) override { event(0x24); return c.playing; }
        int lock(unsigned, unsigned offset, unsigned bytes, StreamLock& spans, unsigned) override {
            event(0x2c);
            m.w32(0x380018, offset, 0);
            m.w32(0x38001c, bytes, 0);
            spans = {0x340000, bytes, 0, 0};
            return 0;
        }
        void read_file(unsigned, unsigned dst, unsigned bytes) override {
            event(2);
            const auto from = 0x300000 + m.u32(0x380024, 0);
            for (unsigned i = 0; i < bytes; ++i) m.w8(dst + i, m.u8(from + i, 0), 0);
        }
        void unlock(unsigned, const StreamLock&) override { event(0x4c); }
        void post(unsigned, unsigned, unsigned, unsigned param) override {
            event(3);
            m.w32(0x380028, param, 0);
        }
        int play(unsigned, unsigned, unsigned, unsigned flags) override {
            event(0x30);
            m.w32(0x380020, flags, 0);
            return c.play;
        }
    };
    std::ifstream file(suite.data_directory / "RES.003", std::ios::binary);
    if (!file) {
        suite.out << "SKIP stream startup: no RES.003\n";
        return;
    }
    std::vector<std::uint8_t> archive(0x19300);
    file.read(reinterpret_cast<char*>(archive.data()), 0x19000);
    constexpr char wave[] = "RIFF\x34\0\0\0WAVEJUNK\1\0\0\0x0data\5\0\0\0abcde0fmt "
                            "\x10\0\0\0\1\0\1\0\x40\x1f\0\0\x40\x1f\0\0\1\0\10\0";
    static_assert(sizeof(wave) == 61);
    for (unsigned i : {0x19000, 0x19100}) std::memcpy(archive.data() + i, wave, 60);
    archive[0x19100 + 40] = 12;
    unsigned index = 0;
    for (const auto& c : cases) {
        Memory m;
        std::vector<std::uint8_t> data(113 + 0x18000), device(4), slot(20), window(4), music(3);
        std::fill(data.begin() + 113, data.end(), 0xcd);
        auto bytes = std::span<std::uint8_t>(data);
        m.map(0x300000, std::span<std::uint8_t>(archive));
        m.map(0x4b2600, std::span<std::uint8_t>(device));
        m.map(0x4c2a30, std::span<std::uint8_t>(slot));
        m.map(0x4c2c1c, bytes.first(4));
        m.map(0x4c2c20, std::span<std::uint8_t>(window));
        m.map(0x4c2d70, bytes.subspan(4, 61));
        m.map(0x380000, bytes.subspan(65, 48));
        m.map(0x340000, bytes.subspan(113));
        for (unsigned i = 0; i < 3; ++i) m.w32(0x300008 + 4*i, 0x19000 + i*256, 0);
        m.w32(0x4c2a30, 91, 0);
        m.w32(0x4c2a3c, 0x300000, 0);
        m.w32(0x4c2a40, 0x300004, 0);
        m.w32(0x4b2600, c.enabled * 0x390000, 0);
        m.w32(0x4c2d74, c.old * 0x390004, 0);
        m.w32(0x4c2d88, 0x300060, 0);
        m.w32(0x4c2d90, 32, 0);
        m.w32(0x4c2d98, 4, 0);
        m.w32(0x4c2da4, 123, 0);
        m.w32(0x4c2da9, 1, 0);
        m.w32(0x4c2c1c, 77, 0);
        IO io(m, c);
        m.map(0x4b76b1, std::span<std::uint8_t>(music));
        m.w8(0x4b76b1, c.mission == 1 || c.mission == 6, 0);
        m.w8(0x4b76b3, c.volume, 0);
        Passage result;
        if (c.mission >= 6) {
            // Match the shortened RES.003 fixture in check-stream-start.py.
            for (unsigned i = 13; i <= 16; ++i) m.w32(0x300004 + 4*i, m.u32(0x300004, 0), 0);
            result = leader_music(m, &io, c.id);
        } else if (c.mission >= 3) {
            m.w32(0x4c2da4, c.id, 0);
            auto handler = [&](unsigned msg, unsigned wp, unsigned lp) {
                io.event(4);
                if (msg != 0x1500 || wp != 7 || lp != 123) m.w8(0x380004, 255, 0);
                if (c.mission == 5) m.w32(0x4c2da4, 0x80030001, 0);
                return Passage{c.mission == 4, 0};
            };
            result = music_message(m, &io, nullptr, handler, 0x1500, 7, 123);
        } else {
            result = c.mission ? mission_music(m, &io, nullptr, c.id) : start_stream(m, io, c.id, c.volume);
        }
        m.w32(0x38002c, result.value, 0);
        suite.report("stream startup " + std::to_string(++index), !result.unported && crc32(data) == c.crc);
    }
}

void timer_dispatch(Suite& suite, const Resources& resources) {
    struct Case {
        unsigned clock, paused, active, play, offset, chunk, used, total, fail, span, crc;
    };
    constexpr Case cases[] = {
#include "timer_dispatch_refs.inc"
    };
    struct IO final : TimerIO {
        Memory& m;
        const Case& c;
        IO(Memory& memory, const Case& test) : m(memory), c(test) {}
        void record(unsigned offset, std::initializer_list<unsigned> values) {
            for (const auto value : values) {
                m.w32(0x3e0000 + offset, value, 0);
                offset += 4;
            }
        }
        void sleep_ms(unsigned delay) override { record(0, {delay}); }
        unsigned play_cursor(unsigned sound) override {
            record(4, {sound});
            return c.play;
        }
        int lock(unsigned sound, unsigned offset, unsigned bytes, StreamLock& spans, unsigned flags) override {
            record(8, {sound, offset, bytes, flags});
            spans = {0x3e3000, c.span, 0x3e3018, bytes - c.span};
            return c.fail;
        }
        void read_file(unsigned file, unsigned dst, unsigned bytes) override {
            record(24, {file, dst, bytes});
            for (unsigned i = 0; i < bytes; ++i) m.w8(dst + i, 0xa7, 0);
        }
        void unlock(unsigned sound, const StreamLock& spans) override {
            record(36, {sound, spans.first, spans.first_size, spans.second, spans.second_size});
        }
        void post(unsigned window, unsigned message, unsigned wparam, unsigned lparam) override {
            record(56, {window, message, wparam, lparam, m.u32(0x4c2c31, 0)});
        }
    };
    unsigned index = 0;
    for (const auto& c : cases) {
        Memory m;
        std::vector<std::uint8_t> bytes(4 + 0x2b0 + 76 + 32);
        std::fill(bytes.end() - 32, bytes.end(), 0xcd);
        auto data = std::span<std::uint8_t>(bytes);
        m.map(0x4c29ec, data.first(4));
        m.map(0x4c2b00, data.subspan(4, 0x2b0));
        m.map(0x3e0000, data.subspan(4 + 0x2b0, 76));
        m.map(0x3e3000, data.last(32));
        m.w32(0x4c29ec, c.clock, 0);
        m.w32(0x4c2c14, c.paused, 0);
        m.w32(0x4c2b34, 1, 0);
        m.w32(0x4c2c20, 77, 0);
        m.w8(0x4c2c24, 1, 0);
        m.w32(0x4c2c2d, 0x800100be, 0);
        m.w32(0x4c2d60, 3, 0);
        m.w16(0x4c2d64, 257, 0);
        m.w32(0x4c2d66, 100, 0);
        m.w32(0x4c2d6a, 100, 0);
        m.w32(0x4c2d70, 91, 0);
        m.w32(0x4c2d74, c.active * 0x3e2000, 0);
        m.w32(0x4c2d8c, c.total, 0);
        m.w32(0x4c2d90, 32, 0);
        m.w32(0x4c2d94, c.chunk, 0);
        m.w32(0x4c2d98, c.offset, 0);
        m.w32(0x4c2d9c, c.used, 0);
        m.w32(0x4c2da4, 55, 0);
        m.w8(0x4c2da8, 128, 0);
        IO io(m, c);
        const auto result = timer_iteration(m, io, resources, {}, nullptr);
        suite.report("timer dispatch " + std::to_string(++index), !result.unported && crc32(bytes) == c.crc);
    }
}

void notice_timer(Suite& suite, const Resources& resources) {
    struct Screen final : NoticeScreen {
        unsigned calls = 0;
        void record(Memory& m, unsigned at, unsigned surface, unsigned layer) {
            m.w32(at, surface, 0);
            m.w32(at + 4, layer, 0);
            m.w32(at + 8, m.u32(0x4c2b34, 0), 0);
            m.w32(at + 12, ++calls, 0);
            m.w32(0x4c2dd0, calls, 0);
            // Force the caller to reload both inputs after erase.
            m.w8(0x4c2dae, m.u8(0x4c2dae, 0) ^ 1, 0);
            m.w32(0x4c2c04, m.u32(0x4c2c04, 0) + 1, 0);
        }
        void erase_layer(Memory& m, unsigned s, unsigned l) override { record(m, 0x4c2db0, s, l); }
        void draw(Memory& m, unsigned s, unsigned l) override { record(m, 0x4c2dc0, s, l); }
        void build_surfaces(Memory&) override { throw Unmapped{0x413ab4}; }
    };
    struct Case { unsigned gate, layer, clock, crc; };
    constexpr Case cases[] = {
#include "notice_timer_refs.inc"
    };
    for (const auto& c : cases) {
        Screen screen;
        std::vector<std::uint8_t> state(0x2b0 + 36), timer(4);
        Memory m;
        m.map(0x4c2b00, std::span<std::uint8_t>(state));
        m.map(0x4c29ec, std::span<std::uint8_t>(timer));
        m.w32(0x4c2c04, 123, 0);
        m.w8(0x4c2dae, c.layer, 0);
        m.w8(0x4c2c24, 1, 0);
        m.w32(0x4c2c2d, 0x800100be, 0);
        m.w32(0x4c2d60, 3, 0);
        m.w8(0x4c2d64, 1, 0);
        m.w8(0x4c2d65, 1, 0);
        m.w32(0x4c2d66, 100, 0);
        m.w32(0x4c2d6a, 50, 0);
        m.w32(0x4c29ec, c.clock, 0);
        if (c.gate) m.w32(c.gate, 256, 0);
        const auto result = tick_notice(m, resources, {}, &screen);
        suite.report("notice timer gate " + std::to_string(c.gate) + " layer " + std::to_string(c.layer) +
                     " clock " + std::to_string(c.clock), !result.unported && crc32(state) == c.crc);
    }
}

void notice_steps(Suite& suite, const Resources& resources) {
    struct Case {
        const char* label;
        std::uint32_t counter, mode, direction, frame, repeats, clock, deadline, result, message, crc;
    };
    constexpr Case cases[] = {
#include "notice_step_refs.inc"
    };
    for (const auto& c : cases) {
        std::vector<std::uint8_t> state(0x14a), timer(4);
        Memory m;
        m.map(0x4c2c24, std::span<std::uint8_t>(state));
        m.map(0x4c29ec, std::span<std::uint8_t>(timer));
        m.w8(0x4c2c24, c.counter, 0);
        m.w32(0x4c2c2d, 0x800100be, 0);
        m.w32(0x4c2c31, c.frame, 0);
        m.w32(0x4c2d58, c.repeats, 0);
        m.w32(0x4c2d60, 3, 0);
        m.w8(0x4c2d64, c.direction, 0);
        m.w8(0x4c2d65, c.mode, 0);
        m.w32(0x4c2d66, c.deadline, 0);
        m.w32(0x4c2d6a, 100, 0);
        m.w32(0x4c29ec, c.clock, 0);
        int calls = 0;
        bool valid = true;
        const auto result = advance_notice(m, resources, [&](auto eax, auto edx, auto ebx) {
            ++calls;
            valid = eax == c.message && !edx && !ebx && crc32(state) == c.crc;
            return Passage{};
        });
        suite.report(std::string("notice step: ") + c.label, valid && calls == (c.message != 0) &&
                     !result.unported && result.value == c.result && crc32(state) == c.crc);
    }
}

// Reference: checks/ww1/check-notice.py (captured 2026-12-12): the notice 0x413eb8 and the frame
// measurement 0x411954, with the three screen routines 0x413c40, 0x413ab4 and 0x413e30 stubbed (the stub
// logs its tag and registers, as the original's do under the QEMU probe). Per case the notice region
// 0x4c2b00..0x4c2db0 is patterned (0x5b + 7n + 0x3d k), the inputs are written, the notice is shown (or
// the mission-start sequence 0x41fc8d-0x41fca9 is run), and the CRC-32 of the region is compared.
// Regenerate the table with `python3 -I checks/ww1/check-notice.py --grid`.
void notice(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "RES.001")) {
        suite.out << "SKIP notice: no RES.001 in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    struct Call {
        std::uint32_t tag, surface, layer;
        bool operator==(const Call&) const = default;
    };
    struct Case {
        const char* label;
        bool mission;
        std::uint32_t id, first, last, repeat, mode, counter, windowed, layer, surface, clock, side;
        std::uint32_t crc;
        std::vector<Call> calls;
    };
    const std::vector<Case> cases = {
        {"mission side 0", true, 0x0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x1234, 0, 0xc57e8a0fU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 1", true, 0x0, 0, 0, 0, 0, 0, 0, 1, 0x4c2b28, 0x40, 1, 0x0b0c7e9fU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 2", true, 0x0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0xfffffff0, 2, 0x062125f9U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 3", true, 0x0, 0, 0, 0, 0, 0, 0, 1, 0x4c2b28, 0x0, 3, 0x1605a295U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 0, notice showing", true, 0x0, 0, 0, 0, 0, 1, 0, 0, 0x4c2b28, 0x99, 0, 0xc6e98eb1U,
         {{{0x413c40, 0x4c2b28, 0x1}, {0x413ab4, 0x0, 0x0}, {0x413e30, 0x4c2b28, 0x1}}}},
        {"mission side 2, windowed", true, 0x0, 0, 0, 0, 0, 1, 1, 1, 0x4c2b28, 0x99, 2, 0x49a8e6beU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 2, counter 2", true, 0x0, 0, 0, 0, 0, 2, 0, 0, 0x4c2b28, 0x99, 2, 0x9f1af2b5U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mission side 5 (index 0xbe)", true, 0x0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x7fffffff, 5, 0x157c478cU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"four frames, mode 1", false, 0x800100be, 0, 3, 4294967295, 1, 0, 0, 0, 0x4c2b28, 0x100, 0, 0x2f00bfa7U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"four frames, mode 2, first 1", false, 0x800100be, 1, 3, 5, 2, 0, 0, 1, 0x4c2b28, 0x100, 0, 0x4efe4a04U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"first == last, mode 1", false, 0x800100be, 2, 2, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0, 0xc8ccfdf8U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"first == last, mode 2", false, 0x800100bf, 3, 3, 1, 2, 0, 0, 0, 0x4c2b28, 0x100, 0, 0xf64592ffU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"mode 0, first != last", false, 0x800100be, 0, 3, 2, 0, 0, 0, 0, 0x4c2b28, 0x100, 0, 0x6bd0e99cU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"notice showing, layer 0", false, 0x800100be, 3, 0, 1, 2, 1, 0, 0, 0x4c2b28, 0x100, 0, 0x8de93407U,
         {{{0x413c40, 0x4c2b28, 0x1}, {0x413ab4, 0x0, 0x0}, {0x413e30, 0x4c2b28, 0x1}}}},
        {"notice showing, layer 1", false, 0x800100be, 3, 0, 1, 2, 1, 0, 1, 0x4c2b28, 0x100, 0, 0x6ffcc147U,
         {{{0x413c40, 0x4c2b28, 0x0}, {0x413ab4, 0x0, 0x0}, {0x413e30, 0x4c2b28, 0x0}}}},
        {"notice showing, windowed 2", false, 0x800100be, 3, 0, 1, 2, 1, 2, 1, 0x4c2b28, 0x100, 0, 0xcaeb3cadU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"frame past the count", false, 0x800100be, 4, 4, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0, 0x5578aa4bU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"frame past the count, count 1", false, 0x800100b9, 1, 1, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0, 0x66a1e906U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"negative frame", false, 0x800100be, 4294967294, 7, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0, 0xd4968738U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"entry without flag 0x1000", false, 0x800100b5, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0, 0xfd5dd64aU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"id 0", false, 0x0, 0, 0, 0, 0, 0, 0, 0, 0x4c2b28, 0x100, 0, 0xe7dec4f0U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"counter 3", false, 0x800100bf, 3, 0, 4294967295, 1, 3, 0, 0, 0x4c2b28, 0x100, 0, 0xde8022e2U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"counter 0x80", false, 0x800100b9, 0, 0, 0, 0, 128, 0, 0, 0x4c2b28, 0x100, 0, 0xa010dfe3U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"counter 0xff", false, 0x800100ba, 0, 0, 0, 0, 255, 0, 0, 0x4c2b28, 0x100, 0, 0x1c60287dU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"counter 0, windowed", false, 0x800100bb, 0, 0, 0, 0, 0, 1, 0, 0x4c2b28, 0x100, 0, 0x786fe2ecU,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"repeat 0", false, 0x800100bc, 0, 1, 0, 1, 0, 0, 0, 0x4c2b28, 0x100, 0, 0x6b6c77c3U,
         {{{0x413ab4, 0x0, 0x0}}}},
        {"surface 0", false, 0x800100bd, 0, 0, 2147483647, 0, 1, 0, 0, 0x0, 0x100, 0, 0x90851256U,
         {{{0x413c40, 0x0, 0x1}, {0x413ab4, 0x0, 0x0}, {0x413e30, 0x0, 0x1}}}},
    };
    struct Log final : NoticeScreen {
        std::vector<Call> calls;
        void erase_layer(Memory&, std::uint32_t surface, std::uint32_t layer) override {
            calls.push_back({0x413c40, surface, layer});
        }
        void build_surfaces(Memory&) override { calls.push_back({0x413ab4, 0, 0}); }
        void draw(Memory&, std::uint32_t surface, std::uint32_t layer) override {
            calls.push_back({0x413e30, surface, layer});
        }
    };
    Resources resources;
    resources.set(1, ResourceArchive(read_file(dir / "RES.001")));
    notice_steps(suite, resources);
    notice_timer(suite, resources);
    timer_dispatch(suite, resources);
    notice_layers(suite, resources);
    notice_surfaces(suite, resources);
    frame_cache(suite, resources);
    notice_sequence(suite, resources);
    std::vector<std::uint8_t> state(0x330);
    Memory memory;
    const std::uint32_t regions[][2] = {{0x4b3420, 0x40}, {0x4c29e0, 0x40}, {0x4c2b00, 0x2b0}};
    std::uint32_t at = 0;
    for (const auto& region : regions) {
        memory.map(region[0], std::span<std::uint8_t>(state).subspan(at, region[1]));
        at += region[1];
    }
    for (std::size_t n = 0; n < cases.size(); ++n) {
        const Case& c = cases[n];
        for (std::uint32_t k = 0; k < 0x2b0; ++k)
            state[0x80 + k] = static_cast<std::uint8_t>(0x5b + 7 * n + 0x3d * k);
        memory.w8(0x4c2c24, static_cast<std::uint8_t>(c.counter), 0);
        memory.w32(0x4c2bf4, c.windowed, 0);
        memory.w8(0x4c2dae, static_cast<std::uint8_t>(c.layer), 0);
        memory.w32(0x4c2c04, c.surface, 0);
        memory.w32(0x4c29ec, c.clock, 0);
        memory.w8(0x4b342e, static_cast<std::uint8_t>(c.side), 0);
        Log log;
        const Passage p = c.mission ? start_closing_notice(memory, resources, &log)
                                    : show_notice(memory, resources, c.id, c.first, c.last, c.repeat,
                                                  static_cast<std::uint8_t>(c.mode), &log);
        suite.report(std::string("notice: ") + c.label,
                     p.unported == 0 && log.calls == c.calls &&
                         crc32(std::span<const std::uint8_t>(state).subspan(0x80, 0x2b0)) == c.crc);
    }
}

// Reference: checks/ww1/check-ai-reset.py on LEVELS.DAT 11 (captured 2026-12-11): after the loader, queue
// entries appended (thing 0x123, +0x800, +0x1000, others; kinds 0xf and 3; the last two both matches),
// AI blocks 0, 3, 8, 9 and 0x4b99e0 patterned, P[k].+0x72 = 0xff; then 0x4578bc(0, 3, 8, 9),
// 0x4270d0(0x123), 0x47ad88(), then 0x41f64c's 0x41fba3-0x41fc88 with [0x4b2663] = 1 and P[k].+0x70
// naming things for players 1, 2, 5, 9, 12 (0x455f38). CRC-32 of the dumped regions before and after.
void ai_reset(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP ai reset: no SCENARIO/LEVELS.DAT in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    constexpr std::uint32_t kThing = 0x123;
    const std::uint32_t base = t.byte_4b3ae4;
    const std::pair<std::uint32_t, std::uint8_t> added[] = {{kThing, 0xf}, {kThing + 0x800, 0xf}, {kThing, 3},
                                                            {kThing + 1, 0xf}, {kThing + 0x1000, 0xf}, {0x7ff, 0xf},
                                                            {kThing, 0xf}, {kThing, 0xf}};
    std::vector<std::uint8_t> count(4), area(0x170), queue(t.block_5425b8.begin(), t.block_5425b8.end()),
        players(12 * 0x101);
    const std::uint32_t total = base + 8;
    for (int b = 0; b < 4; ++b) count[b] = static_cast<std::uint8_t>(total >> (8 * b));
    for (std::uint32_t k = 0; k < 8; ++k) {
        const std::uint32_t e = 9 * (base + 1 + k);
        const auto delay = static_cast<std::uint16_t>(0x40 + k);
        queue[e] = static_cast<std::uint8_t>(added[k].first);
        queue[e + 1] = static_cast<std::uint8_t>(added[k].first >> 8);
        queue[e + 3] = queue[e + 5] = static_cast<std::uint8_t>(delay);
        queue[e + 4] = queue[e + 6] = static_cast<std::uint8_t>(delay >> 8);
        queue[e + 7] = added[k].second;
        queue[e + 8] = 0x99;
    }
    const auto pattern = [](std::vector<std::uint8_t>& v, std::uint8_t first) {
        std::uint8_t b = first;
        for (auto& x : v) {
            x = b;
            b = static_cast<std::uint8_t>(b + 0x2b);
        }
    };
    pattern(area, 0x17);
    std::vector<std::uint16_t> live;
    for (std::uint32_t i = 1; i < 0x800; ++i)
        if (t.things[0x7c * i + 1]) live.push_back(static_cast<std::uint16_t>(i));
    if (live.empty()) live.push_back(1);  // (LEVELS.DAT 11 has things; keeps the index below defined)
    constexpr int kNamed[] = {1, 2, 5, 9, 12};
    std::vector<std::uint8_t> things(t.things.begin(), t.things.end()), released(0x400), switches{0, 0, 0, 1};
    for (int k = 0; k < 12; ++k) players[0x101 * k + 0x72] = std::array<std::uint8_t, 4>{0x5b, 0xf7, 0x08, 0xff}[k % 4];
    for (std::size_t n = 0; n < 5; ++n) {
        const std::uint16_t thing = live[(7 * n) % live.size()];
        players[0x101 * (kNamed[n] - 1) + 0x70] = static_cast<std::uint8_t>(thing);
        players[0x101 * (kNamed[n] - 1) + 0x71] = static_cast<std::uint8_t>(thing >> 8);
        for (int b = 0; b < 4; ++b) things[0x7c * thing + 0x14 + b] = static_cast<std::uint8_t>(0x5a5e9a5dU >> (8 * b));
    }
    for (std::size_t k = 0; k < released.size(); ++k) released[k] = static_cast<std::uint8_t>(0x11 * (1 + k / 4 % 15));
    constexpr std::uint32_t kBlocks[] = {0, 3, 8, 9};
    std::vector<std::vector<std::uint8_t>> blocks;
    for (const std::uint32_t k : kBlocks) {
        blocks.emplace_back(0x7628);
        pattern(blocks.back(), static_cast<std::uint8_t>(0x31 + k));
    }
    const auto state = [&] {
        std::vector<std::uint8_t> all(count);
        all.insert(all.end(), area.begin(), area.end());
        all.insert(all.end(), queue.begin(), queue.end());
        all.insert(all.end(), players.begin(), players.end());
        for (const auto& b : blocks) all.insert(all.end(), b.begin(), b.end());
        all.insert(all.end(), switches.begin(), switches.end());
        all.insert(all.end(), things.begin(), things.end());
        all.insert(all.end(), released.begin(), released.end());
        return all;
    };
    const bool setup = crc32(state()) == 0x282fccedU;
    Memory memory;
    memory.map(0x4b3ae4, std::span<std::uint8_t>(count));
    memory.map(0x4b99e0, std::span<std::uint8_t>(area));
    memory.map(0x5425b8, std::span<std::uint8_t>(queue));
    memory.map(0x544122, std::span<std::uint8_t>(players));
    for (std::size_t n = 0; n < 4; ++n) memory.map(0x580a80 + 0x7628 * kBlocks[n], std::span<std::uint8_t>(blocks[n]));
    memory.map(0x4b2660, std::span<std::uint8_t>(switches));
    memory.map(0x5044a0, std::span<std::uint8_t>(things));
    memory.map(0x57f1ec, std::span<std::uint8_t>(released));
    bool ported = true;
    for (const std::uint32_t k : kBlocks) ported = ported && reset_ai_block(memory, k).unported == 0;
    ported = ported && remove_release_events(memory, kThing).unported == 0 && clear_4b99e0(memory).unported == 0 &&
             release_flagged_players(memory, [](int, std::uint32_t) { return false; }).unported == 0;
    suite.report("ai reset: LEVELS.DAT 11, 0x4578bc, 0x4270d0, 0x47ad88, 0x41fba3-0x41fc88",
                 setup && ported && crc32(state()) == 0x94e7eb86U);
}

// Reference: checks/ww1/check-ai-predicates.py --grid (captured 2026-12-11): LEVELS.DAT 11 after the
// loader, fixed pokes into players, things 1..0x3f, units 1..0x3f, the action records and the mode
// globals, then the 14 read-only routines of 0x47a32c (0x478ed0 ... 0x479040) over a fixed argument
// grid, then 0x44aacc, 0x44b470 and 0x47a0bc (3840 calls); CRC-32 of their EAX values. The loader leaves DGROUP as in WW.EXE, the players
// zero but for the end marker, and the AI blocks zero.
void ai_predicates(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP ai predicates: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), players(0xf00),
        blocks(0x7628 * 14), things(t.things.begin(), t.things.end()), units(t.units.begin(), t.units.end()),
        houses(t.houses.begin(), t.houses.end());
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - 0x543f00));
    Memory memory;
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(units));
    memory.map(0x503f28, std::span<std::uint8_t>(houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(things));
    memory.map(0x543f00, std::span<std::uint8_t>(players));
    memory.map(0x580a80, std::span<std::uint8_t>(blocks));
    const auto P = [](std::uint32_t k) { return 0x544122 + 0x101 * (k - 1); };
    const auto A = [](std::uint32_t k, std::uint32_t i) { return 0x587b4b + 0x7628 * k + 11 * i; };
    for (std::uint32_t k = 1; k <= 12; ++k) {
        memory.w8(P(k), static_cast<std::uint8_t>(k % 5), 0);
        memory.w32(P(k) + 2, k * 137, 0);
        memory.w32(P(k) + 0x66, 0x1f838 * k, 0);
        memory.w32(P(k) + 0x6c, (k * 5) << 16, 0);
        memory.w8(P(k) + 0x72, k % 3 == 0 ? 4 : 8, 0);
        for (std::uint32_t f = 0x12; f < 0x18; ++f) memory.w8(P(k) + f, (k + f) % 3 == 0 ? 1 : 0, 0);
        for (std::uint32_t f = 0x1f; f < 0x66; ++f) memory.w8(P(k) + f, static_cast<std::uint8_t>((k * f) % 4), 0);
        for (std::uint32_t c = 0; c < 15; ++c) memory.w16(P(k) + 0x87 + 4 * c, static_cast<std::uint16_t>((k * 7 + c * 3) % 0x40), 0);
        for (std::uint32_t i = 0; i < 39; ++i) {
            memory.w8(A(k, i), static_cast<std::uint8_t>((k + i) % 2), 0);
            memory.w32(A(k, i) + 1, (k * i) % 7, 0);
            memory.w32(A(k, i) + 5, i % 3, 0);
            memory.w16(A(k, i) + 9, static_cast<std::uint16_t>(i % 4 == 0 ? (k * 3 + i) % 0x40 : 0), 0);
        }
    }
    constexpr std::uint8_t kTypes[] = {0x11, 0x1d, 0x22, 0x33, 5}, kStates[] = {0, 1, 2, 3, 0x19, 0x1c, 0x6d, 0x72};
    constexpr std::uint32_t kBits[] = {0x1f, 0x3f, 0x1e}, kOrders[] = {0, 7, 0x28, 0x13, 5};
    for (std::uint32_t n = 1; n < 0x40; ++n) {
        const std::uint32_t T = 0x5044a0 + 0x7c * n, U = 0x4ea7a0 + 0x78 * n;
        memory.w8(T, kTypes[n % 5], 0);
        memory.w16(T + 2, static_cast<std::uint16_t>(n), 0);
        memory.w8(T + 0x10, n % 3 ? 0x80 : 0, 0);
        memory.w8(T + 0x18, static_cast<std::uint8_t>(n % 13), 0);
        memory.w16(T + 0x41, static_cast<std::uint16_t>(n + 5 < 0x40 ? n + 5 : 0), 0);
        memory.w8(U + 0x15, kStates[n % 8], 0);
        memory.w32(U + 0x23, kBits[n % 3], 0);
        memory.w8(U + 0x26, n % 4 == 0 ? 2 : 0, 0);
        memory.w32(U + 0x61, kOrders[n % 5], 0);
    }
    memory.w32(0x4b66ec, 0, 0);
    memory.w32(0x4b66e8, 1, 0);
    memory.w8(0x4b342e, 0, 0);
    std::vector<std::uint8_t> results;
    bool ported = true;
    const auto put = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int b = 0; b < 4; ++b) results.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
    };
    for (std::uint32_t a = 0; a < 2; ++a)
        for (std::uint32_t b = 0; b < 9; ++b)
            for (std::uint32_t side = 0; side < 5; ++side)
                for (std::int32_t c1 = -1; c1 < 13; ++c1) put(action_cost(memory, a, b, side, static_cast<std::uint32_t>(c1)));
    for (std::uint32_t k = 1; k <= 12; ++k) {
        for (std::uint32_t ty = 0; ty < 0x40; ty += 3) put(type_requirements(memory, P(k) - 0x2a, ty, 0));
        for (std::uint32_t ty = 0; ty < 0x40; ty += 5) put(type_blocked(memory, k, ty));
    }
    for (std::uint32_t n = 1; n < 0x40; ++n) {
        put(thing_engaged(memory, n));
        put(free_worker(memory, n));
        put(special_ready(memory, n, P(1) - 0x2a));
        put(special_ready(memory, n, P(6) - 0x2a));
    }
    for (std::uint32_t k = 1; k <= 12; ++k) {
        put(count_free_workers(memory, k));
        put(count_unengaged(memory, k));
        put(pending_cost(memory, k));
        put(special_unit(memory, k, 0));
        put(special_unit(memory, k, 5));
        for (std::uint32_t c = 0; c < 15; ++c) put(first_off_map(memory, k, c));
        for (std::uint32_t j = 0; j < 41; ++j) {
            put(action_done(memory, j, k));
            if (j < 39) put(action_depth(memory, j, k));
            if (j < 40) put(action_score(memory, j, k));
        }
    }
    constexpr std::uint32_t kSubtypes[] = {0xd, 0xe, 0x17, 0x18, 0x22, 0x2b, 0x2c};
    for (std::uint32_t k = 1; k <= 12; ++k) {  // the group pick (2.1k5c); 0x47a0bc writes, so last
        for (std::uint32_t c = 0; c < 6; ++c) put(build_blocked(memory, k, c, kSubtypes[(k + c) % 7]));
        for (std::uint32_t cat = 0; cat < 7; ++cat) put(house_of_category(memory, cat, k));
        for (std::uint32_t c = 0; c < 6; ++c) put(pick_worker(memory, k, c));
    }
    suite.report("ai predicates: LEVELS.DAT 11, 0x478ed0 ... 0x479040, 0x47a0bc, 0x44b470, 0x44aacc over 3840 calls",
                 ported && results.size() == 4 * 3840 && crc32(results) == 0x1401d51aU);
}

// Reference: checks/ww1/check-ai-site.py --grid (captured 2026-12-11): LEVELS.DAT 11 after the loader, no
// pokes; 0x44c208 and 0x423520 on every house, 0x4796e8 over 8x8 windows around the first three units
// of players 1..8 (s 0, 1, 2), 0x479a0c for the first eight with s 0, 1, 4 (280 calls, 23 sites).
// CRC-32 of the results (AL for 0x4796e8 / 0x44c208, the block's words for 0x479a0c) and of the build
// records G of the 14 blocks after.
// The region connectivity test (TASKS 2.1k5c): LEVELS.DAT 11's region maps from ww1::build_region_maps,
// then the grid of checks/ww1/check-region-link.py --grid: 0x4804f4 for every label pair up to
// min(N + 1, 24), 0x47faa8 / 0x47fb14 at every 7th cell, and 0x48198c between cells (7i, 5j) and
// (5i + 3, 7j + 2); CRC-32 of the results, against WW.EXE's under the QEMU probe.
void region_link(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP region link: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), regions(0x612490 - 0x5e1dd0);
    Memory memory;
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5e1dd0, std::span<std::uint8_t>(regions));
    std::uint8_t merge_list[4] = {};
    memory.map(0x4ba48c, std::span<std::uint8_t>(merge_list));
    bool ported = build_region_maps(memory).unported == 0;
    std::vector<std::uint8_t> out;
    std::uint32_t calls = 0;
    const auto take = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
        ++calls;
    };
    const std::uint32_t top = std::min<std::uint32_t>(regions[0x61248c - 0x5e1dd0] + 1u, 24);
    for (std::uint32_t a = 0; a <= top; ++a)
        for (std::uint32_t b = 0; b <= top; ++b)
            take(regions_linked(memory, static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b)));
    for (std::uint32_t c = 0; c < 0x9000; c += 7) {
        const std::uint32_t p = c % 0xc0 | (c / 0xc0) << 16;
        take(span_start_label(memory, p));
        take(span_end_label(memory, p));
    }
    for (std::int32_t i = 0; i < 24; i += 3)
        for (std::int32_t j = 0; j < 24; j += 3)
            for (std::int32_t di = 0; di < 3; ++di)
                take(cells_connected(memory, 7 * (i + di), 5 * j, 5 * (i + di) + 3, 7 * j + 2));
    suite.report("region link: LEVELS.DAT 11, 0x4804f4, 0x47faa8, 0x47fb14 and 0x48198c over " +
                     std::to_string(calls) + " calls",
                 ported && calls == 10826 && crc32(out) == 0x811d36efU);
}

// The straight-line walk cost (TASKS 2.1k5c): LEVELS.DAT 11 as loaded, then the grid of
// checks/ww1/check-walk-cost.py --grid: 0x424e94 at every 3rd cell, then for movers -1, 0, the first unit of
// each U.+0x1d class and the first two cars, 0x47d4e8 from (8i + 4, 8j + 4), i, j < 24 in steps of 5,
// to its eight neighbours and (+1, +2), (+2, +1), (+3, +5), and 0x4820a8 from there to (+6, -3) and to
// itself; CRC-32 of the results, against WW.EXE's.
// checks/ww1/check-visibility-reference.py check_detour_queue, through
// the first dequeue and replacement of the waiting unit's goal.
enum class RouteCase { edge, competing, successive, shared_component, distinct_components, changed_goal, tied_goal, enclosed, sealed, limit, fixed, invalid_goal, repeated, closed_left, closed_right };

void route_requests(Suite& suite, RouteCase fixture, unsigned edge_row = 0) {
    const bool edge = fixture == RouteCase::edge;
    const bool tie = fixture == RouteCase::tied_goal;
    const bool changed = tie || fixture == RouteCase::changed_goal;
    const bool shared = fixture == RouteCase::shared_component;
    const bool labeled = shared || fixture == RouteCase::distinct_components;
    const bool successive = labeled || fixture == RouteCase::successive;
    const bool repeated = fixture == RouteCase::repeated;
    const bool invalid = fixture == RouteCase::invalid_goal;
    const bool fixed = repeated || invalid || fixture == RouteCase::fixed;
    const bool limit = fixture == RouteCase::limit;
    const bool sealed = limit || fixture == RouteCase::sealed;
    const bool enclosed = fixed || sealed || fixture == RouteCase::enclosed;
    const bool closed = fixture == RouteCase::closed_left || fixture == RouteCase::closed_right;
    const bool single = edge || changed || successive || enclosed || closed;
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP route requests: no WW.EXE\n";
        return;
    }
    Memory m;
    Heap heap(m);
    std::vector<std::uint8_t> bytes(0x6124a1 - 0x4b2500);
    auto maps = std::span(bytes).subspan(kPassMaps - 0x4b2500, kPassMapsSize);
    const auto initialized = exe->bytes(0x4b2500, 0x8700);
    std::copy(initialized.begin(), initialized.end(), bytes.begin());
    m.map(0x4b2500, std::span(bytes));
    m.map(0x4b193c, exe->bytes(0x4b193c, 0x14));
    const auto unit = [](unsigned id) { return 0x4ea7a0 + 120 * id; };
    const auto submit = [&](unsigned id, unsigned x) {
        const unsigned row = (edge ? edge_row : 10 * id) << 16;
        m.w32(unit(id) + 84, row | x, 0);
        const auto result = unit_route(m, heap, id, row | 64, row | x);
        return !result.unported && !result.value && m.u32(unit(id) + 35, 0) == 0x200000;
    };
    const auto check = [&](unsigned node, unsigned id, unsigned x, unsigned priority) {
        return node && m.u16(node, 0) == id && m.u32(node + 2, 0) == 64 &&
               m.u32(node + 6, 0) == 10 * id && m.u32(node + 10, 0) == x &&
               m.u32(node + 14, 0) == 10 * id && !m.u32(node + 18, 0) &&
               m.u32(node + 22, 0) == priority;
    };
    m.w8(0x4b342c, 1, 0);
    m.w16(0x4b26d0, 1, 0);
    m.w32(0x4b3ae4, 0, 0);
    bool ok = true;
    const auto margin = single ? 3u : 2u;
    for (unsigned id = 1; id <= (single ? 1u : 3u); ++id) {
        const unsigned t = 0x5044a0 + 124 * id, u = unit(id), y = edge ? edge_row : 10 * id;
        m.w8(t + 1, 2, 0);
        m.w16(t + 2, id, 0);
        m.w32(t + 4, (y << 16) | 64, 0);
        m.w8(t + 9, 3, 0);
        m.w8(t + 16, 2, 0);
        m.w8(t + 24, 1, 0);
        m.w16(u, id, 0);
        m.w8(u + 20, 2, 0);
        m.w8(u + 21, single || id != 1, 0);
        m.w8(u + 28, 4, 0);
        m.w8(u + 30, 3, 0);
        if (limit) {
            for (unsigned row = 0; row < 192; ++row) {
                for (unsigned col = 0; col < 192; ++col) {
                    const bool wall = row >= 4 && row <= 170 && col >= 67 && col <= 175 &&
                                      (row == 4 || row == 170 || col == 67 || col == 175);
                    m.w16(0x4f1f28 + 2 * (192 * row + col), wall ? 0xe000 : 0x800, 0);
                }
            }
        }
        for (unsigned row = y < margin ? 0 : y - margin; row <= y + margin && row < 192; ++row) {
            for (unsigned col = 61; col <= 69; ++col) {
                const auto cell = 0x4f1f28 + 2 * (192 * row + col);
                const auto center = sealed ? 68u : 64u;
                const bool ring = enclosed && row >= 9 && row <= 11 && col >= center - 1 && col <= center + 1 &&
                                  (row != 10 || col != center);
                const bool wall = !sealed && row == y && (col == 65 || (successive && col == 67));
                const bool rim = edge && col == 66 && (row == y || row == 0 || row == 191);
                if (!limit) m.w16(cell, ring || wall || rim ? 0xe000 : 0x800, 0);
                ok &= !refresh_cell(m, maps, col, row).unported;
            }
        }
        m.w16(0x4f1f28 + 2 * (192 * y + 64), 0x800 | id, 0);
    }
    if (closed) {
        const unsigned row = fixture == RouteCase::closed_left ? 9 : 11;
        for (unsigned y = row - 1; y <= row + 1; ++y) {
            for (unsigned x = 64; x <= 66; ++x) {
                if (x == 65 && y == row) continue;
                m.w16(0x4f1f28 + 2 * (192 * y + x), x == 64 && y == 10 ? 0xe001 : 0xe000, 0);
                ok &= !refresh_cell(m, maps, x, y).unported;
            }
        }
        const auto u = unit(1);
        constexpr unsigned t = 0x5044a0 + 124;
        m.w8(t + 16, 0, 0);
        m.w16(u + 2, 9, 0);
        m.w32(u + 35, 0x1000, 0);
        m.w8(u + 40, 1, 0);
        m.w32(u + 84, 0xa0043, 0);
        const auto request = unit_route(m, heap, 1, 0xa0040, 0xa0043);
        ok &= !request.unported && !request.value && m.u32(u + 35, 0) == 0x201000;
        const auto step = consume_route(m, heap, maps);
        suite.report("closed turn at row " + std::to_string(row) + " cancels pursuit and frees both chains",
                     ok && !step.unported && m.u32(0x612490, 0) == 1 && m.u8(0x6124a0, 0) == 1 &&
                     !m.u16(u + 2, 0) && !m.u32(u + 4, 0) && !m.u32(u + 8, 0) &&
                     !m.u8(u + 21, 0) && !m.u32(u + 35, 0) && m.u32(t + 16, 0) == 0x80000 &&
                     !m.u32(0x5e1dc0, 0) && !heap.live_blocks());
        return;
    }
    if (edge) {
        ok &= submit(1, 67);
        const auto step = consume_route(m, heap, maps);
        const auto head = m.u32(unit(1) + 4, 0), tail = m.u32(unit(1) + 8, 0);
        const auto turn_row = edge_row < 2 ? edge_row + 1 : edge_row - 1;
        ok &= !step.unported && m.u32(0x612490, 0) == 3 && head && tail && head != tail &&
              m.u32(head, 0) == ((turn_row << 16) | 66) && !m.u32(head + 4, 0) &&
              m.u32(head + 8, 0) == tail && m.u32(tail, 0) == ((edge_row << 16) | 67) &&
              !m.u32(tail + 4, 0) && !m.u32(tail + 8, 0) && heap.live_blocks() == 2;
        replace_route(m, heap, unit(1), 0);
        suite.report("detour at map row " + std::to_string(edge_row), ok && !heap.live_blocks());
        return;
    }
    if (enclosed) {
        const unsigned u = unit(1), t = 0x5044a0 + 124;
        m.w16(u + 2, 9, 0);
        m.w32(u + 35, 0x1000, 0);
        m.w8(u + 40, 1, 0);
        const auto destination = sealed ? 0xa0044u : 0xa0042u;
        m.w32(u + 84, destination, 0);
        if (fixed) {
            m.w16(0x5044a0 + 124 * 2, 0x501, 0);
            m.w16(0x4f1f28 + 2 * 1985, 0xe002, 0);
            m.w32(u + 84, invalid ? 0xa00c0 : 0xa0044, 0);
            m.w32(u + 97, repeated ? 11 : 7, 0);
            m.w32(u + 101, 123, 0);
        }
        const auto request = unit_route(m, heap, 1, 0xa0040, destination);
        suite.report(fixed ? "fixed obstacle queues pursuit" : limit ? "search limit queues pursuit" : sealed ? "sealed destination queues pursuit" : "enclosed mover queues pursuit",
                     ok && !request.unported && !request.value &&
                     m.u32(0x5e1dc0, 0) && m.u32(u + 35, 0) == 0x201000 && m.u32(t + 16, 0) == 2);
        const auto consumed = consume_route(m, heap, maps);
        if (consumed.unported) suite.out << "  enclosed stop " << std::hex << consumed.unported << std::dec << '\n';
        if (fixed) {
            suite.report(repeated ? "order 11 preserves displaced order" :
                         invalid ? "fixed obstacle saves invalid goal sentinel" : "fixed obstacle saves pursuit",
                         !consumed.unported && m.u8(0x6124a0, 0) == 2 && !m.u32(0x5e1dc0, 0) &&
                         !m.u32(u + 4, 0) && !m.u32(u + 8, 0) && !heap.live_blocks() &&
                         m.u16(u + 2, 0) == 9 && m.u8(u + 21, 0) == 1 && m.u8(u + 40, 0) == 1 &&
                         m.u32(u + 35, 0) == 0x1000 && m.u32(t + 16, 0) == 2 &&
                         m.u32(u + 84, 0) == destination && m.u32(u + 97, 0) == 11 &&
                         m.u32(u + 101, 0) == 1985 && m.u8(u + 105, 0) == (repeated ? 0 : 1) &&
                         m.u16(u + 106, 0) == (repeated ? 0 : 9) && m.u32(u + 108, 0) == (repeated ? 0u : 7u) &&
                         m.u32(u + 112, 0) == (repeated ? 0u : 123u) &&
                         m.u32(u + 116, 0) == (repeated ? 0u : invalid ? 0xc03fu : 1988u));
            return;
        }
        if (sealed) {
            const auto head = m.u32(u + 4, 0);
            suite.report(limit ? "search limit retries at last open cell" : "sealed destination shortens route after two searches", !consumed.unported &&
                         m.u32(0x612490, 0) == (limit ? 513u : 52u) && m.u8(0x6124a0, 0) == (limit ? 1 : 3) &&
                         m.u16(u + 2, 0) == 9 && m.u8(u + 21, 0) == 1 && m.u32(u + 35, 0) == 0x1000 &&
                         m.u32(t + 16, 0) == 2 && !m.u32(0x5e1dc0, 0) && head && head == m.u32(u + 8, 0) &&
                         m.u32(head, 0) == 0xa0042 && !m.u32(head + 4, 0) && !m.u32(head + 8, 0) &&
                         heap.live_blocks() == (limit ? 2u : 1u));
            replace_route(m, heap, u, 0);
            return;
        }
        suite.report("enclosed mover cancels pursuit and releases search", !consumed.unported &&
                     !m.u32(0x5e1dc0, 0) && !m.u32(u + 4, 0) && !m.u32(u + 8, 0) &&
                     !m.u16(u + 2, 0) && !m.u8(u + 21, 0) && !m.u8(u + 40, 0) &&
                     !m.u32(u + 35, 0) && m.u32(t + 16, 0) == 0x80000 && m.u16(t + 8, 0) == 0x300 &&
                     m.u8(0x6124a0, 0) == 1 && !heap.live_blocks());
        return;
    }
    if (changed) {
        const unsigned u = unit(1), t = 0x5044a0 + 124;
        const unsigned goal = tie ? 66 : 68;
        ok &= submit(1, goal);
        const auto block = [&](unsigned x, unsigned y) {
            m.w16(0x4f1f28 + 2 * (192 * y + x), 0xe000, 0);
            ok &= !refresh_cell(m, maps, x, y).unported;
        };
        if (tie) {
            for (unsigned y = 8; y <= 12; ++y)
                for (unsigned x = 64; x <= 68; ++x)
                    if (y != 10 || (x != 64 && x != 68)) block(x, y);
        } else block(goal, 10);
        const auto step = consume_route(m, heap, maps);
        if (step.unported) suite.out << "  queued goal stop " << std::hex << step.unported << std::dec << '\n';
        const auto head = m.u32(u + 4, 0), tail = m.u32(u + 8, 0);
        ok &= !step.unported && !m.u32(0x5e1dc0, 0) && !m.u32(u + 35, 0) &&
              m.u32(u + 84, 0) == (0xa0000 | goal) && m.u32(0x57f1a4, 0) == (tie ? 200u : 100u);
        if (tie) {
            suite.report("queued destination rejects equal distance", ok && !head && !tail &&
                         !m.u32(0x612498, 0) && m.u32(t + 16, 0) == 0x80000 && !heap.live_blocks());
        } else {
            suite.report("queued destination accepts closer cell", ok && m.u32(0x612498, 0) == 0xa0043 &&
                         m.u32(t + 16, 0) == 2 && head && tail && head != tail &&
                         m.u32(head, 0) == 0x90041 && !m.u32(head + 4, 0) && m.u32(head + 8, 0) == tail &&
                         m.u32(tail, 0) == 0xa0043 && !m.u32(tail + 4, 0) && !m.u32(tail + 8, 0) &&
                         heap.live_blocks() == 2);
            replace_route(m, heap, u, 0);
            suite.report("queued destination releases search allocations", !heap.live_blocks());
        }
        return;
    }
    if (successive) {
        if (labeled) {
            m.w32(0x5e1dd0 + 4 * (192 * 10 + 65), 1, 0);
            m.w32(0x5e1dd0 + 4 * (192 * 10 + 67), shared ? 1 : 2, 0);
        }
        ok &= submit(1, 68);
        RouteTrace trace;
        const auto step = consume_route(m, heap, maps, &trace);
        if (step.unported) suite.out << "  merge stop " << std::hex << step.unported << std::dec << '\n';
        const std::vector<std::array<unsigned, 2>> chain{{0xa0040, 0}, {0x90043, 341}, {0xa0044, 482}};
        if (labeled) {
            const std::vector<std::array<unsigned, 2>> exits{
                {0xa0042, shared ? 0xa0044u : 0xa0042u}, {0xa0044, 0xa0044}};
            suite.report(shared ? "same component exits" : "distinct component exits",
                         trace.component_exits == exits);
            suite.report(shared ? "same component search count" : "distinct component search count",
                         m.u32(0x612490, 0) == (shared ? 12u : 4u));
        }
        suite.report(shared ? "same component retains only left chain" : "successive obstacles merge both chains",
                     ok && !step.unported && trace.merged[0] == chain &&
                     (shared ? trace.merged[1].empty() : trace.merged[1] == chain));
        const auto head = m.u32(unit(1) + 4, 0), tail = m.u32(unit(1) + 8, 0);
        suite.report("successive obstacles install two waypoints",
                     head && tail && head != tail && m.u32(head, 0) == 0x90043 &&
                     !m.u32(head + 4, 0) && m.u32(head + 8, 0) == tail &&
                     m.u32(tail, 0) == 0xa0044 && !m.u32(tail + 4, 0) && !m.u32(tail + 8, 0));
        replace_route(m, heap, unit(1), 0);
        suite.report("successive obstacles release search nodes and pairs", !heap.live_blocks());
        return;
    }
    for (unsigned id = 1; id <= 3; ++id) ok &= submit(id, 66);
    const auto second = m.u32(0x5e1dc0, 0);
    const auto third = second ? m.u32(second + 26, 0) : 0;
    const auto first = third ? m.u32(third + 26, 0) : 0;
    ok = ok && check(second, 2, 66, 262) && check(third, 3, 66, 262) &&
         check(first, 1, 66, 7) && !m.u32(first + 26, 0);
    suite.report("route request priority and stable ties", ok);
    if (!ok) return;
    const auto step = consume_route(m, heap, maps);
    if (step.unported) suite.out << "  route stop " << std::hex << step.unported << std::dec << '\n';
    ok = !step.unported && m.u32(0x5e1dc0, 0) == third && check(third, 3, 66, 312) &&
         check(first, 1, 66, 57) && !m.u32(unit(2) + 35, 0) && m.u16(0x57f1ac, 0) == 2;
    suite.report("route dequeue and aging", ok);
    const auto blocks = heap.live_blocks();
    suite.report("route update preserves waiting record", submit(3, 67) &&
                 m.u32(0x5e1dc0, 0) == third && check(third, 3, 67, 312) &&
                 m.u32(third + 26, 0) == first && check(first, 1, 66, 57) && heap.live_blocks() == blocks);
    const auto installed = [&](unsigned id, unsigned goal) {
        const auto tail = m.u32(unit(id) + 8, 0);
        return tail && m.u32(tail, 0) == ((10 * id) << 16 | goal) &&
               !m.u32(tail + 8, 0) && !m.u32(unit(id) + 35, 0);
    };
    if (!ok) return;
    ok = installed(2, 66) && !m.u32(unit(1) + 8, 0) && !m.u32(unit(3) + 8, 0);
    const auto update = consume_route(m, heap, maps);
    ok = ok && !update.unported && m.u32(0x5e1dc0, 0) == first && check(first, 1, 66, 107) &&
         !m.u32(unit(1) + 8, 0) && installed(2, 66) && installed(3, 67);
    suite.report("route installs one solution per dequeue", ok);
    if (!ok) return;
    const auto last = consume_route(m, heap, maps);
    suite.report("route final idle request", !last.unported && !m.u32(0x5e1dc0, 0) &&
                 installed(1, 66) && installed(2, 66) && installed(3, 67));
    for (unsigned id = 1; id <= 3; ++id) replace_route(m, heap, unit(id), 0);
    suite.report("route search releases temporary chains", !heap.live_blocks());

    // check-visibility-reference.py check_prepend. Verify both the list and
    // the number of surviving allocations after each 0x42dacc call.
    const auto prepend = [&](std::initializer_list<unsigned> incoming, std::initializer_list<unsigned> expected) {
        unsigned head = 0;
        for (auto it = incoming.end(); it != incoming.begin();) {
            const auto point = calloc_41056c(m, heap, 12);
            if (point.unported || !point.value) return false;
            m.w32(point.value, (10u << 16) | *--it, 0);
            m.w32(point.value + 8, head, 0);
            head = point.value;
        }
        install_route(m, heap, unit(1), head, 0x42dacc);
        auto next = m.u32(unit(1) + 4, 0);
        unsigned tail = 0;
        for (auto x : expected) {
            if (!next || m.u32(next, 0) != ((10u << 16) | x)) return false;
            tail = next;
            next = m.u32(next + 8, 0);
        }
        return !next && tail == m.u32(unit(1) + 8, 0) && heap.live_blocks() == expected.size();
    };
    suite.report("waypoint prepend, duplicates, shared head and retained suffix",
                 prepend({66,67}, {66,67}) && prepend({66,68}, {66,67}) &&
                 prepend({67,69}, {66,67}) && prepend({64,67}, {66,67}) &&
                 prepend({64,66}, {64,66,67}) && prepend({62,63}, {62,63,64,66,67}) &&
                 prepend({}, {62,63,64,66,67}));
    replace_route(m, heap, unit(1), 0);
}

void walk_costs(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP walk cost: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end());
    dgroup[0x4b3ae4 - 0x4b2600] = t.byte_4b3ae4;
    Memory memory;
    memory.map(0x4b1940, exe->bytes(0x4b1940, 0x10));
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    std::vector<std::uint8_t> out;
    std::uint32_t calls = 0;
    bool ported = true;
    const auto take = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
        ++calls;
    };
    const auto pack = [](std::int32_t x, std::int32_t y) {
        return (static_cast<std::uint32_t>(x) & 0xffff) | (static_cast<std::uint32_t>(y) & 0xffff) << 16;
    };
    for (std::uint32_t c = 0; c < 0x9000; c += 3)
        take(middle_ground(memory, static_cast<std::uint16_t>(c % 0xc0), static_cast<std::uint16_t>(c / 0xc0)));
    std::vector<std::uint32_t> movers{0xffffffffu, 0}, cars;
    std::vector<bool> classes(0x100);
    for (std::uint32_t i = 1; i < 0x800; ++i) {  // the first unit of each movement class U.+0x1d
        if (t.things[0x7c * i + 1] == 2) {
            const std::uint32_t unit = t.things[0x7c * i + 2] | t.things[0x7c * i + 3] << 8;
            const std::uint8_t move = t.units[0x78 * unit + 0x1d];
            if (!classes[move]) {
                classes[move] = true;
                movers.push_back(i);
            }
        }
        if (t.things[0x7c * i + 1] == 3 && cars.size() < 2) cars.push_back(i);
    }
    movers.insert(movers.end(), cars.begin(), cars.end());
    constexpr std::int32_t kAround[11][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1},
                                             {-1, 0}, {-1, -1}, {1, 2},  {2, 1}, {3, 5}};
    for (const std::uint32_t m : movers)
        for (std::int32_t i = 0; i < 24; i += 5)
            for (std::int32_t j = 0; j < 24; j += 5) {
                const std::int32_t x = 8 * i + 4, y = 8 * j + 4;
                for (const auto& d : kAround) take(step_cost(memory, pack(x, y), pack(x + d[0], y + d[1]), m));
                take(walk_cost(memory, m, pack(x, y), pack(x + 6, y - 3)));
                take(walk_cost(memory, m, pack(x, y), pack(x, y)));
            }
    suite.report("walk cost: LEVELS.DAT 11, 0x424e94, 0x47d4e8 and 0x4820a8 over " + std::to_string(calls) + " calls",
                 ported && calls == 13913 && crc32(out) == 0x91091382U);
}

// The reachable-house choice (TASKS 2.1k5c): LEVELS.DAT 11 with the port's region maps and each
// owner's houses linked in index order (P.+0x7f, T.+0x3d), then the grid of checks/ww1/check-ai-house.py
// --grid: 0x44b4ec from 3 cells left of each house of owners 1..8 for categories 0..6 (force 0), then
// for k 1..8, categories 0..6 and (24i + 11, 24j + 7), i, j < 8 in steps of 3 (force (i + j) & 1);
// CRC-32 of the EAX values, against WW.EXE's.
void ai_house(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP ai house: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), players(0xf00),
        regions(0x612490 - 0x5e1dd0);
    dgroup[0x4b3ae4 - 0x4b2600] = t.byte_4b3ae4;
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - 0x543f00));
    std::uint8_t merge_list[4] = {};
    Memory memory;
    memory.map(0x4b1940, exe->bytes(0x4b1940, 0x10));
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4ba48c, std::span<std::uint8_t>(merge_list));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x543f00, std::span<std::uint8_t>(players));
    memory.map(0x5e1dd0, std::span<std::uint8_t>(regions));
    bool ported = build_region_maps(memory).unported == 0;
    const auto owner = [&](std::uint32_t i) { return t.things[0x7c * i + 0x18]; };
    std::vector<std::uint32_t> houses;
    for (std::uint32_t i = 1; i < 0x800; ++i)
        if (t.things[0x7c * i + 1] == 1) houses.push_back(i);
    for (std::uint32_t k = 1; k <= 13; ++k) {  // checks/ww1/check-ai-house.py link_lists
        std::uint32_t first = 0, previous = 0;
        for (const std::uint32_t h : houses) {
            if (owner(h) != k) continue;
            if (previous == 0) first = h;
            else memory.w16(0x5044a0 + 0x7c * previous + 0x3d, static_cast<std::uint16_t>(h), 0);
            previous = h;
        }
        if (previous != 0) memory.w16(0x5044a0 + 0x7c * previous + 0x3d, 0, 0);
        memory.w16(0x5441a1 + 0x101 * (k - 1), static_cast<std::uint16_t>(first), 0);
    }
    std::vector<std::uint8_t> out;
    std::uint32_t calls = 0;
    const auto take = [&](const Passage& p) {
        ported = ported && p.unported == 0;
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
        ++calls;
    };
    for (const std::uint32_t h : houses) {
        if (owner(h) < 1 || owner(h) > 8) continue;
        const auto x = static_cast<std::uint16_t>(t.things[0x7c * h + 4] | t.things[0x7c * h + 5] << 8);
        const auto y = static_cast<std::uint16_t>(t.things[0x7c * h + 6] | t.things[0x7c * h + 7] << 8);
        for (std::uint16_t cat = 0; cat < 7; ++cat)
            take(reachable_house(memory, cat, static_cast<std::uint16_t>(x - 3), y, owner(h), 0));
    }
    for (std::uint8_t k = 1; k <= 8; ++k)
        for (std::uint16_t cat = 0; cat < 7; ++cat)
            for (std::uint32_t i = 0; i < 8; i += 3)
                for (std::uint32_t j = 0; j < 8; j += 3)
                    take(reachable_house(memory, cat, static_cast<std::uint16_t>(24 * i + 11),
                                         static_cast<std::uint16_t>(24 * j + 7), k, (i + j) & 1));
    suite.report("ai house: LEVELS.DAT 11, 0x44b4ec over " + std::to_string(calls) + " calls",
                 ported && calls == 714 && crc32(out) == 0x571dc6a0U);
}

// The action evaluator (TASKS 2.1k5d): checks/ww1/check-ai-evaluate.py --grid over LEVELS.DAT 11 after
// 0x415f1c, with the house lists and class lists linked and the players' counts set.
// The state of checks/ww1/check-ai-evaluate.py --grid (also the base of check-ai-setup.py --grid), handed to
// `body(memory, maps, blocks, things, units, ported)`.
std::array<std::uint8_t, 0x1a5e> tail{};  // the queue and player area as the last body left them
std::vector<std::uint8_t> tail_players;

template <typename Body>
void with_evaluate_grid(Suite& suite, const char* name, Body body, int level = 11) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP " << name << ": no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), level, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), players(0xf00), maps(0x4800),
        blocks(0x5e1dd0 - 0x580a80), regions(0x61a200 - 0x5e1dd0);
    dgroup[0x4b3ae4 - 0x4b2600] = t.byte_4b3ae4;
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - 0x543f00));
    std::uint8_t merge_list[4] = {};
    Memory memory;
    memory.map(0x4b1940, exe->bytes(0x4b1940, 0x10));
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4ba48c, std::span<std::uint8_t>(merge_list));
    memory.map(0x4d5b78, std::span<std::uint8_t>(t.terrain_map));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x543f00, std::span<std::uint8_t>(players));
    memory.map(0x57a990, std::span<std::uint8_t>(maps));
    memory.map(0x580a80, std::span<std::uint8_t>(blocks));
    memory.map(0x5e1dd0, std::span<std::uint8_t>(regions));
    bool ported = rebuild_pass_maps(memory, maps).unported == 0;
    const auto thing = [&](std::uint32_t i, std::uint32_t f) { return t.things[0x7c * i + f]; };
    const auto P = [](std::uint32_t k) { return 0x544122u + 0x101u * (k - 1); };
    for (std::uint32_t k = 1; k <= 13; ++k) {  // checks/ww1/check-ai-evaluate.py link_lists without rng
        const auto chain = [&](std::uint32_t head, std::uint32_t next, auto&& in) {
            std::uint32_t first = 0, previous = 0;
            for (std::uint32_t i = 1; i < 0x800; ++i) {
                if (!in(i)) continue;
                if (previous == 0) first = i;
                else memory.w16(0x5044a0 + 0x7c * previous + next, static_cast<std::uint16_t>(i), 0);
                previous = i;
            }
            if (previous != 0) memory.w16(0x5044a0 + 0x7c * previous + next, 0, 0);
            memory.w16(head, static_cast<std::uint16_t>(first), 0);
        };
        chain(P(k) + 0x7f, 0x3d, [&](std::uint32_t i) { return thing(i, 1) == 1 && thing(i, 0x18) == k; });
        std::vector<std::uint32_t> mine;
        for (std::uint32_t i = 1; i < 0x800; ++i)
            if (thing(i, 1) == 2 && thing(i, 0x18) == k) mine.push_back(i);
        for (std::uint32_t c = 1; c < 15; ++c) {
            std::vector<std::uint32_t> list;
            for (std::size_t n = 0; n < mine.size(); ++n)
                if (n % 4 + 1 == c) list.push_back(mine[n]);
            chain(P(k) + 0x87 + 4 * c, 0x41, [&](std::uint32_t i) {
                return std::find(list.begin(), list.end(), i) != list.end();
            });
        }
    }
    for (std::uint32_t i = 1; i < 0x800; ++i)
        if (thing(i, 1) == 2 && i % 4) t.things[0x7c * i + 0x10] |= 0x80;
    for (std::uint32_t k = 1; k <= 8; ++k) {
        const std::uint32_t base = 10u * std::min<std::uint32_t>(memory.u8(P(k), 0), 3) + 0xc;
        memory.w32(P(k) + 2, 700 * k, 0);
        memory.w32(P(k) + 0x66, 0, 0);
        for (std::uint32_t f = 0x12; f < 0x18; ++f) memory.w8(P(k) + f, 1, 0);
        for (std::uint32_t f = base + 0x1f; f < base + 0x2a; ++f) memory.w8(P(k) + f, static_cast<std::uint8_t>((k + f) % 3), 0);
    }
    body(memory, std::span<std::uint8_t>(maps), std::span<const std::uint8_t>(blocks),
         std::span<const std::uint8_t>(t.things), std::span<const std::uint8_t>(t.units), ported);
    tail = std::move(t.block_5425b8);
    tail_players = std::move(players);
}

void ai_evaluate(Suite& suite) {
    with_evaluate_grid(suite, "ai evaluate", [&](Memory& memory, std::span<std::uint8_t>, std::span<const std::uint8_t>,
                                                std::span<const std::uint8_t>, std::span<const std::uint8_t>, bool ported) {
        std::vector<std::uint8_t> out;
        std::uint32_t calls = 0;
        const auto take = [&](const Passage& p) {
            ported = ported && p.unported == 0;
            for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
            ++calls;
        };
        for (std::uint32_t k = 1; k <= 8; ++k) {
            for (std::uint32_t j = 0; j < 40; ++j) take(evaluate_action(memory, k, j));
            take(evaluate_actions(memory, k));
        }
        suite.report("ai evaluate: LEVELS.DAT 11, 0x47a32c and 0x4793c8 over " + std::to_string(calls) + " calls",
                     ported && calls == 328 && crc32(out) == 0xe0cdd5b9U);
    });
}

// The scenario script's scan and groups (TASKS 2.1k6, parts 1-3): checks/ww1/check-groups.py --grid.
void script_groups(Suite& suite) {
    static const int calls[][7] = {
        {5, -1, 2, 94, 94, 96, 96}, {5, 0, 1, 179, 86, 187, 94}, {5, 2, -1, 61, 98, 65, 102},
        {5, -1, -1, 146, 170, 146, 170}, {5, 2, -1, 59, 93, 67, 101}, {2, 2, 20, 183, 176, 187, 180},
        {5, -1, -1, 57, 161, 57, 161}, {5, 0, 4, 186, 87, 186, 87}, {5, -1, -1, 69, 161, 77, 169},
        {5, 2, 1, 124, 168, 140, 184}, {6, 0, 5, 22, 178, 24, 180}, {5, -1, -1, 131, 175, 133, 177},
        {5, -1, 4, 73, 99, 81, 107}, {5, 0, -1, 53, 109, 69, 125}, {5, 2, -1, 46, 99, 54, 107},
        {5, 2, 2, 87, 105, 103, 121}, {5, 0, 4, 75, 162, 83, 170}, {5, 2, -1, 72, 87, 88, 103},
        {5, -1, -1, 4, 161, 6, 163}, {5, -1, -1, 17, 171, 19, 173}, {5, 0, -1, 168, 74, 176, 82},
        {5, -1, 1, 35, 180, 37, 182}, {5, 0, -1, 162, 55, 178, 71}, {5, -1, -1, 168, 90, 168, 90},
        {5, 0, -1, 184, 98, 186, 100}};
    with_evaluate_grid(suite, "script groups", [&](Memory& memory, std::span<std::uint8_t>, std::span<const std::uint8_t>,
                                                  std::span<const std::uint8_t>, std::span<const std::uint8_t>, bool ported) {
        Heap heap(memory);
        for (std::uint32_t t = 0; t < 0x800; ++t) memory.w32(0x5044a0 + 0x7c * t + 0x31, 0, 0);
        for (const auto& c : calls) {
            const Passage list = scan_rect(memory, heap, static_cast<std::uint8_t>(c[0]), c[1], c[2], c[3], c[4], c[5], c[6]);
            ported = ported && list.unported == 0 && group_things(memory, heap, list.value).unported == 0;
        }
        std::vector<std::uint8_t> flat;
        const auto put = [&](std::uint32_t v) {
            for (int b = 0; b < 4; ++b) flat.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
        };
        std::uint32_t grouped = 0;
        for (std::uint32_t t = 1; t < 0x800; ++t) {
            std::vector<std::uint32_t> values;
            for (std::uint32_t n = memory.u32(0x5044a0 + 0x7c * t + 0x31, 0); n != 0; n = memory.u32(n + 4, 0))
                values.push_back(memory.u32(n, 0));
            grouped += !values.empty();
            put(static_cast<std::uint32_t>(values.size()));
            for (const std::uint32_t v : values) put(v);
        }
        suite.report("script groups: LEVELS.DAT 11, 0x45ec2c and 0x42b314 over 25 groups (" + std::to_string(grouped) +
                         " things)",
                     ported && grouped == 164 && crc32(flat) == 0x9ae07220U);
    });
}

void seed_script_triggers(Memory& memory) {
    for (std::uint32_t i = 0; i < 50; ++i) memory.w32(0x5e0ae0 + 4 * i, 0, 0);
    for (std::uint32_t i = 0; i < 0x800; ++i) {
        const std::uint32_t t = 0x5044a0 + 0x7c * i;
        memory.w32(t + 0x51, 0, 0);
        memory.w32(t + 0x29, 0x800 - i, 0);
        memory.w32(t + 0x2d, 0x5a5a5a5a, 0);
        memory.w32(t + 0x10, memory.u32(t + 0x10, 0) | 0x800, 0);
    }
}

// TASKS 2.1k6 part 4, reference from checks/ww1/check-triggers.py --grid.
void script_triggers(Suite& suite) {
    with_evaluate_grid(suite, "script triggers", [&](Memory& memory, std::span<std::uint8_t>,
                                                    std::span<const std::uint8_t>, std::span<const std::uint8_t>,
                                                    std::span<const std::uint8_t>, bool ported) {
        seed_script_triggers(memory);
        Heap heap(memory);
        const auto checked = [&](Passage p) {
            ported = ported && p.unported == 0;
            return p.value;
        };
        const auto scan = [&] {
            return checked(scan_rect(memory, heap, 2, 1, 22, 187, 3, 187, 3));
        };
        unsigned warnings = 0;
        const MessageSink report = [&](int, std::uint32_t) { ++warnings; return false; };

        const auto nested = checked(new_arg(memory, heap, 27, 2));
        const auto nested_arg = checked(new_arg(memory, heap, nested, 5));
        checked(create_trigger(memory, heap, 3, 4, nested_arg, scan(), 0, 1, report));

        const auto pair = checked(calloc_41056c(memory, heap, 4));
        if (pair == 0) {
            suite.report("script triggers: allocate argument pair", false);
            return;
        }
        memory.w16(pair, 12, 0);
        memory.w16(pair + 2, 34, 0);
        const auto pair_arg = checked(new_arg(memory, heap, pair, 4));
        checked(create_thing_triggers(memory, heap, 7, 8, pair_arg, scan(), 1, report));
        checked(free_args(memory, heap, pair_arg));

        const auto live_before = heap.live_blocks();
        checked(free_triggers(memory, heap));
        bool slots_empty = true;
        for (std::uint32_t i = 0; i < 50; ++i)
            slots_empty = slots_empty && memory.u32(0x5e0ae0 + 4 * i, 0) == 0;
        constexpr std::uint32_t t = 0x5044a0 + 0x7c * 3;
        const auto head = memory.u32(t + 0x51, 0);
        const auto next = head ? memory.u32(head + 4, 0) : 0;
        suite.report("script triggers: LEVELS.DAT 11, create, attach and clean up two triggers",
                     ported && warnings == 0 && slots_empty && live_before == heap.live_blocks() + 8 &&
                     head && next && memory.u32(head, 0) == 1 && memory.u32(next, 0) == 0 &&
                     memory.u32(next + 4, 0) == 0 && memory.u32(t + 0x29, 0) == 8 &&
                     memory.u32(t + 0x2d, 0) == 0 && memory.u32(t + 0x10, 0) == 0x80);
    });
}

// The scenario script's prologue and dispatch (TASKS 2.1k6, part 6): checks/ww1/check-script-start.py --grid.
void script_start(Suite& suite) {
    static const std::uint32_t outcomes[45] = {
        0x462b1f, 0x4606da, 0x460a73, 0x460d8f, 0x46113d, 0x4614b6, 0x46183d, 0x461a34, 0x465ad6, 0x465b42, 0x465bae, 0,
        0x461bd4, 0x461f8e, 0x4628f0, 0x462b1f, 0x462e40, 0x46301b, 0x4632d6, 0x465c17, 0x465ccf, 0x465f32, 0,
        0x4636c7, 0x463b3e, 0x463bd1, 0x463e44, 0x46403f, 0x46411a, 0x464507, 0x466812, 0x466aa5, 0x46741c, 0,
        0x46471d, 0x4649b3, 0x464ad0, 0x464c7b, 0x464da7, 0x4651c7, 0x4654b5, 0x4675f1, 0x467ef8, 0x46816f, 0};
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) return;  // with_evaluate_grid reports the skip
    const auto table = exe->bytes(0x4604e0, 75 * 4);
    with_evaluate_grid(suite, "script start", [&](Memory& memory, std::span<std::uint8_t>, std::span<const std::uint8_t>,
                                                 std::span<const std::uint8_t>, std::span<const std::uint8_t> units,
                                                 bool ported) {
        memory.map(0x4604e0, table);
        Heap heap(memory);
        seed_script_triggers(memory);
        std::uint32_t matched = 0;
        const auto call = [&](std::uint32_t side, std::uint32_t mission, std::uint32_t want) {
            memory.w32(0x4b66ec, 0, 0);
            memory.w8(0x544122, static_cast<std::uint8_t>(side), 0);
            memory.w32(0x4b66e8, mission, 0);
            const Passage p = script_dispatch(memory, heap);
            matched += p.unported == 0 && p.value == want;
        };
        call(1, 3, outcomes[0]);
        for (std::uint32_t k = 0; k < 44; ++k) call(k / 11, k % 11, outcomes[1 + k]);
        suite.report("script start: LEVELS.DAT 11, 0x46060c prologue and dispatch for side 1 mission 3 and all 44",
                     ported && matched == 45 && crc32(units) == 0x83ca7117U);
    });
}

// The implemented case bodies (TASKS 2.1k6, part 7): checks/ww1/check-script-cases.py --grid.
void scenario_cases(Suite& suite) {
    const auto exe = ExeImage::load(suite.data_directory.parent_path() / "WW.EXE");
    if (!exe) {
        suite.out << "SKIP scenario cases: no WW.EXE\n";
        return;
    }
    const auto table = exe->bytes(0x4604e0, 75 * 4);
    struct Case {
        int level;
        std::uint32_t side, mission, grouped, triggers, warnings, things_crc, units_crc, ai_crc;
    };
    static constexpr Case cases[] = {
        {1, 0, 0, 13, 39, 0, 0x933e0e09U, 0x1d309e65U, 0x0daaba4cU},
        {2, 0, 1, 6, 2, 0, 0x5f8c8e14U, 0xbcabd6c6U, 0x48adcb62U},
        {3, 0, 2, 15, 0, 0, 0x053d22bbU, 0x1181ca33U, 0xba6787d4U},
        {4, 0, 3, 38, 2, 0, 0x15adfb77U, 0xd6bb4871U, 0x71bc1cc9U},
        {5, 0, 4, 37, 1, 0, 0x7be5a5d5U, 0xb8fb7d18U, 0x4def20c7U},
        {6, 0, 5, 12, 1, 0, 0x5b5284f7U, 0xa43760e4U, 0x0e608576U},
        {7, 0, 6, 0, 1, 0, 0x883d2292U, 0xa64a17c1U, 0xc5df36cfU},
        {8, 1, 0, 5, 1, 0, 0xa952325eU, 0xf1b8e19fU, 0x57335815U},
        {9, 1, 1, 0, 39, 0, 0xa6fe0d6fU, 0x9d601a23U, 0x82a52426U},
        {10, 1, 2, 33, 0, 0, 0x2e1b5299U, 0xec3a841dU, 0x9f091883U},
        {11, 1, 3, 0, 2, 0, 0x4b725de2U, 0x9fcf5283U, 0xf1682836U},
        {12, 1, 4, 0, 1, 0, 0xc0c2320aU, 0x5075cfe5U, 0xba1fc87aU},
        {13, 1, 5, 79, 1, 0, 0x26e3da4eU, 0x3d6382acU, 0x22cfd7a9U},
        {14, 1, 6, 62, 1, 0, 0xd8965a51U, 0x4a5aec13U, 0x6d05ff14U},
        {15, 2, 0, 4, 4, 0, 0x239d3a71U, 0x22085799U, 0x17d9c6a4U},
        {16, 2, 1, 31, 0, 0, 0x1f5ee10aU, 0xbbd3ba7eU, 0xb1a733f9U},
        {17, 2, 2, 2, 0, 0, 0x0b961465U, 0x2fc1a5b1U, 0xe93829feU},
        {18, 2, 3, 39, 0, 0, 0x89ee60deU, 0x55730937U, 0x3396ad8fU},
        {19, 2, 4, 0, 0, 0, 0x094880adU, 0x960ca36fU, 0x4461de8fU},
        {20, 2, 5, 43, 1, 0, 0xb4e308c6U, 0x0c1e2150U, 0x83530c1cU},
        {21, 2, 6, 45, 0, 0, 0x20a11ca3U, 0x4d767f5fU, 0x56e9b3e5U},
        {22, 3, 0, 0, 1, 0, 0x6758b6ccU, 0xc6eeb540U, 0x385cf279U},
        {23, 3, 1, 24, 0, 0, 0x67cab63aU, 0xae28a2b4U, 0xb6b401c9U},
        {24, 3, 2, 6, 1, 0, 0x3448b10dU, 0xf5d2ebf9U, 0x86578392U},
        {25, 3, 3, 17, 0, 0, 0x63b00b4dU, 0xfd9c8de0U, 0x0f91f527U},
        {26, 3, 4, 51, 2, 0, 0x4a45f62cU, 0x79e49522U, 0x7f8d927eU},
        {27, 3, 5, 35, 0, 0, 0x4d1ac2c3U, 0x2c9cce68U, 0xb9574c60U},
        {28, 3, 6, 26, 1, 0, 0x5d382297U, 0x40c414e6U, 0xeb7b98acU},
        {52, 3, 7, 42, 4, 0, 0x040c05f9U, 0x194498acU, 0x4e3ac157U},
        {56, 2, 7, 0, 1, 0, 0x336372f2U, 0x7b935185U, 0x4a8be0b2U},
        {59, 1, 7, 0, 0, 0, 0xdc998b8cU, 0x6aa4ea02U, 0x9111844dU},
        {63, 3, 8, 0, 0, 0, 0xd8b33374U, 0x3dd73c48U, 0xa34de8c8U},
        {64, 1, 8, 0, 0, 0, 0x1d50f15dU, 0x809df0d8U, 0xa34de8c8U},
        {70, 2, 8, 71, 0, 0, 0x8ad49aecU, 0xfd735e23U, 0x30528f32U},
        {72, 2, 9, 13, 0, 0, 0xf997781dU, 0xd728a07eU, 0xeca4a0e8U},
        {73, 3, 9, 0, 0, 0, 0xb025061aU, 0x7a56861aU, 0xb49f14b2U},
        {75, 1, 9, 0, 8, 0, 0xd1727166U, 0x76985ca5U, 0x56e9b3e5U},
        {55, 0, 7, 0, 0, 0, 0x6397ecadU, 0xc74f1327U, 0xad51556cU},
        {61, 0, 8, 0, 0, 0, 0x823d2d96U, 0x07e4e70dU, 0xe4e85b0cU},
        {66, 0, 9, 0, 0, 0, 0xfd858b88U, 0x12c29fd2U, 0x0c669839U},
    };
    for (const auto& c : cases) {
        const std::string name = "scenario case: LEVELS.DAT " + std::to_string(c.level);
        with_evaluate_grid(suite, name.c_str(), [&](Memory& memory, std::span<std::uint8_t> maps,
                                                    std::span<const std::uint8_t> blocks,
                                                    std::span<const std::uint8_t> things,
                                                    std::span<const std::uint8_t> units, bool ported) {
            constexpr std::uint32_t slots = 0x5e0ae0;
            memory.map(0x4604e0, table);
            memory.w32(0x4b66ec, 0, 0);
            memory.w8(0x544122, c.side, 0);
            memory.w32(0x4b66e8, c.mission, 0);
            seed_script_triggers(memory);
            for (std::uint32_t i = 0; i < 0x800; ++i) memory.w32(0x5044a0 + 0x7c * i + 0x31, 0, 0);
            std::vector<std::uint8_t> ai_changes(blocks.begin(), blocks.end());
            Heap heap(memory);
            std::uint32_t warnings = 0;
            const Passage result = run_scenario_script(memory, heap, maps, [&](int, std::uint32_t) {
                ++warnings;
                return false;
            });
            std::uint32_t triggers = 0, grouped = 0;
            for (std::uint32_t i = 0; i < 50; ++i) triggers += memory.u32(slots + 4 * i, 0) != 0;
            std::vector<std::uint8_t> masked_things(things.begin(), things.end());
            for (std::size_t i = 0; i < things.size(); i += 0x7c) {
                grouped += memory.u32(0x5044a0 + static_cast<std::uint32_t>(i) + 0x31, 0) != 0;
                std::fill_n(masked_things.begin() + i + 0x31, 4, 0);
                std::fill_n(masked_things.begin() + i + 0x51, 4, 0);
            }
            for (std::size_t i = 0; i < blocks.size(); ++i) ai_changes[i] ^= blocks[i];
            std::fill_n(ai_changes.begin() + (slots - 0x580a80), 200, 0);
            suite.report(name, ported && result.unported == 0 && grouped == c.grouped &&
                                   triggers == c.triggers && warnings == c.warnings && crc32(masked_things) == c.things_crc &&
                                   crc32(units) == c.units_crc && crc32(ai_changes) == c.ai_crc);
        }, c.level);
    }
}

// checks/ww1/check-network-players.py's grid pokes over with_evaluate_grid's state; maps 0x415958 and
// 0x57f1ec (`released`).
const std::uint8_t kProfiles[4] = {4, 6, 5, 7};  // 0x415958

void network_seats(Memory& memory, std::vector<std::uint8_t>& released) {
    memory.map(0x415958, std::span<const std::uint8_t>(kProfiles));
    memory.map(0x57f1ec, std::span<std::uint8_t>(released));
    for (std::uint32_t i = 0; i < 8; ++i) {
        memory.w8(0x61a150 + 14 * i, std::array<std::uint8_t, 8>{1, 8, 0x10, 0, 1, 1, 2, 1}[i], 0);
        memory.w32(0x61a151 + 14 * i, 0x1000 + i, 0);
        memory.w8(0x6127cc + 0x2a * i, static_cast<std::uint8_t>(i % 4), 0);
        memory.w8(0x6127cd + 0x2a * i, static_cast<std::uint8_t>(0x11 * i), 0);
    }
    for (std::uint32_t n = 0; n < 8; ++n) {
        const std::uint32_t at = 0x612565 + 0x3c * n;
        memory.w32(at, 0x1000 + 7 - n, 0);
        memory.w8(at + 4, 'P', 0);
        for (std::uint32_t c = 0; c < n; ++c) memory.w8(at + 5 + c, static_cast<std::uint8_t>(0x61 + c), 0);
        memory.w8(at + 5 + n, 0, 0);
    }
    memory.w8(0x4b342c, 2, 0);
}

// The network AI start 0x41fbf1-0x41fc83 (TASKS 2.1k5): checks/ww1/check-network-ai.py --grid.
void network_ai(Suite& suite) {
    bool ran = false, ok = false;
    std::string errors;
    with_evaluate_grid(suite, "network ai", [&](Memory& memory, std::span<std::uint8_t> maps,
                                               std::span<const std::uint8_t> blocks, std::span<const std::uint8_t> things,
                                               std::span<const std::uint8_t> units, bool ported) {
        std::vector<std::uint8_t> released(0x400);
        network_seats(memory, released);
        memory.w8(0x4b2663, 1, 0);
        memory.w16(0x544122 + 0x70, 0, 0);
        memory.w16(0x544122 + 0x101 * 5 + 0x70, 0x100, 0);
        memory.w8(0x580a80 + 0x20, 0x5a, 0);
        const Passage p = start_network_ai(memory, maps, [](int, std::uint32_t) { return false; },
            [&](int level, std::uint32_t message, std::uint32_t player) {
                errors += std::to_string(level) + ":" + std::to_string(message) + ":" + std::to_string(player) + " ";
                return false;
            });
        ran = true;
        ok = ported && p.unported == 0 && p.value == 0 && crc32(blocks) == 0xa02e2f7fU &&
             crc32(things) == 0x1cfc6d7fU && crc32(units) == 0x6120b6afU;
    });
    if (!ran) return;
    suite.report("network ai: LEVELS.DAT 11, 0x41fbf1-0x41fc83: blocks, things and units after", ok);
    suite.report("network ai: missing-unit errors for players 1, 5 and 8",
                 errors == "2:2147484748:1 2:2147484748:5 2:2147484748:8 ");
    suite.report("network ai: the player area and event queue after",
                 crc32(tail_players) == 0xc2f3960dU && crc32(tail) == 0xd1d18491U);
}

// The network player setup 0x41f4e8 (TASKS 2.1k5): checks/ww1/check-network-players.py --grid.
void network_players(Suite& suite) {
    bool ran = false, ok = false;
    with_evaluate_grid(suite, "network players", [&](Memory& memory, std::span<std::uint8_t> maps,
                                                    std::span<const std::uint8_t> blocks, std::span<const std::uint8_t> things,
                                                    std::span<const std::uint8_t> units, bool ported) {
        std::vector<std::uint8_t> released(0x400);
        network_seats(memory, released);
        ported = ported && start_network_players(memory, maps, [](int, std::uint32_t) { return false; }).unported == 0;
        ran = true;
        ok = ported && crc32(blocks) == 0xec12a882U && crc32(things) == 0x1cfc6d7fU && crc32(units) == 0x83ca7117U;
    });
    if (!ran) return;
    suite.report("network players: LEVELS.DAT 11, 0x41f4e8: blocks, things and units after", ok);
    suite.report("network players: the player area and event queue after",
                 crc32(tail_players) == 0x92790331U && crc32(tail) == 0xdf616ed6U);
}

// The AI block setup (TASKS 2.1k5f): checks/ww1/check-ai-setup.py --grid.
void ai_setup(Suite& suite) {
    with_evaluate_grid(suite, "ai setup", [&](Memory& memory, std::span<std::uint8_t> maps,
                                             std::span<const std::uint8_t> blocks, std::span<const std::uint8_t> things,
                                             std::span<const std::uint8_t> units, bool ported) {
        memory.w16(0x544122 + 0x101 * 8 + 0x70, 0, 0);  // P[9].+0x70 = 0, side 1: S5 makes a thing
        memory.w8(0x544122 + 0x101 * 8, 1, 0);
        std::vector<std::uint8_t> out;
        const auto take = [&](const Passage& p) {
            ported = ported && p.unported == 0;
            for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
        };
        for (std::uint32_t k = 0; k < 13; ++k) take(setup_ai_block(memory, maps, k, 0, 1, 0));
        take(setup_ai_block(memory, maps, 0, 1, 1, 0));
        for (std::uint32_t k = 1; k <= 8; ++k)
            take(setup_ai_block(memory, maps, k, 4 + k % 4, static_cast<std::uint8_t>(0x11 * k), static_cast<std::uint8_t>(k)));
        suite.report("ai setup: LEVELS.DAT 11, 0x457920 over 22 calls: results", ported && crc32(out) == 0x779050daU);
        suite.report("ai setup: the blocks, things and units after",
                     crc32(blocks) == 0x70ecac9dU && crc32(things) == 0x814cc191U && crc32(units) == 0x36314974U);
    });
}

// Thing creation (TASKS 2.1k5e): checks/ww1/check-create-thing.py --grid over LEVELS.DAT 11 after 0x415f1c.
void create_things(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP create thing: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), players(0xf00), maps(0x4800),
        regions(0x612550 - 0x5e1dd0);
    dgroup[0x4b3ae4 - 0x4b2600] = t.byte_4b3ae4;
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - 0x543f00));
    std::uint8_t merge_list[4] = {};
    Memory memory;
    memory.map(0x4b1940, exe->bytes(0x4b1940, 0x10));
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4ba48c, std::span<std::uint8_t>(merge_list));
    memory.map(0x4d5b78, std::span<std::uint8_t>(t.terrain_map));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x543f00, std::span<std::uint8_t>(players));
    memory.map(0x57a990, std::span<std::uint8_t>(maps));
    memory.map(0x5e1dd0, std::span<std::uint8_t>(regions));
    bool ported = rebuild_pass_maps(memory, maps).unported == 0;
    memory.w8(0x4b342c, 1, 0);
    memory.w8(0x544122 + 0x101 * 2 + 0x72, 8, 0);
    memory.w8(0x544122 + 0x101 * 4 + 0x72, 0x20, 0);
    std::vector<std::uint8_t> out;
    constexpr std::uint8_t kSubtypes[] = {0xc, 0x16, 0x20, 0x2a}, kKinds[] = {1, 3, 6};
    for (std::uint32_t n = 0; n < 96; ++n) {
        const auto subtype = static_cast<std::uint8_t>(n % 3 == 2 ? n % 0x40 : kSubtypes[n % 4]);
        const std::uint8_t kind = n % 8 == 7 ? kKinds[n % 3] : 2;
        const Passage p = create_thing(memory, maps, subtype, kind, static_cast<std::uint16_t>(0x111 * n),
                                       static_cast<std::uint8_t>((37 * n) % 0xc0), static_cast<std::uint8_t>((53 * n + 7) % 0xc0),
                                       static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(n % 9));
        ported = ported && p.unported == 0;
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(p.value >> (8 * b)));
    }
    suite.report("create thing: LEVELS.DAT 11, 0x42c75c over 96 calls: results",
                 ported && crc32(out) == 0xe83497e4U);
    suite.report("create thing: the things, units and players after",
                 crc32(std::span<const std::uint8_t>(t.things)) == 0x80855012U &&
                     crc32(std::span<const std::uint8_t>(t.units)) == 0x24b7b9e3U &&
                     crc32(std::span<const std::uint8_t>(players)) == 0xd8d7d135U);
}

void ai_site(Suite& suite) {
    const auto& dir = suite.data_directory;
    const auto exe = ExeImage::load(dir.parent_path() / "WW.EXE");
    if (!exe || !std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP ai site: no WW.EXE or SCENARIO/LEVELS.DAT under " << dir.string() << "\n";
        return;
    }
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    read_campaign_level(read_file(dir / "SCENARIO/LEVELS.DAT"), 11, t, quit);
    const auto dgroup_bytes = exe->bytes(0x4b2600, 0x4ba000 - 0x4b2600);
    std::vector<std::uint8_t> dgroup(dgroup_bytes.begin(), dgroup_bytes.end()), players(0xf00), blocks(0x7628 * 14);
    dgroup[0x4b3ae4 - 0x4b2600] = t.byte_4b3ae4;
    std::copy(t.end_marker.begin(), t.end_marker.end(), players.begin() + (0x5440f4 - 0x543f00));
    Memory memory;
    memory.map(0x4b2600, std::span<std::uint8_t>(dgroup));
    memory.map(0x4d5b78, std::span<std::uint8_t>(t.terrain_map));
    memory.map(0x4e9800, std::span<std::uint8_t>(t.cars));
    memory.map(0x4ea7a0, std::span<std::uint8_t>(t.units));
    memory.map(0x4f1f28, std::span<std::uint8_t>(t.thing_map));
    memory.map(0x503f28, std::span<std::uint8_t>(t.houses));
    memory.map(0x5044a0, std::span<std::uint8_t>(t.things));
    memory.map(0x5425b8, std::span<std::uint8_t>(t.block_5425b8));
    memory.map(0x543f00, std::span<std::uint8_t>(players));
    memory.map(0x580a80, std::span<std::uint8_t>(blocks));
    const auto rec = [&](std::uint32_t i, std::uint32_t f) { return t.things[0x7c * i + f]; };
    std::vector<std::uint32_t> workers, houses;
    for (std::uint32_t i = 1; i < 0x800; ++i) {
        if (rec(i, 1) == 2 && rec(i, 0x18) >= 1 && rec(i, 0x18) <= 8) workers.push_back(i);
        if (rec(i, 1) == 1) houses.push_back(i);
    }
    std::vector<std::uint8_t> out;
    bool ported = workers.size() >= 8;
    const auto put = [&](std::uint32_t v) {
        for (int b = 0; b < 4; ++b) out.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
    };
    const auto take = [&](const Passage& p, std::uint32_t mask) {
        ported = ported && p.unported == 0;
        put(p.value & mask);
    };
    for (const std::uint32_t h : houses) {
        take(house_health(memory, h), 0xff);
        take(worker_on(memory, h), 0xffffffffu);
    }
    std::uint32_t calls = 2 * static_cast<std::uint32_t>(houses.size());
    for (std::uint32_t n = 0; n < 3 && ported; ++n) {
        const std::uint32_t w = workers[n];
        const auto x = static_cast<std::int16_t>(rec(w, 4) | rec(w, 5) << 8);
        const auto y = static_cast<std::int16_t>(rec(w, 6) | rec(w, 7) << 8);
        for (int dy = -5; dy < 3; ++dy)
            for (int dx = -5; dx < 3; ++dx, ++calls)
                take(site_flags(memory, w, n, static_cast<std::uint32_t>(x + dx), static_cast<std::uint32_t>(y + dy)), 0xff);
    }
    for (std::uint32_t n = 0; n < 8 && ported; ++n)
        for (const std::uint32_t s : {0u, 1u, 4u}) {
            const Site site = find_site(memory, workers[n], s);
            ported = ported && site.unported == 0;
            put(site.found ? static_cast<std::uint32_t>(static_cast<std::uint16_t>(site.y)) << 16 | static_cast<std::uint16_t>(site.x) : 0);
            ++calls;
        }
    for (std::uint32_t o = 0; o < 14; ++o)
        for (std::uint32_t k = 0; k < 6 * 0x51; ++k) out.push_back(memory.u8(0x587cf8 + 0x7628 * o + k, 0));
    suite.report("ai site: LEVELS.DAT 11, 0x479a0c with 0x4796e8, 0x44c208, 0x423520 over 280 calls",
                 ported && calls == 280 && crc32(out) == 0x77cf79aaU);
}

void levels(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "SCENARIO/LEVELS.DAT")) {
        suite.out << "SKIP levels: no SCENARIO/LEVELS.DAT in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    struct Case {
        std::string_view name;
        const char* file;
        bool network;
        std::uint8_t level;
        std::uint32_t crc;
    };
    const Case cases[] = {
        {"level: LEVELS.DAT 1", "SCENARIO/LEVELS.DAT", false, 1, 0x14681703U},
        {"level: LEVELS.DAT 28", "SCENARIO/LEVELS.DAT", false, 28, 0x6330af0fU},
        {"level: NETWORK/LEVEL57.LVL", "NETWORK/LEVEL57.LVL", true, 1, 0x0e2f9000U},
    };
    auto tables = std::make_unique<LevelTables>();
    LevelTables& t = *tables;
    const ErrorSink quit = [](int, const std::string&) { return true; };
    for (const Case& c : cases) {
        const std::vector<std::uint8_t> file = read_file(dir / c.file);
        std::vector<std::uint8_t> dump;
        int k = 0;
        const auto fill = [&k](auto& member) {
            std::memset(&member, 0x11 * ++k & 0xff, sizeof member);
        };
        fill(t.base_set), fill(t.border_set), fill(t.terrain_map), fill(t.thing_map), fill(t.things);
        fill(t.units), fill(t.houses), fill(t.cars), fill(t.end_marker), fill(t.block_5425b8);
        fill(t.byte_4b3ae4), fill(t.dword_4b2768);
        const LevelResult r = c.network ? read_network_level(file, c.level, t, quit)
                                        : read_campaign_level(file, c.level, t, quit);
        const auto add = [&dump](const auto& member) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(&member);
            dump.insert(dump.end(), bytes, bytes + sizeof member);
        };
        add(t.base_set), add(t.border_set), add(t.terrain_map), add(t.thing_map), add(t.things);
        add(t.units), add(t.houses), add(t.cars), add(t.end_marker), add(t.block_5425b8);
        const std::uint8_t flag = t.byte_4b3ae4;
        dump.push_back(flag);
        for (int i = 0; i < 4; ++i) dump.push_back(static_cast<std::uint8_t>(t.dword_4b2768 >> 8 * i));
        suite.report(c.name, r.status == LevelStatus::continues_unported && r.next_address == 0x447058 &&
                                 crc32(dump) == c.crc);
    }
}

// Reference: the original draw 0x4138b0 under the QEMU probe with recording DirectDraw stand-ins
// (checks/ww1/check-sprites.py compares 18 draws). Captured 2026-12-10 from the GOG installation: the
// calls of two draws, the second after the first, on one shared frame surface.
void sprites(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "RES.004")) {
        suite.out << "SKIP sprites: no RES.004 in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    struct Recorder final : Blitter {
        std::vector<std::vector<std::int32_t>> calls;
        std::int32_t get_colour_key(Surface8& s, std::uint32_t& key) override {
            calls.push_back({1});
            if (!s.has_source_key) return kNoColourKey;
            key = s.source_key;
            return 0;
        }
        std::int32_t set_colour_key(Surface8& s, std::uint32_t key) override {
            calls.push_back({2, static_cast<std::int32_t>(key)});
            s.has_source_key = true;
            s.source_key = key;
            return 0;
        }
        std::int32_t blt_fast(Surface8&, std::int32_t x, std::int32_t y, Surface8&, const Rect& r,
                              std::uint32_t trans) override {
            calls.push_back({3, x, y, static_cast<std::int32_t>(trans), r.left, r.top, r.right, r.bottom});
            return 0;
        }
        std::int32_t blt(Surface8&, const Rect& d, Surface8&, const Rect& r, std::uint32_t flags,
                         std::uint32_t fx) override {
            calls.push_back({4, static_cast<std::int32_t>(flags), static_cast<std::int32_t>(fx), d.left, d.top, d.right,
                             d.bottom, r.left, r.top, r.right, r.bottom});
            return 0;
        }
    };
    const Resources r = Resources::open(dir);
    Recorder blitter;
    Surface8 frame, screen;
    const FrameSurface surfaces = [&frame](std::uint32_t, std::int32_t, DrawState& state) {
        state.last_result = 0;
        return &frame;
    };
    DrawState state;
    state.clip = {0, 639, 0, 479};
    const std::uint32_t id = resource_id(4, 4);
    DrawResult result = draw_frame(blitter, state, surfaces, r.entry(id), id, 0, 180, 130, 0, &screen, nullptr, 5);
    const std::vector<std::vector<std::int32_t>> clipped = {{1}, {2, 5}, {3, 626, 472, 0x11, 0, 0, 14, 8}};
    suite.report("draw: clipped right and bottom, key 5", result.value == 1 && blitter.calls == clipped);
    blitter.calls.clear();
    state.mirror_axis = 300;
    result = draw_frame(blitter, state, surfaces, r.entry(id), id, 2, -10, 10, 2, &screen, nullptr, 0);
    const std::vector<std::vector<std::int32_t>> mirrored = {
        {1}, {2, 0}, {4, 0x1008800, 2, 0x6e, 0x173, 0x91, 0x183, 0, 0, 0x23, 0x10}};
    suite.report("draw: mirrored about 300", result.value == 1 && blitter.calls == mirrored);
}

// Reference: the original text routines 0x43fcfc-0x4400fc under the QEMU probe (checks/ww1/check-text.py
// compares 40 operations). Captured 2026-12-10 from the GOG installation: RES.000 string 0 is 202
// pixels wide in font RES.001[0xe7]; centred in 640 in font 0xf9 (spacing 1) it ends at x 419.
void text(Suite& suite) {
    const auto& dir = suite.data_directory;
    if (!std::filesystem::exists(dir / "RES.001") || !std::filesystem::exists(dir / "RES.000")) {
        suite.out << "SKIP text: no RES.000/RES.001 in " << dir.string() << " (set WW1_DATA)\n";
        return;
    }
    const Resources r = Resources::open(dir);
    TextState state;
    set_font(r, state, resource_id(1, 0xe7));
    suite.report("text: width of RES.000[0] in font 0xe7", text_width(r, state, r.entry(0)) == 202);
    set_font(r, state, resource_id(1, 0xf9));
    SoftwareBlitter blitter;
    DrawState draw;
    draw.clip = {0, 639, 0, 479};
    Surface8 glyph, screen;
    const FrameSurface surfaces = [&glyph](std::uint32_t, std::int32_t, DrawState&) { return &glyph; };
    draw_centred(r, state, TextTarget{blitter, draw, surfaces, &screen}, 0, 50, 640, r.entry(0));
    suite.report("text: centred in font 0xf9", state.spacing == 1 && state.x == 419 && state.y == 50);
}

}  // namespace

int run_verify_diff(std::ostream& out, const std::filesystem::path& data_directory) {
    Suite suite{out, data_directory};
    memory_ranges(suite);
    crt_rand(suite);
    crt_format(suite);
    resources(suite);
    dialog_templates(suite);
    graphics(suite);
    levels(suite);
    passability(suite);
    cell_chains(suite);
    action_cleanup(suite);
    thing_helpers(suite);
    cars(suite);
    boarding(suite);
    carry_over(suite);
    mission_startup(suite);
    mission_start(suite);
    visibility_queries(suite);
    detour_minimap(suite);
    loaded_move_minimap(suite);
    full_mission_start(suite);
    menu_idle(suite);
    midi_dispatch(suite);
    stream_start(suite);
    notice(suite);
    ai_reset(suite);
    ai_predicates(suite);
    ai_site(suite);
    region_link(suite);
    exhausted_destinations(suite);
    building_routes(suite);
    route_requests(suite, RouteCase::competing);
    for (unsigned row : {0, 1, 190, 191}) route_requests(suite, RouteCase::edge, row);
    route_requests(suite, RouteCase::successive);
    route_requests(suite, RouteCase::shared_component);
    route_requests(suite, RouteCase::distinct_components);
    route_requests(suite, RouteCase::changed_goal);
    route_requests(suite, RouteCase::tied_goal);
    route_requests(suite, RouteCase::enclosed);
    route_requests(suite, RouteCase::closed_left);
    route_requests(suite, RouteCase::closed_right);
    route_requests(suite, RouteCase::sealed);
    route_requests(suite, RouteCase::limit);
    route_requests(suite, RouteCase::fixed);
    route_requests(suite, RouteCase::invalid_goal);
    route_requests(suite, RouteCase::repeated);
    walk_costs(suite);
    ai_house(suite);
    ai_evaluate(suite);
    ai_setup(suite);
    network_players(suite);
    network_ai(suite);
    script_groups(suite);
    script_triggers(suite);
    script_start(suite);
    scenario_cases(suite);
    create_things(suite);
    sprites(suite);
    text(suite);
    return suite.failures;
}

}  // namespace ww1
