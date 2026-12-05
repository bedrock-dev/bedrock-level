#ifndef BEDROCK_LEVEL_SUB_CHUNK_H
#define BEDROCK_LEVEL_SUB_CHUNK_H

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "bedrock_key.h"
#include "color.h"
#include "nbt.h"
#include "palette.h"

namespace bl {
    // On-disk SubChunkTerrain version byte.
    enum class SubChunkVersion : uint8_t {
        V1 = 1,  // Legacy single-layer palette storage
        V8 = 8,  // 1.2~1.17: header is version + layer count
        V9 = 9   // 1.18+: header also carries a Y index
    };

    /// Marker for a sub_chunk that was built rather than loaded: it has no version byte yet.
    inline constexpr uint8_t UNSET_SUB_CHUNK_VERSION = 0xff;

    [[nodiscard]] constexpr bool is_supported_sub_chunk_version(uint8_t version) noexcept {
        return version == static_cast<uint8_t>(SubChunkVersion::V1) || version == static_cast<uint8_t>(SubChunkVersion::V8) ||
               version == static_cast<uint8_t>(SubChunkVersion::V9);
    }

    struct block_appearance {
        std::string name{UNKNOWN_BLOCK_NAME};
        bl::color color{173, 8, 172, 255};
        bl::biome_tint_kind tint_kind{bl::biome_tint_kind::none};
        int runtime_id{-1};
        bool is_air{false};
        bool is_water{false};
        bool is_unknown{true};
    };

    class sub_chunk {
       public:
        /// One block layer: a palette plus a palette index per block position.
        struct layer {
            layer() = default;
            uint8_t bits{};
            uint8_t type{};
            uint32_t palette_len{};
            std::vector<uint16_t> blocks{};
            std::vector<palette_entry> palette;

            /// Write a block; untouched positions remain air.
            void set_block(int rx, int ry, int rz, const nbt::compound_tag* tag);

            /// Fill the entire layer with one block.
            void fill_blocks(const nbt::compound_tag* tag);

            /// Fill a clipped sub-chunk-local box with one block.
            void fill_blocks(const block_box& box, const nbt::compound_tag* tag);

            /// Remove unused palette entries and rebuild indices.
            void compact();

            ~layer();
        };

        sub_chunk() = default;
        ~sub_chunk();

        bool deserialize(std::span<const byte_t> data);
        bool deserialize(const byte_t* data, size_t len) { return deserialize(std::span<const byte_t>(data, len)); }

        /// Serialize to a SubChunkTerrain payload.
        [[nodiscard]] std::string serialize() const;

        void set_version(SubChunkVersion version) { this->version_ = static_cast<uint8_t>(version); }
        /// Raw on-disk version byte; UNSET_SUB_CHUNK_VERSION until deserialize() or set_version() runs.
        [[nodiscard]] inline uint8_t version() const { return this->version_; }

        void set_y_index(int8_t y_index) { this->y_index_ = y_index; }
        [[nodiscard]] inline int8_t y_index() const { return this->y_index_; }

        /// Block name without copying (lives as long as the sub_chunk); "minecraft:unknown" on miss
        [[nodiscard]] const std::string& get_block_name(int rx, int ry, int rz, int layer);

        nbt::compound_tag* get_block_raw(int rx, int ry, int rz, int layer);

        block_appearance get_block_with_color(int rx, int ry, int rz, int layer);

        const palette_entry* get_block_entry(int rx, int ry, int rz, int layer = 0) const {
            return this->palette_entry_at(rx, ry, rz, layer);
        }

        /// Write a block, creating missing layers as needed.
        void set_block(int rx, int ry, int rz, const nbt::compound_tag* tag, int layer_index = 0);

        /// True when any layer at one block column contains a non-air block.
        [[nodiscard]] bool is_block_column_non_air(int rx, int ry, int rz) const;

        /// Replaces retained target layers in one block column without creating trailing undefined source layers.
        bool replace_block_column(int rx, int ry, int rz, std::span<const nbt::compound_tag* const> layers,
                                  const nbt::compound_tag* air_block);

        /// Fill whole layers with one block.
        void fill_layer(const nbt::compound_tag* tag, int layer_index = -1);

        /// Fill a left-closed/right-open box in the selected layers.
        void fill_blocks(const block_box& box, const nbt::compound_tag* tag, int layer_index = -1);

        /// Compact every layer before writing.
        void compact();

       private:
        void push_back_layer(std::unique_ptr<layer> layer) { this->layers_.push_back(std::move(layer)); }

        /// Layer at index, appending uniform-air layers until it exists; nullptr when index < 0.
        [[nodiscard]] layer* ensure_layer(int index);

        // Shared palette lookup for the get_block* accessors; nullptr when coords/layer/index are invalid.
        [[nodiscard]] const palette_entry* palette_entry_at(int rx, int ry, int rz, int layer) const;

        uint8_t version_{UNSET_SUB_CHUNK_VERSION};
        int8_t y_index_{0};
        std::vector<std::unique_ptr<layer>> layers_;
    };

}  // namespace bl

#endif  // BEDROCK_LEVEL_SUB_CHUNK_H
