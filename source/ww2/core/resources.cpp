#include "core/resources.hpp"
#include "core/types.hpp"

#include <cstdio>
#include <fstream>

namespace ww2 {

std::optional<std::vector<uint8_t>> load_archive_entry(
    const std::filesystem::path& archive_path, uint32_t index) {
    std::ifstream f(archive_path, std::ios::binary | std::ios::ate);
    if (!f) return std::nullopt;
    auto total = static_cast<size_t>(f.tellg());
    if (total < 8) return std::nullopt;

    uint8_t hdr[4];
    f.seekg(0);
    f.read(reinterpret_cast<char*>(hdr), 4);
    uint32_t count = read_u32(hdr, 0);
    if (index >= count) return std::nullopt;

    size_t table_off = 4 + size_t(index) * 4;
    if (table_off + 8 > total) return std::nullopt;
    uint8_t bounds[8];
    f.seekg(static_cast<std::streamoff>(table_off));
    f.read(reinterpret_cast<char*>(bounds), 8);
    uint32_t start = read_u32(bounds, 0);
    uint32_t end = read_u32(bounds, 4);
    if (end < start || end > total) return std::nullopt;

    std::vector<uint8_t> out(end - start);
    if (!out.empty()) {
        f.seekg(static_cast<std::streamoff>(start));
        f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    }
    return out;
}

std::optional<std::vector<uint8_t>> load_resource(
    const std::filesystem::path& data_dir, uint32_t res_id) {
    uint32_t bank = (res_id >> 16) & 0xffu;
    uint32_t idx = res_id & 0xffffu;
    char name[16];
    std::snprintf(name, sizeof(name), "RES.%03u", bank);
    return load_archive_entry(data_dir / name, idx);
}

std::string load_res0_string(const std::filesystem::path& data_dir, uint32_t index) {
    auto bytes = load_archive_entry(data_dir / "RES.000", index & 0xffffu);
    if (!bytes) return {};
    size_t len = 0;
    while (len < bytes->size() && (*bytes)[len] != 0) ++len;
    return std::string(reinterpret_cast<const char*>(bytes->data()), len);
}

} // namespace ww2
