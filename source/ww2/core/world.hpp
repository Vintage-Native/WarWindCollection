#pragma once

#include "core/audio.hpp"
#include "core/end_of_mission.hpp"
#include "core/entities.hpp"
#include "core/executable.hpp"
#include "core/extra_screens.hpp"
#include "core/hall_of_heroes.hpp"
#include "core/level.hpp"
#include "core/options_screens.hpp"
#include "core/regions.hpp"
#include "core/types.hpp"
#include "core/visibility.hpp"
#include "core/warsav.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ww2 {

using ExecutableImage = Executable;

struct BuildingSize {
    int32_t width = 0;
    int32_t height = 0;
};

/// Proxy so `tables.executable.int32(...)` works seamlessly with `tables.exe`.
struct ExecutableProxy {
    const Executable* ptr = nullptr;
    operator const Executable&() const { return *ptr; }
    uint8_t byte(int32_t va) const { return ptr->byte(va); }
    uint8_t byte(uint32_t va) const { return ptr->byte(va); }
    int32_t int16(int32_t va) const { return ptr->int16(va); }
    int32_t int16(uint32_t va) const { return ptr->int16(va); }
    int32_t int32(int32_t va) const { return ptr->int32(va); }
    int32_t int32(uint32_t va) const { return ptr->int32(va); }
    int16_t i16(uint32_t va) const { return ptr->i16(va); }
    int32_t i32(uint32_t va) const { return ptr->i32(va); }
    uint32_t u32(uint32_t va) const { return ptr->u32(va); }
};

/// Static tables from WARWIND2.EXE used by movement and simulation.
struct MovementTables {
    const Executable* exe = nullptr;
    ExecutableProxy executable{};

    void bind(const Executable* e) { exe = e; executable.ptr = e; }

    int32_t unit_flags(int32_t type) const { return exe->i32(0x4bc4d8 + 184u * static_cast<uint32_t>(type)); }
    int32_t unit_class(int32_t type) const { return exe->i32(0x4bc57c + 184u * static_cast<uint32_t>(type)); }
    int32_t unit_routing(int32_t type) const { return exe->i32(0x4bc4dc + 184u * static_cast<uint32_t>(type)); }
    int32_t building_kind(int32_t type) const { return exe->i32(0x4ca5c8 + 110u * static_cast<uint32_t>(type)); }
    Cell building_entry(int32_t type) const {
        uint32_t base = 0x4ca5c8 + 110u * static_cast<uint32_t>(type);
        return Cell(exe->i16(base + 8), exe->i16(base + 0xa));
    }
    BuildingSize building_size(int32_t type) const {
        uint32_t base = 0x4ca5c8 + 110u * static_cast<uint32_t>(type);
        return {exe->i32(base + 0x10), exe->i32(base + 0x0c)};
    }
    int32_t subcell_class(int32_t bank, int32_t tile, int32_t index) const {
        uint32_t base = (bank == 1) ? 0x4c7328u : (bank == 2 ? 0x4c7568u : 0x4c70b8u);
        return exe->byte(base + 16u * static_cast<uint32_t>(tile) + static_cast<uint32_t>(index));
    }
    bool scenery_allows_movement(int32_t scenery) const {
        return exe->byte(0x4c77a8u + static_cast<uint32_t>(scenery)) != 0;
    }
};

struct StatusEntry {
    int32_t entity = 0;
    int32_t kind = 0;
    int32_t timer = 0;
    int32_t copy = 0;

    StatusEntry() = default;
    StatusEntry(int32_t e, int32_t k, int32_t t = 0) : entity(e), kind(k), timer(t), copy(t) {}
};

struct WallMaps {
    std::array<uint8_t, 16384> defensive{};
    std::array<uint8_t, 16384> offensive{};
    std::array<uint8_t, 16384> type1f{};
    std::array<uint8_t, 16384> type20{};
    std::array<uint8_t, 16384> ruin_walls{};
    std::array<uint8_t, 16384> paths_bitmap{};

    void load_from_map(const WarMap& map);
};

enum class PathHandler : int32_t {
    Replace = 0,
    Prepend = 1,
    Append = 2,
};

struct PathRequest {
    int32_t entity = 0;
    Cell start;
    Cell goal;
    int32_t parameter = 0;
    int32_t priority = 0;
    bool operator==(const PathRequest&) const = default;
};

struct MovementWorld;

// Seats and roster handed to MovementWorld::start_network_match
// (source/ww2/core/netplay/match_start.cpp).
struct NetworkMatchSetup {
    int32_t local_side = 1;      // 0x4b7a70
    bool is_host = false;        // 0x8d1da0
    uint8_t roster_count = 0;    // 0x8d1dc0
    uint32_t host_id = 0;        // 0x8d1db8
    uint32_t seed = 0;           // 0x4c5e80
    std::array<uint8_t, 4> slot_kind{};          // slot table +0
    std::array<uint32_t, 4> slot_player{};       // slot table +1
    std::array<uint32_t, 4> slot_participant{};  // slot table +10
    std::array<uint8_t, 4> seat_production{};    // lobby seat +0x30
    std::array<uint8_t, 4> seat_stance{};        // lobby seat +0x31
    std::array<uint32_t, 8> roster_ids{};        // roster +0, local first
    std::array<std::string, 8> roster_names{};   // roster +8
};

struct PathQueue {
    std::vector<PathRequest> requests;

    static int32_t priority(int32_t entity, const MovementWorld& world);
    bool request(int32_t entity, Cell start, Cell goal, int32_t parameter, const MovementWorld& world);
    void insert(const PathRequest& req);
    void remove_requests(int32_t entity);
    std::optional<PathRequest> pop();
};

struct CellSearchResult {
    int32_t code = 0;
    bool delivered = false;
    std::optional<std::vector<Cell>> path;
};

struct Selection {
    int32_t head = 0;
    int32_t count = 0;
    int32_t portrait = 0;
    int32_t refresh_flags = 0;
};

struct SubmenuRecord {
    uint8_t kind = 0;
    int32_t index = 0;
    int32_t restrictions = 0;
    int32_t frame = 0;
    bool operator==(const SubmenuRecord&) const = default;
};

struct CommandBarState {
    int32_t submenu = 0;                 // dword 0x7433a8
    int32_t targeting_placement = 0;     // dword 0x4c6158
    int32_t targeting_line = 0;          // dword 0x4c615c
    uint8_t placement_type = 0;          // byte 0x708d60
    uint8_t placement_preview_color = 0; // byte 0x74338d
    std::array<int32_t, 4> placement_rectangle{}; // dwords 0x5c6d00..0x5c6d0c
    uint8_t line_preview_ready = 0;      // byte 0x4c5ff0
    Cell line_preview_start{0, 0};       // signed words 0x72916c/0x72916e
    Cell line_preview_end{0, 0};         // signed words 0x729168/0x72916a
    int32_t line_preview_color = 0;      // dword 0x716060
    uint8_t waypoint_count = 0;          // 0x729140
    uint8_t waypoint_limit = 5;          // 0x74338c
    bool waypoint_limit_reached = false; // byte 0x716064
    std::array<Cell, 5> waypoints{};     // 0x729150
    int32_t patrol = 0;                  // dword 0x4c6198
    int32_t spell_entity = 0;            // word 0x4c5f70
    int32_t previous_panel = 0;          // dword 0x4c6168
    int32_t panel = 7;                   // dword 0x4c6170
    int32_t page = 0;                    // dword 0x4c6160
    int32_t projects_page = 0;           // dword 0x4c6164
    int16_t portrait_cycle_cursor = 0;   // word 0x4c6b94
    int32_t inspected_entity = 0;        // dword 0x5c6d14
    std::array<int32_t, 4> panel_counters{}; // 0x716070..0x71607c
    std::array<int32_t, 4> stance_rectangle{}; // 0x743300..0x74330c
    std::array<int32_t, 10> skill_rows{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1}; // 0x5c6d20..0x5c6d44
    std::array<SubmenuRecord, 27> panel_records{};
    int32_t building_command = 0;        // dword 0x5c44e4
    int32_t selected_action = 0;         // dword 0x4c94d8
    int32_t display_count = 0;           // dword 0x4c6128
    int32_t display_offset = 0;          // dword 0x4c6124
    int32_t display_dirty = 1;           // dword 0x4c612c
    std::array<uint8_t, 90> display_entries{}; // 0x5c4460
    int32_t talk_pending = 0;            // byte 0x4c5fec
    // Command ring 0x487d00 / 0x489e40
    int32_t ring_kind = 0;               // dword 0x4c94c0
    uint32_t ring_mask = 0;              // dword 0x4c94c4
    int32_t ring_bit = 0;                // dword 0x4c94c8
    int32_t ring_count = 0;              // dword 0x4c94cc
    int32_t ring_4c94d0 = 0;
    int32_t ring_4c94d4 = 0;
    int32_t ring_icon_x = 0;
    int32_t ring_icon_y = 0;
    int32_t ring_x = 0;
    int32_t ring_y = 0;
};

struct SubmenuClickFields {
    uint8_t kind = 0;
    int32_t index = 0;
    int32_t restrictions = 0;
};

struct SubmenuHit {
    int32_t slot = 0;
    int32_t column = 0;
    int32_t row = 0;
};

struct ConstructionSubmenuEntry {
    int32_t kind = 0;
    int32_t index = 0;
    int32_t restrictions = 0;
    bool dimmed = false;
    int32_t icon_offset_x = 2;
    bool operator==(const ConstructionSubmenuEntry&) const = default;
};

struct SpriteHitTable {
    struct Entry {
        int32_t entity = 0;
        int32_t top = 0;
        int32_t left = 0;
        int32_t bottom = 0;
        int32_t right = 0;
    };
    int32_t read_bank = 0;
    std::array<Entry, 512> entries{};

    void begin_frame();
    static int32_t bucket(int32_t x, int32_t y);
    bool submit(int32_t id, int32_t sprite_x, int32_t sprite_y,
                const EntityTable& entities, const MovementTables& tables);
    std::optional<int32_t> hit(int32_t x, int32_t y, Cell camera,
                               const EntityTable& entities,
                               const std::array<int32_t, 16384>& occupants) const;
};

struct WorldSubmission {
    enum class Kind { Sprite, Overlay, Error };
    Kind kind = Kind::Sprite;
    int32_t site = 0;
    std::vector<int32_t> args;
    bool operator==(const WorldSubmission&) const = default;
};

struct WorldDrawOptions {
    int32_t health_bars = 1;
    int32_t roofs_hidden = 0;
    int32_t pulse = 0;
    bool operator==(const WorldDrawOptions&) const = default;
};

struct MissionCursorState {
    uint32_t res_id = 0x80010264u;
    bool animated = false;
    bool operator==(const MissionCursorState&) const = default;
};

struct WallLineAnchor {
    int32_t x = 0;
    int32_t y = 0;
    int16_t camera_x = 0;
    int16_t camera_y = 0;
    bool operator==(const WallLineAnchor&) const = default;
};

struct WallLineDraw {
    Cell start{0, 0};
    Cell end{0, 0};
    int32_t color = 0;
    bool operator==(const WallLineDraw&) const = default;
};

struct DragSelectRect {
    int16_t min_x = 0;
    int16_t min_y = 0;
    int16_t max_x = 0;
    int16_t max_y = 0;
    bool operator==(const DragSelectRect&) const = default;
};

struct TopHUDDraw {
    int32_t kind = 0; // 0 sprite, 1 fill, 2 literal text, 3 resource text, 4 border, 5 building action
    std::vector<int32_t> values;
    std::array<int32_t, 4> clip{0, 0, 640, 480};
    std::string text;
    bool operator==(const TopHUDDraw&) const = default;
};

struct BuildingActionDraw {
    bool opaque = false;
    int32_t resource = 0;
    int32_t frame = 0;
    int32_t x = 0;
    int32_t y = 0;
    bool operator==(const BuildingActionDraw&) const = default;
};

struct HUDTickState {
    int32_t portrait_countdown = 0;
    uint8_t kill_countdown = 0;
    uint8_t attack_countdown = 0;
    uint8_t top_refresh = 0;
    uint8_t secondary_refresh = 0;
    uint8_t selection_refresh = 0;

    bool advance(int32_t random700, int32_t random7, int32_t mode, uint16_t gate, uint32_t& refresh);
    static int32_t border_color(uint8_t phase);
};

struct ListOverlayRecord {
    std::vector<uint8_t> text;
    int32_t percent = 0;
    bool operator==(const ListOverlayRecord&) const = default;
};

struct ListOverlayDraw {
    enum class Kind { Cursor, Text, ResourceText, Fill };
    Kind kind = Kind::Cursor;
    int32_t a = 0, b = 0, c = 0, d = 0, e = 0;
    uint32_t res_id = 0;
    std::vector<uint8_t> text_bytes;

    static ListOverlayDraw cursor(int32_t x, int32_t y) {
        ListOverlayDraw r; r.kind = Kind::Cursor; r.a = x; r.b = y; return r;
    }
    static ListOverlayDraw text(std::vector<uint8_t> t) {
        ListOverlayDraw r; r.kind = Kind::Text; r.text_bytes = std::move(t); return r;
    }
    static ListOverlayDraw resource_text(uint32_t id) {
        ListOverlayDraw r; r.kind = Kind::ResourceText; r.res_id = id; return r;
    }
    static ListOverlayDraw fill(int32_t x, int32_t y, int32_t w, int32_t h, int32_t color) {
        ListOverlayDraw r; r.kind = Kind::Fill; r.a = x; r.b = y; r.c = w; r.d = h; r.e = color; return r;
    }
};

struct NoticeQueue {
    static constexpr size_t kSlotSize = 90;
    static constexpr size_t kTimerBase = 360;
    static constexpr size_t kSize = 368;
    std::array<uint8_t, kSize> bytes{};

    uint16_t timer(size_t slot) const {
        return static_cast<uint16_t>(bytes[kTimerBase + 2 * slot]) |
               static_cast<uint16_t>(static_cast<uint16_t>(bytes[kTimerBase + 2 * slot + 1]) << 8);
    }
    void set_timer(size_t slot, uint16_t value) {
        bytes[kTimerBase + 2 * slot] = static_cast<uint8_t>(value & 0xffu);
        bytes[kTimerBase + 2 * slot + 1] = static_cast<uint8_t>((value >> 8) & 0xffu);
    }
    void clear() { bytes.fill(0); }
    void push(const std::vector<uint8_t>& text, int32_t duration);
    std::vector<std::pair<int32_t, std::vector<uint8_t>>> tick();
private:
    void shift(uint16_t last_timer);
};

struct KeyModifiers {
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool operator==(const KeyModifiers&) const = default;
};

struct KeyboardState {
    bool hud_visible = true;
    int32_t scroll_speed = 0;
    int32_t redraw_argument = 0;
    int32_t music_track = 0;
    int32_t sound_enabled = 1;
    int32_t sound_volume = 0;
    int32_t input_block_a = 0;
    int32_t dialog = 0;
    uint8_t dialog_byte_4c5e70 = 0;
    int32_t overlay_key = 0;
    int32_t dword_4c6118 = 0;
    uint8_t chat_active = 0;
    uint8_t chat_done = 0;
    uint8_t chat_limit = 0;
    int32_t chat_pending = 0;
    std::array<uint8_t, 101> chat_text{};
    int32_t right_held = 0;
    uint8_t portrait_right_press = 0;
    std::array<int16_t, 4> press{-1, -1, 0, 0};
};

struct AllianceEntry {
    int32_t side = 0;
    bool allied = false;
    int32_t key = 0;
    bool operator==(const AllianceEntry&) const = default;
};

enum class WorldClickResult { Handled, GroundDispatched };

struct CameraUpdate {
    std::optional<int32_t> redraw;
    bool refresh_all = false;
    bool operator==(const CameraUpdate&) const = default;
};

std::vector<std::array<int32_t, 3>> original_hud_text_glyphs(
    const std::string& text, const std::vector<uint8_t>& font, int32_t x, int32_t y, int32_t width);
std::vector<std::array<int32_t, 3>> original_text_glyphs(
    const std::vector<uint8_t>& codes, const std::vector<uint8_t>& font, int32_t x, int32_t y);
std::vector<uint8_t> list_overlay_format(const std::vector<uint8_t>& format, const std::vector<uint8_t>& arg);

struct NetworkOrder {
    uint32_t tick = 0;
    uint16_t entity = 0;
    uint16_t message = 0;
    uint16_t argument = 0;
    uint16_t value = 0;
    bool operator==(const NetworkOrder&) const = default;
};

struct NetworkOrderQueue {
    uint32_t tick = 0;
    int32_t local_slot = 0;
    uint8_t slot_count = 0;
    std::array<std::vector<NetworkOrder>, 8> pending;
    std::vector<NetworkOrder> outgoing;
    uint8_t outgoing_count = 0;

    bool receiving() const { return slot_count != 0; }
    void set_receiving(bool on) { slot_count = on ? std::max<uint8_t>(slot_count, 1) : 0; }
    std::vector<NetworkOrder> take_due_orders();
    bool enqueue(const NetworkOrder& order, int32_t slot);
};

struct LockstepTurnPacket {
    uint8_t slot = 0;
    uint32_t tick = 0;
    uint32_t checksum = 0;
    std::vector<NetworkOrder> orders;

    std::vector<uint8_t> encode() const;
    static std::optional<LockstepTurnPacket> decode(const std::vector<uint8_t>& b);
};

struct LockstepSession {
    std::vector<int32_t> active_slots;
    int32_t local_slot = 0;
    std::unordered_map<uint32_t, std::unordered_map<int32_t, uint32_t>> received_turns;

    LockstepSession(std::vector<int32_t> slots, int32_t local)
        : active_slots(std::move(slots)), local_slot(local) {
        std::sort(active_slots.begin(), active_slots.end());
    }
    void record_turn(int32_t slot, uint32_t tick, uint32_t checksum) {
        received_turns[tick][slot] = checksum;
    }
    bool is_ready(uint32_t tick) const {
        auto it = received_turns.find(tick);
        if (it == received_turns.end()) return false;
        for (int32_t s : active_slots) {
            if (it->second.find(s) == it->second.end()) return false;
        }
        return true;
    }
    bool has_desync(uint32_t tick) const {
        auto it = received_turns.find(tick);
        if (it == received_turns.end() || it->second.empty()) return false;
        bool has_first = false;
        uint32_t first_val = 0;
        for (int32_t s : active_slots) {
            auto sit = it->second.find(s);
            if (sit == it->second.end()) continue;
            if (!has_first) { first_val = sit->second; has_first = true; }
            else if (sit->second != first_val) return true;
        }
        return false;
    }
    void consume(uint32_t tick) { received_turns.erase(tick); }
};

struct Shot {
    int32_t cls = 0;
    int32_t x = 0, y = 0;
    int32_t end_x = 0, end_y = 0;
    int32_t kind = 0;
    int32_t step_x = 0, step_y = 0;
    int32_t facing = 0;
    int32_t frames = 0;
    int32_t shooter = 0;
    int32_t target = 0;
    int32_t anim = 0;
    bool operator==(const Shot&) const = default;
};

struct BeamLine {
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint8_t color = 0;
    int32_t layer = 0;
    bool operator==(const BeamLine&) const = default;
};

struct AIBuildPlan {
    int32_t x = 0, y = 0;
    uint8_t status = 0;
    std::array<int32_t, 36> grid{};
};

struct PendingBuildingGhost {
    int32_t id = 0, x = 0, y = 0, type = 0;
    int32_t width = 0, height = 0;
    int32_t graphic = 0, remembered = 0, fp_dword = 0;
};

enum class ProductionActionKind {
    BuildBuilding,
    UpgradeBuilding,
    ProduceUnit,
    TrainUnit,
    Research,
};

struct ProductionAction {
    ProductionActionKind kind = ProductionActionKind::BuildBuilding;
    int32_t param = 0;
    int32_t cost = 0;
    int32_t influence_cost = 0;
    bool affordable = false;
    int32_t label_resource_id = 0;
};

enum class ChatBodyKind { Resource, Piggy, Text };

struct ChatLine {
    std::optional<int32_t> sender;
    ChatBodyKind body_kind = ChatBodyKind::Text;
    uint32_t resource_id = 0;
    std::vector<uint8_t> text;
    int32_t duration = 0xa0;
};

struct ChatEvaluation {
    ChatLine line;
    std::vector<std::vector<int32_t>> calls;
};

struct ChatPacket {
    std::optional<int32_t> side;
    std::vector<uint8_t> bytes;
};

struct KeyEffect {
    enum class Kind {
        Redraw, VersionNotice, AllianceList, GameSpeed, Music, Screenshot,
        Overlay, Sound, CursorShow, BoxSelectPoint, Chat, DialogNo
    };
    Kind kind = Kind::Redraw;
    int32_t a = 0, b = 0;
    uint32_t res_id = 0;
    std::vector<std::vector<AllianceEntry>> alliances;
    std::shared_ptr<ChatEvaluation> chat_eval;
    std::vector<ChatPacket> chat_packets;

    static KeyEffect redraw(int32_t arg) { KeyEffect e; e.kind = Kind::Redraw; e.a = arg; return e; }
    static KeyEffect version_notice() { KeyEffect e; e.kind = Kind::VersionNotice; return e; }
    static KeyEffect alliance_list(std::vector<std::vector<AllianceEntry>> l) {
        KeyEffect e; e.kind = Kind::AllianceList; e.alliances = std::move(l); return e;
    }
    static KeyEffect game_speed(int32_t s) { KeyEffect e; e.kind = Kind::GameSpeed; e.a = s; return e; }
    static KeyEffect music(int32_t t) { KeyEffect e; e.kind = Kind::Music; e.a = t; return e; }
    static KeyEffect screenshot() { KeyEffect e; e.kind = Kind::Screenshot; return e; }
    static KeyEffect overlay(int32_t m) { KeyEffect e; e.kind = Kind::Overlay; e.a = m; return e; }
    static KeyEffect sound(uint32_t id, int32_t vol) { KeyEffect e; e.kind = Kind::Sound; e.res_id = id; e.a = vol; return e; }
    static KeyEffect cursor_show() { KeyEffect e; e.kind = Kind::CursorShow; return e; }
    static KeyEffect box_select_point(int32_t x, int32_t y) { KeyEffect e; e.kind = Kind::BoxSelectPoint; e.a = x; e.b = y; return e; }
    static KeyEffect chat(const ChatEvaluation& ev, std::vector<ChatPacket> pkts);
    static KeyEffect dialog_no() { KeyEffect e; e.kind = Kind::DialogNo; return e; }
};

struct ScriptValue {
    int32_t kind = 0; // 0=int, 1=entities, 2=op, 4=cell, 5=nested
    int32_t int_val = 0;
    int16_t cell_x = 0, cell_y = 0;
    std::vector<int32_t> entities_val;
    std::vector<ScriptValue> nested_val;

    static ScriptValue make_int(int32_t v) { ScriptValue s; s.kind = 0; s.int_val = v; return s; }
    static ScriptValue make_entities(std::vector<int32_t> e) { ScriptValue s; s.kind = 1; s.entities_val = std::move(e); return s; }
    static ScriptValue make_op(int32_t v) { ScriptValue s; s.kind = 2; s.int_val = v; return s; }
    static ScriptValue make_cell(int16_t x, int16_t y) { ScriptValue s; s.kind = 4; s.cell_x = x; s.cell_y = y; return s; }
    std::optional<int32_t> integer() const {
        if (kind == 0 || kind == 2) return int_val;
        return std::nullopt;
    }
};

struct ScriptTeam {
    int32_t condition = 0;
    int32_t action = 0;
    std::vector<ScriptValue> payload;
    std::vector<int32_t> members;
    uint8_t one_shot = 0;
    int32_t deferred = 0;
};

struct MovementWorld {
    static constexpr int32_t kWidth = WarMap::kSide;
    static constexpr int32_t kHeight = WarMap::kSide;
    static constexpr int32_t width = kWidth;
    static constexpr int32_t height = kHeight;

    enum class MissionOutcome { Ongoing, Victory, Defeat };

    MovementTables tables;
    WarMap map;
    std::array<int32_t, 16384> occupants{};
    std::unordered_map<int32_t, int32_t> scenery_changes;
    VisibilityMemory visibility;
    WallMaps wall_maps;
    uint8_t wall_sprite_option = 0; // 0x4d0aec
    int32_t live_entity_head = 0;   // 0x4c60fc
    int32_t ionic_brakus_head = 0;  // 0x4cf0c4
    bool formation_modifier = false;
    int32_t space_key_4c61a4 = 0;

    Cell camera_cell{0, 0};
    int32_t local_player = 1;
    std::optional<NetworkOrderQueue> network_orders;
    bool fast_repair = false;
    int32_t game_speed_setting = 3;
    int32_t speed_tables_465530 = 4;
    int32_t session_mode = 0;

    std::array<uint8_t, 5> side_setup_factions{};
    std::array<uint8_t, 5> session_factions{};
    std::array<int32_t, 5> participant_ids{};
    uint8_t network_slot_count_8d1dc0 = 0;
    std::array<uint32_t, 4> network_slot_ticks_8ea665{};
    uint32_t network_min_tick_8ea6d4 = 0;
    std::array<uint32_t, 4> network_player_ids_8d1dc1{};
    uint32_t network_host_id_8d1db8 = 0;

    int32_t campaign_faction = 0;
    int32_t campaign_mission = 0;

    std::array<Shot, 255> shots{};
    std::vector<Shot> drawn_shots;
    std::vector<BeamLine> drawn_beams;

    int32_t hud_order_mode = 0;
    int32_t difficulty = 2;
    int32_t mission_index = 0;
    bool loading_level = false;
    int32_t save_kind = 0;
    std::array<uint8_t, 0x4000> terrain_map_4eb070{};
    std::array<uint8_t, 0xa00> hero_roster_8b0a30{};
    std::array<uint8_t, 0x1e00> hero_cargo_74d3e0{};
    WarsavRuntimeState warsav_state;
    WarsavMemory hall_memory;
    std::vector<int32_t> hall_dialog_requests;
    std::vector<HallEffect> hall_effects;
    uint8_t hall_dirty_4dc798 = 0;
    uint32_t hall_frame_deadline_4c6154 = 0;
    bool hall_left_held_4c67c0 = false;
    bool hall_right_held_4c67c4 = false;

    uint8_t reload_flag_4bbdc4 = 0;
    int32_t live_entity_count_4cf954 = 0;
    std::array<uint8_t, 9> session_slot_flags_8ea652{};
    int32_t mission_flag_6180 = 0, mission_flag_5e6c = 0;
    int32_t mission_flag_617c = 0, mission_flag_6184 = 0;
    int32_t talk_side_4c5f98 = 0, dword_4c6d3c = 0, dialog_4c5e68 = 0, counter_4b303c = 0;
    std::array<int32_t, 12> roll_row_4c8900{};
    std::array<int32_t, 12> roll_index_573850{};
    int32_t friendly_fire_4bbd80 = 0, option_4bbd70 = 0, flags_579450 = 0;
    uint8_t cheat_byte_4c5fa4 = 0, cheat_byte_4c5fac = 0, cheat_byte_4c5fb4 = 0;
    uint8_t mission_flag_5ea0 = 0, mission_branch_4b3040 = 0, mission_flag_4b3044 = 0;
    int32_t script_entity_4d2778 = 0;
    Cell level_goal_cell{0, 0};
    bool tutorial_mode = false;
    int32_t death_script = 0;
    int32_t scenario_byte_4c5e9c = 0;
    int32_t overlord_gate_4c5eac = 0;
    uint8_t scenario_byte_8cd440 = 0;
    bool custom_scenario_4c6174 = false;
    uint8_t leader_type_4c5588 = 0;
    int32_t kill_tally_4c5ea4 = 0;
    int32_t campaign_latch_8eea6a = 0, campaign_latch_8eea6e = 0;

    /// Flat 13 x 1,762-byte player table (0x8ee7c0..0x8f3a58).
    PlayerTable players;
    bool alternate_resource_rules = false;
    bool network_game_active = false;
    int32_t last_created_unit = 0;
    int32_t local_working_flag = 0;
    uint32_t hud_attack_countdown = 0;
    uint32_t hud_kill_countdown = 0;
    int32_t hud_frame_4 = 0;
    uint32_t hud_random_clock = 0;
    uint32_t hud_random_seed_base = 0;

    // Computer-player blocks 0x579460 + 0x6400 * side.
    std::array<int32_t, 13> computer_player_mode{};
    std::array<int32_t, 13> computer_player_side{};
    std::array<int32_t, 13> computer_player_flags{};
    std::array<int32_t, 13> ai_attack_ready{};
    std::array<int32_t, 13> ai_slot_mask{};
    std::array<int32_t, 13> ai_tech_mask{};
    std::array<int32_t, 13> ai_enhance_mask{};
    std::array<std::array<int32_t, 12>, 13> ai_target_03{};
    std::array<std::array<int32_t, 160>, 13> ai_slot_disabled{};
    std::array<std::array<int32_t, 160>, 13> ai_slot_base_weight{};
    std::array<std::array<int32_t, 160>, 13> ai_slot_bonus_weight{};
    std::array<std::array<int32_t, 160>, 13> ai_slot_entities{};
    std::array<std::unordered_map<int32_t, AIBuildPlan>, 13> ai_build_plans;
    std::array<int32_t, 13> ai_attack_enabled{};
    std::array<int32_t, 13> ai_cyber_pending{};
    std::array<std::array<int32_t, 12>, 13> ai_target_18{};

    int32_t possession_marker = 0;
    bool had_initial_leader = false;
    bool alliances_ignored = false;
    bool order_costs_enforced = true;
    int32_t hud_word_4c94bc = 0;
    std::vector<PendingBuildingGhost> pending_building_ghosts;
    bool live_mission_mode = false;

    EntityTable entities;
    std::array<std::array<uint8_t, 0x800>, 8> bitmaps{};
    std::vector<StatusEntry> status_entries;
    RegionMap regions;
    std::unordered_map<int32_t, std::vector<Cell>> paths;
    std::vector<std::pair<int32_t, int32_t>> unported_calls;
    std::vector<std::pair<int32_t, int32_t>> diagnostics;

    uint32_t ambient_sound_mask = 0;
    int32_t background_music_track = 0;
    PathQueue pending_requests;
    bool animated_this_frame = false;
    int32_t random_value = 99;
    std::optional<CRand> movement_rng;
    Selection selection;
    CommandBarState command_bar;
    SpriteHitTable sprite_hits;
    bool hit_frame_available = false;
    bool hit_frame_recorded = false;
    bool records_world_draws = false;
    WorldDrawOptions world_draw_options;
    std::vector<WorldSubmission> world_draws;
    std::array<uint8_t, 4096> sight_grid{};
    int32_t list_overlay_mode = 0;
    std::vector<ListOverlayRecord> list_overlay_records;
    NoticeQueue notices;
    std::array<std::array<int16_t, 18>, 10> hotkey_groups{};
    std::vector<std::optional<ScriptTeam>> teams = std::vector<std::optional<ScriptTeam>>(50);
    std::unordered_map<int32_t, std::vector<int32_t>> entity_teams;
    std::unordered_map<int32_t, std::vector<int32_t>> shared_unit_lists;
    std::unordered_map<int32_t, std::vector<ScriptValue>> unit_callback_payloads;
    bool shift_key_state = false;

    CampaignRestrictions restrictions;
    std::vector<uint8_t> restricted_race1;
    std::vector<uint8_t> restricted_race2;
    std::vector<uint8_t> restricted_race3;
    std::vector<uint8_t> restricted_race4;
    int32_t target_marker = 0;
    int32_t target_marker_timer = 0;
    std::optional<Cell> ground_marker;

    // Callbacks (front-end / test seams)
    std::function<void(uint32_t, int32_t)> on_movement_notice;
    std::function<void(uint32_t, int32_t, int32_t)> on_movement_formatted_notice;
    std::function<void(uint32_t, int32_t)> on_movement_sound;
    std::function<void(const SoundCue&)> on_sound_cue;
    std::function<void(const MusicCue&)> on_music_cue;
    std::function<void()> on_hud_panel_reset;
    std::function<void(int32_t)> on_building_ghost;
    std::function<bool(int32_t, int32_t, int32_t)> on_submenu_dispatch;

    // Construction
    MovementWorld(const WarMap& map, const Executable& exe);

    // Basic accessors & helpers
    bool in_map(int32_t x, int32_t y) const { return x >= 0 && y >= 0 && x < kWidth && y < kHeight; }
    int32_t scenery(int32_t cell) const;
    int32_t player_i32(int32_t side, size_t off) const { return players.i32(side, off); }
    void set_player_i32(int32_t side, size_t off, int32_t v) { players.set_i32(side, off, v); }
    void add_player_i32(int32_t side, size_t off, int32_t delta) { players.add_i32(side, off, delta); }
    int32_t player_flags(int32_t side) const { return players.i32(side, 0x32e); }
    void set_player_flags(int32_t side, int32_t v) { players.set_i32(side, 0x32e, v); }
    int32_t player_order_counter(int32_t side) const { return players.i32(side, 0x316); }
    void set_player_order_counter(int32_t side, int32_t v) { players.set_i32(side, 0x316, v); }
    int32_t player_unload_counter(int32_t side) const { return players.i32(side, 0x2fe); }
    void set_player_unload_counter(int32_t side, int32_t v) { players.set_i32(side, 0x2fe, v); }

    int32_t rand_next();
    int32_t rand() { return rand_next(); }
    int32_t campaign_death_script(int32_t faction, int32_t mission) const;
    void remove_from_hotkey_groups(int32_t e);
    void remove_from_teams(int32_t e);
    void prune_shared_unit_list(int32_t e);
    void set_flag(int32_t e, size_t offset, int32_t mask, bool on);

    // Core movement & passability (world.cpp)
    int32_t terrain_class(int32_t x, int32_t y) const;
    int32_t occupant(int32_t category, int32_t x, int32_t y) const;
    bool building_admits(int32_t id, int32_t x, int32_t y) const;
    int32_t status_index(int32_t entity, int32_t kind) const;
    bool flyer_blocks(int32_t mover, int32_t x, int32_t y) const;
    bool passable(int32_t mover, int32_t x, int32_t y, bool check = false) const;
    bool fits(int32_t mover, int32_t x, int32_t y, bool check = false) const;
    void build_passability_bitmaps();
    void refresh_cell(int32_t x, int32_t y);
    void release(int32_t entity, int32_t flag);
    bool clear_line(Cell a, Cell b, int32_t bitmap) const;
    int32_t bitmap_index(int32_t id) const;
    std::optional<Cell> waypoint(int32_t entity, Cell start, Cell goal) const;
    static bool is_set(const std::array<uint8_t, 0x800>& bitmap, int32_t x, int32_t y);
    void update_coarse_resource_mask(int32_t x, int32_t y);

    // Visibility (visibility.cpp)
    std::unordered_set<int32_t> update_sight_40cb50(std::unordered_set<int32_t>& explored, bool reset_detection = true);

    // Regions (regions.cpp)
    void build_region_map();
    void register_bridge(int32_t object, bool compact);
    bool regions_connected(int32_t a, int32_t b) const;
    bool can_reach(int32_t x1, int32_t y1, int32_t x2, int32_t y2) const;
    Cell clip_to_reachable(Cell from, Cell to) const;

    // Cell search (cell_search.cpp)
    bool search_passable(int32_t e, Cell p) const;
    int32_t step_cost(Cell a, Cell b, int32_t e) const;
    int32_t line_cost(int32_t e, Cell a, Cell b) const;
    bool holds_type_1d(Cell p) const;
    bool holds_blocking_unit(Cell p) const;
    int32_t closed_building(Cell p) const;
    Cell anchor(int32_t o) const;
    CellSearchResult cell_search(int32_t e, Cell from, Cell target);

    // Path setup (path_setup.cpp)
    void deliver(int32_t e, const std::optional<std::vector<Cell>>& list, PathHandler handler);
    Cell ring_search(Cell p, int32_t d, int32_t e, int32_t tx, int32_t ty) const;
    std::optional<Cell> near_building_cell(Cell p, int32_t d, int32_t e, int32_t ax, int32_t ay) const;
    int32_t route_entity(int32_t e, Cell from, Cell target, PathHandler handler);
    int32_t route_or_queue(int32_t e, Cell start, Cell target, PathHandler handler, PathQueue& queue);
    void path_set(int32_t e);
    void path_missing(int32_t e);
    void path_pass(PathQueue& queue);

    // Audio cues (audio.cpp)
    void emit_cell_sound(int32_t x, int32_t y, bool loop, int32_t res_id);
    void emit_spatial_sound(int32_t e, bool loop, int32_t res_id);
    void emit_death_sound(int32_t e, int32_t x, int32_t y);
    void emit_action_sound(int32_t e);
    void emit_side_sound(int32_t side, int32_t res_id);
    int32_t ambient_sound_bit(int32_t e) const;
    void emit_ambient_sound(int32_t e);
    void flush_ambient_sounds();
    static std::optional<int32_t> faction_music_track(int32_t faction, int32_t offset);
    static constexpr int32_t kMenuMusicTrack = 8;
    static int32_t mission_music_track(int32_t level_number);
    std::optional<int32_t> leader_event_voice(int32_t leader_type, int32_t event) const;

    // ===== Phase 3A: unit_update.cpp =====
    bool search_accepts(int32_t o, int32_t filter, int32_t owner) const;
    std::optional<std::vector<int32_t>> area_search(int32_t x, int32_t y, int32_t radius, int32_t filter, int32_t category, int32_t owner, bool stop) const;
    int32_t stealth_level(int32_t e) const;
    bool can_engage(int32_t e, int32_t c, bool check = false) const;
    int32_t engage_candidate(int32_t e, int32_t head, int32_t x, int32_t y) const;
    std::optional<int32_t> auto_engage_target(int32_t e);
    void steal_cargo(int32_t e);
    void heal_refresh(int32_t e, bool selected);
    void regenerate(int32_t e);
    void heal_passengers(int32_t e);
    void rally(int32_t e);
    void release_rally(int32_t e);
    void pick_up_item(int32_t e, int32_t item);
    void raid_arrival(int32_t e);
    void return_home(int32_t e);
    bool building_under(int32_t unit_class, int32_t x, int32_t y) const;
    void clear_selection_mark();
    void landing_arrival(int32_t e);

    // ===== Phase 3A: combat.cpp =====
    int32_t entity_value(int32_t e) const;
    int32_t entity_capacity(int32_t e) const;
    int32_t find_building_defender(int32_t source, int32_t b) const;
    bool damage(int32_t source, int32_t e, int32_t amount, bool armor, bool hit);
    void mark_fighting(int32_t e);
    void end_fighting(int32_t e);
    void clear_timed_effects(int32_t e, bool all);
    void kill_unit(int32_t e, bool drop);
    void drop_cargo(int32_t e, int32_t x, int32_t y);
    void remove_entity(int32_t e);
    void leave_vehicles(int32_t e);
    void disown_vehicle(int32_t v, int32_t owner);
    int32_t passenger_slots(int32_t v) const;
    void destroy_vehicle(int32_t v, int32_t source);
    void unload_order_arrival(int32_t v);
    bool unload_passengers(int32_t v, int32_t first, int32_t x, int32_t y);
    bool place_passenger(int32_t owner, int32_t v, int32_t p, int32_t x, int32_t y);
    static int32_t sign_facing(Cell a, Cell b);
    bool can_land_here(int32_t e);
    void release_cell(int32_t x, int32_t y);
    bool fire_passes(int32_t x, int32_t y, int32_t e) const;
    bool line_of_fire(Cell a, Cell b, int32_t e, int32_t t) const;
    bool line_of_fire_or_reroute(int32_t e, int32_t t);
    int32_t reload_time(int32_t e, int32_t kind);
    void reload_weapon(int32_t e);
    void attack(int32_t e);
    void spawn_shots(int32_t e, int32_t t);
    void create_shot(int32_t e, int32_t t, int32_t kind, int32_t spread);
    std::tuple<int32_t, int32_t, int32_t> side_shot_end(size_t i, int32_t spread, int32_t e, int32_t t, int32_t k) const;
    void shot_step(size_t i);
    void move_shot(size_t i);
    void release_shot(size_t i);
    void shot_frame();

    // ===== Phase 3A: area_damage.cpp =====
    int32_t roll_range(int32_t lo, int32_t hi);
    int32_t weapon_class(int32_t e) const;
    void area_damage(Cell cell, int32_t s, int32_t kind);
    uint32_t cell_distance(Cell a, Cell b) const;
    void chase_target(int32_t e, int32_t t);
    bool fires_projectile(int32_t e, int32_t r) const;
    void direct_hit(int32_t e, int32_t t, int32_t r);
    void hit_roll(int32_t e, int32_t t, int32_t r, int32_t a4);
    int32_t blast_roll(int32_t s, int32_t kind, int32_t w);
    int32_t side_flags(int32_t side) const;
    int32_t weapon_level(int32_t s) const;
    int32_t damage_bonus(int32_t d, int32_t s, int32_t t) const;
    void class3_attack(int32_t e, int32_t r);
    Cell scatter_attack(int32_t e, int32_t t, int32_t r);
    void emit_beam_lines(int32_t sx, int32_t sy, int32_t tx, int32_t ty, int32_t facing,
                         const std::array<std::pair<int32_t, int32_t>, 8>& orig,
                         uint8_t outer_color, uint8_t core_color, bool core_first);
    void melee_beam_attack(int32_t e, int32_t t, int32_t r);
    bool burnable_scenery(int32_t x, int32_t y) const;
    void line_attack(int32_t e, int32_t y, int32_t x);
    void dual_line_attack(int32_t e);
    int32_t within_order_range(int32_t e, Cell cell, int32_t r) const;
    void barrel_explosion(int32_t o);
    void offset_behind_aggressor(int32_t t, int32_t a, bool always);
    void retaliate(int32_t t, int32_t a, int32_t flag);
    void ai_hit_reaction(int32_t t, int32_t a, int32_t flag);
    bool can_buff(int32_t e) const;
    int32_t spell_school(int32_t e) const;
    int32_t wounded_ally(int32_t e, int32_t flag) const;
    bool no_friendly_in_box(int32_t e, int32_t owner, int32_t packed_cell, int32_t r) const;
    bool spell_reaction(int32_t e, int32_t a);
    bool other_slot_occupied(int32_t v, int32_t s) const;
    std::optional<Cell> flee_cell(int32_t e, Cell a) const;
    int32_t garrison_building(int32_t e) const;
    int32_t range_result(int32_t e, int32_t t, Cell aim) const;
    int32_t tower_redirect(int32_t u, int32_t a) const;
    bool flee_instead(int32_t u, Cell a);
    Cell aim_cell(int32_t e, int32_t t) const;
    void group_alarm(int32_t t, int32_t a, int32_t mode);

    // ===== Phase 3A: spells.cpp =====
    bool pay(int32_t side, int32_t a, int32_t b, int32_t c, int32_t d);
    void cast_arrival(int32_t e);
    std::optional<bool> cast_block_clear(int32_t x, int32_t y) const;
    void start_cast(int32_t e, int32_t kind, int32_t sub, uint32_t table);
    std::optional<int32_t> spawn_entity(int32_t type, int32_t category, int32_t quantity);
    int32_t caster_level(int32_t e) const;
    void cast_idle(int32_t e);
    void cast_effect(int32_t e);
    void continue_line(int32_t e, int32_t msg, int32_t x, int32_t y);
    void detector_frame(int32_t o);
    int32_t can_cast_special(int32_t idx, int32_t e) const;
    int32_t spell_range(int32_t e, Cell target, int32_t range) const;
    void spend_spell_mana(int32_t e, int32_t raw_cost);
    void special_attack(int32_t e, int32_t mode, int32_t x, int32_t y, int32_t check_target);
    int32_t run_spell_handler(int32_t idx, int32_t e, int32_t x, int32_t y);
    void regrow_scenery(int32_t x, int32_t y);
    int32_t random_summon(int32_t e, int32_t mana);

    // ===== Phase 3A: unit_step.cpp =====
    int32_t step_frames(int32_t speed) const;
    int32_t change_phase(int32_t speed) const;
    void add_status(int32_t e, int32_t time, int32_t kind);
    void remove_status(int32_t e, int32_t kind);
    void status_tick();
    int32_t link_slot(int32_t q, int32_t x, int32_t y) const;
    void remove_occupant(int32_t e, int32_t x, int32_t y);
    void insert_occupant(int32_t e, int32_t x, int32_t y);
    void move_unit(int32_t e, Cell from, Cell to);
    void set_order_mode(int32_t e, int32_t m);
    void stop_unit(int32_t e);
    void reserve_cell(int32_t x, int32_t y);
    std::pair<std::vector<int32_t>, std::vector<int32_t>> group_members(int32_t e) const;
    void pop_head(int32_t e);
    bool contains_target(int32_t target, Cell cell) const;
    bool target_near(int32_t target, Cell cur) const;
    bool cast_window(int32_t e, Cell cur, Cell a);
    bool reached(Cell cur, int32_t e);
    void phase_advance(int32_t e);
    void flight_animation(int32_t e, int32_t m);
    void animate(int32_t e);
    void animate_and_advance(int32_t e);
    bool step_passable(int32_t e, Cell p) const;
    bool step_passable_for_arrival(int32_t e, Cell p) const { return step_passable(e, p); }
    int32_t moving_blocker(Cell c) const;
    int32_t drop_path(int32_t e);
    void wait_blocked(int32_t e);
    void arrive_here(int32_t e);
    void cancel_target_order(int32_t e, int32_t argument);
    void remove_cargo_statuses(int32_t cargo, bool include_biased);
    void cancel_order(int32_t e, int32_t mode);
    void route_after_target_loss(int32_t e);
    std::optional<std::vector<int32_t>> targeters(int32_t cargo);
    void release_targeters_of(int32_t cargo);
    bool remove_cargo_item(int32_t cargo);
    bool remove_cargo(int32_t item, const std::function<void(MovementWorld&)>& before_removal) {
        before_removal(*this);
        return remove_cargo_item(item);
    }
    bool script_at_end(int32_t e) const;
    void continue_script(int32_t e);
    void finish_empty_path(int32_t e, Cell cur);
    void mode_eight(int32_t e, bool large, Cell cur);
    void step_unit(int32_t e);
    void blocked(int32_t e, Cell cur, Cell head, Cell next);
    void leave_building_cell(int32_t u);
    static int32_t block_direction(Cell a, Cell b);
    void step_large_unit(int32_t e);
    void death_animation(int32_t e, bool idle);
    void stance_idle(int32_t e);
    void idle_unit(int32_t e);
    void rescale_phase(int32_t e);
    bool object_affects_unit(int32_t object, int32_t e) const;
    bool object_contact(int32_t object, int32_t e, int32_t frame);
    int32_t ionic_brakus_distance(int32_t e) const;
    void append_owned_vehicle(int32_t id, int32_t side, size_t head, size_t previous);
    void acquire_vehicle(int32_t target, int32_t side);
    void refresh_multiplayer_leaders();
    int32_t boarding_sprite(int32_t e, int32_t side);
    void recruit_arrival(int32_t e);
    void recruit_unit(int32_t target, int32_t side, int32_t cost);
    void jump_landing(int32_t e);
    bool approach_vehicle(int32_t e);
    void update_unit(int32_t e, int32_t frame);
    void movement_frame(int32_t frame);

    // ===== Phase 3A: standing_orders.cpp =====
    void standing_order(int32_t e, int32_t frame);
    void standing_tail(int32_t e, int32_t frame, bool save_mode);
    bool route_and_set(int32_t e, Cell start, Cell goal);
    void standing_raid(int32_t e, int32_t frame);
    bool line_crosses_water(Cell from, Cell to) const;
    bool line_crosses_impassable(Cell from, Cell to) const;
    Cell patrol_waypoint(int32_t e);
    std::optional<Cell> explore_waypoint(int32_t e);
    void explore_step(int32_t e);
    void standing_patrol(int32_t e, int32_t frame);
    void standing_garrison(int32_t e, int32_t frame);
    void standing_cast_at(int32_t e, int32_t frame, int32_t cast_mode, int32_t sub, uint32_t table);
    void standing_wall(int32_t e, int32_t frame);
    void standing_convoy(int32_t e, int32_t frame);
    void standing_land(int32_t e, int32_t frame);
    void standing_move(int32_t e, int32_t frame);
    void standing_leader(int32_t e, int32_t frame);
    void standing_drop(int32_t e, int32_t frame);
    void standing_build(int32_t e, int32_t frame);
    void standing_train(int32_t e, int32_t frame);
    void train_at_building(int32_t e, int32_t frame);
    void standing_request(int32_t e, int32_t frame);
    void standing_leave(int32_t e, int32_t frame);
    void standing_enhance(int32_t e, int32_t frame);
    void walk_to_building(int32_t e, int32_t b);
    void enhance_at_building(int32_t e, int32_t frame);
    void standing_repair_site(int32_t e, int32_t frame);
    void cyber_at_building(int32_t e, int32_t frame);
    void standing_cyber(int32_t e, int32_t frame);
    static bool building_kind_matches(int32_t type, int32_t kind);
    int32_t search_buildings(int32_t kind, int32_t x, int32_t y, int32_t owner, bool entry_test) const;
    int32_t nearest_building_of_kind(int32_t kind, int32_t x, int32_t y, int32_t owner) const;
    int32_t reachable_building_of_kind(int32_t kind, int32_t x, int32_t y, int32_t side) const;
    bool touches_building(int32_t e, int32_t b) const;
    void move_off_building(int32_t e);
    void train_idle(int32_t e, bool enhance);
    void cyber_idle(int32_t e);
    void research_idle(int32_t e);
    bool draw_technology(int32_t side);
    void grant_research_resources(int32_t e);
    void cyber_level_idle(int32_t e);
    void lower_stats(int32_t e);
    void owner_power_expired(int32_t e, int32_t bit);
    void timed_animation_idle(int32_t e);
    int32_t merge_partner(int32_t e) const;
    void merge_idle(int32_t e);
    int32_t unit_race(int32_t e) const;
    void raise_stats(int32_t e);
    int32_t building_type_plus_one(int32_t x, int32_t y) const;
    void wander_hook(int32_t e);
    void wander(int32_t e, bool follow, std::optional<int32_t> toward);
    void standing_ai_move(int32_t e, int32_t frame, bool is_order18);
    bool has_active_builder(int32_t id) const;
    uint8_t check_ai_build_site(int32_t e, int32_t k, int32_t X, int32_t Y) const;
    void standing_build_plan(int32_t e, int32_t frame);
    bool has_nearby_resource(int32_t u) const;
    int32_t nearest_resource_ally(int32_t side, int32_t e) const;
    void standing_ai_worker(int32_t e, int32_t frame);

    // ===== Phase 3A: post.cpp =====
    void post(int32_t e, int32_t msg, int32_t a, int32_t b, bool immediate = true);
    void building_post(int32_t e, int32_t msg, int32_t a, int32_t b);
    bool unit_pre_switch(int32_t e, int32_t msg, int32_t a, int32_t b);
    void player_victory(int32_t side);
    void player_defeat(int32_t e, bool quit);
    void drop_network_slot(int32_t slot);
    int32_t group_slowest_speed(int32_t e) const;
    void roll_player_table(int32_t e);
    int32_t place_vehicle(int32_t type, int32_t x, int32_t y, int32_t hp, int32_t side);
    void invulnerable(int32_t e);
    void blocked_post(int32_t e, int32_t msg, int32_t a);
    void apply_bits(int32_t e, size_t offset, int32_t bits, int32_t op);
    void order_tail(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y, bool route);
    void default_post(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y);
    void main_post(int32_t e, int32_t msg, int32_t a, int32_t b, int32_t x, int32_t y);

    // ===== Phase 3A: orders.cpp =====
    std::vector<int32_t> selected_entities() const;
    void unlink_selected(int32_t e);
    void link_selected(int32_t e);
    void deselect(int32_t e);
    void clear_selection();
    void select_add(int32_t e, bool clear_first, bool keep_others, int32_t player);
    void box_select(Cell a, Cell b, int32_t player);
    bool click_unit(int32_t bp, Cell cell, int32_t player);
    void process_network_orders();
    Cell boarding_goal(Cell anchor) const;
    void advance_target_marker();
    void order_move(int32_t e, Cell cell);
    bool ground_order(Cell cell, int32_t player, int32_t hit_entity = 0);
    bool is_special_order_scenery(Cell cell) const;
    bool allied_with_local(int32_t e) const;
    void ground_click_core(int32_t click_x, int32_t click_y, int32_t hit);
    void dispatch_selection(int32_t order, int32_t target, int32_t x, int32_t y, std::optional<int32_t> anchor);
    bool placement_target_click_blocked() const;
    std::optional<Cell> prepare_line_target(int32_t screen_x, int32_t screen_y, int32_t start_x, int32_t start_y, Cell start_camera);
    Cell construction_target_cell(Cell cell) const;
    Cell prepare_construction_target(Cell cell);
    bool finish_command_target_click();
    void command_target_click(Cell cell, int32_t screen_x, int32_t screen_y, int32_t sprite_hit, bool modifier = false);
    void targeted_order(Cell cell, int32_t message, int32_t screen_x, int32_t screen_y, int32_t sprite_hit, bool modifier);
    int32_t exploration_direction(int32_t screen_x, int32_t screen_y) const;
    std::optional<int32_t> targeted_repair_target(Cell cell) const;
    int32_t targeted_attack_target(int32_t sprite_hit) const;
    void dispatch_targeted_order(Cell cell, int32_t message, int32_t target, int32_t anchor = 0);
    int32_t building_action_icon_frame(int32_t command) const;
    int32_t building_action_restrictions(int32_t side, int32_t command) const;
    int32_t special_build_restrictions(int32_t side, int32_t index_in, int32_t worker) const;
    void execute_spell_submenu(int32_t index_in);
    void execute_build_submenu(int32_t index_in, int32_t entity);
    int32_t selected_ability_caster(int32_t requested_index, int32_t entity) const;
    void execute_ability_submenu(int32_t index, int32_t entity);
    void dispatch_selected_ability(int32_t entity, int32_t index);
    void click_ability_submenu(int32_t index, int32_t column, int32_t row);
    std::vector<int32_t> ability_submenu_indices() const;
    std::vector<int32_t> refresh_ability_submenu_records();
    std::optional<SubmenuClickFields> submenu_click_fields(int32_t slot) const;
    static std::optional<SubmenuHit> construction_submenu_hit(int32_t x_in, int32_t y_in);
    void click_construction_submenu(const ConstructionSubmenuEntry& entry, int32_t column, int32_t row);
    int32_t construction_submenu_restrictions(int32_t entity, int32_t index, int32_t kind) const;
    std::vector<ConstructionSubmenuEntry> construction_submenu_entries(int32_t entity) const;
    std::vector<ConstructionSubmenuEntry> refresh_construction_submenu_records(int32_t entity);
    void click_submenu_record(int32_t slot, int32_t column, int32_t row);

    // ===== Phase 3A: animation_and_heroes.cpp =====
    int32_t unit_animation_frame(int32_t e);
    int32_t vehicle_animation_frame(int32_t e);
    std::optional<int32_t> on_screen_unit_frame(int32_t e);
    bool is_hero_type_45a810(int32_t type, int32_t faction) const;
    std::optional<std::pair<int32_t, int32_t>> hero_range(int32_t faction) const;
    int32_t roster_int32(int32_t k, int32_t off) const;
    void save_hero_roster_45afe0();
    void restore_hero_roster_45abe0();
    int32_t leader_in_cargo(int32_t faction, int32_t v) const;
    void place_mission_leader(int32_t mx, int32_t my, int32_t mission, bool flag4c5fb8 = false, bool hero_roster = true);
    bool board_vehicle_49b850(int32_t v, int32_t e);
    void transfer_ownership_49b320(int32_t e, int32_t from, int32_t to);
    bool click_leader_ability(int32_t x_in, int32_t y_in);
    void activate_leader_ability(int32_t entity, int32_t message);

    // ===== Phase 3B: economy.cpp =====
    bool is_gather_cell(int32_t x, int32_t y, int32_t mode) const;
    int32_t gather_arrival(int32_t e, Cell cur);
    int32_t gather_site_arrival(int32_t e, Cell cur);
    bool find_adjacent_gather_cell(int32_t x, int32_t y, int32_t f, int32_t e, int32_t mode);
    int32_t research_gather_cell(int32_t x, int32_t y, int32_t e, int32_t mode);
    bool scan_gather_line(int32_t e, int32_t dir, int32_t mode, int32_t cx, int32_t cy);
    int32_t damage_stage(int32_t id) const;
    int32_t nearest_depot(int32_t x, int32_t y, int32_t owner) const;
    void route_to_depot(int32_t e, int32_t t);
    std::optional<int32_t> make_item(int32_t type, int32_t x, int32_t y, int32_t quantity);
    std::optional<int32_t> make_item(int32_t type, int32_t quantity, Cell c) { return make_item(type, c.x, c.y, quantity); }
    void gather_idle(int32_t e);
    void place_cargo(int32_t e, int32_t slot, Cell cell);
    void update_unload_counter(int32_t e);
    void notify_cargo_unloaded(int32_t e);
    void recalculate_carrier_stats(int32_t e);
    int32_t stat_speed(int32_t e) const;
    int32_t stat_armor(int32_t e) const;
    int32_t stat_f6(int32_t e) const;
    int32_t stat_fa(int32_t e) const;
    int32_t stat_fe(int32_t e) const;
    int32_t cargo_resource_value(int32_t e) const;
    void unload_overflow(int32_t e, Cell cur, int32_t pile, uint32_t total);
    int32_t cargo_slot_count(int32_t e) const;
    int32_t unload_cargo(int32_t e, Cell cur);
    void arrive_for_deposit(int32_t e, Cell cur);
    bool can_resume_gathering(int32_t e) const;
    void deposit_cargo(int32_t e, Cell cur);
    void click_inventory_item(int32_t item, int32_t carrier, int32_t slot_in);
    bool click_inline_inventory(int32_t x_in, int32_t y_in);
    void use_equipment_item(int32_t carrier);
    void use_healing_item(int32_t carrier);
    void use_teleport_item(int32_t carrier, Cell target_in);
    void drop_armed_item(int32_t u, Cell cell);
    void use_special_item(int32_t e, Cell cell);
    void detonate_item(int32_t e, Cell cell);

    // ===== Phase 3B: buildings_part1.cpp =====
    std::optional<int32_t> create_unit(int32_t type, int32_t category, int32_t quantity, int32_t x, int32_t y, int32_t facing, int32_t owner);
    static int32_t summon_type_for_mode(int32_t mode);
    void summon_arrival(int32_t e, int32_t type);
    bool add_health(int32_t e, int32_t delta);
    bool covers_neighborhood(int32_t target, int32_t x, int32_t y) const;
    void summon_idle(int32_t e);
    int32_t entity_faction(int32_t e) const;
    bool is_building_campaign_restricted(int32_t type) const;
    bool is_unit_campaign_restricted(int32_t type) const;
    int32_t unit_build_skill(int32_t e) const;
    int32_t unit_tech_skill(int32_t e) const;
    int32_t building_build_restrictions(int32_t side, int32_t building_type, int32_t worker) const;
    int32_t unit_summon_restrictions(int32_t side, int32_t unit_type, int32_t worker) const;
    int32_t unit_train_restrictions(int32_t side, int32_t unit_type) const;
    int32_t trainable_result_type(int32_t target_type, int32_t trainee) const;
    bool building_upgrade_prereqs_met(int32_t side, int32_t target_type) const;
    bool select_building(int32_t b, int32_t player);
    std::vector<ProductionAction> available_production_actions(int32_t entity, int32_t side) const;
    std::optional<std::pair<int32_t, int32_t>> find_trainee(int32_t unit_type, int32_t building, int32_t side) const;
    bool issue_production_action(ProductionActionKind kind, int32_t param, int32_t entity,
                                 std::optional<Cell> anchor = std::nullopt, std::optional<int32_t> trainee = std::nullopt);
    int32_t building_descriptor(int32_t type) const { return 0x4ca5c8 + 110 * type; }
    void insert_building(int32_t e, int32_t x, int32_t y);
    bool under_construction(int32_t b) const;
    bool building_site_clear(int32_t e, int32_t type, int32_t x, int32_t y) const;
    void add_building_bonus(int32_t side, int32_t type);
    std::optional<int32_t> create_building(int32_t type, int32_t x, int32_t y, int32_t hp, int32_t owner);
    void build_arrival(int32_t e, Cell cell, int32_t type, int32_t kind = 0xc);
    bool add_building_health(int32_t b_in, int32_t delta);
    void build_idle(int32_t e);
    void build_step(int32_t e, int32_t bit, int32_t kind);
    void leave_building(int32_t e);
    bool cell_clear_for_building(int32_t x, int32_t y) const;
    bool upgrade_site_blocked(int32_t e) const;
    void unlink_building_footprint(int32_t e);
    void link_building_footprint(int32_t e, int32_t x, int32_t y, int32_t type);
    void upgrade_building(int32_t e);
    int32_t ai_slot_index(int32_t type, int32_t category) const;
    int32_t scaled_timer(int32_t index) const;
    int32_t half_scaled_timer(int32_t index) const;
    void repair_contact(int32_t e, Cell cur);
    void face_repair_target(int32_t e);
    void transfer_repaired_building(int32_t id, int32_t side);
    void repair_on_idle(int32_t e);
    void promote(int32_t e);
    void transform_idle(int32_t e);
    void apply_descriptor_stats(int32_t e);
    void adjust_resource_count(int32_t side, int32_t unit, int32_t sign);
    void takeover_arrival(int32_t e);
    void release_arrival(int32_t e);

    // ===== Phase 3B: buildings_part2.cpp =====
    void building_frame(int32_t e);
    void queue_building_ghost(int32_t e);
    void remove_building(int32_t e);
    void capture_scan(int32_t e, bool building);
    void transfer_unit(int32_t a, int32_t from, int32_t to);
    void transfer_ownership(int32_t e, int32_t a);
    void item_frame(int32_t e);
    void effect_frame(int32_t e);
    std::pair<int32_t, int32_t> item_holder(int32_t item) const;
    void unlink_live(int32_t e);
    void delete_entity(int32_t e);
    void remove_vehicle(int32_t v);
    void delete_held_item(int32_t item, int32_t carrier, int32_t slot);
    uint8_t wall_bits(int32_t type, int32_t cell) const;
    void set_wall_bits(int32_t type, int32_t cell, uint8_t value);
    int32_t wall_entity(int32_t type, Cell cell) const;
    void remove_wall(int32_t e, Cell center);
    void redraw_walls(int32_t x, int32_t y, int32_t type, int32_t owner);
    void build_wall(int32_t x, int32_t y, int32_t type, int32_t owner_in);
    void build_barrier(int32_t x, int32_t y, int32_t type, int32_t owner_in);

    // ===== Phase 3B: triggers.cpp =====
    static int32_t trigger_callback(int32_t a);
    void compile_triggers(const std::vector<uint8_t>& records);
    void allocate_team(int32_t condition, int32_t action, std::vector<ScriptValue> payload,
                       std::vector<int32_t> members, uint8_t one_shot, int32_t deferred);
    void trigger_tick();
    bool run_unit_callback(int32_t e);
    void run_script_callback(int32_t e, int32_t index);
    std::optional<int32_t> script_screen_hit(int32_t sx, int32_t sy) const;

    // ===== Phase 3B: objectives.cpp =====
    int32_t unit_role_class(int32_t e) const;
    int32_t unit_stealth_tier(int32_t e) const;
    bool is_carried_in_vehicle(int32_t e) const;
    bool no_enemy_of_role(int32_t role, int32_t side) const;
    bool no_enemy_of_caster_level(int32_t level, int32_t side) const;
    bool no_wild_units_remain() const;
    bool side_has_no_entities(int32_t side) const;
    bool leader_at_level_goal(int32_t side) const;
    bool evaluate_objective(int32_t side_index, int32_t obj);

    // ===== Phase 3B: cheats.cpp =====
    static int32_t cheat_hash(const std::vector<uint8_t>& text, int32_t limit = -1);
    ChatEvaluation evaluate_chat_line(const std::vector<uint8_t>& text, int32_t sender);
    std::pair<std::optional<ChatEvaluation>, std::vector<ChatPacket>> submit_chat_line(const std::vector<uint8_t>& text);
    uint32_t world_checksum() const;
    void enable_multiplayer(int32_t local_slot, uint32_t seed, uint8_t slot_count = 4, std::optional<bool> is_host = std::nullopt);
    LockstepTurnPacket flush_outgoing_turn(LockstepSession& session);
    bool receive_turn_packet(const LockstepTurnPacket& packet, LockstepSession& session);
    std::pair<bool, bool> step_lockstep_frame(LockstepSession& session);

    // ===== Phase 3B: computer_player.cpp =====
    void reset_computer_player(int32_t side);
    void init_computer_player(int32_t side, int32_t mode, int32_t flags, int32_t attack_enabled, bool apply_unit_stances = true);
    int32_t init_computer_player_weights(int32_t side, int32_t mode);
    void ensure_hq_plan(int32_t side);
    void computer_players_frame();
    void computer_player_frame(int32_t side);
    bool line_crosses_void(Cell from, Cell to) const;
    void ai_wander_engage(int32_t side);
    int32_t find_nearest_wildlife_resource(int32_t e) const;
    void wildlife_steal_influence(int32_t e, int32_t radius);
    void wildlife_detect_ambush(int32_t e, int32_t radius);
    void ai_wildlife(int32_t side);
    void ai_tactical(int32_t side);
    bool is_ai_combatant(int32_t e) const;
    int32_t garrison_building_at(int32_t e) const;
    int32_t count_ai_combatants(int32_t side, bool all) const;
    int32_t count_patrol_units(int32_t side) const;
    int32_t euclidean_dist(int32_t ax, int32_t ay, int32_t bx, int32_t by) const;
    std::optional<Cell> pick_patrol_destination(int32_t side, int32_t leader);
    void dispatch_patrol_squad(int32_t side, int32_t unit_head, int32_t leader, int32_t count);
    void ai_attack_coordinator(int32_t side);
    bool is_unit_available_for_ai(int32_t u) const;
    int32_t find_skilled_unit(int32_t side, int32_t skill_index, int32_t min_level, bool available_only) const;
    int32_t find_unit_of_type(int32_t side, int32_t unit_type, bool available_only) const;
    bool has_building_of_kind(int32_t side, int32_t kind, bool include_busy) const;
    bool can_obtain_unit_type(int32_t side, int32_t unit_type) const;
    int32_t count_available_workers(int32_t side) const;
    bool side_owns_ai_slot_entity(int32_t slot, int32_t side) const;
    int32_t pick_best_ai_unit_slot(int32_t side) const;
    void request_ai_unit_slot(int32_t side, int32_t slot);
    int32_t missing_tech_to_ai_mask(int32_t side, int32_t missing) const;
    void evaluate_ai_goals(int32_t side);
    int32_t unit_building_prereq_mask(int32_t side, int32_t unit_type, int32_t base_mask = 0) const;
    int32_t building_prereq_mask(int32_t side, int32_t building_type, bool check_in_flight) const;
    bool can_execute_ai_slot(int32_t side, int32_t slot) const;
    int32_t resolve_next_ai_slot(int32_t side);
    std::optional<Cell> find_ai_build_site(int32_t worker, int32_t building_type) const;
    int32_t find_nearest_neutral_recruit(int32_t side, int32_t recruit_type) const;
    std::optional<Cell> find_owned_building_origin(int32_t side, int32_t building_kind) const;
    int32_t find_ai_trainee(int32_t side, int32_t unit_type, int32_t building_kind) const;
    void execute_ai_slot(int32_t side, int32_t slot);
    void ai_production_pass(int32_t side);
    void economy_upkeep_tick();
    void economy_resource_tick();
    void economy_influence_tick();
    bool is_leader_unit_type(int32_t type) const;
    void discover_leaders(int32_t min_side = 1);
    void rebuild_fresh_mission_lists();
    void init_mission_ai_422a80(bool skirmish);
    void mana_regen_tick();
    bool live_game_frame(int32_t frame);

    // ===== Phase 4A/4B hooks (temporary stubs in world.cpp until Phase 4A/4B) =====
    void reset_command_panel();
    void command_bar_reset_display();
    void queue_world_draw(int32_t category, int32_t entity);
    void mission_win_check(int32_t frame, bool custom_scenario);
    void update_scenario_byte(int32_t source, int32_t e);
    MissionOutcome mission_outcome_flags() const;
    void select_message(int32_t e, bool clear_first, bool local, int32_t side);
    bool open_command_ring_for_select(int32_t e);
    bool sight_hidden(int32_t x, int32_t y) const;

private:
    struct StatInputs {
        int32_t table = 0;
        int32_t flags = 0;
        int32_t equipment = 0;
        int32_t tech = 0;
        std::array<int32_t, 4> cargo{};
    };

    void set_bitmap_bit(int32_t bitmap, int32_t x, int32_t y, bool value);
    void refresh_blocks(int32_t bitmap, int32_t mover, int32_t x, int32_t y);
    void mark_large(int32_t e);
    int32_t search_and_deliver(int32_t e, Cell from, Cell to, PathHandler handler);

    // Region flood helpers
    bool same_class(int32_t x, int32_t y) const;
    void fill_region(int32_t x, int32_t y);
    void add_merge(int32_t id);
    int32_t flood_span(int32_t y, int32_t x, int32_t dy, int32_t parent_left, int32_t parent_right, int32_t depth, int32_t id);
    int32_t flood_blocked(int32_t y, int32_t x, int32_t dy, int32_t parent_left, int32_t parent_right);
    void build_bridge_records();
    void compact_records();

    // Private helpers for Phase 3A/3B
    std::vector<std::pair<ConstructionSubmenuEntry, bool>> construction_submenu_candidates(int32_t entity) const;
    void copy_into_roster(int32_t k, int32_t e);
    int32_t cargo_int32(int32_t k, int32_t s, int32_t off) const;
    void keep_gathering(int32_t e, Cell cur, int32_t mode);
    StatInputs stat_inputs(int32_t e) const;
    void route_after_deposit(int32_t e, Cell goal);
    std::optional<std::pair<int32_t, int32_t>> marked_inventory_item(int32_t carrier) const;
    void dispatch_item_effect(int32_t a1, Cell cell, int32_t a3, int32_t a4, int32_t kind);
    void item_center_effect(int32_t a1, int32_t x, int32_t y);
    void item_stun_or_retaliate(int32_t o, int32_t a1, int32_t a3, int32_t a4);
    void item_blast(int32_t a1, Cell cell, int32_t a3, int32_t a4, int32_t kind);
    void item_freeze(int32_t a1, Cell cell, int32_t a3, int32_t a4);
    void item_ring_blast(int32_t a1, Cell cell, int32_t a3, int32_t a4);
    int32_t unit_sprite(int32_t id);
    void append_to_side_list(int32_t id, int32_t side, int32_t head, int32_t previous);
    void end_summon(int32_t e, bool row);
    bool covers_cell(int32_t id, int32_t x, int32_t y) const;
    void rebuild_cell(int32_t e, int32_t x, int32_t y);
    int32_t build_step_time(int32_t type) const;
    void end_build(int32_t e, int32_t kind);
    int32_t repair_interval(int32_t target) const;
    void refresh_repair_status(int32_t e, int32_t target);
    void revive_building(int32_t target, int32_t side);
    std::optional<Cell> wall_neighbor(int32_t x, int32_t y, int32_t entry) const;
    void new_wall_object(int32_t type, int32_t quantity, Cell cell, int32_t owner, int32_t frame, int32_t hp);
    void set_wall_frame(int32_t type, Cell cell, int32_t owner, int32_t frame, int32_t quantity, int32_t hp);
    void redraw_barriers(int32_t x, int32_t y, int32_t type, int32_t owner);
    void unlink_team_slot(int32_t slot, int32_t e);
    static std::optional<int32_t> op_node(const std::vector<ScriptValue>& payload, size_t index);
    void distribute_tail(ScriptTeam& team, size_t index);
    bool evaluate_trigger_condition(int32_t slot);
    bool count_condition(ScriptTeam& team);
    bool engage_condition(ScriptTeam& team);
    bool countdown_condition(ScriptTeam& team);
    bool area_condition(ScriptTeam& team);
    void distribute(int32_t op, std::vector<ScriptValue>& args, const std::vector<int32_t>& members, int32_t deferred);
    void scripted_click(int32_t e, const std::vector<ScriptValue>& payload);
    void assign_transport_driver(int32_t carrier);
    bool has_live_type_zero_unit() const;
    int32_t ai_slot_score_numerator(int32_t slot, int32_t side) const;
    int32_t ai_slot_cost(int32_t enabled, int32_t category, int32_t type) const;
    bool is_ai_train_slot(int32_t slot) const;
    void add_enhance_prereqs(int32_t side, int32_t slot, int32_t& m0) const;
    void add_building_prereqs(int32_t side, int32_t missing, int32_t& m0, int32_t& m2) const;
    void add_unit_prereqs(int32_t side, int32_t missing_bldg, int32_t missing_tech, int32_t& m0, int32_t& m1, int32_t& m2) const;
    int32_t ai_research_code_offset(int32_t slot) const;
    int32_t faction_hq_building(int32_t e) const;

public:
    // ===== Phase 4A: sprites.cpp =====
    void set_sight_grid(const std::unordered_set<int32_t>& visible);
    bool unit_corners_hidden(int32_t id) const;
    bool building_footprint_hidden(int32_t x, int32_t y, int32_t type) const;
    static bool is_leader_marker_type(int32_t type);
    int32_t status_timer(int32_t id, int32_t kind) const;
    int32_t visibility_mode(int32_t id) const;
    int32_t disguise_sprite(int32_t id);
    std::pair<int32_t, int32_t> step_offset(int32_t id, int32_t facing, int32_t phase) const;
    std::pair<int32_t, int32_t> hover_offset(int32_t id);
    std::pair<int32_t, int32_t> sprite_origin(int32_t id);
    int32_t roof_building(int32_t x, int32_t y) const;
    std::vector<WorldSubmission> dispatch_world_sprite(int32_t cat, int32_t id, const WorldDrawOptions& options);
    std::vector<WorldSubmission> submit_world_sprite(bool hidden, int32_t id, const WorldDrawOptions& options);
    static std::vector<int32_t> building_sight_cells(int32_t x, int32_t y, int32_t w, int32_t h);
    void start_recording_world_draws();
    void queue_timed_object_draw(int32_t id);
    void flush_world_hits();
    void begin_hit_frame();

    // ===== Phase 4A: cursor.cpp =====
    bool has_subtype_zero_building_493540(int32_t x, int32_t y) const;
    bool is_burnable_scenery_40dfd0(int32_t x, int32_t y) const;
    bool has_free_inventory_slot_432680(int32_t e) const;
    std::optional<MissionCursorState> resolve_mission_cursor_46e8e0(
        int32_t mouse_x, int32_t mouse_y, bool hud_visible, int32_t hit_entity,
        MissionCursorState current_cursor) const;
    int32_t construction_preview_site(int32_t builder, int32_t type, int32_t x, int32_t y) const;
    bool placement_has_land_neighbour(int32_t x, int32_t y) const;
    void update_placement_preview(int32_t screen_x, int32_t screen_y);
    static WallLineAnchor wall_line_press_anchor(int32_t x_in, int32_t y_in, Cell camera, Cell previous_camera,
                                                 int32_t cursor, bool hud_visible, bool modal_blocked);
    void update_wall_line_preview(int32_t screen_x, int32_t screen_y, int32_t start_x, int32_t start_y, Cell start_camera);
    std::optional<WallLineDraw> wall_line_preview_draw(bool button_held, bool hud_visible) const;
    DragSelectRect drag_select_rect(int16_t x, int16_t y, const std::array<int16_t, 4>& press, bool hud_visible) const;
    void drag_select(int16_t x, int16_t y, std::array<int16_t, 4>& press, bool hud_visible, bool shift);

    // ===== Phase 4A: hud.cpp =====
    void execute_command_bar(int32_t bit_in, int32_t entity);
    void cancel_command_targeting();
    void command_bar_post_selection(int32_t message, bool clear_mark = false);
    void command_ring_entity_mask(int32_t e, uint32_t caller_mask);
    bool open_command_ring();
    void submit_command_waypoints();
    void prepare_command_waypoints(int32_t entity);
    void post_command_waypoints(int32_t entity);
    bool command_waypoints_allowed(bool notify = true);
    bool append_command_waypoint(Cell input);
    std::vector<TopHUDDraw> top_hud_draws(bool visible, int32_t frame4, const std::string& network_name = "");
    int32_t unit_hud_attack(int32_t e);
    std::vector<std::pair<int32_t, int32_t>> unit_hud_skills(int32_t e) const;
    int32_t unit_hud_skill_frame(int32_t kind, int32_t value) const;
    std::vector<TopHUDDraw> unit_hud_draws(int32_t e, bool skills_page, uint8_t phase, int32_t supply_stack_residue);
    static int32_t original_hud_bar_width(int32_t value, int32_t maximum);
    int32_t building_hud_health_width(int32_t entity) const;
    std::vector<TopHUDDraw> building_card_hud_draws(int32_t e, const std::function<std::string(int32_t)>& resource_text);
    std::vector<BuildingActionDraw> building_action_press_draws(int32_t x_in, int32_t y_in) const;
    std::vector<BuildingActionDraw> refresh_building_action_records(int32_t entity);
    static std::optional<SubmenuHit> building_action_hit(int32_t x_in, int32_t y_in);
    void click_building_action_record(const SubmenuRecord& record, int32_t column, int32_t row);
    int32_t building_action_target_payload(int32_t building, int32_t& command, int32_t target) const;
    void target_building_action(int32_t building, int32_t target);
    std::vector<TopHUDDraw> projects_hud_draws();
    std::pair<bool, std::optional<int32_t>> click_top_right_hud(int32_t x_in, int32_t y_in, bool right);
    std::optional<std::vector<TopHUDDraw>> inspection_hud_draws(
        bool skills_page, uint8_t phase, const std::function<std::string(int32_t)>& resource_text);
    std::optional<int32_t> press_projects_hud(int32_t x_in, int32_t y_in);
    static Cell original_hud_camera_cell(int32_t x_in, int32_t y_in, int32_t w, int32_t h);
    int32_t leader_hud_carrier(int32_t e) const;
    std::optional<int32_t> next_hud_combat_unit();
    static int32_t project_hud_hit(int32_t x_in, int32_t y_in);
    int32_t project_hud_lookup(int32_t requested) const;
    void open_projects_hud();
    void next_projects_hud_page();
    bool release_hud_inspection();
    int32_t build_projects_list(int32_t p, const std::function<std::vector<uint8_t>(uint32_t)>& resource);
    std::vector<ListOverlayDraw> list_overlay_rows(
        int32_t threshold, int32_t bias, int16_t mouse_y,
        const std::function<int32_t(const std::vector<uint8_t>&)>& text_width) const;
    std::vector<ListOverlayDraw> list_overlay(
        int32_t arg, int16_t mouse_y,
        const std::function<int32_t(const std::vector<uint8_t>&)>& text_width,
        const std::function<std::vector<uint8_t>(uint32_t)>& resource);

    // ===== Phase 4A: input.cpp =====
    int32_t stance_index(int32_t entity) const;
    bool click_stance(int32_t x_in, int32_t y_in);
    void set_possession_word(int32_t v);
    int32_t right_press(int32_t cursor_x, int32_t cursor_y, KeyboardState& keys);
    std::vector<KeyEffect> reopen_ring(int32_t e, bool multi, bool clear_both);
    std::pair<int32_t, std::vector<KeyEffect>> right_release(
        int32_t raw_x, int32_t raw_y, int32_t hovered, const KeyModifiers& mods, KeyboardState& keys);
    void set_status_message(int32_t id, int32_t value);
    bool select_cell_chain(int32_t start, Cell cell, bool shift);
    void click_selected(int32_t bp, bool vehicle);
    std::optional<bool> entity_click(int32_t hit, Cell cell, int32_t screen_x, int32_t screen_y, bool shift);
    WorldClickResult world_left_click(
        Cell cell, int32_t screen_x, int32_t screen_y, int32_t hit, const KeyModifiers& mods, bool stance_cycle);
    static uint8_t virtual_key_character(int32_t vk);
    static uint8_t key_character(int32_t vk, bool shift);
    bool head_is_commandable() const;
    void reset_hud_display();
    KeyEffect jump_camera(int32_t e);
    std::vector<KeyEffect> backspace_deselect();
    std::vector<KeyEffect> toggle_alliance(int32_t i);
    std::vector<std::vector<AllianceEntry>> alliance_list() const;
    void post_to_owned_selection(int32_t message);
    static int32_t overlay_volume(const KeyboardState& k);
    std::pair<int32_t, std::vector<KeyEffect>> special_key(int32_t vk, const KeyModifiers& mods, KeyboardState& keys);
    bool letter_hotkey(uint8_t character);
    void run_ring_command(int32_t bit, int32_t ordinal);
    void dispatch_submenu(int32_t address, int32_t index, int32_t entity);
    int32_t command_bar_entity() const;
    std::pair<int32_t, std::vector<KeyEffect>> key_down(
        int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
        const std::function<bool(uint8_t)>& glyph);
    int32_t chat_key(int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
                     const std::function<bool(uint8_t)>& glyph);
    std::pair<int32_t, std::vector<KeyEffect>> window_key_down(
        int32_t vk, const KeyModifiers& mods, KeyboardState& keys,
        const std::function<bool(uint8_t)>& glyph);
    std::pair<int32_t, std::vector<KeyEffect>> key_up(
        int32_t vk, bool sys, const KeyModifiers& mods, KeyboardState& keys);
    static int32_t coarse_camera(int32_t v);
    int32_t camera_max_x(bool hud_visible) const;
    std::optional<CameraUpdate> arrow_scroll(int32_t vk, int32_t scroll_speed, bool hud_visible, int32_t redraw_argument);
    std::pair<std::optional<CameraUpdate>, std::optional<CameraUpdate>> edge_scroll(
        int32_t x, int32_t y, int32_t scroll_speed, bool hud_visible, int32_t redraw_argument);
    bool toggle_hud(bool hud_visible);
    std::optional<CameraUpdate> minimap_drag(
        int32_t x, int32_t y, int32_t press_x, bool left_held, bool right_held, bool hud_visible, Cell drawn_camera);
    void set_group_word(int32_t index, int16_t value);
    void assign_hotkey_group(int32_t g);
    std::optional<CameraUpdate> recall_hotkey_group(int32_t g);
    std::vector<std::array<int32_t, 4>> screen_centre_gather_orders() const;
    void gather_to_screen_centre();

    // ===== Phase 4B: end_of_mission.cpp =====
    void outcome_summary(int32_t x78, const std::function<int32_t(const ScreenDraw&)>& wrap6,
                         const std::function<void(const ScreenDraw&)>& draw) const;
    uint32_t objective_resource() const;
    ModalGeometry objective_modal(const std::function<int32_t(const ScreenDraw&)>& wrap6,
                                  const std::function<void(const ScreenDraw&)>& draw) const;
    static int32_t objective_choice(int16_t x, int16_t y, const ModalGeometry& g);
    ModalGeometry scenario_message_modal(int32_t e, bool& voice_played,
                                         const std::function<int32_t(const ScreenDraw&)>& wrap6,
                                         const std::function<void(const ScreenDraw&)>& draw);
    int32_t voice_index(int32_t e) const;
    void record_campaign_progress(const std::function<uint32_t(const std::string&)>& read,
                                  const std::function<void(const std::string&, uint32_t)>& write) const;
    int32_t type_class(int32_t e) const;
    void overlord_side_change();
    int32_t mission_objective_check(int32_t side, const WinCheckHooks& hooks = {});
    void mission_win_check(int32_t frame, bool custom_scenario, const WinCheckHooks& hooks);
    std::optional<std::string> victory_cinematic(int32_t f, int32_t m) const;
    static std::optional<std::string> loss_cinematic(int32_t f);

    // ===== Phase 4B: warsav.cpp =====
    static WarsavMemory warsav_executable_base(const Executable& image);
    WarsavMemory warsav_image(const WarsavMemory& base) const;
    void apply_warsav(const WarsavMemory& m, const WarsavLoadOutcome& outcome, bool run_restore = true);
    std::vector<uint8_t> save_warsav(const std::optional<std::vector<uint8_t>>& minimap = std::nullopt) const;
    static std::optional<std::pair<MovementWorld, WarsavLoadOutcome>> load_warsav(
        const std::vector<uint8_t>& data, const Executable& exe, int32_t mode = 0, bool run_restore = true);
    void restore_world_47fd40();
    void place_building_492580(int32_t e, int32_t x, int32_t y);
    void restore_sprite_bases_47f900();

    // ===== Phase 4B: hall_of_heroes.cpp & hall_of_heroes_render.cpp =====
    void hall_setup_1402(const std::vector<uint8_t>& levels);
    void hall_carry_in_480622(Cell marker, bool flag_4c5fb8 = false);
    void rebuild_live_list_47dd30();
    void rebuild_occupants_47ddd0();
    void apply_carried_units_459900();
    void cleanup_carry_markers_480240();
    void hall_reset_458f60();
    void load_next_level_4595c0(int32_t level, const std::vector<uint8_t>& levels);
    void hall_hero_choices_45a600();
    int32_t shadow_occupant_45a8c0(int32_t category, int32_t x, int32_t y);
    void carry_army_459170();
    void copy_live_to_hall(int32_t id, uint32_t dst);
    void hall_scroll_and_draw_45ea50();
    void hall_update_dialog_hover_45eb10(int16_t cursor_x, int16_t cursor_y);
    void hall_tick_1401(uint32_t now, int16_t cursor_x, int16_t cursor_y);
    void hall_select_hero_45ab90(int32_t slot);
    void hall_advance_army_forward();
    int32_t hall_hit_and_drop_45b470(uint16_t x, uint16_t y, int32_t sfx_attenuation = -10000);
    int32_t hall_l_button_down_45f770(uint16_t x, uint16_t y, int32_t sfx_attenuation = -10000);
    int32_t hall_l_button_up_45ee10(uint16_t x, uint16_t y, const std::vector<uint8_t>& levels, int32_t sfx_attenuation = -10000);
    int32_t hall_r_button_down_45fb90(uint16_t x, uint16_t y);
    int32_t hall_r_button_up_45fb70();
    void hall_rename_backspace_45fcc0();
    void hall_rename_char_45fd10(uint8_t ch, const std::function<int32_t(uint8_t)>& char_width,
                                 const std::function<int32_t(const std::vector<uint8_t>&)>& string_width);
    int32_t hall_key_down_45fdf0(int32_t vk, bool shift,
                                 const std::function<int32_t(uint8_t)>& char_width,
                                 const std::function<int32_t(const std::vector<uint8_t>&)>& string_width);
    void hall_teardown_1403();
    void set_status_text(const std::string& text, int32_t count);
    static int32_t scale_bar_40db10(int32_t cur, int32_t max_val, int32_t width);
    int32_t hall_max_hp_45b440(int32_t type) const;
    int32_t hall_skill_frame_458db0(int32_t kind, int32_t level) const;
    static void hall_clear_skill_grid_458e00(std::vector<HallDraw>& draws);
    static void hall_clear_item_slots_458f30(std::vector<HallDraw>& draws);
    int32_t hall_collect_skills_458e50(const std::array<int32_t, 12>& skills);
    int32_t hall_average_base_damage(int32_t type) const;
    int32_t hall_damage_bonus_459cf0(int32_t dmg, int32_t idx, int32_t target) const;
    int32_t hall_damage_bonus_459e20(int32_t dmg, int32_t idx, int32_t target) const;
    int32_t hall_damage_bonus_459f80(int32_t dmg, int32_t idx, int32_t target) const;
    int32_t hall_stat_attack_45a0c0(int32_t idx) const;
    int32_t hall_stat_attack_45a1c0(int32_t idx) const;
    int32_t hall_stat_attack_45a2c0(int32_t idx) const;
    int32_t hall_stat_armor_45a3c0(int32_t idx) const;
    int32_t hall_stat_armor_45a480(int32_t idx) const;
    int32_t hall_stat_armor_45a540(int32_t idx) const;
    void hall_tooltip_45bcf0(int32_t x, int32_t y, const std::function<std::string(uint32_t)>& resolve_string);
    void hall_cursor_45c2d0(int16_t cursor_x, int16_t cursor_y, uint32_t current_res_id, uint8_t current_anim,
                            std::vector<HallDraw>& draws);
    std::vector<HallDraw> hall_render_45c460(
        int16_t cursor_x, int16_t cursor_y,
        const std::function<std::string(uint32_t)>& resolve_string,
        const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_scroll,
        const std::function<int32_t(int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)>& measure_wrap_box);

    // ===== Live Mission Entry (computer_player.cpp) =====
    void start_live_mission(int32_t faction, int32_t mission_idx, bool tutorial = false,
                            bool skirmish = false, std::optional<uint32_t> seed = std::nullopt,
                            uint8_t leader_type = 0,
                            const std::optional<std::pair<std::array<uint8_t, 0xa00>, std::array<uint8_t, 0x1e00>>>& hero_roster = std::nullopt,
                            const std::optional<WarsavMemory>& hall_carry = std::nullopt);

    // ===== Network match entry (netplay/match_start.cpp) =====
    void start_network_match(const NetworkMatchSetup& setup);
};

} // namespace ww2
