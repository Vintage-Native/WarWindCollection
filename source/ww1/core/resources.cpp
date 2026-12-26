#include "core/resources.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace ww1 {

std::optional<std::uint32_t> ResourceArchive::dword(std::uint64_t at) const {
    if (at + 4 > bytes_.size()) return std::nullopt;
    return static_cast<std::uint32_t>(bytes_[at]) | static_cast<std::uint32_t>(bytes_[at + 1]) << 8 |
           static_cast<std::uint32_t>(bytes_[at + 2]) << 16 | static_cast<std::uint32_t>(bytes_[at + 3]) << 24;
}

std::span<const std::uint8_t> ResourceArchive::entry(std::uint32_t index) const {
    const std::optional<std::uint32_t> offset = entry_offset(index);
    if (!offset || *offset > bytes_.size()) return {};
    return std::span<const std::uint8_t>(bytes_).subspan(*offset);
}

Resources Resources::open(const std::filesystem::path& directory) {
    Resources resources;
    for (int n = 0; n < kResourceArchives; ++n) {
        char name[16];
        std::snprintf(name, sizeof name, "RES.%03d", n);  // 0x4107c3
        std::ifstream file(directory / name, std::ios::binary);
        if (!file) continue;  // 0x4107e5: a missing archive stays closed
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        resources.archives_[n].emplace(std::move(bytes));
    }
    return resources;
}

std::span<const std::uint8_t> Resources::entry(std::uint32_t id) const {
    const ResourceArchive* a = archive(resource_archive(id));
    return a ? a->entry(resource_index(id)) : std::span<const std::uint8_t>{};
}

}  // namespace ww1
