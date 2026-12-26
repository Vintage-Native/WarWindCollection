#include "core/world.hpp"

#include <cstdlib>

namespace ww2 {

void MovementWorld::emit_cell_sound(int32_t /*x*/, int32_t /*y*/, bool loop, int32_t res_id) {
    if (!on_sound_cue) return;
    if (loop) {
        uint32_t bit = static_cast<uint32_t>(wrap_add(res_id, 0x2e) & 0x1f);
        if (bit < 24) ambient_sound_mask |= (1u << bit);
    } else {
        on_sound_cue(SoundPlayCue{res_id, false});
    }
}

void MovementWorld::emit_spatial_sound(int32_t e, bool loop, int32_t res_id) {
    if (!on_sound_cue) return;
    int32_t x = entities.x(e), y = entities.y(e);
    bool on_screen = x >= camera_cell.x && x <= camera_cell.x + 24 && y >= camera_cell.y && y <= camera_cell.y + 20;
    if (on_screen || (entities.flags(e) & 1) != 0) {
        emit_cell_sound(x, y, loop, res_id);
    }
}

void MovementWorld::emit_death_sound(int32_t e, int32_t x, int32_t y) {
    if (!on_sound_cue) return;
    int32_t res_id = static_cast<int32_t>(0x8002006au + static_cast<uint32_t>(entities.type(e)));
    bool on_screen = x >= camera_cell.x && x <= camera_cell.x + 24 && y >= camera_cell.y && y <= camera_cell.y + 20;
    if (on_screen || entities.i32(e, 0x4a) == local_player) {
        on_sound_cue(SoundPlayCue{res_id, false});
    }
}

void MovementWorld::emit_action_sound(int32_t e) {
    if (!on_sound_cue) return;
    int32_t m = entities.mode(e);
    if ((m >= 0xb0 && m <= 0xd7) || (m >= 0x50 && m <= 0x62) || (m >= 0xe6 && m <= 0xef)) {
        if ((entities.flags(e) & 1) != 0) emit_spatial_sound(e, false, static_cast<int32_t>(0x80020000u));
        return;
    }
    if (m == 0x0b || m == 0xf1) {
        if ((entities.flags(e) & 1) != 0) emit_spatial_sound(e, false, static_cast<int32_t>(0x80020036u));
        return;
    }
    if (entities.category(e) == 2 && entities.type(e) == 0x1a) {
        emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d9u));
        return;
    }
    emit_spatial_sound(e, false, static_cast<int32_t>(0x80020002u + static_cast<uint32_t>(entities.type(e))));
}

void MovementWorld::emit_side_sound(int32_t side, int32_t res_id) {
    if (!on_sound_cue || side != local_player) return;
    on_sound_cue(SoundPlayCue{res_id, false});
}

int32_t MovementWorld::ambient_sound_bit(int32_t e) const {
    const auto* img = tables.exe;
    int32_t cat = entities.category(e), t = entities.type(e);
    if (cat == 2) {
        if (t < 0x1a || t > 0x67) return 0;
        uint8_t idx = img->byte(0x481b20u + static_cast<uint32_t>(t - 0x1a));
        uint32_t target = img->u32(0x481af4u + 4u * idx);
        switch (target) {
            case 0x481a7b: return 0x03;
            case 0x481a81: return 0x04;
            case 0x481a87: return 0x01;
            case 0x481a8d: return 0x02;
            case 0x481a93: return 0x0b;
            case 0x481a99: return 0x13;
            case 0x481a9f: return 0x0f;
            case 0x481aa5: return 0x0d;
            case 0x481aab: return 0x0e;
            default: return 0;
        }
    }
    if (cat == 1) {
        if (t < 0x1c || t > 0x55) return 0;
        uint8_t idx = img->byte(0x481b8cu + static_cast<uint32_t>(t - 0x1c));
        uint32_t target = img->u32(0x481b70u + 4u * idx);
        switch (target) {
            case 0x481acf: return 0x15;
            case 0x481ad5: return 0x16;
            case 0x481adb: return 0x05;
            case 0x481ae1: return 0x14;
            case 0x481ae7: return 0x12;
            case 0x481aed: return 0x10;
            default: return 0;
        }
    }
    return 0;
}

void MovementWorld::emit_ambient_sound(int32_t e) {
    if (!on_sound_cue) return;
    if ((entities.flags(e) & 0x2000) != 0) {
        emit_spatial_sound(e, true, static_cast<int32_t>(0x800200e9u));
    }
    int32_t cat = entities.category(e);
    if (cat == 1) {
        if ((entities.i32(e, 0x5a) & 4) != 0 && (entities.flags(e) & 0x200000) == 0) return;
        int32_t t = entities.type(e);
        if (t < 0x1c || t > 0x55) return;
        uint8_t idx = tables.exe->byte(0x481e0cu + static_cast<uint32_t>(t - 0x1c));
        uint32_t target = tables.exe->u32(0x481df4u + 4u * idx);
        if (target == 0x481cad) {
            if ((entities.flags(e) & 2) != 0) {
                emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d2u + static_cast<uint32_t>(ambient_sound_bit(e))));
            }
        } else if (target == 0x481cd4) {
            int32_t f = entities.flags(e);
            if ((f & 2) != 0 && (f & 0x200000) != 0) emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d8u));
            else if ((f & 2) != 0) emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d2u));
            else if ((f & 0x200000) != 0) emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d8u));
        }
    } else if (cat == 2) {
        if ((entities.i32(e, 0x5a) & 4) != 0 && (entities.flags(e) & 0x200000) == 0) return;
        int32_t t = entities.type(e);
        if (t < 0x1a || t > 0x67) return;
        uint8_t idx = tables.exe->byte(0x481e6cu + static_cast<uint32_t>(t - 0x1a));
        uint32_t target = tables.exe->u32(0x481e48u + 4u * idx);
        if (target == 0x481d67) {
            if (entities.mode(e) == 0xad && entities.i32(e, 0x4a) == local_player) {
                emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d9u));
            } else if ((entities.flags(e) & 2) != 0) {
                emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d5u));
            }
        } else if (target == 0x481dab) {
            if ((entities.flags(e) & 2) != 0) {
                emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d2u + static_cast<uint32_t>(ambient_sound_bit(e))));
            }
        } else if (target == 0x481dce) {
            if ((entities.flags(e) & 0x200000) != 0) {
                emit_spatial_sound(e, true, static_cast<int32_t>(0x800200d2u + static_cast<uint32_t>(ambient_sound_bit(e))));
            }
        }
    }
}

void MovementWorld::flush_ambient_sounds() {
    if (on_sound_cue) on_sound_cue(SoundAmbientMaskCue{ambient_sound_mask});
}

std::optional<int32_t> MovementWorld::faction_music_track(int32_t faction, int32_t offset) {
    if (offset < 0) return std::nullopt;
    switch (faction) {
        case 1: return 0x0e + offset;
        case 2: return 0x16 + offset;
        case 3: return 0x0a + offset;
        case 4: return 0x12 + offset;
        default: return std::nullopt;
    }
}

int32_t MovementWorld::mission_music_track(int32_t level_number) {
    return std::abs(level_number) % 6;
}

std::optional<int32_t> MovementWorld::leader_event_voice(int32_t leader_type, int32_t event) const {
    if (leader_type < 0x0c || leader_type > 0x45) return std::nullopt;
    uint8_t idx = tables.exe->byte(0x4821c4u + static_cast<uint32_t>(leader_type - 0x0c));
    uint32_t target = tables.exe->u32(0x482198u + 4u * idx);
    int32_t ecx = 0x14;
    switch (target) {
        case 0x482046: if (event == 4) ecx = 0; if (event == 2) ecx = 1; break;
        case 0x482064: if (event == 3) ecx = 2; if (event == 1) ecx = 3; break;
        case 0x482085: if (event == 1) ecx = 4; if (event == 4) ecx = 5; break;
        case 0x4820a6: if (event == 3) ecx = 6; break;
        case 0x4820bd: if (event == 3) ecx = 7; break;
        case 0x4820d4:
            if (event == 1) ecx = 9;
            if (event == 2) ecx = 0xa;
            if (event == 3) ecx = 8;
            if (event == 4) ecx = 0xb;
            break;
        case 0x482102:
            if (event == 1) ecx = 0xc;
            if (event == 2) ecx = 0xd;
            if (event == 4) ecx = 0xe;
            break;
        case 0x482126:
            if (event == 1) ecx = 0xf;
            if (event == 4) ecx = 0x10;
            break;
        case 0x482140: if (event == 2) ecx = 0x11; break;
        case 0x482150: if (event == 3) ecx = 0x12; break;
        default: break;
    }
    if (ecx == 0x14) return std::nullopt;
    return static_cast<int32_t>(0x800203feu + static_cast<uint32_t>(ecx));
}

} // namespace ww2
