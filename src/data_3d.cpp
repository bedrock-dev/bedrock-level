#include "data_3d.h"

#include <algorithm>
#include <cstdio>

#include "bedrock_key.h"
#include "binary_io.h"
#include "raw_chunk.h"
#include "utils.h"

namespace bl {
    namespace {
        bool load_subchunk_biome(std::span<const byte_t> data, std::vector<biome>& result, int& read) {
            read = 0;
            if (data.empty()) return false;
            const auto* raw = data.data();
            uint8_t head = raw[0];
            read = 1;
            if (head == 0xff) {
                result.assign(4096, biome::none);
                return true;
            }

            auto bits = static_cast<uint8_t>(head >> 1);
            if (bits >= 32) return false;
            int index[4096]{0};
            constexpr auto BLOCK_NUM = 4096;
            int palette_len = 1;
            if (bits != 0) {
                int bpw = 32 / bits;
                auto word_count = BLOCK_NUM / bpw;
                if (BLOCK_NUM % bpw != 0) word_count++;
                const auto word_bytes = static_cast<size_t>(word_count) * sizeof(uint32_t);
                if (word_bytes > data.size() - static_cast<size_t>(read)) return false;
                int position = 0;

                for (int wordi = 0; wordi < word_count; wordi++) {
                    const auto word = binary::read_u32_le(raw + read + wordi * 4);
                    const auto mask = (uint32_t{1} << bits) - 1;
                    // word_count * bpw can exceed 4096 for widths such as 3, 5, and 6.
                    for (int block = 0; block < bpw && position < BLOCK_NUM; block++) {
                        int state = (word >> ((position % bpw) * bits)) & mask;
                        index[position] = state;
                        position++;
                    }
                }

                read += static_cast<int>(word_bytes);
                if (data.size() - static_cast<size_t>(read) < sizeof(int32_t)) return false;
                palette_len = static_cast<int>(binary::read_i32_le(raw + read));
                read += 4;
            }

            if (palette_len <= 0 || static_cast<size_t>(palette_len) > (data.size() - static_cast<size_t>(read)) / sizeof(int32_t))
                return false;

            result.assign(4096, bl::biome::none);
            std::vector<biome> biomes_palettes;
            biomes_palettes.reserve(static_cast<size_t>(palette_len));

            for (int i = 0; i < palette_len; i++) {
                auto biomeId = binary::read_i32_le(raw + read);
                read += 4;
                biomes_palettes.push_back(static_cast<biome>(biomeId));
            }

            for (int i = 0; i < 4096; i++) {
                if (index[i] >= 0 && index[i] < static_cast<int>(biomes_palettes.size())) {
                    result[i] = biomes_palettes[static_cast<size_t>(index[i])];
                }
            }

            return true;
        }

        // Packs one biome sub-chunk in the on-disk x * 256 + z * 16 + y order.
        void append_packed_biome_sub_chunk(std::string& out, const std::vector<biome>& values) {
            std::array<int32_t, 256> slot;
            slot.fill(-1);
            std::vector<biome> palette;
            std::vector<int32_t> index(values.size(), 0);
            for (size_t i = 0; i < values.size(); i++) {
                const auto id = static_cast<uint8_t>(values[i]);
                if (slot[id] < 0) {
                    slot[id] = static_cast<int32_t>(palette.size());
                    palette.push_back(values[i]);
                }
                index[i] = slot[id];
            }

            if (palette.size() <= 1) {
                // 0xff marks an empty sub-chunk; a single biome needs no index array.
                if (palette.empty() || palette[0] == biome::none) {
                    out.push_back(static_cast<char>(0xff));
                    return;
                }
                out.push_back('\0');
                binary::append_i32_le(out, static_cast<int32_t>(palette[0]));
                return;
            }

            int bits = 1;
            while ((1 << bits) < static_cast<int>(palette.size())) bits++;
            out.push_back(static_cast<char>(bits << 1));

            const int bpw = 32 / bits;
            const int total = static_cast<int>(index.size());
            for (int word = 0; word * bpw < total; word++) {
                uint32_t packed = 0;
                for (int s = 0; s < bpw; s++) {
                    const int pos = word * bpw + s;
                    if (pos >= total) break;
                    packed |= static_cast<uint32_t>(index[pos]) << (s * bits);
                }
                binary::append_u32_le(out, packed);
            }
            binary::append_i32_le(out, static_cast<int32_t>(palette.size()));
            for (const auto b : palette) binary::append_i32_le(out, static_cast<int32_t>(b));
        }

        void read_height_map(std::array<int16_t, 256>& height_map, const byte_t* data) {
            for (size_t i = 0; i < height_map.size(); ++i) {
                height_map[i] = binary::read_i16_le(data + i * sizeof(int16_t));
            }
        }

        void append_height_map(std::string& out, const std::array<int16_t, 256>& height_map) {
            for (const auto height : height_map) binary::append_i16_le(out, height);
        }
    }  // namespace

    bool biome3d::deserialize_d3d(const byte_t* data, size_t len) {
        int index = 0;
        if (len < 512) {
            LOG_F(ERROR, "Invalid Data3d format");
            return false;
        }
        this->use_3d_biome_maps_ = true;
        read_height_map(this->height_map_, data);
        index += 512;
        this->biomes_.reserve(std::max(this->biomes_.size(), size_t{384}));
        while (index < static_cast<int>(len)) {
            int read = 0;
            std::vector<biome> sub_chunk_biome;
            if (!load_subchunk_biome(std::span<const byte_t>(data + index, len - static_cast<size_t>(index)), sub_chunk_biome,
                                     read) ||
                read <= 0) {
                LOG_F(ERROR, "Invalid biome sub-chunk data");
                return false;
            }
            for (int y = 0; y < 16; y++) {
                std::array<biome, 256> layer{};
                for (int x = 0; x < 16; x++) {
                    for (int z = 0; z < 16; z++) {
                        layer[x * 16 + z] = sub_chunk_biome[x * 256 + z * 16 + y];
                    }
                }
                this->biomes_.push_back(layer);
            }
            index += read;
        }
        return true;
    }

    biome biome3d::get_biome(int cx, int y, int cz) {
        if (!this->use_3d_biome_maps_) {
            return this->biomes_.empty() ? bl::biome::none : this->biomes_[0][cx * 16 + cz];
        }
        y -= dimension_min_y(this->pos_.dim);

        if (y >= static_cast<int>(this->biomes_.size()) || y < 0) {
            return biome::none;
        }
        return this->biomes_[y][cx * 16 + cz];
    }

    std::vector<std::vector<biome>> biome3d::get_biome_y(int y) {
        std::vector<std::vector<biome>> layer(16, std::vector<biome>(16, bl::biome::none));
        if (!this->use_3d_biome_maps_) {
            if (!this->biomes_.empty()) {
                for (int x = 0; x < 16; x++) {
                    for (int z = 0; z < 16; z++) {
                        layer[x][z] = this->biomes_[0][x * 16 + z];
                    }
                }
            }
            return layer;
        }
        y -= dimension_min_y(this->pos_.dim);
        if (y < 0 || y >= static_cast<int>(this->biomes_.size())) {
            return {};
        }
        for (int x = 0; x < 16; x++) {
            for (int z = 0; z < 16; z++) {
                layer[x][z] = this->biomes_[y][x * 16 + z];
            }
        }
        return layer;
    }

    biome biome3d::get_top_biome(int cx, int cz) {
        if (!this->use_3d_biome_maps_) return this->get_biome(cx, 0, cz);
        int y = (int)this->biomes_.size() - 1;
        while (y >= 0 && this->biomes_[y][cx * 16 + cz] == none) {
            y--;
        }
        return y < 0 ? biome::none : this->biomes_[y][cx * 16 + cz];
    }
    bool biome3d::deserialize_d2d(const byte_t* data, size_t len) {
        if (len != 768) {  // 512-byte height map plus 256-byte biome map
            LOG_F(ERROR, "Invalid Data2d format (%llu)", static_cast<unsigned long long>(len));
            return false;
        }
        read_height_map(this->height_map_, data);
        this->use_3d_biome_maps_ = false;
        std::array<biome, 256> layer{};
        for (int x = 0; x < 16; x++) {
            for (int z = 0; z < 16; z++) {
                layer[x * 16 + z] = static_cast<biome>(data[512 + x + 16 * z]);
            }
        }
        this->biomes_.push_back(layer);
        return true;
    }

    void biome3d::set_all(biome b) {
        for (auto& layer : biomes_) {
            std::fill(layer.begin(), layer.end(), b);
        }
    }

    bool set_raw_chunk_biome(raw_chunk& chunk, biome b) {
        auto payload = chunk.get_normal_key(chunk_key::Data3D);
        const bool has3d = !payload.empty();
        if (!has3d) payload = chunk.get_normal_key(chunk_key::Data2D);
        if (payload.empty()) return false;

        biome3d d3d;
        d3d.set_chunk_pos(chunk.pos());
        const bool loaded = has3d ? d3d.deserialize_d3d(reinterpret_cast<const byte_t*>(payload.data()), payload.size())
                                  : d3d.deserialize_d2d(reinterpret_cast<const byte_t*>(payload.data()), payload.size());
        if (!loaded) return false;

        d3d.set_all(b);
        chunk.set_normal(has3d ? chunk_key::Data3D : chunk_key::Data2D, d3d.serialize());
        return true;
    }

    void biome3d::set_height(int x, int z, int world_y) {
        // Data2D has no Y anchor, so its rows remain in world-space.
        const int my = this->use_3d_biome_maps_ ? dimension_min_y(this->pos_.dim) : 0;
        this->height_map_[x + z * 16] = static_cast<int16_t>(world_y - my);
    }

    std::string biome3d::serialize() const {
        if (!this->use_3d_biome_maps_) {
            std::string result;
            result.reserve(512 + 256);
            append_height_map(result, height_map_);
            result.resize(512 + 256, '\0');
            if (!biomes_.empty()) {
                for (int x = 0; x < 16; x++) {
                    for (int z = 0; z < 16; z++) {
                        result[512 + x + 16 * z] = static_cast<char>(biomes_[0][x * 16 + z]);
                    }
                }
            }
            return result;
        }

        std::string result;
        result.reserve(512 + biomes_.size() * 5);
        append_height_map(result, height_map_);

        const size_t layer_count = biomes_.size();
        for (size_t sc = 0; sc * 16 < layer_count; ++sc) {
            std::vector<biome> values(4096, biome::none);
            for (size_t y = 0; y < 16 && sc * 16 + y < layer_count; ++y) {
                const auto& layer = biomes_[sc * 16 + y];
                for (int x = 0; x < 16; x++) {
                    for (int z = 0; z < 16; z++) {
                        values[x * 256 + z * 16 + y] = layer[x * 16 + z];
                    }
                }
            }
            append_packed_biome_sub_chunk(result, values);
        }
        return result;
    }

}  // namespace bl
