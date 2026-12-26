#pragma once

#include "sdl3/render_queue.hpp"

namespace ww2 {

void render_enhanced_world(WorldRenderer& renderer, Canvas8& fb, MovementWorld& w,
                      int32_t camera_x, int32_t camera_y,
                      const std::unordered_set<int32_t>& visible_coarse,
                      int32_t frame_number, int32_t hover_entity,
                      const std::optional<WorldRenderer::DragAnchor>& drag_start,
                      std::pair<int32_t, int32_t> mouse_pos,
                      const std::optional<WorldRenderer::BuildPreview>& build_preview = std::nullopt,
                      const std::optional<WorldRenderer::DestMarker>& dest_marker = std::nullopt,
                      bool show_health_bars_option = false,
                      bool hud_visible = true,
                      const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback = nullptr,
                      bool bottom_hud = false);

} // namespace ww2
