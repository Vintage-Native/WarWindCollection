#include "core/level.hpp"
#include "core/types.hpp"

#include <algorithm>
#include <cstring>

namespace ww2 {

std::optional<WarMap> WarMap::parse(std::span<const uint8_t> data) {
    if (data.size() < 107027) return std::nullopt;
    if (std::memcmp(data.data(), "WARMAP", 6) != 0) return std::nullopt;
    if (read_u32(data, 6) != 1 || read_u32(data, 515) != 8 || read_u32(data, 519) != 1024
        || read_u32(data, 8715) != 6 || read_u32(data, 8719) != 16384) {
        return std::nullopt;
    }
    WarMap m;
    m.bytes_.assign(data.begin(), data.end());
    size_t tlen = 0;
    while (tlen < 64 && data[10 + tlen] != 0) ++tlen;
    m.title_.assign(reinterpret_cast<const char*>(data.data() + 10), tlen);

    size_t pos = 107027;
    while (pos + 656 <= data.size() && read_u32(data, pos + 4) == 644u) {
        int id = static_cast<int>(read_u32(data, pos + 652));
        m.records_[id] = pos;
        pos += 652;
    }
    m.records_end_ = pos + 4;
    return m;
}

uint16_t WarMap::word(size_t off) const { return read_u16(bytes_, off); }
int32_t WarMap::integer(size_t off) const { return read_i32(bytes_, off); }

std::pair<int, int> WarMap::tile(int index) const {
    return {read_u16(bytes_, 523 + size_t(index) * 8), read_u16(bytes_, 525 + size_t(index) * 8)};
}

int WarMap::occupant(int cell) const { return read_u16(bytes_, 8723 + size_t(cell) * 6); }
int WarMap::scenery(int cell) const { return read_i32(bytes_, 8725 + size_t(cell) * 6); }

std::optional<int32_t> WarMap::field(int id, size_t offset) const {
    auto it = records_.find(id);
    if (it == records_.end()) return std::nullopt;
    return read_i32(bytes_, it->second + 12 + offset);
}

std::optional<WarMap::Block> WarMap::runtime_block(int index) const {
    size_t off = records_end_ + 5;
    for (int i = 0; i <= index; ++i) {
        if (off + 8 > bytes_.size()) return std::nullopt;
        size_t sz = read_u32(bytes_, off);
        size_t cnt = read_u32(bytes_, off + 4);
        off += 8;
        if (cnt != 0 && sz > (bytes_.size() - off) / cnt) return std::nullopt;
        if (i == index) return Block{off, sz, cnt};
        off += sz * cnt;
    }
    return std::nullopt;
}

std::optional<std::vector<uint8_t>> WarMap::trigger_records() const {
    size_t off = records_end_ + 5;
    std::vector<std::pair<size_t, size_t>> headers;
    while (off + 8 <= bytes_.size()) {
        size_t sz = read_u32(bytes_, off);
        size_t cnt = read_u32(bytes_, off + 4);
        if (cnt != 0 && sz > (bytes_.size() - off - 8) / cnt) return std::nullopt;
        headers.emplace_back(sz, cnt);
        off += 8 + sz * cnt;
        if (headers.size() < 7) continue;
        if (headers[headers.size() - 7] != std::pair<size_t, size_t>{1, 1024}) continue;
        bool six_ok = true;
        for (size_t k = headers.size() - 6; k < headers.size(); ++k) {
            if (headers[k] != std::pair<size_t, size_t>{1, 16384}) { six_ok = false; break; }
        }
        if (!six_ok) continue;
        if (off + 4 > bytes_.size()) return std::nullopt;
        int32_t count32 = read_i32(bytes_, off);
        int32_t recs = std::max<int32_t>(0, count32 + 1);
        if (recs > 200) return std::nullopt;
        size_t end = off + 4 + static_cast<size_t>(recs) * 0x732;
        if (end + 24 > bytes_.size()) return std::nullopt;
        if (read_u32(bytes_, end) != 1 || read_u32(bytes_, end + 4) != 8
            || read_u32(bytes_, end + 16) != 4 || read_u32(bytes_, end + 20) != 48) {
            return std::nullopt;
        }
        std::vector<uint8_t> block(200 * 0x732, 0);
        std::memcpy(block.data(), bytes_.data() + off + 4, static_cast<size_t>(recs) * 0x732);
        return block;
    }
    return std::nullopt;
}

CampaignRestrictions WarMap::campaign_restrictions() const {
    CampaignRestrictions r{};
    if (bytes_.size() >= 139) {
        size_t t = bytes_.size() - 139;
        if (read_u32(bytes_, t) == 1 && read_u32(bytes_, t + 4) == 0x1b
            && read_u32(bytes_, t + 35) == 1 && read_u32(bytes_, t + 39) == 0x1b
            && read_u32(bytes_, t + 70) == 1 && read_u32(bytes_, t + 74) == 0x18
            && read_u32(bytes_, t + 102) == 1 && read_u32(bytes_, t + 106) == 0x19) {
            std::memcpy(r.race1.data(), bytes_.data() + t + 8, 27);
            std::memcpy(r.race2.data(), bytes_.data() + t + 43, 27);
            std::memcpy(r.race3.data(), bytes_.data() + t + 78, 24);
            std::memcpy(r.race4.data(), bytes_.data() + t + 110, 25);
        }
    }
    return r;
}

} // namespace ww2
