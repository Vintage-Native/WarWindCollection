#include "cinepak.hpp"

#include <algorithm>

namespace ww1 {
namespace {
using Bytes = std::span<const std::uint8_t>;

int word(Bytes bytes, int offset) {
    return (bytes[offset] << 8) | bytes[offset + 1];
}

// Strip and chunk lengths include their own headers.
bool take(Bytes& input, int header, int& kind, Bytes& payload) {
    if (input.size() < 4) return false;
    kind = word(input, 0);
    const int size = word(input, 2);
    if (size < header || static_cast<std::size_t>(size) > input.size()) return false;
    payload = input.subspan(4, size - 4);
    input = input.subspan(size);
    return true;
}

// Flag words are interleaved with the data they describe, MSB first.
struct Flags {
    std::uint32_t bits = 0;
    int left = 0;

    bool read(Bytes& data, bool& value) {
        if (!left) {
            if (data.size() < 4) return false;
            bits = (std::uint32_t(word(data, 0)) << 16) | word(data, 2);
            data = data.subspan(4);
            left = 32;
        }
        value = (bits >> --left) & 1;
        return true;
    }
};

std::uint8_t channel(int n) {
    return static_cast<std::uint8_t>(std::clamp(n, 0, 255));
}
}  // namespace

bool Cinepak::update(Book& book, Bytes data, bool selective) {
    Flags flags;
    for (auto& vector : book) {
        if (data.empty() && !flags.left) break;
        if (selective) {
            bool present;
            if (!flags.read(data, present)) return false;
            if (!present) continue;
        }
        if (data.size() < 6) return false;
        const int u = static_cast<std::int8_t>(data[4]);
        const int v = static_cast<std::int8_t>(data[5]);
        for (int i = 0; i < 4; ++i) {
            const int y = data[i];
            vector[i] = {channel(y + 2 * v), channel(y - (u / 2) - v), channel(y + 2 * u)};
        }
        data = data.subspan(6);
    }
    return data.empty();
}

bool Cinepak::blocks(int strip, int kind, Bytes data) {
    Flags flags;
    const auto& books = strips_[strip];
    for (int y = strip * 120; y < (strip + 1) * 120; y += 4) {
        for (int x = 0; x < 320; x += 4) {
            if (kind == 0x3100) {
                bool changed;
                if (!flags.read(data, changed)) return false;
                if (!changed) continue;
            }
            bool fine = false;
            if (kind != 0x3200 && !flags.read(data, fine)) return false;
            const std::size_t count = fine ? 4 : 1;
            if (data.size() < count) return false;
            // A coarse vector gives one colour per quadrant. Fine blocks
            // instead select a separate four-colour vector per quadrant.
            for (int q = 0; q < 4; ++q) {
                const int origin = (y + (q / 2) * 2) * 320 + x + (q % 2) * 2;
                for (int p = 0; p < 4; ++p) {
                    const auto& rgb = fine ? books.fine[data[q]][p] : books.coarse[data[0]][q];
                    const int pixel = origin + (p / 2) * 320 + p % 2;
                    std::copy(rgb.begin(), rgb.end(), pixels_.data() + 3 * pixel);
                }
            }
            data = data.subspan(count);
        }
    }
    // Some block chunks contain a final alignment byte of unspecified value.
    return data.size() <= 1;
}

bool Cinepak::decode(Bytes packet) {
    if (packet.size() < 10 || packet[0] > 1 || (!ready_ && packet[0]) ||
        packet.size() != (std::size_t(packet[1]) << 16) + word(packet, 2) ||
        word(packet, 4) != 320 || word(packet, 6) != 240 || word(packet, 8) != 2) return false;
    const bool independent = packet[0] != 0;
    packet = packet.subspan(10);
    for (int i = 0; i < 2; ++i) {
        Bytes strip;
        int id;
        if (!take(packet, 12, id, strip) || (id != 0x1000 && id != 0x1100) ||
            word(strip, 0) || word(strip, 2) || word(strip, 4) != 120 || word(strip, 6) != 320) return false;
        if (i && !independent) strips_[i] = strips_[i - 1];
        strip = strip.subspan(8);
        bool drawn = false;
        while (!strip.empty()) {
            int kind;
            Bytes data;
            if (drawn || !take(strip, 4, kind, data)) return false;
            switch (kind) {
            case 0x2000: case 0x2100:
                if (!update(strips_[i].fine, data, kind == 0x2100)) return false;
                break;
            case 0x2200: case 0x2300:
                if (!update(strips_[i].coarse, data, kind == 0x2300)) return false;
                break;
            case 0x3000: case 0x3100: case 0x3200:
                if (!blocks(i, kind, data)) return false;
                drawn = true;
                break;
            default: return false;
            }
        }
        if (!drawn) return false;
    }
    ready_ = packet.empty();
    return ready_;
}

}  // namespace ww1
