// RES.000-RES.014: WW.EXE's resource archives (docs/ww1/data-formats.md, "RES archives").
//
// The original maps each archive file whole (0x4107b8: CreateFileA, CreateFileMappingA, MapViewOfFile)
// into one of 15 slots of 0x14 bytes at 0x4c29f4: +0x00 file, +0x04 mapping, +0x08 the first dword
// (the entry count), +0x0c the view, +0x10 the offset table (view + 4). A resource ID is
// archive << 16 | index (bits 16-30 and 0-15, 0x410934); 0x41094c returns view + table[index], with no
// bound on the index and no size: an entry runs on to whatever follows it.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace ww1 {

constexpr int kResourceArchives = 15;  // 0x4108d4, 0x4108f8

constexpr std::uint32_t resource_archive(std::uint32_t id) { return (id & 0x7fff0000U) >> 16; }  // 0x410934
constexpr std::uint32_t resource_index(std::uint32_t id) { return id & 0xffffU; }                  // 0x410934
constexpr std::uint32_t resource_id(std::uint32_t archive, std::uint32_t index) {
    return archive << 16 | index;
}

class ResourceArchive {
public:
    explicit ResourceArchive(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}

    // The first dword (slot +0x08). The original never checks an index against it.
    std::uint32_t count() const { return dword(0).value_or(0); }

    // 0x41094c: the offset of entry `index` from the start of the file, read from the table at +4
    // without a bound on `index`. Empty when the table slot lies outside the file (the original would
    // read whatever is mapped there).
    std::optional<std::uint32_t> entry_offset(std::uint32_t index) const {
        return dword(4 + 4 * static_cast<std::uint64_t>(index));
    }

    // The bytes from entry `index` to the end of the file, or empty when the offset is outside it.
    std::span<const std::uint8_t> entry(std::uint32_t index) const;

    std::span<const std::uint8_t> bytes() const { return bytes_; }

private:
    std::optional<std::uint32_t> dword(std::uint64_t at) const;

    std::vector<std::uint8_t> bytes_;
};

class Resources {
public:
    // 0x4108d4 / 0x4107b8: opens RES.000 to RES.014 in `directory`, each one that exists.
    static Resources open(const std::filesystem::path& directory);

    // 0x4108b8: whether archive `archive` is open.
    bool is_open(std::uint32_t archive) const {
        return archive < archives_.size() && archives_[archive].has_value();
    }
    const ResourceArchive* archive(std::uint32_t archive) const {
        return is_open(archive) ? &*archives_[archive] : nullptr;
    }

    // 0x41094c: entry `id` to the end of its archive; empty when the archive is not open or the
    // offset lies outside the file.
    std::span<const std::uint8_t> entry(std::uint32_t id) const;

    void set(std::uint32_t archive, ResourceArchive contents) { archives_.at(archive) = std::move(contents); }

private:
    std::array<std::optional<ResourceArchive>, kResourceArchives> archives_;
};

}  // namespace ww1
