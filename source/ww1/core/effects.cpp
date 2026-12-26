#include "core/main_menu.hpp"
#include "core/things.hpp"

#include <algorithm>

namespace ww1 {

// 0x410dd4. The low bit of the returned status governs reuse, even on error.
bool MainMenu::effect_playing(unsigned slot) {
    if (!memory.u32(slot, 0x410de4)) return false;
    const auto buffer = memory.u32(slot + 4, 0x410ded);
    if (!buffer) return false;
    if (!effects) throw Unmapped{0x410e03};
    unsigned flags = 0;
    memory.w32(0x4c2c1c, effects->status(buffer, flags), 0x410e06);
    return flags & 1;
}

// 0x410f88, EAX resource, EAX channel or zero.
unsigned MainMenu::check_channels(unsigned resource) {
    for (unsigned channel = 1; channel <= 10; ++channel) {
        const auto slot = 0x4c2960 + channel * 12;
        if (memory.u32(slot, 0x410f97) == resource && effect_playing(slot)) return channel;
    }
    return 0;
}

// 0x410f24 (matching resource) and 0x410f58 (all occupied channels).
// 0x410e80 stops without releasing. A later 0x410e18 owns reclamation.
unsigned MainMenu::stop_effects(unsigned resource) {
    unsigned count = 0;
    for (unsigned slot = 0x4c296c; slot < 0x4c29e4; slot += 12) {
        const auto id = memory.u32(slot, resource ? 0x410f36 : 0x410f67);
        if (!id || (resource && id != resource)) continue;
        const auto buffer = memory.u32(slot + 4, 0x410e95);
        if (!buffer || !effects) throw Unmapped{0x410e9c};
        memory.w32(0x4c2c1c, effects->stop(buffer), 0x410ea1);
        ++count;
    }
    return count;
}

// 0x410e18. Release precedes clearing the three channel dwords.
bool MainMenu::reclaim_effect(unsigned slot) {
    if (!memory.u32(slot, 0x410e2b) || effect_playing(slot)) return false;
    const auto object = memory.u32(slot + 4, 0x410e4b);
    if (!object || !effects) throw Unmapped{0x410e52};
    memory.w32(0x4c29e4, memory.u32(0x4c29e4, 0x410e3f) - memory.u32(slot + 8, 0x410e45), 0x410e56);
    effects->release(object);
    memory.w32(slot, 0, 0x410e5f);
    memory.w32(slot + 4, 0, 0x410e65);
    memory.w32(slot + 8, 0, 0x410e70);
    return true;
}

// 0x411140, EAX buffer, EDX PCM, EBX size. Lock can split the destination.
static bool fill_effect(EffectsIO& io, unsigned buffer, std::span<const std::uint8_t> pcm) {
    if (!buffer || pcm.empty()) return false;
    EffectLock spans{};
    if (io.lock(buffer, pcm.size(), spans) < 0) return false;
    for (auto dest : {spans.first, spans.second}) {
        if (dest.size() > pcm.size()) throw Unmapped{0x41119a};
        std::copy_n(pcm.begin(), dest.size(), dest.begin());
        pcm = pcm.subspan(dest.size());
    }
    io.unlock(buffer, spans);
    return true;
}

// 0x4111f8, EAX resource, EDX loop, EBX signed volume.
MainMenu::EffectResult MainMenu::play_effect(unsigned resource, bool loop, int volume) {
    auto& m = memory;
    const auto device = m.u32(0x4b2600, 0x411210);
    // 0x45b342 can save the returned EBX over a future AI score.
    // 0x410eac and 0x410ffc preserve the incoming volume.
    if (!device) return {false, unsigned(volume)};
    if (!effects) throw Unmapped{0x411226};
    if (static_cast<int>(m.u32(0x4c29e4, 0x411226)) >= static_cast<int>(m.u32(0x4b2634, 0x41122b))) {
        // 0x410eac includes channel zero. 0x410ffc starts at one.
        for (unsigned i = 0; i <= 10; ++i) reclaim_effect(0x4c2960 + i * 12);
    }
    unsigned slot = 0x4c296c;
    for (; slot < 0x4c29e4; slot += 12)
        if (!m.u32(slot, 0x411027) || reclaim_effect(slot)) break;
    if (slot == 0x4c29e4) return {false, unsigned(volume)};
    unsigned source = 0;
    for (unsigned at = 0x4c296c; at < 0x4c29e4; at += 12) {
        if (m.u32(at, 0x411268) == resource) {
            source = at;
            break;
        }
    }

    auto buffer = m.u32(slot + 4, 0x41128e);
    unsigned bytes = 0;
    if (source) {
        const int hr = effects->duplicate(device, m.u32(source + 4, 0x4112a0), buffer);
        m.w32(slot + 4, buffer, 0x4112b1);
        m.w32(0x4c2c1c, hr, 0x4112b4);
        if (hr) return {false, device};  // 0x4112a7
    } else {
        const auto entry = resources.entry(resource);
        if (entry.empty()) throw Unmapped{0x4112f9};
        Memory view;
        view.map(0, entry);
        Wave wave;
        if (!wave_entry(view, 0, wave)) return {false, std::nullopt};
        bytes = wave.size;
        const auto format_size = view.u32(wave.format - 4, 0x41109f);
        if (wave.format > entry.size() || format_size > entry.size() - wave.format) throw Unmapped{0x41133d};
        const int hr = effects->create(device, 0xc2, bytes, entry.subspan(wave.format, format_size), buffer);
        m.w32(slot + 4, buffer, 0x41133d);
        m.w32(0x4c2c1c, hr, 0x411340);
        if (hr) return {false, effects->device_table};  // EBX at 0x41133a
        if (wave.data > entry.size() || bytes > entry.size() - wave.data) throw Unmapped{0x41119a};
        if (!fill_effect(*effects, buffer, entry.subspan(wave.data, bytes))) {
            effects->release(buffer);
            // 0x411353 loads the PCM byte count. A failed Lock jumps
            // from 0x411186 to 0x4111ec before EBX is reused.
            return {false, bytes};
        }
    }
    // 0x411380..389 leaves 12 * channel in EBX even if Play fails.
    const auto channel_offset = slot - 0x4c2960;
    m.w32(0x4c2c1c, effects->position(buffer, 0), 0x41139f);
    m.w32(0x4c2c1c, effects->volume(buffer, volume), 0x4113b4);
    const int hr = effects->play(buffer, loop ? 1 : 0);
    m.w32(0x4c2c1c, hr, 0x4113d3);
    if (hr) return {false, channel_offset};
    m.w32(slot, resource, 0x4113ea);
    m.w32(slot + 8, bytes, source ? 0x4113f4 : 0x411408);
    if (!source) m.w32(0x4c29e4, m.u32(0x4c29e4, 0x411400) + bytes, 0x41140e);
    return {true, channel_offset};
}

MainMenu::EffectResult MainMenu::play_one_shot(unsigned resource) {
    const int volume = memory.u8(0x4b76b0, 0x46fc1d) ? 20 * memory.u8(0x4b76b2, 0x46fc28) - 1280 : -10000;
    return play_effect(resource, false, volume);
}

// The command and acknowledgement paths use the same three voice columns.
static unsigned voice_column(const Memory& m, unsigned id) {
    const auto subtype = m.u8(0x5044a0 + 124 * id, 0x41d131);
    const auto kind = m.u8(0x4b3c38 + 32 * subtype, 0x41d140);
    return kind == 1 ? 0 : kind == 2 || kind == 3 ? 2 : 1;
}

// 0x41d0c6..0x41d23f. The command sound number is a signed word.
unsigned command_voice(const Memory& memory) {
    const auto number = static_cast<std::int16_t>(memory.u16(0x4b60f0, 0x41d0c6));
    if (!number) return 0;
    if (number == 19) return 0x80020091;
    const auto id = memory.u16(0x4b274c, 0x41d113);
    unsigned side = memory.u8(0x4b342e, 0x41d216), column = 2;
    if (id <= 2048) {
        column = voice_column(memory, id);
        const auto race = race_of(memory, id);
        if (race.unported) throw Unmapped{race.unported};
        if (race.value != 0xffffffff) side = race.value;
    }
    return memory.u32(0x4b26d4 + 12 * side + 4 * column, 0x41d1dd) + number - 1;
}

void MainMenu::command_sound() {
    if (const auto id = command_voice(memory)) play_one_shot(id);
}

// 0x41dfe4 and 0x41e80c alternate a fixed voice bank with a table lookup.
unsigned order_voice(Memory& memory, bool ground) {
    const auto toggle = memory.u8(0x4b2659, ground ? 0x41dfe4 : 0x41e80c) ^ 1;
    memory.w8(0x4b2659, toggle, ground ? 0x41dfed : 0x41e815);
    const auto id = memory.u16(0x4b274c, 0x41dff9);
    unsigned side = memory.u8(0x4b342e, 0x41e0a6);
    unsigned column = 1;
    if (id <= 2048) {
        const auto race = race_of(memory, id);
        if (race.unported) throw Unmapped{race.unported};
        if (race.value != 0xffffffff) {
            side = race.value;
            column = voice_column(memory, id);
        } else column = toggle ? 0 : 2;
    }
    if (toggle) return 0x800201b5 + 3 * side + column;
    if (id > 2048 && !ground) column = 2;
    const auto base = memory.u32(0x4b26d4 + 12 * side + 4 * column, ground ? 0x41e1d7 : 0x41e9fd);
    return base + (id > 2048 && !ground ? 1 : 2);
}

}  // namespace ww1
