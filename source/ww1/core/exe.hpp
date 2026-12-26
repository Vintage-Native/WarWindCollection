// WW.EXE's initialised data, read from the user's installation: the static tables in DGROUP
// (unit types 0x4b3c38, house types 0x4b5e4c, ...) are the original's bytes, not copies in the source.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace ww1 {

class ExeImage {
public:
    // Maps each PE section's raw data at image base + RVA. Watcom leaves VirtualSize 0, so a
    // section's extent is its raw size. Returns nothing when the file is not a PE image.
    static std::optional<ExeImage> load(const std::filesystem::path& path);
    static std::optional<ExeImage> parse(std::vector<std::uint8_t> file);

    // The initialised bytes [address, address + size), or an empty span when they are not all
    // inside one section's raw data.
    std::span<const std::uint8_t> bytes(std::uint32_t address, std::uint32_t size) const;

private:
    struct Section {
        std::uint32_t address, size, offset;
    };
    std::vector<std::uint8_t> file_;
    std::vector<Section> sections_;
};

}  // namespace ww1
