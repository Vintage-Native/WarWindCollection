#include "core/exe.hpp"

#include <fstream>
#include <iterator>

namespace ww1 {
namespace {

std::uint32_t read32(const std::vector<std::uint8_t>& d, std::size_t at) {
    return d[at] | d[at + 1] << 8 | d[at + 2] << 16 | static_cast<std::uint32_t>(d[at + 3]) << 24;
}

std::uint16_t read16(const std::vector<std::uint8_t>& d, std::size_t at) {
    return static_cast<std::uint16_t>(d[at] | d[at + 1] << 8);
}

}  // namespace

std::optional<ExeImage> ExeImage::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return parse(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {}));
}

std::optional<ExeImage> ExeImage::parse(std::vector<std::uint8_t> file) {
    if (file.size() < 0x40 || file[0] != 'M' || file[1] != 'Z') return std::nullopt;
    const std::size_t pe = read32(file, 0x3c);
    if (pe + 0xf8 > file.size() || read32(file, pe) != 0x4550) return std::nullopt;
    const unsigned count = read16(file, pe + 6);
    const std::size_t optional_size = read16(file, pe + 0x14);
    const std::uint32_t base = read32(file, pe + 0x34);
    const std::size_t table = pe + 0x18 + optional_size;
    if (table + count * 0x28 > file.size()) return std::nullopt;
    ExeImage image;
    for (unsigned i = 0; i < count; ++i) {
        const std::size_t s = table + i * 0x28;
        const std::uint32_t rva = read32(file, s + 0x0c), raw_size = read32(file, s + 0x10),
                            raw_offset = read32(file, s + 0x14);
        if (raw_size == 0 || static_cast<std::uint64_t>(raw_offset) + raw_size > file.size()) continue;
        image.sections_.push_back({base + rva, raw_size, raw_offset});
    }
    image.file_ = std::move(file);
    return image;
}

std::span<const std::uint8_t> ExeImage::bytes(std::uint32_t address, std::uint32_t size) const {
    for (const Section& s : sections_)
        if (address >= s.address && static_cast<std::uint64_t>(address) + size <= static_cast<std::uint64_t>(s.address) + s.size)
            return {file_.data() + s.offset + (address - s.address), size};
    return {};
}

}  // namespace ww1
