#include "sdl3/render_queue.hpp"

#include "core/resources.hpp"

#include <algorithm>

namespace ww2 {

void DrawQueue::flush(Canvas8& surface,
                      const std::function<std::optional<IndexedFrame>(int32_t, int32_t)>& sprite_lookup,
                      const std::function<int32_t(int32_t)>& building_width,
                      const std::function<int32_t(int32_t)>& remembered_state,
                      const std::vector<uint8_t>& blend_table,
                      const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback,
                      const std::function<bool(int32_t)>& building_has_roof) const {
    for (int32_t layer = layer_count - 1; layer >= 0; --layer) {
        for (const auto& item : layers[static_cast<size_t>(layer)]) {
            switch (item.kind) {
            case Item::Kind::Sprite: {
                int32_t graphic = item.a, frame = item.b, x = item.c, y = item.d, flags = item.e;
                int32_t entity = item.f, cat = item.g;
                if ((flags & 0x40) != 0 && cat == 3) {
                    int32_t rem = remembered_state(entity);
                    if (rem <= 0) continue;
                    int32_t f0 = (rem == 1) ? 0 : (rem - 1);
                    draw_sprite_record(graphic, f0, x, y, flags, entity, cat, true, surface,
                                       sprite_lookup, building_width, blend_table, hit_callback);
                    if (rem >= 2 && (!building_has_roof || building_has_roof(entity))) {
                        draw_sprite_record(graphic, rem + 1, x, y, flags, entity, cat, false, surface,
                                           sprite_lookup, building_width, blend_table, hit_callback);
                    }
                    continue;
                }
                draw_sprite_record(graphic, frame, x, y, flags, entity, cat, true, surface,
                                   sprite_lookup, building_width, blend_table, hit_callback);
                break;
            }
            case Item::Kind::Line:
                surface.draw_line(item.a, item.b, item.c, item.d, item.color);
                break;
            case Item::Kind::Bar: {
                int32_t x = item.a, y = item.b, fill_w = item.c, max_w = item.d, h = item.e;
                surface.fill_rect(x - 1, y - 1, max_w + 2, h + 2, 0);
                if (fill_w > 0) {
                    surface.fill_rect(x, y, std::min(max_w, fill_w), h, item.color);
                }
                break;
            }
            case Item::Kind::Rect:
                surface.stroke_rect(item.a, item.b, item.a + item.c, item.b + item.d, item.color);
                break;
            case Item::Kind::Pixel:
                surface.put_pixel(item.a, item.b, item.color);
                break;
            }
        }
    }
}

void DrawQueue::draw_sprite_record(int32_t graphic, int32_t frame, int32_t x, int32_t y, int32_t flags,
                                   int32_t entity, int32_t cat, bool emit_hit, Canvas8& surface,
                                   const std::function<std::optional<IndexedFrame>(int32_t, int32_t)>& sprite_lookup,
                                   const std::function<int32_t(int32_t)>& building_width,
                                   const std::vector<uint8_t>& blend_table,
                                   const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback) const {
    auto f = sprite_lookup(graphic, frame);
    if (!f) return;
    bool mirror = (flags & 0x01) != 0;
    bool use_blend = (flags & 0x08) != 0;
    bool is_scenery = (static_cast<uint32_t>(graphic) == 0x80080006u);
    int32_t dx = 0, dy = 0;
    if (is_scenery) {
        dx = x + f->y;
        dy = y + f->x;
    } else if (mirror) {
        int32_t pivot = 0xa2;
        if ((flags & 0x02) != 0) pivot = 0xa2;
        else if ((flags & 0x04) != 0) pivot = 0xae;
        else if ((flags & 0x200) != 0) pivot = 12 * building_width(entity) + 0x93;
        int32_t w_even = (cat == 3) ? (f->width & ~1) : f->width;
        dx = x + 2 * pivot - f->x - w_even;
        dy = y + f->y;
    } else {
        dx = x + f->x;
        dy = y + f->y;
    }
    surface.blit(*f, dx, dy, true, mirror, use_blend ? &blend_table : nullptr);
    if (emit_hit && entity != 0 && hit_callback) {
        hit_callback(entity, cat, dx, dy, f->width, f->height);
    }
}

WorldRenderer::WorldRenderer(const std::filesystem::path& data_dir,
                             const std::vector<uint8_t>& exe_data_ref,
                             const std::vector<uint8_t>& res001_ref,
                             const std::vector<uint8_t>& res008_ref)
    : res001(res001_ref), res008(res008_ref), exe_data(exe_data_ref) {
    if (auto raw = load_resource_entry(data_dir, "RES.001", 3); raw && raw->size() >= 65536) {
        blend_table.assign(raw->begin(), raw->begin() + 65536);
    }
    for (int32_t e = 4; e <= 6; ++e) {
        if (auto bank = graphics_bank_entry(res001, e)) {
            if (auto f = bank->frame(0)) fog_masks.push_back(*f);
        }
    }
    scenery_bank_ = graphics_bank_entry(res008, 6);
    if (exe_data.size() >= 0xc51b4) {
        owner_colors.assign(exe_data.begin() + 0xc5198, exe_data.begin() + 0xc51a4);
        initial_layer_table.assign(exe_data.begin() + 0xc51a8, exe_data.begin() + 0xc51b4);
    } else {
        owner_colors.assign(12, 0);
        initial_layer_table.assign(12, 0);
    }
    layer_table = initial_layer_table;
    tick_start_layer_table_ = initial_layer_table;
}

void WorldRenderer::reset_mission() {
    remembered_building.clear();
    building_ghosts.clear();
    unit_random.clear();
    layer_table = initial_layer_table;
    tick_start_layer_table_ = initial_layer_table;
    last_marker_tick_ = -1;
    flicker_rand_ = CRand{};
}

void WorldRenderer::record_building_ghost(int32_t id, const MovementWorld& w) {
    auto it = remembered_building.find(id);
    if (it == remembered_building.end() || it->second <= 0) return;
    int32_t rem = it->second;
    int32_t ex = w.entities.x(id), ey = w.entities.y(id);
    int32_t type = w.entities.type(id);
    auto sz = w.tables.building_size(type);
    int32_t fp = w.tables.executable.int32(w.building_descriptor(type));
    int32_t key = ex * 128 + ey;
    building_ghosts[key] = BuildingGhost{
        key, ex, ey, type, sz.width, sz.height,
        w.entities.int32(id, 0x52), rem - 1, fp
    };
}

void WorldRenderer::record_building_ghost(const PendingBuildingGhost& ghost) {
    int32_t cur_rem = 0;
    if (auto it = remembered_building.find(ghost.id); it != remembered_building.end()) cur_rem = it->second;
    int32_t rem = std::max(cur_rem, ghost.remembered);
    if (rem <= 0) return;
    int32_t key = ghost.x * 128 + ghost.y;
    building_ghosts[key] = BuildingGhost{
        key, ghost.x, ghost.y, ghost.type, ghost.width, ghost.height,
        ghost.graphic, rem - 1, ghost.fp_dword
    };
}

std::optional<IndexedFrame> WorldRenderer::cached_frame(int32_t graphic, int32_t frame) {
    if (static_cast<uint32_t>(graphic) == 0x80080006u) {
        if (!scenery_bank_ || scenery_bank_->frame_count() <= 0) return std::nullopt;
        int32_t idx = (frame >= 0 && frame < scenery_bank_->frame_count()) ? frame : 0;
        return scenery_bank_->frame(idx);
    }
    uint32_t entry = static_cast<uint32_t>(graphic) & 0xffffu;
    uint32_t key = (entry << 16) | (static_cast<uint32_t>(frame) & 0xffffu);
    if (auto it = frame_cache_.find(key); it != frame_cache_.end()) return it->second;
    auto bank = graphics_bank_entry(res001, static_cast<int32_t>(entry));
    if (!bank || bank->frame_count() <= 0 || frame < 0 || frame >= bank->frame_count()) return std::nullopt;
    auto f = bank->frame(frame);
    if (!f) return std::nullopt;
    if (frame_cache_.size() > 4096) frame_cache_.clear();
    frame_cache_.emplace(key, *f);
    return f;
}

void WorldRenderer::bake_terrain(const std::vector<uint8_t>& level) {
    terrain_surface.clear(0);
    auto word = [&](size_t off) -> int32_t {
        if (off + 1 >= level.size()) return 0;
        return static_cast<int32_t>(level[off]) | (static_cast<int32_t>(level[off + 1]) << 8);
    };
    auto dword = [&](size_t off) -> int32_t {
        return word(off) | (word(off + 2) << 16);
    };
    std::vector<D3GRBank> tile_banks;
    for (int32_t b = 0; b < 3; ++b) {
        if (auto bank = graphics_bank_entry(res008, b)) tile_banks.push_back(std::move(*bank));
    }
    for (int32_t ty = 0; ty < 32; ++ty) {
        for (int32_t tx = 0; tx < 32; ++tx) {
            int32_t tile = dword(523u + static_cast<size_t>((ty * 32 + tx) * 8));
            int32_t frame_idx = tile & 0xffff;
            int32_t bank_idx = static_cast<int32_t>(static_cast<uint32_t>(tile) >> 16);
            if (bank_idx >= 0 && static_cast<size_t>(bank_idx) < tile_banks.size()) {
                if (auto f = tile_banks[static_cast<size_t>(bank_idx)].frame(frame_idx)) {
                    terrain_surface.blit(*f, tx * 96, ty * 96, false);
                }
            }
        }
    }
    animated_scenery.clear();
    if (scenery_bank_) {
        for (int32_t cell = 0; cell < 16384; ++cell) {
            int32_t sid = word(8725u + static_cast<size_t>(cell * 6));
            int32_t cx = cell % 128, cy = cell / 128;
            if (sid >= 0x7c && sid < 0x100) {
                animated_scenery.push_back(AnimatedScenery{cx, cy, sid});
            } else if (sid < scenery_bank_->frame_count()) {
                if (auto f = scenery_bank_->frame(sid)) {
                    terrain_surface.blit(*f, cx * 24 + f->y, cy * 24 + f->x, true);
                }
            }
        }
    }
    for (int32_t cell = 0; cell < 16384; ++cell) {
        int32_t x = cell % 128, y = cell / 128;
        int32_t tile = dword(523u + static_cast<size_t>(((y / 4) * 32 + x / 4) * 8));
        int32_t frame = tile & 0xffff;
        int32_t bank = static_cast<int32_t>(static_cast<uint32_t>(tile) >> 16);
        int32_t scenery = word(8725u + static_cast<size_t>(cell * 6));
        uint8_t idx = 0;
        if (scenery < 9) {
            idx = 0xc5;
        } else if (bank < 2) {
            size_t table = (bank == 0) ? (0xc1800u - 0x1a00u) : (0xc15c0u - 0x1a00u);
            size_t off = table + static_cast<size_t>(frame * 16 + (y % 4) * 4 + (x % 4));
            idx = (off < exe_data.size()) ? exe_data[off] : 0;
        } else {
            idx = (frame < 4 || frame == 21) ? 0xf0 : 0xcc;
        }
        minimap_terrain[static_cast<size_t>(cell)] = idx;
    }
}

void WorldRenderer::advance_flicker_random(MovementWorld& w) {
    int32_t e = w.live_entity_head, guard_steps = 0;
    while (e != 0 && guard_steps < 2048) {
        ++guard_steps;
        int32_t cat = w.entities.category(e);
        if (cat == 1 || cat == 2) {
            for (int i = 0; i < 6; ++i) (void)flicker_rand_.next();
            int32_t val = flicker_rand_.next() % 50;
            unit_random[e] = val;
            w.entities.set_int8(e, 0x214, val);
        }
        e = w.entities.int32(e, 0x96);
    }
}

uint8_t WorldRenderer::pulse_color_index(int32_t frame_number) {
    int32_t al = frame_number % 14;
    if (al < 0) al += 14;
    return static_cast<uint8_t>((al < 7 ? al : 14 - al) + 8);
}

void WorldRenderer::render_world(Canvas8& fb, MovementWorld& w,
                                 int32_t camera_x, int32_t camera_y,
                                 const std::unordered_set<int32_t>& visible_coarse,
                                 int32_t frame_number, int32_t /*hover_entity*/,
                                 const std::optional<DragAnchor>& drag_start,
                                 std::pair<int32_t, int32_t> mouse_pos,
                                 const std::optional<BuildPreview>& build_preview,
                                 const std::optional<DestMarker>& dest_marker,
                                 bool /*show_health_bars_option*/,
                                 bool hud_visible,
                                 const std::function<void(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>& hit_callback) {
    int32_t view_right = hud_visible ? 0x1e8 : 0x278;
    fb.set_clip(8, 25, view_right, 456);
    fb.blit_surface(terrain_surface, camera_x, camera_y, 8, 25, view_right - 8, 431);

    if (scenery_bank_ && !animated_scenery.empty()) {
        int32_t fast_off = (frame_number % 12) / 3;
        int32_t slow_step = (frame_number % 450) / 75;
        int32_t slow_off = (slow_step <= 3) ? slow_step : (6 - slow_step);
        for (const auto& sc : animated_scenery) {
            int32_t sx = 8 + sc.x * 24 - camera_x;
            int32_t sy = 25 + sc.y * 24 - camera_y;
            if (sx <= -96 || sx >= view_right + 32 || sy <= -96 || sy >= 490) continue;
            int32_t fid = (sc.base_id < 0xd0 || sc.base_id >= 0xfc) ? (sc.base_id + fast_off) : (sc.base_id + slow_off);
            if (fid < scenery_bank_->frame_count()) {
                if (auto f = scenery_bank_->frame(fid)) {
                    fb.blit(*f, sx + f->y, sy + f->x, true);
                }
            }
        }
    }

    world_queue.reset();
    int32_t cam_cell_x = camera_x / 24, cam_cell_y = camera_y / 24;
    uint8_t pulse_color = pulse_color_index(frame_number);

    last_world_submissions = w.world_draws;
    for (const auto& call : w.world_draws) {
        const auto& a = call.args;
        if (call.kind == WorldSubmission::Kind::Sprite) {
            if (a.size() < 10 || a[5] < 0) continue;
            bool owned = (call.site == 0x4784a5 || call.site == 0x4786db);
            world_queue.push(DrawQueue::Item::sprite(
                a[0], a[1], a[2], a[3], a[4], owned ? a[6] : 0, a[7], a[8], a[9]), a[5]);
        } else if (call.kind == WorldSubmission::Kind::Overlay) {
            if (a.size() < 8 || a[7] < 0) continue;
            if (a[6] != 0) {
                world_queue.push(DrawQueue::Item::bar(a[0], a[1], a[3], a[5], a[2], static_cast<uint8_t>(a[4] & 0xff)), a[7]);
            } else {
                world_queue.push(DrawQueue::Item::rect(a[0], a[1], a[3], a[2], static_cast<uint8_t>(a[4] & 0xff)), a[7]);
            }
        }
    }

    int32_t e = w.live_entity_head, guard_steps = 0;
    while (e != 0 && guard_steps < 2048) {
        ++guard_steps;
        int32_t id = e;
        e = w.entities.int32(id, 0x96);
        if (w.entities.category(id) == 3 && w.entities.int32(id, 0x9a) > 0) {
            remembered_building[id] = w.entities.int32(id, 0x9a);
        }
    }

    if (!building_ghosts.empty()) {
        std::vector<int32_t> to_drop;
        for (const auto& [key, g] : building_ghosts) {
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
            if (dx > 25 || dy > 21 || dx + g.width < -2 || dy + g.height < -2) continue;
            int32_t ox = 8 + g.x * 24 - 147 - camera_x;
            int32_t oy = 25 + g.y * 24 - 88 - camera_y;
            int32_t layer = 650 - 24 * dy - dx;
            world_queue.push(DrawQueue::Item::sprite(g.graphic, g.frame, ox, oy, 0, 0, 3, (g.x << 7) | g.y, 0), layer);
            if (g.fp_dword == 0 && g.frame > 0) {
                world_queue.push(DrawQueue::Item::sprite(g.graphic, g.frame + 2, ox, oy, 0, 0, 3, (g.x << 7) | g.y, 0), 5);
            }
        }
        for (int32_t k : to_drop) building_ghosts.erase(k);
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
        if (sx <= -200 || sx >= 640 || sy <= -200 || sy >= 560) continue;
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
        world_queue.push(DrawQueue::Item::sprite(shot.kind, pose, sx, sy, s_flags, 0, 0, 0, 0), 1);
    }

    for (const auto& beam : w.drawn_beams) {
        world_queue.push(DrawQueue::Item::line(
            8 + beam.x0 - camera_x, 25 + beam.y0 - camera_y,
            8 + beam.x1 - camera_x, 25 + beam.y1 - camera_y,
            beam.color), beam.layer);
    }

    world_queue.flush(
        fb,
        [this](int32_t g, int32_t f) { return cached_frame(g, f); },
        [&w](int32_t id) { return w.tables.building_size(w.entities.type(id)).width; },
        [&w](int32_t id) { return w.entities.int32(id, 0x9a); },
        blend_table,
        hit_callback,
        [&w](int32_t id) { return w.tables.executable.int32(w.building_descriptor(w.entities.type(id))) == 0; });

    if (dest_marker && dest_marker->frame >= 1 && dest_marker->frame <= 8) {
        if (auto f = cached_frame(static_cast<int32_t>(0x80010293u), dest_marker->frame - 1)) {
            int32_t ox = 8 + dest_marker->cell.x * 24 - 147 - camera_x;
            int32_t oy = 25 + dest_marker->cell.y * 24 - 88 - camera_y;
            fb.blit(*f, ox + f->x, oy + f->y, true);
        }
    }

    render_fog(fb, camera_x, camera_y, visible_coarse, view_right - 8);

    if (build_preview) {
        int32_t rx = 8 + build_preview->x * 24 - camera_x;
        int32_t ry = 25 + build_preview->y * 24 - camera_y;
        uint8_t col = build_preview->valid ? 0x4d : 0x0a;
        fb.stroke_rect(rx, ry, rx + build_preview->w * 24 - 1, ry + build_preview->h * 24 - 1, col);
    }

    if (drag_start && !(hud_visible && drag_start->x >= 500)) {
        int32_t sx = drag_start->x + drag_start->cam_x - camera_x;
        int32_t sy = drag_start->y + drag_start->cam_y - camera_y;
        int32_t ex = std::min(mouse_pos.first, hud_visible ? 0x1f8 : 0x278);
        int32_t ey = std::min(mouse_pos.second, 480);
        if (sx != ex && sy != ey) {
            fb.stroke_rect(sx, sy, ex, ey, pulse_color);
        }
    }

    fb.reset_clip();
}

void WorldRenderer::render_fog(Canvas8& fb, int32_t camera_x, int32_t camera_y,
                               const std::unordered_set<int32_t>& visible_coarse, int32_t width) {
    if (fog_masks.size() != 3) return;
    int32_t cx_start = std::max(0, camera_x / 48);
    int32_t cx_end = std::min(64, (camera_x + width) / 48 + 2);
    int32_t cy_start = std::max(0, camera_y / 48);
    int32_t cy_end = std::min(64, (camera_y + 431) / 48 + 2);
    for (int32_t row = cy_start; row < cy_end; ++row) {
        int32_t col = cx_start;
        while (col < cx_end) {
            if (visible_coarse.count(row * 64 + col) != 0) { ++col; continue; }
            int32_t run = 1;
            while (run < 3 && col + run < 64 && visible_coarse.count(row * 64 + col + run) == 0) ++run;
            const auto& mask = fog_masks[static_cast<size_t>(run - 1)];
            fb.blit(mask, 8 + col * 48 + (mask.x - 147) - camera_x,
                    25 + row * 48 + (mask.y - 88) - camera_y, true);
            col += run;
        }
    }
}

void WorldRenderer::render_minimap(Canvas8& fb, const MovementWorld& w,
                                   int32_t camera_x, int32_t camera_y,
                                   const std::unordered_set<int32_t>& visible_coarse,
                                   const std::unordered_set<int32_t>& explored_coarse,
                                   int32_t tick, bool draw_markers, bool draw_camera_outline) {
    for (int32_t y = 0; y < 128; ++y) {
        size_t row_base = static_cast<size_t>((325 + y) * fb.width + 500);
        int32_t coarse_row = (y >> 1) * 64;
        for (int32_t x = 0; x < 128; ++x) {
            bool explored = explored_coarse.count(coarse_row + (x >> 1)) != 0;
            fb.pixels[row_base + static_cast<size_t>(x)] = explored ? minimap_terrain[static_cast<size_t>(y * 128 + x)] : 0;
        }
    }

    if (draw_markers) {
        if (tick == last_marker_tick_) {
            layer_table = tick_start_layer_table_;
        } else {
            tick_start_layer_table_ = layer_table;
            last_marker_tick_ = tick;
        }
        minimap_queue.reset();
        std::vector<int32_t> ids;
        int32_t e = w.live_entity_head, guard_steps = 0;
        while (e != 0 && guard_steps < 2048) {
            ++guard_steps;
            ids.push_back(e);
            e = w.entities.int32(e, 0x96);
        }
        std::sort(ids.begin(), ids.end());
        for (int32_t id : ids) {
            int32_t cat = w.entities.category(id);
            if (cat < 1 || cat > 3) continue;
            if (cat != 3 && ((w.entities.flags(id) & 0x20) != 0 || w.entities.mode(id) == 0xad)) continue;
            if (tick > 0 && tick % 15 == 0) {
                uint8_t saved = layer_table[11];
                for (int32_t k = 11; k >= 1; --k) layer_table[static_cast<size_t>(k)] = layer_table[0];
                layer_table[0] = saved;
            }
            int32_t raw_owner = w.entities.int32(id, 0x4a);
            int32_t layer_idx = (cat != 3 && raw_owner >= 0x5a) ? 0 : std::max(0, std::min(11, raw_owner));
            int32_t color_idx = std::max(0, std::min(11, raw_owner));
            int32_t s_mode = w.visibility_mode(id);
            if (raw_owner != w.local_player && cat == 1 && s_mode != 0 && s_mode != 2) continue;
            int32_t ex = w.entities.x(id), ey = w.entities.y(id);
            if (ex < 0 || ex >= 128 || ey < 0 || ey >= 128) continue;
            if (visible_coarse.count((ey >> 1) * 64 + (ex >> 1)) == 0) continue;
            uint8_t col = owner_colors[static_cast<size_t>(color_idx)];
            int32_t layer = static_cast<int32_t>(layer_table[static_cast<size_t>(layer_idx)]);
            int32_t mw = 1, mh = 1;
            if (cat == 3) {
                if (w.entities.int32(id, 0xca) <= 0) continue;
                auto sz = w.tables.building_size(w.entities.type(id));
                mw = sz.width; mh = sz.height;
            } else {
                int32_t sz = (w.tables.unit_class(w.entities.type(id)) == 1) ? 1 : 2;
                mw = sz; mh = sz;
            }
            for (int32_t dy = 0; dy < mh; ++dy) {
                for (int32_t dx = 0; dx < mw; ++dx) {
                    minimap_queue.push(DrawQueue::Item::pixel(500 + ex + dx, 325 + ey + dy, col), layer);
                }
            }
        }
        minimap_queue.flush(fb,
            [](int32_t, int32_t) -> std::optional<IndexedFrame> { return std::nullopt; },
            [](int32_t) { return 1; },
            [](int32_t) { return 0; },
            blend_table);
    }

    if (draw_camera_outline) {
        fb.set_clip(500, 325, 628, 453);
        int32_t cx = camera_x / 24, cy = camera_y / 24;
        fb.stroke_rect(std::max(500, 500 + cx - 1), std::max(325, 325 + cy - 1),
                       std::min(627, 500 + cx + 20), std::min(452, 325 + cy + 18), 0x4d);
        fb.reset_clip();
    }
}

} // namespace ww2
