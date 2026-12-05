#ifndef BEDROCK_LEVEL_RAW_CHUNK_H
#define BEDROCK_LEVEL_RAW_CHUNK_H

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bedrock_key.h"
#include "leveldb/write_batch.h"
#include "utils.h"

namespace bl {

    class bedrock_level;

    namespace nbt {
        class compound_tag;
    }  // namespace nbt

    class actor;

    // Bitmask of chunk data to read and parse.
    enum chunk_load_policy : uint8_t {
        Terrain = 1 << 0,      // subchunks + biome/height map
        PendingTick = 1 << 1,  // pending ticks key
        Actor = 1 << 2,        // entities (actors) + digest
        BlockActor = 1 << 3,   // block entities key
        Others = 1 << 4,       // version keys and remaining normal keys
        Jigsaw = 1 << 5,       // JigsawStructureBlueprint values
        HSA = 1 << 6,          // hardcoded spawn areas
        All = Terrain | PendingTick | Actor | BlockActor | Others | Jigsaw | HSA
    };

    constexpr chunk_load_policy operator|(chunk_load_policy a, chunk_load_policy b) {
        return static_cast<chunk_load_policy>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
    }

    constexpr bool has_flag(chunk_load_policy value, chunk_load_policy flag) {
        return (static_cast<uint8_t>(value) & static_cast<uint8_t>(flag)) != 0;
    }

    // Raw chunk key/value data.
    class raw_chunk {
       public:
        // Marker keys that gate chunk validity, oldest format first.
        inline static const chunk_key::key_type MARKER_KEYS[] = {chunk_key::LegacyTerrain, chunk_key::VersionOld, chunk_key::VersionNew};

        explicit raw_chunk(const chunk_pos& pos) : pos_(pos) {}

        raw_chunk() = default;
        raw_chunk(const raw_chunk& other) = default;

        /// Format the chunk was saved in, taken from the version marker payload.
        [[nodiscard]] LevelChunkFormat chunk_format() const { return this->chunk_format_; }

        /// Set the format for a raw chunk built from scratch.
        void set_chunk_format(LevelChunkFormat format) { this->chunk_format_ = format; }

        void clear_terrain();
        void clear_entities();

        bool read(bedrock_level& level, chunk_load_policy policy = chunk_load_policy::All);

        bool write(leveldb::WriteBatch& batch, bool clear);

        [[nodiscard]] std::vector<byte_t> serialize() const;
        bool deserialize(const std::vector<byte_t>& data);

        [[nodiscard]] std::string_view get_normal_key(chunk_key::key_type key) const noexcept;
        [[nodiscard]] std::string_view get_sub_chunk(int8_t yindex) const noexcept;
        const std::map<chunk_key::key_type, std::string>& get_normal_data() const { return data_; }
        /// Raw JigsawStructureBlueprint values keyed by their identifier hash.
        const std::map<std::uint64_t, std::string>& get_jigsaw_data() const { return jigsaw_data_; }
        const std::map<int8_t, std::string>& get_sub_chunks() const { return sub_chunk_data_; }
        const std::string& get_actor_digest() const { return actor_digest_; }
        const std::map<std::string, std::string>& get_entities() const { return entities_; }
        const chunk_pos& pos() const { return pos_; }

        /// Return the stored terrain's world Y range, or {0, -1} when empty.
        [[nodiscard]] std::pair<int, int> get_y_range() const;

        /// Move stored world coordinates to another chunk position.
        void move_to(const bl::chunk_pos& pos, bedrock_level* level);
        void set_normal(chunk_key::key_type key, std::string_view data) { data_[key] = data; }
        /// Replaces the SubChunkTerrain payload at yindex (empty data deletes the key on write).
        void set_sub_chunk(int8_t yindex, std::string data) { sub_chunk_data_[yindex] = std::move(data); }
        /// Replace the entity payload using this chunk's storage format.
        void set_entities(const std::vector<bl::actor*> actors);

        /// Replace the concatenated BlockEntity payload; empty clears it.
        void set_block_entities(const std::vector<nbt::compound_tag*>& entities);

       private:
        chunk_pos pos_;
        std::map<chunk_key::key_type, std::string> data_;
        std::map<std::uint64_t, std::string> jigsaw_data_;
        std::map<int8_t, std::string> sub_chunk_data_;
        std::string actor_digest_;
        std::map<std::string, std::string> entities_;
        LevelChunkFormat chunk_format_{LevelChunkFormat::V1_18_3IndividualActorStorage};
    };

}  // namespace bl

#endif  // BEDROCK_LEVEL_RAW_CHUNK_H
