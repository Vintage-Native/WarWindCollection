#include "sdl3/engine.hpp"

#include "core/resources.hpp"

#include <algorithm>
#include <unordered_map>

namespace ww2 {

std::optional<int32_t> WarWindEngine::virtual_key(SDL_Keycode sym) {
    if (sym >= SDLK_A && sym <= SDLK_Z) return 0x41 + static_cast<int32_t>(sym - SDLK_A);
    if (sym >= SDLK_0 && sym <= SDLK_9) return 0x30 + static_cast<int32_t>(sym - SDLK_0);
    if (sym >= SDLK_F1 && sym <= SDLK_F12) return 0x70 + static_cast<int32_t>(sym - SDLK_F1);
    switch (sym) {
    case SDLK_BACKSPACE: return 0x08;
    case SDLK_TAB: return 0x09;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return 0x0d;
    case SDLK_ESCAPE: return 0x1b;
    case SDLK_SPACE: return 0x20;
    case SDLK_END: return 0x23;
    case SDLK_HOME: return 0x24;
    case SDLK_LEFT: return 0x25;
    case SDLK_UP: return 0x26;
    case SDLK_RIGHT: return 0x27;
    case SDLK_DOWN: return 0x28;
    case SDLK_PAUSE: return 0x13;
    case SDLK_SEMICOLON: return 0xba;
    case SDLK_EQUALS: return 0xbb;
    case SDLK_COMMA: return 0xbc;
    case SDLK_MINUS: return 0xbd;
    case SDLK_PERIOD: return 0xbe;
    case SDLK_SLASH: return 0xbf;
    case SDLK_GRAVE: return 0xc0;
    case SDLK_LEFTBRACKET: return 0xdb;
    case SDLK_BACKSLASH: return 0xdc;
    case SDLK_RIGHTBRACKET: return 0xdd;
    case SDLK_APOSTROPHE: return 0xde;
    default: return std::nullopt;
    }
}

KeyModifiers WarWindEngine::key_modifiers(SDL_Keymod mod) {
    return KeyModifiers{
        (mod & SDL_KMOD_CTRL) != 0,
        (mod & SDL_KMOD_SHIFT) != 0,
        (mod & SDL_KMOD_ALT) != 0
    };
}

void WarWindEngine::sync_keyboard_settings() {
    keyboard.scroll_speed = game_options.scroll_speed();
    keyboard.music_track = game_options.music_track();
}

void WarWindEngine::sync_input_state_from_core() {
    if (!world) return;
    const auto& w = *world;
    if (w.camera_cell.x * 24 != camera_x || w.camera_cell.y * 24 != camera_y) {
        camera_x = w.camera_cell.x * 24;
        camera_y = w.camera_cell.y * 24;
    }
    if (w.command_bar.targeting_placement == 0 && w.command_bar.targeting_line == 0 &&
        armed_command == ArmedCommand::target() && static_cast<int16_t>(w.possession_marker & 0xffff) == 0) {
        armed_command = ArmedCommand::none();
    }
    if (w.command_bar.submenu == 0 && (show_build_submenu || show_spell_submenu)) {
        show_build_submenu = false;
        show_spell_submenu = false;
    }
    if (w.command_bar.targeting_placement == 0) pending_build_type = std::nullopt;
    if (static_cast<int16_t>(w.possession_marker & 0xffff) == 2 && w.command_bar.ring_mask != 0) {
        int32_t anchor = static_cast<int32_t>(w.command_bar.spell_entity) & 0xffff;
        show_command_ring(anchor != 0 ? anchor : w.selection.head);
    } else if (command_menu_entity != 0) {
        close_command_menu();
    }
    if (keyboard.chat_active != 0) {
        std::string s = "> ";
        for (uint8_t b : keyboard.chat_text) {
            if (b == 0) break;
            s.push_back(static_cast<char>(b));
        }
        status_bar_text = std::move(s);
    }
    refresh_submenu_icons();
}

void WarWindEngine::apply_input_effects(const std::vector<KeyEffect>& effects) {
    for (const auto& effect : effects) {
        switch (effect.kind) {
        case KeyEffect::Kind::Redraw:
            break;
        case KeyEffect::Kind::VersionNotice:
            if (world) {
                world->notices.push(notice_bytes(static_cast<uint32_t>(executable.int32(0x4c610c))), 0xa0);
            }
            break;
        case KeyEffect::Kind::AllianceList:
            if (world) {
                for (const auto& line : effect.alliances) {
                    std::string joined;
                    for (size_t i = 0; i < line.size(); ++i) {
                        if (i > 0) joined += ", ";
                        joined += "Player " + std::to_string(line[i].side) + " " +
                                  res0_string(line[i].allied ? 0x35e : 0x35d) +
                                  " (Ctrl-F" + std::to_string(line[i].key) + ")";
                    }
                    std::vector<uint8_t> bytes(joined.begin(), joined.end());
                    world->notices.push(bytes, 0xa0);
                }
            }
            break;
        case KeyEffect::Kind::GameSpeed: {
            int32_t s = effect.a;
            game_options.set_game_speed(s - 1);
            apply_game_options();
            speed_tables_465530 = s;
            if (world) world->speed_tables_465530 = s;
            break;
        }
        case KeyEffect::Kind::Music: {
            int32_t track = effect.a;
            game_options.set_music_track(track);
            apply_game_options();
            audio.stop_music();
            audio.play_music(track);
            registry["Music Selection"] = track;
            save_preferences();
            break;
        }
        case KeyEffect::Kind::Screenshot:
            break;
        case KeyEffect::Kind::Overlay:
            if (world) {
                (void)world->list_overlay(effect.a, static_cast<int16_t>(mouse_pos.second),
                                          [this](const std::vector<uint8_t>& t) { return overlay_text_width(t); },
                                          [this](uint32_t id) { return overlay_resource(id); });
            }
            break;
        case KeyEffect::Kind::Sound:
            audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(effect.res_id), false}});
            break;
        case KeyEffect::Kind::CursorShow:
            break;
        case KeyEffect::Kind::BoxSelectPoint:
            if (world) {
                world->drag_select(static_cast<int16_t>(effect.a), static_cast<int16_t>(effect.b),
                                   keyboard.press, keyboard.hud_visible, key_modifiers(SDL_GetModState()).shift);
            }
            break;
        case KeyEffect::Kind::Chat:
            if (world && effect.chat_eval) {
                std::vector<uint8_t> line;
                if (effect.chat_eval->line.sender) {
                    std::string prefix = "Player " + std::to_string(*effect.chat_eval->line.sender) + ": ";
                    line.insert(line.end(), prefix.begin(), prefix.end());
                }
                if (effect.chat_eval->line.body_kind == ChatBodyKind::Resource) {
                    auto nb = notice_bytes(effect.chat_eval->line.resource_id);
                    line.insert(line.end(), nb.begin(), nb.end());
                } else if (effect.chat_eval->line.body_kind == ChatBodyKind::Piggy) {
                    auto nb = notice_bytes(0x4c6ca8u);
                    line.insert(line.end(), nb.begin(), nb.end());
                } else {
                    line.insert(line.end(), effect.chat_eval->line.text.begin(), effect.chat_eval->line.text.end());
                }
                world->notices.push(line, effect.chat_eval->line.duration);
            }
            break;
        case KeyEffect::Kind::DialogNo:
            break;
        }
    }
}

void WarWindEngine::mission_key_down(SDL_Keycode sym, SDL_Keymod mod) {
    if (!world) return;
    auto vk = virtual_key(sym);
    if (!vk) return;
    sync_keyboard_settings();
    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
    auto res = world->window_key_down(*vk, key_modifiers(mod), keyboard, [](uint8_t c) {
        return c >= 0x20 && c < 0x7f;
    });
    apply_input_effects(res.second);
    sync_input_state_from_core();
}

void WarWindEngine::handle_key_up(SDL_Keycode sym, SDL_Keymod mod) {
    if (screen != Screen::Mission || !world || active_overlay != Overlay::none() || mission_modal != MissionModal::None) return;
    auto vk = virtual_key(sym);
    if (!vk) return;
    auto res = world->key_up(*vk, false, key_modifiers(mod), keyboard);
    apply_input_effects(res.second);
    sync_input_state_from_core();
}

void WarWindEngine::mission_right_press(int32_t x, int32_t y) {
    if (!world) return;
    (void)world->right_press(x, y, keyboard);
}

void WarWindEngine::mission_right_release(int32_t x, int32_t y, SDL_Keymod mod) {
    if (!world) return;
    keyboard.right_held = 0;
    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
    int32_t hovered = (x >= 8 && y >= 25) ? entity_at_screen(x, y) : 0;
    auto res = world->right_release(x, y, hovered, key_modifiers(mod), keyboard);
    if (world->command_bar.submenu == 0) {
        show_build_submenu = false;
        show_spell_submenu = false;
    }
    if (armed_command != ArmedCommand::none() && static_cast<int16_t>(world->possession_marker & 0xffff) == 0) {
        armed_command = ArmedCommand::none();
    }
    apply_input_effects(res.second);
    sync_input_state_from_core();
}

int32_t WarWindEngine::overlay_text_width(const std::vector<uint8_t>& text) const {
    auto copy = text;
    copy.push_back(0x20);
    auto glyphs = original_text_glyphs(copy, font_normal, 0, 0);
    return glyphs.empty() ? 0 : glyphs.back()[1];
}

std::vector<uint8_t> WarWindEngine::overlay_resource(uint32_t id) const {
    std::string s = res0_string(static_cast<int32_t>(id & 0x7fffffffu));
    return std::vector<uint8_t>(s.begin(), s.end());
}

void WarWindEngine::draw_list_overlay() {
    if (!world) return;
    auto draws = world->list_overlay(-1, static_cast<int16_t>(mouse_pos.second),
                                     [this](const std::vector<uint8_t>& t) { return overlay_text_width(t); },
                                     [this](uint32_t id) { return overlay_resource(id); });
    auto bank = D3GRBank::parse(font_normal);
    if (!bank) return;
    int32_t sl = fb.clip_left, st = fb.clip_top, sr = fb.clip_right, sb = fb.clip_bottom;
    fb.set_clip(0, 0, 640, 480);
    int32_t cx = 0, cy = 0;
    auto draw_t = [&](const std::vector<uint8_t>& t) {
        for (const auto& g : original_text_glyphs(t, font_normal, cx, cy)) {
            if (auto f = bank->frame(g[0])) fb.blit(*f, g[1] + f->x, g[2] + f->y, true);
        }
    };
    for (const auto& d : draws) {
        switch (d.kind) {
        case ListOverlayDraw::Kind::Cursor:
            cx = d.a; cy = d.b;
            break;
        case ListOverlayDraw::Kind::Text:
            draw_t(d.text_bytes);
            break;
        case ListOverlayDraw::Kind::ResourceText:
            draw_t(overlay_resource(d.res_id));
            break;
        case ListOverlayDraw::Kind::Fill:
            fb.fill_rect(d.a, d.b, d.c, d.d, static_cast<uint8_t>(d.e & 0xff));
            break;
        }
    }
    fb.set_clip(sl, st, sr, sb);
}

void WarWindEngine::minimap_drag_frame() {
    if (screen != Screen::Mission || !world || !left_button_held || !left_press_x) return;
    world->camera_cell = Cell{camera_x / 24, camera_y / 24};
    Cell drawn = world->camera_cell;
    if (world->minimap_drag(mouse_pos.first, mouse_pos.second, *left_press_x, true,
                            keyboard.right_held != 0, keyboard.hud_visible, drawn)) {
        camera_x = world->camera_cell.x * 24;
        camera_y = world->camera_cell.y * 24;
    }
}

} // namespace ww2
