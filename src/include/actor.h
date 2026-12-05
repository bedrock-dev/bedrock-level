#ifndef BEDROCK_LEVEL_ACRTOR_H
#define BEDROCK_LEVEL_ACRTOR_H
#include <cstdint>
#include <optional>
#include <string_view>

#include "bedrock_key.h"
#include "nbt.h"
#include "utils.h"

namespace bl {
    class bedrock_level;
    class actor {
       public:
        bool deserialize(const byte_t* data, size_t len);

        bool deserialize(const bl::nbt::compound_tag* nbt);

        /// Take ownership of nbt (no deep copy); on failure the caller keeps ownership
        bool deserialize_owned(bl::nbt::compound_tag* nbt);

        [[nodiscard]] static std::optional<vec3> position_from_nbt(const bl::nbt::compound_tag* nbt);

        /// Offset the entity's Pos by (dx, dy, dz), modify nbt in place
        void offset_pos(float dx, float dy, float dz);

        /// Overwrite the entity's Pos, modify nbt in place
        void set_pos(float x, float y, float z);

        void reassign_uid(int64_t uid);

        [[nodiscard]] inline int64_t uid() const { return this->uid_; }

        [[nodiscard]] int64_t storage_key() const {
            auto u = static_cast<uint64_t>(this->uid_);
            auto wsc = u >> 32;
            auto index = u & 0x00000000ffffffff;
            auto key = static_cast<int64_t>(((0x00000000FFFFFFFFULL - wsc) << 32) | index);
            return key;
        }

        [[nodiscard]] std::string storage_key_raw() const {
            auto key = storage_key();
            std::string result(8, '\0');
            for (int i = 0; i < 8; i++) {
                result[i] = static_cast<char>((key >> (56 - i * 8)) & 0xFF);
            }
            return result;
        }

        void dump();
        [[nodiscard]] vec3 pos() const { return this->pos_; };
        [[nodiscard]] std::string_view identifier() const noexcept { return this->identifier_; };
        [[nodiscard]] bl::nbt::compound_tag* root() const { return this->root_; }
        actor() = default;

       private:
        bool preload(const bl::nbt::compound_tag* root);

        bool loaded_ = false;
        int64_t uid_{-1};
        bl::nbt::compound_tag* root_{nullptr};
        std::string identifier_{"minecraft:unknown"};
        vec3 pos_{0, 0, 0};

       public:
        ~actor();
    };

    // Actor digest entries map a chunk digest key to actorprefix + uid keys.

    struct actor_digest_list {
        bool deserialize(std::string_view raw) {
            if (raw.size() % 8 != 0) return false;
            const size_t actor_num = raw.size() / 8;
            if (actor_num == 0) return true;
            this->actor_digests_.reserve(actor_num);
            auto it = raw.begin();
            for (size_t i = 0; i < actor_num; i++) {
                this->actor_digests_.emplace_back(it, it + 8);
                it += 8;
            }
            return true;
        }
        std::vector<std::string> actor_digests_;
    };

}  // namespace bl

#endif  // BEDROCK_LEVEL_ACRTOR_H
