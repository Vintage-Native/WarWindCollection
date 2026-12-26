#include "core/timer.hpp"

namespace ww1 {
namespace {

// REP STOSD with zero-extended AL, then REP STOSB for the remainder.
void padding(Memory& m, std::uint32_t dst, std::uint32_t count, bool exhausted) {
    const auto byte = m.u8(0x4c2da8, exhausted ? 0x4109e5 : 0x410a75);
    while (count >= 4) {
        m.w32(dst, byte, exhausted ? 0x4109ef : 0x410a81);
        dst += 4;
        count -= 4;
    }
    for (unsigned i = 0; i < count; ++i) m.w8(dst + i, byte, exhausted ? 0x4109f6 : 0x410a88);
}

}  // namespace

Passage refill_stream(Memory& m, TimerIO& io, std::uint32_t bytes) {
    try {
        StreamLock spans{};
        const auto offset = m.u32(0x4c2d98, 0x4109b2);
        const auto sound = m.u32(0x4c2d74, 0x4109b8);
        if (!sound) return {0, 0x4109be};
        if (io.lock(sound, offset, bytes, spans, 0)) return {};
        const auto used = m.u32(0x4c2d9c, 0x4109cc);
        const auto total = m.u32(0x4c2d8c, 0x4109d1);
        if (used >= total) {
            padding(m, spans.first, spans.first_size, true);
            io.unlock(m.u32(0x4c2d74, 0x410a0b), spans);
            const auto next = m.u32(0x4c2d98, 0x410a17) + bytes;
            const auto size = m.u32(0x4c2d90, 0x410a20);
            if (!size) return {0, 0x410a26};
            m.w32(0x4c2d98, next % size, 0x410a28);
            return {};
        }

        // The read uses the requested count even when Lock returned a second span.
        const auto read = used + bytes > total ? total - used : bytes;
        io.read_file(m.u32(0x4c2d70, 0x410a5a), spans.first, read);
        if (bytes > read) padding(m, spans.first + read, bytes - read, false);
        io.unlock(m.u32(0x4c2d74, 0x410a9d), spans);
        const auto consumed = m.u32(0x4c2d9c, 0x410aa9) + bytes;
        const auto next = m.u32(0x4c2d98, 0x410aaf) + bytes;
        const auto size = m.u32(0x4c2d90, 0x410aba);
        if (!size) return {0, 0x410ac0};
        const auto end = m.u32(0x4c2d8c, 0x410ac2);
        m.w32(0x4c2d9c, consumed, 0x410ac8);
        m.w32(0x4c2d98, next % size, 0x410ace);
        if (consumed >= end) {
            const auto param = m.u32(0x4c2da4, 0x410ad8);
            io.post(m.u32(0x4c2c20, 0x410ae6), 0x1500, 0, param);
        }
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

// 0x41103c with all three output pointers supplied by 0x411510.
bool wave_entry(Memory& m, std::uint32_t entry, Wave& wave) {
    const auto riff = m.u32(entry, 0x411066);
    const auto end = entry + 8 + m.u32(entry + 4, 0x411069);
    const auto type = m.u32(entry + 8, 0x41106c);
    if (riff != 0x46464952 || type != 0x45564157) return false;
    for (auto at = entry + 12; at < end;) {
        const auto chunk = m.u32(at, 0x41109c);
        const auto size = m.u32(at + 4, 0x41109f);
        const auto payload = at + 8;
        if (chunk == 0x20746d66 && !wave.format) {
            if (size < 14) return false;
            wave.format = payload;
            if (wave.data && wave.size) return true;
        } else if (chunk == 0x61746164 && (!wave.data || !wave.size)) {
            wave.data = payload;
            wave.size = size;
            if (wave.format) return true;
        }
        const auto next = payload + ((size + 1) & ~1u);
        if (next <= at) throw Unmapped{0x41112b};
        at = next;
    }
    return false;
}

namespace {
void stop_buffer(Memory& m, StreamIO& io, std::uint32_t handle, bool replacing) {
    io.stop(handle);
    io.release(m.u32(0x4c2d74, replacing ? 0x41155e : 0x411698));
    m.w32(0x4c2d74, 0, replacing ? 0x41156b : 0x4116a5);
}

// 0x4114b8. Slot +0xc is the mapped view, +0x10 the offset table.
bool prepare_stream(Memory& m, StreamIO& io, std::uint32_t id) {
    const auto slot = 0x4c29f4 + 20 * resource_archive(id);
    const auto index = resource_index(id) * 4;
    const auto table = m.u32(slot + 16, 0x4114ed);
    const auto view = m.u32(slot + 12, 0x4114f4);
    const auto entry = view + m.u32(table + index, 0x4114fb);
    Wave wave;
    if (!wave_entry(m, entry, wave)) return false;
    if (const auto sound = m.u32(0x4c2d74, 0x41151d)) {
        const auto old = m.u32(0x4c2d88, 0x41152a);
        if (m.u16(wave.format + 2, 0x41152f) != m.u16(old + 2, 0x411533) ||
            m.u32(old + 4, 0x41153d) != m.u32(wave.format + 4, 0x411540) ||
            m.u16(old + 14, 0x411549) != m.u16(wave.format + 14, 0x41154d))
            stop_buffer(m, io, sound, true);
    }
    if (!m.u32(0x4c2d74, 0x411570)) {
        const bool eight = m.u16(wave.format + 14, 0x411581) == 8;
        m.w8(0x4c2da8, eight ? 128 : 0, eight ? 0x411588 : 0x411593);
        m.w32(0x4c2d90, 0x18000, 0x4115ad);
        m.w32(0x4c2d94, 0x2000, 0x4115c7);
        // 20-byte descriptor copied at 0x4115d3. Reserved comes from 0x410030.
        m.w32(0x4c2d78, 20, 0x4115d3);
        m.w32(0x4c2d7c, 128, 0x4115d3);
        m.w32(0x4c2d80, 0x18000, 0x4115d3);
        m.w32(0x4c2d84, 0, 0x4115d3);
        m.w32(0x4c2d88, wave.format, 0x4115d3);
        const auto hr = io.create(m.u32(0x4b2600, 0x4115e4), 0x4c2d78, 0x4c2d74, 0);
        m.w32(0x4c2c1c, hr, 0x4115f0);
        if (hr) return false;
        m.w32(0x4c2d98, 0, 0x4115fd);
    }
    // 0x411424 seeks even when reusing an already playing buffer.
    const auto file = m.u32(slot, 0x411444);
    const auto offsets = m.u32(slot + 16, 0x41144b);
    m.w32(0x4c2d70, file, 0x411452);
    const auto offset = wave.data - entry + m.u32(offsets + index, 0x41145a);
    m.w32(0x4c2da0, offset, 0x411463);
    io.seek(file, offset);
    m.w32(0x4c2d9c, 0, 0x411472);
    m.w32(0x4c2d8c, wave.size, 0x411617);
    return true;
}
}  // namespace

Passage start_stream(Memory& m, StreamIO& io, std::uint32_t id, std::int32_t volume) {
    try {
        const auto device = m.u32(0x4b2600, 0x411668);
        m.w32(0x4c2da9, 0, 0x41166e);
        if (!device) return {};
        if (!id) {
            const auto sound = m.u32(0x4c2d74, 0x411683);
            if (!sound) return {};
            stop_buffer(m, io, sound, false);
            m.w32(0x4c2da4, 0, 0x4116aa);
            return {1, 0};
        }
        if (!prepare_stream(m, io, id)) return {};
        if (volume <= 0) {
            if (const auto sound = m.u32(0x4c2d74, 0x411631))
                m.w32(0x4c2c1c, io.volume(sound, volume), 0x411644);
        }
        const auto sound = m.u32(0x4c2d74, 0x4116d3);
        if (!sound) return {0, 0x4116d9};
        if (!(io.status(sound) & 1)) {
            const auto fill = refill_stream(m, io, m.u32(0x4c2d90, 0x4116e5));
            if (fill.unported) return fill;
            const auto hr = io.play(m.u32(0x4c2d74, 0x4116f3), 0, 0, 1);
            m.w32(0x4c2c1c, hr, 0x411700);
            if (hr) return {};
        }
        m.w32(0x4c2da4, id, 0x411719);
        m.w32(0x4c2da9, 1, 0x41171f);
        return {1, 0};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

namespace {
// 0x414d08. The caller ignores MCI errors and the open flag follows the
// requested operation. The host supplies the resolved directory from 0x486b34.
Passage midi_song(Memory& m, MidiIO& io, std::uint32_t filename) {
    if (m.u32(0x4b263c, 0x414d16)) {
        io.send("stop SONG", m.u32(0x4c2c20, 0x414d1f));
        io.send("close SONG", m.u32(0x4c2c20, 0x414d36));
        m.w32(0x4b263c, 0, 0x414d4f);
    }
    if (filename) {
        std::string command = "open " + io.data_directory() + "\\MIDI\\";
        while (const auto ch = m.u8(filename++, 0x414d7d)) command.push_back(static_cast<char>(ch));
        command += " alias SONG";
        io.send(command, m.u32(0x4c2c20, 0x414d85));
        io.send("play SONG notify", m.u32(0x4c2c20, 0x414d9c));
        m.w32(0x4b263c, 1, 0x414db2);
    }
    return {};
}
}  // namespace

Passage music_message(Memory& m, StreamIO* stream, MidiIO* midi, const NoticeMessage& handler,
                      std::uint32_t message, std::uint32_t wparam, std::uint32_t lparam) {
    if (message != 0x1500 && message != 0x3b9) return {0, 0x414eec};
    try {
        if (!handler) return {0, message == 0x1500 ? 0x415034u : 0x41505fu};
        const auto result = handler(message, wparam, lparam);
        if (result.unported) return result;
        if (result.value) return {};
        if (message == 0x1500) {
            const auto id = m.u32(0x4c2da4, 0x415043);
            if (!stream) return {0, 0x41165c};
            const auto restarted = start_stream(m, *stream, id, 1);
            if (restarted.unported) return restarted;
        } else if (wparam == 1) {
            if (!midi) return {0, 0x41507c};
            midi->send("seek SONG to start", m.u32(0x4c2c20, 0x41506e));
            midi->send("play SONG notify", m.u32(0x4c2c20, 0x415083));
        }
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage leader_music(Memory& m, StreamIO* io, std::uint32_t faction) {
    try {
        if (!m.u32(0x4c2a30, 0x4108c0)) return {};
        if (!io) return {0, 0x41165c};
        if (faction == 0xffffffffu) return start_stream(m, *io, 0, 0);
        const auto volume = m.u8(0x4b76b1, 0x47c8f1) ? 20 * m.u8(0x4b76b3, 0x47c8fc) - 1280 : -10000;
        return start_stream(m, *io, 0x8003000du + faction, volume);
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage mission_music(Memory& m, StreamIO* io, MidiIO* midi, std::uint32_t track) {
    try {
        if (!m.u8(0x4b76b1, 0x47c858)) track = 0xffffffffu;
        if (!m.u32(0x4c2a30, 0x4108c0)) {
            if (!midi) return {0, 0x414d08};
            const auto filename = track == 0xffffffffu ? 0 : m.u32(0x4ba3ec + 4 * track, 0x47c8c5);
            return midi_song(m, *midi, filename);
        }
        if (!io) return {0, 0x41165c};
        if (track == 0xffffffffu) return start_stream(m, *io, 0, 0);
        const auto volume = m.u8(0x4b76b1, 0x47c885) ? 20 * m.u8(0x4b76b3, 0x47c890) - 1280 : -10000;
        return start_stream(m, *io, 0x80030000u + track, volume);
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage tick_stream(Memory& m, TimerIO& io) {
    try {
        if (const auto sound = m.u32(0x4c2d74, 0x410b20)) {
            const auto play = io.play_cursor(sound);
            const auto offset = m.u32(0x4c2d98, 0x410b40);
            if (offset >= play || offset + m.u32(0x4c2d94, 0x410b49) <= play)
                return refill_stream(m, io, m.u32(0x4c2d94, 0x410b53));
        }
        return {};
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

Passage timer_iteration(Memory& m, TimerIO& io, const Resources& resources, const NoticeMessage& message,
                        NoticeScreen* screen) {
    try {
        io.sleep_ms(20);
        m.w32(0x4c29ec, m.u32(0x4c29ec, 0x410b10) + 20, 0x410b10);
        if (m.u32(0x4c2c14, 0x410b17)) return {};
        if (const auto result = tick_stream(m, io); result.unported) return result;
        return tick_notice(m, resources, message, screen);
    } catch (const Unmapped& u) {
        return {0, u.address};
    }
}

}  // namespace ww1
