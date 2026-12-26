#include "sdl3/enhanced/enhanced_render.hpp"
#include "core/resources.hpp"
#include "sdl3/enhanced/enhanced_hud.hpp"
#include <algorithm>
namespace ww2 {
void render_enhanced_world(WorldRenderer& renderer, Canvas8& fb, MovementWorld& w,
                                 int32_t camera_x, int32_t camera_y,
                                 const std::unordered_set<int32_t>& visible_coarse,
                                 int32_t frame_number, int32_t /*hover_entity*/,
                                 const std::optional<WorldRenderer::DragAnchor>& drag_start,
                                 std::pair<int32_t, int32_t> mouse_pos,
                                 const std::optional<WorldRenderer::BuildPreview>& build_preview,
                                 const std::optional<WorldRenderer::DestMarker>& dest_marker,
                                 bool /*show_health_bars_option*/,
                                 bool hud_visible,
                                 const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback,
                                 bool bottom_hud) {
    const int view_right = (hud_visible && !bottom_hud) ? fb.width - 152 : fb.width - 8;
    const int view_bottom = bottom_hud && hud_visible ? fb.height : 456;
    fb.set_clip(8, 25, view_right, view_bottom);
    fb.blit_surface(renderer.terrain_surface, camera_x, camera_y, 8, 25, view_right - 8, view_bottom - 25);

    if (const auto* bank = renderer.scenery_bank(); bank && !renderer.animated_scenery.empty()) {
        int32_t fast_off = (frame_number % 12) / 3;
        int32_t slow_step = (frame_number % 450) / 75;
        int32_t slow_off = (slow_step <= 3) ? slow_step : (6 - slow_step);
        for (const auto& sc : renderer.animated_scenery) {
            int32_t sx = 8 + sc.x * 24 - camera_x;
            int32_t sy = 25 + sc.y * 24 - camera_y;
            if (sx <= -96 || sx >= view_right + 32 || sy <= -96 || sy >= 490) continue;
            int32_t fid = (sc.base_id < 0xd0 || sc.base_id >= 0xfc) ? (sc.base_id + fast_off) : (sc.base_id + slow_off);
            if (fid < bank->frame_count()) {
                if (auto f = bank->frame(fid)) {
                    fb.blit(*f, sx + f->y, sy + f->x, true);
                }
            }
        }
    }

    renderer.world_queue.reset();
    int32_t cam_cell_x = camera_x / 24, cam_cell_y = camera_y / 24;
    uint8_t pulse_color = WorldRenderer::pulse_color_index(frame_number);

    renderer.last_world_submissions = w.world_draws;
    for (const auto& call : w.world_draws) {
        const auto& a = call.args;
        if (call.kind == WorldSubmission::Kind::Sprite) {
            if (a.size() < 10 || a[5] < 0) continue;
            bool owned = (call.site == 0x4784a5 || call.site == 0x4786db);
            renderer.world_queue.push(DrawQueue::Item::sprite(
                a[0], a[1], a[2], a[3], a[4], owned ? a[6] : 0, a[7], a[8], a[9]), a[5]);
        } else if (call.kind == WorldSubmission::Kind::Overlay) {
            if (a.size() < 8 || a[7] < 0) continue;
            if (a[6] != 0) {
                renderer.world_queue.push(DrawQueue::Item::bar(a[0], a[1], a[3], a[5], a[2], static_cast<uint8_t>(a[4] & 0xff)), a[7]);
            } else {
                renderer.world_queue.push(DrawQueue::Item::rect(a[0], a[1], a[3], a[2], static_cast<uint8_t>(a[4] & 0xff)), a[7]);
            }
        }
    }

    int32_t e = w.live_entity_head, guard_steps = 0;
    while (e != 0 && guard_steps < 2048) {
        ++guard_steps;
        int32_t id = e;
        e = w.entities.int32(id, 0x96);
        if (w.entities.category(id) == 3 && w.entities.int32(id, 0x9a) > 0) {
            renderer.remembered_building[id] = w.entities.int32(id, 0x9a);
        }
    }

    if (!renderer.building_ghosts.empty()) {
        std::vector<int32_t> to_drop;
        for (const auto& [key, g] : renderer.building_ghosts) {
            auto cells = MovementWorld::building_sight_cells(g.x, g.y, g.width, g.height);
            bool seen = false;
            for (int32_t c : cells) {
                if (visible_coarse.count(c) != 0) { seen = true; break; }
            }
            if (seen) {
                to_drop.push_back(key);
                continue;
            }
            int32_t dx = g.x - cam_cell_x, dy = g.y - cam_cell_y;
            if (dx > fb.width / 24 + 2 || dy > 21 || dx + g.width < -2 || dy + g.height < -2) continue;
            int32_t ox = 8 + g.x * 24 - 147 - camera_x;
            int32_t oy = 25 + g.y * 24 - 88 - camera_y;
            int32_t layer = 650 - 24 * dy - dx;
            renderer.world_queue.push(DrawQueue::Item::sprite(g.graphic, g.frame, ox, oy, 0, 0, 3, (g.x << 7) | g.y, 0), layer);
            if (g.fp_dword == 0 && g.frame > 0) {
                renderer.world_queue.push(DrawQueue::Item::sprite(g.graphic, g.frame + 2, ox, oy, 0, 0, 3, (g.x << 7) | g.y, 0), 5);
            }
        }
        for (int32_t k : to_drop) renderer.building_ghosts.erase(k);
    }

    std::vector<Shot> fallback_shots;
    const std::vector<Shot>* render_shots = &w.drawn_shots;
    if (render_shots->empty()) {
        for (const auto& s : w.shots) {
            if (s.shooter != 0) fallback_shots.push_back(s);
        }
        render_shots = &fallback_shots;
    }
    for (const auto& shot : *render_shots) {
        if (shot.shooter == 0) continue;
        int32_t sx = shot.x - camera_x - 0x97;
        int32_t sy = shot.y - camera_y - 0x4b;
        if (sx <= -200 || sx >= fb.width || sy <= -200 || sy >= 560) continue;
        int32_t f = shot.facing;
        int32_t mf = (f < 5) ? f : (8 - f);
        int32_t pose = 0;
        switch (shot.cls) {
        case 1: pose = mf; break;
        case 2: pose = 4 * mf + shot.anim + 0x2c; break;
        case 3:
        case 4: pose = shot.anim; break;
        case 5: {
            int32_t d = shot.anim - shot.frames;
            pose = (d < 4) ? d : std::min(4, shot.frames);
            break;
        }
        default: pose = 0; break;
        }
        int32_t s_flags = (f >= 5) ? 1 : 0;
        renderer.world_queue.push(DrawQueue::Item::sprite(shot.kind, pose, sx, sy, s_flags, 0, 0, 0, 0), 1);
    }

    for (const auto& beam : w.drawn_beams) {
        renderer.world_queue.push(DrawQueue::Item::line(
            8 + beam.x0 - camera_x, 25 + beam.y0 - camera_y,
            8 + beam.x1 - camera_x, 25 + beam.y1 - camera_y,
            beam.color), beam.layer);
    }

    renderer.world_queue.flush(
        fb,
        [&renderer](int32_t g, int32_t f) { return renderer.cached_frame(g, f); },
        [&w](int32_t id) { return w.tables.building_size(w.entities.type(id)).width; },
        [&w](int32_t id) { return w.entities.int32(id, 0x9a); },
        renderer.blend_table,
        hit_callback,
        [&w](int32_t id) { return w.tables.executable.int32(w.building_descriptor(w.entities.type(id))) == 0; });

    if (dest_marker && dest_marker->frame >= 1 && dest_marker->frame <= 8) {
        if (auto f = renderer.cached_frame(static_cast<int32_t>(0x80010293u), dest_marker->frame - 1)) {
            int32_t ox = 8 + dest_marker->cell.x * 24 - 147 - camera_x;
            int32_t oy = 25 + dest_marker->cell.y * 24 - 88 - camera_y;
            fb.blit(*f, ox + f->x, oy + f->y, true);
        }
    }

    renderer.render_fog(fb, camera_x, camera_y, visible_coarse, view_right - 8);

    if (build_preview) {
        int32_t rx = 8 + build_preview->x * 24 - camera_x;
        int32_t ry = 25 + build_preview->y * 24 - camera_y;
        uint8_t col = build_preview->valid ? 0x4d : 0x0a;
        fb.stroke_rect(rx, ry, rx + build_preview->w * 24 - 1, ry + build_preview->h * 24 - 1, col);
    }

    if (drag_start && !(hud_visible && drag_start->x >= view_right)) {
        int32_t sx = drag_start->x + drag_start->cam_x - camera_x;
        int32_t sy = drag_start->y + drag_start->cam_y - camera_y;
        int32_t ex = std::min(mouse_pos.first, view_right);
        int32_t ey = std::min(mouse_pos.second, view_bottom);
        if (sx != ex && sy != ey) {
            fb.stroke_rect(sx, sy, ex, ey, pulse_color);
        }
    }

    fb.reset_clip();
}

}
