#include "actor.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>

#include "bedrock_level.h"
#include "nbt.h"

namespace bl {

    bool actor::deserialize(const byte_t* data, size_t len) {
        auto parsed = bl::nbt::parse_all(std::span<const byte_t>(data, len));
        if (!parsed) {
            LOG_F(ERROR, "Invalid Actor: %s", bl::nbt::parse_error_to_string(parsed.error_code));
            return false;
        }
        if (parsed.roots.size() != 1) {
            for (auto* root : parsed.roots) delete root;
            LOG_F(ERROR, "Invalid Actor: expected one NBT root");
            return false;
        }

        this->root_ = parsed.roots.front();
        this->loaded_ = this->preload(root_);
        return this->loaded_;
    }

    void actor::dump() {
        printf("- type: %s\n", this->identifier_.c_str());
        printf("- pos: [%f %f %f]\n", pos_.x, pos_.y, pos_.z);
        printf("- NBT:\n\n");
        for (auto& kv : this->root_->value) {
            kv.second->write(std::cout, 0);
            printf("=============================\n");
        }
    }
    bool actor::deserialize(const bl::nbt::compound_tag* nbt) {
        if (!this->preload(nbt)) return false;
        this->root_ = dynamic_cast<bl::nbt::compound_tag*>(nbt->copy());
        return true;
    }

    bool actor::deserialize_owned(bl::nbt::compound_tag* nbt) {
        if (!this->preload(nbt)) return false;
        this->root_ = nbt;
        this->loaded_ = true;
        return true;
    }

    std::optional<vec3> actor::position_from_nbt(const bl::nbt::compound_tag* nbt) {
        if (!nbt) return std::nullopt;
        auto it = nbt->value.find("Pos");
        if (it == nbt->value.end()) return std::nullopt;
        auto* pos_tag = dynamic_cast<bl::nbt::list_tag*>(it->second);
        if (!pos_tag || pos_tag->value.size() < 3) return std::nullopt;

        const auto read = [](const bl::nbt::abstract_tag* value) -> std::optional<float> {
            if (const auto* float_value = value ? value->as<const bl::nbt::float_tag*>() : nullptr) return float_value->value;
            if (const auto* double_value = value ? value->as<const bl::nbt::double_tag*>() : nullptr) {
                return static_cast<float>(double_value->value);
            }
            return std::nullopt;
        };
        const auto x = read(pos_tag->value[0]);
        const auto y = read(pos_tag->value[1]);
        const auto z = read(pos_tag->value[2]);
        if (!x || !y || !z || !std::isfinite(*x) || !std::isfinite(*y) || !std::isfinite(*z)) return std::nullopt;
        return vec3{*x, *y, *z};
    }

    bool actor::preload(const bl::nbt::compound_tag* root) {
        if (!root) return false;
        bool read_pos = false;
        bool read_uid = false;
        bool read_identifier = false;
        if (const auto position = position_from_nbt(root)) {
            this->pos_ = *position;
            read_pos = true;
        }

        auto it2 = root->value.find("identifier");
        if (it2 != root->value.end()) {
            const auto* id_tag = dynamic_cast<const bl::nbt::string_tag*>(it2->second);
            if (id_tag) {
                this->identifier_ = id_tag->value;
                read_identifier = true;
            }
        }
        auto it3 = root->value.find("UniqueID");
        if (it3 != root->value.end()) {
            const auto* lt = dynamic_cast<const bl::nbt::long_tag*>(it3->second);
            if (lt) {
                this->uid_ = lt->value;
                read_uid = true;
            }
        }
        return read_pos && read_identifier && read_uid;
    }
    actor::~actor() { delete this->root_; }

    void actor::reassign_uid(int64_t uid) {
        this->uid_ = uid;
        if (!root_) return;

        auto it = root_->value.find("UniqueID");
        if (it != root_->value.end()) {
            auto* lt = dynamic_cast<bl::nbt::long_tag*>(it->second);
            if (lt) {
                lt->value = uid;
            }
        }

        auto storage_key = this->storage_key_raw();
        auto* ic = dynamic_cast<bl::nbt::compound_tag*>(root_->get("internalComponents"));
        if (!ic) {
            ic = new bl::nbt::compound_tag("internalComponents");
            root_->put(ic);
        }
        auto* eskc = dynamic_cast<bl::nbt::compound_tag*>(ic->get("EntityStorageKeyComponent"));
        if (!eskc) {
            eskc = new bl::nbt::compound_tag("EntityStorageKeyComponent");
            ic->put(eskc);
        }
        eskc->put(new bl::nbt::string_tag("StorageKey", storage_key));
    }

    void actor::offset_pos(float dx, float dy, float dz) {
        if (!root_) return;
        auto it = root_->value.find("Pos");
        if (it == root_->value.end()) return;
        auto* pos_tag = dynamic_cast<bl::nbt::list_tag*>(it->second);
        if (!pos_tag || pos_tag->value.size() != 3) return;
        auto* tx = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[0]);
        auto* ty = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[1]);
        auto* tz = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[2]);
        if (tx) {
            tx->value += dx;
            pos_.x = tx->value;
        }
        if (ty) {
            ty->value += dy;
            pos_.y = ty->value;
        }
        if (tz) {
            tz->value += dz;
            pos_.z = tz->value;
        }
    }

    void actor::set_pos(float x, float y, float z) {
        if (!root_) return;
        auto it = root_->value.find("Pos");
        if (it == root_->value.end()) return;
        auto* pos_tag = dynamic_cast<bl::nbt::list_tag*>(it->second);
        if (!pos_tag || pos_tag->value.size() != 3) return;
        auto* tx = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[0]);
        auto* ty = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[1]);
        auto* tz = dynamic_cast<bl::nbt::float_tag*>(pos_tag->value[2]);
        if (tx) tx->value = x;
        if (ty) ty->value = y;
        if (tz) tz->value = z;
        pos_ = vec3{x, y, z};
    }
}  // namespace bl
