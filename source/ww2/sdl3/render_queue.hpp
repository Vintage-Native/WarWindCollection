#pragma once

#include "core/world.hpp"
#include "sdl3/surface8.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ww2 {

/// Exact port of WARWIND2.EXE's layered draw queue (0x743390 world queue with 1024 layers,
/// 0x5c44d0 minimap overlay queue with 5 layers).
struct DrawQueue {
    struct Item {
        enum class Kind { Sprite, Line, Bar, Rect, Pixel };
        Kind kind = Kind::Pixel;
        int32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0, i = 0;
        uint8_t color = 0;

        static Item sprite(int32_t graphic, int32_t frame, int32_t x, int32_t y, int32_t flags,
                           int32_t entity, int32_t category, int32_t cell, int32_t owner) {
            return Item{Kind::Sprite, graphic, frame, x, y, flags, entity, category, cell, owner, 0};
        }
        static Item line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t col) {
            return Item{Kind::Line, x0, y0, x1, y1, 0, 0, 0, 0, 0, col};
        }
        static Item bar(int32_t x, int32_t y, int32_t fill_w, int32_t max_w, int32_t h_px, uint8_t col) {
            return Item{Kind::Bar, x, y, fill_w, max_w, h_px, 0, 0, 0, 0, col};
        }
        static Item rect(int32_t x, int32_t y, int32_t w, int32_t h_px, uint8_t col) {
            return Item{Kind::Rect, x, y, w, h_px, 0, 0, 0, 0, 0, col};
        }
        static Item pixel(int32_t x, int32_t y, uint8_t col) {
            return Item{Kind::Pixel, x, y, 0, 0, 0, 0, 0, 0, 0, col};
        }
    };

    int32_t layer_count = 0;
    std::vector<std::vector<Item>> layers;

    explicit DrawQueue(int32_t count) : layer_count(count), layers(static_cast<size_t>(count)) {}

    void reset() {
        for (auto& l : layers) l.clear();
    }

    void push(const Item& item, int32_t layer) {
        int32_t clamped = std::max(0, std::min(layer_count - 1, layer));
        layers[static_cast<size_t>(clamped)].push_back(item);
    }

    void flush(Canvas8& surface,
               const std::function<std::optional<IndexedFrame>(int32_t, int32_t)>& sprite_lookup,
               const std::function<int32_t(int32_t)>& building_width,
               const std::function<int32_t(int32_t)>& remembered_state,
               const std::vector<uint8_t>& blend_table,
               const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback = nullptr,
               const std::function<bool(int32_t)>& building_has_roof = nullptr) const;

private:
    void draw_sprite_record(int32_t graphic, int32_t frame, int32_t x, int32_t y, int32_t flags,
                            int32_t entity, int32_t cat, bool emit_hit, Canvas8& surface,
                            const std::function<std::optional<IndexedFrame>(int32_t, int32_t)>& sprite_lookup,
                            const std::function<int32_t(int32_t)>& building_width,
                            const std::vector<uint8_t>& blend_table,
                            const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback) const;
};

/// Exact port of WARWIND2.EXE's mission world & minimap renderer.
class WorldRenderer {
public:
    struct BuildingGhost {
        int32_t cell_key = 0;
        int32_t x = 0, y = 0, type = 0, width = 0, height = 0, graphic = 0, frame = 0, fp_dword = 0;
    };

    struct AnimatedScenery {
        int32_t x = 0, y = 0, base_id = 0;
    };

    struct DragAnchor {
        int32_t x = 0, y = 0, cam_x = 0, cam_y = 0;
    };

    struct BuildPreview {
        int32_t x = 0, y = 0, w = 0, h = 0;
        bool valid = false;
    };

    struct DestMarker {
        Cell cell;
        int32_t frame = 0;
    };

    const std::vector<uint8_t>& res001;
    const std::vector<uint8_t>& res008;
    const std::vector<uint8_t>& exe_data;
    std::vector<uint8_t> blend_table;
    std::vector<IndexedFrame> fog_masks;
    std::vector<uint8_t> owner_colors;
    std::vector<uint8_t> initial_layer_table;

    Canvas8 terrain_surface{3072, 3072};
    std::vector<AnimatedScenery> animated_scenery;
    std::vector<uint8_t> minimap_terrain = std::vector<uint8_t>(128 * 128, 0);
    DrawQueue world_queue{1024};
    DrawQueue minimap_queue{5};
    std::vector<uint8_t> layer_table;
    std::unordered_map<int32_t, int32_t> remembered_building;
    std::unordered_map<int32_t, BuildingGhost> building_ghosts;
    std::unordered_map<int32_t, int32_t> unit_random;
    std::vector<WorldSubmission> last_world_submissions;

    WorldRenderer(const std::filesystem::path& data_dir,
                  const std::vector<uint8_t>& exe_data_ref,
                  const std::vector<uint8_t>& res001_ref,
                  const std::vector<uint8_t>& res008_ref);

    void reset_mission();
    void record_building_ghost(int32_t id, const MovementWorld& w);
    void record_building_ghost(const PendingBuildingGhost& ghost);
    std::optional<IndexedFrame> cached_frame(int32_t graphic, int32_t frame);
    const D3GRBank* scenery_bank() const { return scenery_bank_ ? &*scenery_bank_ : nullptr; }
    void bake_terrain(const std::vector<uint8_t>& level);
    void advance_flicker_random(MovementWorld& w);
    static uint8_t pulse_color_index(int32_t frame_number);

    void render_world(Canvas8& fb, MovementWorld& w,
                      int32_t camera_x, int32_t camera_y,
                      const std::unordered_set<int32_t>& visible_coarse,
                      int32_t frame_number, int32_t hover_entity,
                      const std::optional<DragAnchor>& drag_start,
                      std::pair<int32_t, int32_t> mouse_pos,
                      const std::optional<BuildPreview>& build_preview = std::nullopt,
                      const std::optional<DestMarker>& dest_marker = std::nullopt,
                      bool show_health_bars_option = false,
                      bool hud_visible = true,
                      const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback = nullptr);

    void render_fog(Canvas8& fb, int32_t camera_x, int32_t camera_y,
                    const std::unordered_set<int32_t>& visible_coarse, int32_t width = 480);

    void render_minimap(Canvas8& fb, const MovementWorld& w,
                        int32_t camera_x, int32_t camera_y,
                        const std::unordered_set<int32_t>& visible_coarse,
                        const std::unordered_set<int32_t>& explored_coarse,
                        int32_t tick, bool draw_markers, bool draw_camera_outline = true);

private:
    std::unordered_map<uint32_t, IndexedFrame> frame_cache_;
    std::optional<D3GRBank> scenery_bank_;
    std::vector<uint8_t> tick_start_layer_table_;
    int32_t last_marker_tick_ = -1;
    CRand flicker_rand_;
};

} // namespace ww2
