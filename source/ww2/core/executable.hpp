#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace ww2 {

/// Read-only PE section mapper for WARWIND2.EXE static data tables.
class Executable {
public:
    static std::optional<Executable> load(const std::filesystem::path& path);

    uint8_t byte(uint32_t va) const;
    int16_t i16(uint32_t va) const;
    uint16_t u16(uint32_t va) const;
    int32_t i32(uint32_t va) const;
    uint32_t u32(uint32_t va) const;

    // Convenience signed-VA overloads
    uint8_t byte(int32_t va) const { return byte(static_cast<uint32_t>(va)); }
    int32_t int16(int32_t va) const { return i16(static_cast<uint32_t>(va)); }
    int32_t int32(int32_t va) const { return i32(static_cast<uint32_t>(va)); }
    int32_t int16(uint32_t va) const { return i16(va); }
    int32_t int32(uint32_t va) const { return i32(va); }

    struct SectionView {
        uint32_t address = 0;
        std::vector<uint8_t> bytes;
    };
    std::vector<SectionView> section_contents() const;

private:
    struct Section {
        uint32_t va = 0;
        uint32_t raw_off = 0;
        uint32_t raw_size = 0;
        uint32_t virt_size = 0;
    };
    std::optional<size_t> file_offset(uint32_t va) const;
    std::vector<uint8_t> bytes_;
    std::vector<Section> sections_;
};

} // namespace ww2
