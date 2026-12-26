#pragma once

#include <optional>
#include <utility>

namespace ww2 {

// Display regions and their corresponding coordinates in the existing HUD.
struct EnhancedHud {
    struct Region {
        int x, y, width, height, source_x, source_y, source_height;
        int source_width = 0;

        bool contains(int px, int py) const {
            return px >= x && px < x + width && py >= y && py < y + height;
        }

        int source_column(int px) const { return source_x + (px - x) * (source_width ? source_width : width) / width; }
        int source_row(int py) const { return source_y + (py - y) * source_height / height; }
    };

    static constexpr int top = 368;
    static constexpr int screen_height = 480;
    static constexpr int panel_inset = 4;
    static constexpr int panel_top = top + panel_inset;
    static constexpr int panel_end = screen_height - panel_inset;
    static constexpr int panel_height = panel_end - panel_top;
    static constexpr int action_cell = panel_height / 4;
    static constexpr int inventory_cell = panel_height / 4;
    static constexpr int group_column = 44;
    static constexpr int group_row = 25;
    static constexpr int panel_gap = 8;
    static constexpr int map_size = panel_height - 4; // Two pixels for the frame on each side.
    static constexpr int portrait_width = 90;
    static constexpr int portrait_bar_height = 13;
    static constexpr int portrait_bar_gap = 2;
    static constexpr int info_width = 184;
    static constexpr int page_rail_width = 20;
    static constexpr int content_width = panel_height + portrait_width + 2 + info_width + 2 +
        2 * inventory_cell + 4 * action_cell + page_rail_width + 4 * panel_gap;
    static constexpr int dock_width = content_width + 2 * panel_inset;
    static constexpr int map_offset = panel_inset;
    static constexpr int portrait_offset = map_offset + panel_height + panel_gap;
    static constexpr int info_offset = portrait_offset + portrait_width + 2 + panel_gap;
    static constexpr int inventory_offset = info_offset + info_width + 2 + panel_gap;
    static constexpr int action_offset = inventory_offset + 2 * inventory_cell + panel_gap;
    static constexpr int bottom(bool visible) { return visible ? top : 456; }

    int width;

    int left() const { return (width - dock_width) / 2; }
    bool covers(int x, int y) const {
        return y >= top && x >= left() && x < left() + dock_width;
    }
    Region action_grid() const { return {left() + action_offset, panel_top, 4 * action_cell, panel_height, 0, 0, 0}; }
    Region action_page_tab(int page) const {
        const auto grid = action_grid();
        return {grid.x + grid.width + 4, grid.y + page * 22, 16, 19, 0, 0, 0};
    }
    Region group_move_toggle() const {
        auto button = action_page_tab(0);
        button.y = panel_end - button.height;
        return button;
    }
    Region action_back() const {
        auto button = group_move_toggle();
        button.y -= 22;
        return button;
    }
    Region minimap() const { return {left() + map_offset + 2, panel_top + 2, map_size, map_size, 500, 325, 128, 128}; }
    std::pair<int, int> minimap_tile(int x, int y) const {
        const auto area = minimap();
        return {area.source_column(x) - area.source_x, area.source_row(y) - area.source_y};
    }
    Region portrait() const { return {left() + portrait_offset + 1, panel_top + 1, portrait_width, panel_height - 2, 0, 0, 0}; }
    Region details() const { return {left() + info_offset + 1, panel_top + 1, info_width, panel_height - 2, 0, 0, 0}; }
    Region inventory() const { return {left() + inventory_offset, panel_top, 2 * inventory_cell, panel_height, 0, 0, 0}; }

    std::optional<std::pair<int, int>> legacy_point(int x, int y) const {
        const auto region = minimap();
        if (region.contains(x, y)) return {{region.source_column(x), region.source_row(y)}};
        return std::nullopt;
    }
};

} // namespace ww2
