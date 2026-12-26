#include "core/executable.hpp"
#include "core/types.hpp"

#include <fstream>

namespace ww2 {

std::optional<Executable> Executable::load(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return std::nullopt;
    auto size = f.tellg();
    if (size < 0x100) return std::nullopt;
    Executable exe;
    exe.bytes_.resize(static_cast<size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(exe.bytes_.data()), size)) return std::nullopt;

    std::span<const uint8_t> b(exe.bytes_);
    uint32_t pe = read_u32(b, 0x3c);
    if (pe + 24 > b.size() || read_u32(b, pe) != 0x00004550u) return std::nullopt;
    uint16_t nsec = read_u16(b, pe + 6);
    uint16_t opt = read_u16(b, pe + 20);
    uint32_t image_base = read_u32(b, pe + 24 + 28);
    size_t table = size_t(pe) + 24 + opt;
    for (uint16_t i = 0; i < nsec; ++i) {
        size_t off = table + size_t(i) * 40;
        if (off + 40 > b.size()) break;
        Section s;
        s.virt_size = read_u32(b, off + 8);
        s.va = image_base + read_u32(b, off + 12);
        s.raw_size = read_u32(b, off + 16);
        s.raw_off = read_u32(b, off + 20);
        exe.sections_.push_back(s);
    }
    return exe;
}

std::optional<size_t> Executable::file_offset(uint32_t va) const {
    for (const auto& s : sections_) {
        uint32_t span = s.raw_size > s.virt_size ? s.raw_size : s.virt_size;
        if (va >= s.va && va < s.va + span) {
            uint32_t delta = va - s.va;
            if (delta < s.raw_size && size_t(s.raw_off) + delta < bytes_.size()) {
                return size_t(s.raw_off) + delta;
            }
            return std::nullopt; // .bss zero-filled
        }
    }
    return std::nullopt;
}

uint8_t Executable::byte(uint32_t va) const {
    auto off = file_offset(va);
    return off ? bytes_[*off] : 0;
}
uint16_t Executable::u16(uint32_t va) const {
    return static_cast<uint16_t>(byte(va) | (uint16_t(byte(va + 1)) << 8));
}
int16_t Executable::i16(uint32_t va) const { return static_cast<int16_t>(u16(va)); }
uint32_t Executable::u32(uint32_t va) const {
    return uint32_t(byte(va)) | (uint32_t(byte(va + 1)) << 8)
         | (uint32_t(byte(va + 2)) << 16) | (uint32_t(byte(va + 3)) << 24);
}
int32_t Executable::i32(uint32_t va) const { return static_cast<int32_t>(u32(va)); }

std::vector<Executable::SectionView> Executable::section_contents() const {
    std::vector<SectionView> out;
    out.reserve(sections_.size());
    for (const auto& s : sections_) {
        if (s.raw_off >= bytes_.size() || s.raw_size == 0) continue;
        size_t len = std::min<size_t>(s.raw_size, bytes_.size() - s.raw_off);
        out.push_back(SectionView{
            s.va,
            std::vector<uint8_t>(bytes_.begin() + static_cast<ptrdiff_t>(s.raw_off),
                                 bytes_.begin() + static_cast<ptrdiff_t>(s.raw_off + len)),
        });
    }
    return out;
}

} // namespace ww2
