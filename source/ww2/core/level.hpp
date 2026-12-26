#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ww2 {

struct CampaignRestrictions {
    std::array<uint8_t, 27> race1{};
    std::array<uint8_t, 27> race2{};
    std::array<uint8_t, 24> race3{};
    std::array<uint8_t, 25> race4{};
};

/// WARMAP level parser.
class WarMap {
public:
    static constexpr int kSide = 128;

    struct Block {
        size_t start = 0;
        size_t size = 0;
        size_t count = 0;
    };

    static std::optional<WarMap> parse(std::span<const uint8_t> data);

    const std::vector<uint8_t>& bytes() const { return bytes_; }
    const std::string& title() const { return title_; }
    const std::map<int, size_t>& records() const { return records_; }
    size_t records_end() const { return records_end_; }

    uint16_t word(size_t off) const;
    int32_t integer(size_t off) const;

    std::pair<int, int> tile(int index) const;
    int occupant(int cell) const;
    int scenery(int cell) const;
    std::optional<int32_t> field(int id, size_t offset) const;
    std::optional<Block> runtime_block(int index) const;
    std::optional<std::vector<uint8_t>> trigger_records() const;
    CampaignRestrictions campaign_restrictions() const;

private:
    std::vector<uint8_t> bytes_;
    std::string title_;
    std::map<int, size_t> records_;
    size_t records_end_ = 0;
};

} // namespace ww2
