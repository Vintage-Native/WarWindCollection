#pragma once

#include <SDL3/SDL.h>
#include <string_view>

namespace ww1::avi {
using Bytes = std::string_view;

// Walk the installed AVI sequentially, independently of the probe's idx1 reader.
// WW.EXE advances over an extra pad byte for odd chunks at 0x412980.
inline bool next_chunk(Bytes& remaining, Bytes& tag, Bytes& payload) {
    if (remaining.size() < 8) return false;
    tag = remaining.substr(0, 4);
    Uint32 length;
    SDL_memcpy(&length, remaining.data() + 4, sizeof(length));
    const std::size_t size = SDL_Swap32LE(length);
    remaining.remove_prefix(8);
    if (size > remaining.size() || (size & 1) > remaining.size() - size) return false;
    payload = remaining.substr(0, size);
    remaining.remove_prefix(size + (size & 1));
    return true;
}

inline Bytes find_list(Bytes chunks, Bytes type) {
    Bytes tag, data;
    while (next_chunk(chunks, tag, data)) {
        if (tag == "LIST" && data.starts_with(type)) return data.substr(4);
    }
    return {};
}

// MainAVIHeader.dwTotalFrames supplies the upper bound at 0x412b1e.
inline int frame_count(Bytes headers) {
    Bytes tag, data;
    if (!next_chunk(headers, tag, data) || tag != "avih" || data.size() < 20) return 0;
    Uint32 frames;
    SDL_memcpy(&frames, data.data() + 16, sizeof(frames));
    return static_cast<int>(SDL_Swap32LE(frames));
}

// AVI stream 01 is WAVE_FORMAT_PCM, mono, 22050 Hz, 44100 bytes/s,
// two bytes per sample. Check the file against the DirectSound request.
inline bool matches_format(Bytes headers) {
    Bytes tag, stream;
    int index = 0;
    while (next_chunk(headers, tag, stream)) {
        if (tag != "LIST" || !stream.starts_with("strl") || index++ != 1) continue;
        stream.remove_prefix(4);
        Bytes data;
        if (!next_chunk(stream, tag, data) || tag != "strh" || !data.starts_with("auds")) return false;
        constexpr Bytes pcm("\x01\x00\x01\x00\x22\x56\x00\x00\x44\xac\x00\x00\x02\x00\x10\x00", 16);
        return next_chunk(stream, tag, data) && tag == "strf" && data == pcm;
    }
    return false;
}

}  // namespace ww1::avi
