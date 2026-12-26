#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ww2 {

/// Reads an indexed entry from a War Wind II archive (RES.000..RES.005, LEVELS.DAT).
std::optional<std::vector<uint8_t>> load_archive_entry(
    const std::filesystem::path& archive_path, uint32_t index);

/// Reads a RES.000..RES.005 entry by 32-bit resource ID (0x8000xxxx..0x8005xxxx).
std::optional<std::vector<uint8_t>> load_resource(
    const std::filesystem::path& data_dir, uint32_t res_id);

/// Reads a NUL-terminated string from RES.000.
std::string load_res0_string(const std::filesystem::path& data_dir, uint32_t index);

} // namespace ww2
