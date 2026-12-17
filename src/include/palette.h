#ifndef BEDROCK_LEVEL_PALETTE_H
#define BEDROCK_LEVEL_PALETTE_H

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "color.h"
#include "nbt.h"

namespace bl {
    inline constexpr std::string_view UNKNOWN_BLOCK_NAME{"minecraft:unknown"};

    [[nodiscard]] constexpr bool is_air_block_name(std::string_view name) noexcept { return name == "minecraft:air"; }
    [[nodiscard]] constexpr bool is_water_block_name(std::string_view name) noexcept {
        return name == "minecraft:water" || name == "minecraft:flowing_water";
    }
    [[nodiscard]] constexpr bool is_unknown_block_name(std::string_view name) noexcept { return name == UNKNOWN_BLOCK_NAME; }
    [[nodiscard]] constexpr bool is_structure_void_block_name(std::string_view name) noexcept { return name == "minecraft:structure_void"; }

    // Read the layer header and 4096 block indices.
    std::vector<uint16_t> read_block_indices(std::span<const byte_t> stream, int& read, uint8_t& bits, uint32_t& palette_len);

    struct palette_entry {
        bl::nbt::compound_tag* tag = nullptr;
        std::string name{UNKNOWN_BLOCK_NAME};
        color base_color{};
        biome_tint_kind tint_kind{biome_tint_kind::none};
        int runtime_id{-1};
        bool is_air{false};
        bool is_water{false};
        bool is_unknown{true};
    };

    // Read palette entries and their resolved names.
    std::vector<palette_entry> read_palettes(std::span<const byte_t> stream, size_t number, int& read);

    // Write a complete layer body, recomputing bits from the palette.
    void write_layer(std::string& out, const std::vector<uint16_t>& blocks, const std::vector<palette_entry>& palette);

    // Build a palette entry from a parsed block-state compound.
    palette_entry make_palette_entry(bl::nbt::compound_tag* tag);
}  // namespace bl

#endif  // BEDROCK_LEVEL_PALETTE_H
