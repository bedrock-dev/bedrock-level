#include "nbt.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

using clock_type = std::chrono::steady_clock;

bl::nbt::compound_tag make_sample(std::size_t entry_count) {
    constexpr std::size_t array_length = 100'000;
    bl::nbt::compound_tag root("root");

    auto* entries = new bl::nbt::list_tag("entries");
    entries->value.reserve(entry_count);
    for (std::size_t i = 0; i < entry_count; ++i) {
        auto* entry = new bl::nbt::compound_tag("");
        entry->put(new bl::nbt::int_tag("id", static_cast<int32_t>(i)));
        entry->put(new bl::nbt::long_tag("seed", static_cast<int64_t>(i) * 31));
        entry->put(new bl::nbt::float_tag("value", static_cast<float>(i) * 0.25f));
        entry->put(new bl::nbt::string_tag("name", "minecraft:benchmark_entry"));
        entries->append(entry);
    }
    root.put(entries);

    std::vector<int32_t> int_values(array_length);
    std::vector<int64_t> long_values(array_length);
    for (std::size_t i = 0; i < array_length; ++i) {
        int_values[i] = static_cast<int32_t>(i);
        long_values[i] = static_cast<int64_t>(i) * 31;
    }
    root.put(new bl::nbt::int_array_tag("int_values", std::move(int_values)));
    root.put(new bl::nbt::long_array_tag("long_values", std::move(long_values)));
    return root;
}

template <typename Function>
double measure_ns_per_operation(Function&& function, std::size_t iterations) {
    const auto start = clock_type::now();
    for (std::size_t i = 0; i < iterations; ++i) {
        function();
    }
    const auto elapsed = std::chrono::duration<double, std::nano>(clock_type::now() - start).count();
    return elapsed / static_cast<double>(iterations);
}

}  // namespace

int main() {
    // Four children per entry plus the entry compound and the root/list nodes.
    constexpr std::size_t entry_count = 100'000;
    constexpr std::size_t node_count = entry_count * 5 + 4;
    constexpr std::size_t iterations = 10;
    const auto sample = make_sample(entry_count);
    const auto serialized = sample.serialize();
    bool roundtrip_ok = false;
    {
        auto parsed = bl::nbt::parse_one(
            std::span<const byte_t>(reinterpret_cast<const byte_t*>(serialized.data()), serialized.size()));
        if (parsed) {
            roundtrip_ok = parsed.root->serialize() == serialized;
            delete parsed.root;
        }
    }
    if (!roundtrip_ok) {
        std::cerr << "roundtrip validation failed\n";
        return 1;
    }

    volatile std::size_t serialized_bytes = 0;
    const auto serialize_ns = measure_ns_per_operation(
        [&] {
            const auto raw = sample.serialize();
            serialized_bytes += raw.size();
        },
        iterations);

    volatile std::size_t parsed_bytes = 0;
    const auto deserialize_ns = measure_ns_per_operation(
        [&] {
            auto parsed = bl::nbt::parse_one(
                std::span<const byte_t>(reinterpret_cast<const byte_t*>(serialized.data()), serialized.size()));
            if (!parsed) {
                delete parsed.root;
                throw std::runtime_error(bl::nbt::parse_error_to_string(parsed.error_code));
            }
            parsed_bytes += parsed.consumed_length;
            delete parsed.root;
        },
        iterations);

    const auto mib = [](double bytes) { return bytes / (1024.0 * 1024.0); };
    const auto serialize_mib_per_second = mib(static_cast<double>(serialized.size())) * 1'000'000'000.0 / serialize_ns;
    const auto deserialize_mib_per_second = mib(static_cast<double>(serialized.size())) * 1'000'000'000.0 / deserialize_ns;
    const auto serialize_nodes_per_second = static_cast<double>(node_count) * 1'000'000'000.0 / serialize_ns;
    const auto deserialize_nodes_per_second = static_cast<double>(node_count) * 1'000'000'000.0 / deserialize_ns;

    std::cout << "NBT benchmark (" << node_count << " nodes, " << iterations << " iterations, " << serialized.size()
              << " bytes)\n"
              << "  serialize:   " << serialize_ns / 1'000'000.0 << " ms/op, " << serialize_mib_per_second
              << " MiB/s, " << serialize_nodes_per_second << " nodes/s\n"
              << "  deserialize: " << deserialize_ns / 1'000'000.0 << " ms/op, " << deserialize_mib_per_second
              << " MiB/s, " << deserialize_nodes_per_second << " nodes/s\n"
              << "  checksums:   " << serialized_bytes << ", " << parsed_bytes << '\n'
              << "  roundtrip:   PASS\n";
    return 0;
}
