//
// Created by xhy on 2023/3/30.
// Rewritten: tests based on Data3D payloads extracted from dumped chunks (tests/data).
//

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "chunk.h"
#include "data_3d.h"
#include "utils.h"

namespace fs = std::filesystem;

#ifndef TEST_DATA_DIR
#define TEST_DATA_DIR "tests/data"
#endif

namespace {
    using steady_clock_t = std::chrono::steady_clock;

    std::vector<std::string> list_chunk_files() {
        std::vector<std::string> files;
        for (auto& entry : fs::directory_iterator(TEST_DATA_DIR "/chunks")) {
            if (entry.path().extension() == ".chunk") {
                files.push_back(entry.path().string());
            }
        }
        std::sort(files.begin(), files.end());
        return files;
    }
}  // namespace

// Extracts every Data3D payload from the dumped chunks, then benchmarks biome3d.
class Data3dBenchmark : public ::testing::Test {
   protected:
    void SetUp() override {
        for (auto& f : list_chunk_files()) {
            auto raw = bl::utils::read_file(f);
            if (raw.empty()) continue;
            bl::raw_chunk rc;
            if (rc.deserialize(raw)) {
                auto d3d = rc.get_normal_key(bl::chunk_key::Data3D);
                if (!d3d.empty()) {
                    payloads_.emplace_back(d3d);
                }
            }
        }
        ASSERT_FALSE(payloads_.empty());
    }

    std::vector<std::string> payloads_;
};

// parse every Data3D payload into biome3d
TEST_F(Data3dBenchmark, LoadD3dAll) {
    constexpr int ROUNDS = 5;
    auto start = steady_clock_t::now();
    size_t bytes = 0;
    for (int round = 0; round < ROUNDS; round++) {
        bytes = 0;
        for (auto& p : payloads_) {
            bl::biome3d d3d;
            d3d.set_chunk_pos(bl::chunk_pos{0, 0, 0});
            ASSERT_TRUE(d3d.deserialize_d3d(reinterpret_cast<const byte_t*>(p.data()), p.size()));
            bytes += p.size();
        }
    }
    auto elapsed_ms = std::chrono::duration<double, std::milli>(steady_clock_t::now() - start).count();
    std::cout << "deserialize_d3d " << payloads_.size() << " chunks -> " << bytes << " bytes in " << elapsed_ms << " ms ("
              << elapsed_ms / ROUNDS << " ms/round)\n";
    EXPECT_GT(bytes, 0u);
}

// serialize parsed biome3d back to bytes
TEST_F(Data3dBenchmark, SerializeAll) {
    constexpr int ROUNDS = 5;
    auto start = steady_clock_t::now();
    size_t bytes = 0;
    for (int round = 0; round < ROUNDS; round++) {
        bytes = 0;
        for (auto& p : payloads_) {
            bl::biome3d d3d;
            ASSERT_TRUE(d3d.deserialize_d3d(reinterpret_cast<const byte_t*>(p.data()), p.size()));
            bytes += d3d.serialize().size();
        }
    }
    auto elapsed_ms = std::chrono::duration<double, std::milli>(steady_clock_t::now() - start).count();
    std::cout << "serialize " << payloads_.size() << " chunks -> " << bytes << " bytes in " << elapsed_ms << " ms (" << elapsed_ms / ROUNDS
              << " ms/round)\n";
    EXPECT_GT(bytes, 0u);
}

// height map must be copied from the payload, and biome lookups must stay in range
TEST_F(Data3dBenchmark, BasicCorrectness) {
    size_t nonzero_height = 0;
    for (auto& p : payloads_) {
        bl::biome3d d3d;
        d3d.set_chunk_pos(bl::chunk_pos{0, 0, 0});
        ASSERT_TRUE(d3d.deserialize_d3d(reinterpret_cast<const byte_t*>(p.data()), p.size()));
        auto hm = d3d.height_map();
        for (auto h : hm) {
            if (h != 0) nonzero_height++;
        }
        // every subchunk slot must be reachable through get_biome without OOB
        for (int y = -64; y < 320; y++) {
            for (int x = 0; x < 16; x++) {
                for (int z = 0; z < 16; z++) {
                    (void)d3d.get_biome(x, y, z);
                }
            }
        }
    }
    EXPECT_GT(nonzero_height, 0u);
}

// load -> serialize -> load must be stable (2nd serialize identical)
TEST_F(Data3dBenchmark, ReSerializeStable) {
    for (auto& p : payloads_) {
        bl::biome3d d1;
        ASSERT_TRUE(d1.deserialize_d3d(reinterpret_cast<const byte_t*>(p.data()), p.size()));
        auto r1 = d1.serialize();

        bl::biome3d d2;
        ASSERT_TRUE(d2.deserialize_d3d(reinterpret_cast<const byte_t*>(r1.data()), r1.size()));
        EXPECT_EQ(d2.serialize(), r1);
    }
}

// serialize() re-packs every biome sub-chunk instead of collapsing it to one biome, so the
// height map and the 3D biome layers must come back out of the serialized payload unchanged.
TEST_F(Data3dBenchmark, SerializeKeepsHeightAndBiomes) {
    bl::chunk_pos cp{0, 0, 0};
    for (auto& p : payloads_) {
        bl::biome3d d1;
        d1.set_chunk_pos(cp);
        ASSERT_TRUE(d1.deserialize_d3d(reinterpret_cast<const byte_t*>(p.data()), p.size()));
        const auto r1 = d1.serialize();

        bl::biome3d d2;
        d2.set_chunk_pos(cp);
        ASSERT_TRUE(d2.deserialize_d3d(reinterpret_cast<const byte_t*>(r1.data()), r1.size()));

        for (int x = 0; x < 16; x++) {
            for (int z = 0; z < 16; z++) {
                ASSERT_EQ(d1.height(x, z), d2.height(x, z)) << "height differs at " << x << "," << z;
            }
        }
        for (int y = -64; y < 320; y++) {
            for (int x = 0; x < 16; x++) {
                for (int z = 0; z < 16; z++) {
                    ASSERT_EQ(d1.get_biome(x, y, z), d2.get_biome(x, y, z)) << "biome differs at " << x << "," << y << "," << z;
                }
            }
        }
    }
}
