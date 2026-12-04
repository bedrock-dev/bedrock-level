#include "nbt.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <stdexcept>

#include "magic-enum/magic_enum.hpp"
#include "utils.h"

namespace bl::nbt {

    namespace {
        constexpr size_t MAX_NBT_DEPTH = 128;

        [[nodiscard]] size_t fixed_payload_size(tag_type type) noexcept {
            switch (type) {
                case Byte:
                    return 1;
                case Short:
                    return 2;
                case Int:
                case Float:
                    return 4;
                case Long:
                case Double:
                    return 8;
                default:
                    return 0;
            }
        }
    }  // namespace

    const char* parse_error_to_string(parse_error error) noexcept {
        switch (error) {
            case parse_error::none:
                return "none";
            case parse_error::empty_input:
                return "empty input";
            case parse_error::truncated_data:
                return "truncated data";
            case parse_error::invalid_tag_type:
                return "invalid tag type";
            case parse_error::invalid_root_type:
                return "root value is not a compound";
            case parse_error::invalid_array_length:
                return "invalid array length";
            case parse_error::invalid_list_length:
                return "invalid list length";
            case parse_error::missing_compound_end:
                return "missing compound end marker";
            case parse_error::invalid_consumed_length:
                return "invalid consumed length";
            case parse_error::resource_exhausted:
                return "resource exhausted";
        }
        return "unknown parse error";
    }

    std::string tag_type_to_str(tag_type type) {
        auto name = magic_enum::enum_name(type);
        return name.empty() ? "UNKNOWN" : std::string(name);
    }

    reader::reader(std::span<const byte_t> data) noexcept : data_(data) {}

    void reader::fail(parse_error error) noexcept {
        if (error_ == parse_error::none) error_ = error;
    }

    bool reader::take(size_t length, const byte_t*& value) noexcept {
        if (length > remaining()) {
            fail(parse_error::truncated_data);
            return false;
        }
        value = length == 0 ? data_.data() : data_.data() + position_;
        position_ += length;
        return true;
    }

    bool reader::skip(size_t length) noexcept {
        const byte_t* ignored = nullptr;
        return take(length, ignored);
    }

    bool reader::read_type(tag_type& type) noexcept {
        const byte_t* bytes = nullptr;
        if (!take(1, bytes)) return false;
        const auto raw = static_cast<uint8_t>(*bytes);
        if (raw > static_cast<uint8_t>(LongArray)) {
            fail(parse_error::invalid_tag_type);
            return false;
        }
        type = static_cast<tag_type>(raw);
        return true;
    }

    bool reader::read_string(std::string_view& value) noexcept {
        const byte_t* bytes = nullptr;
        if (!take(sizeof(uint16_t), bytes)) return false;
        const size_t length = detail::read_u16_le(bytes);
        if (!take(length, bytes)) return false;
        value = std::string_view(bytes, length);
        return true;
    }

    bool reader::read_i32(int32_t& value) noexcept {
        const byte_t* bytes = nullptr;
        if (!take(sizeof(int32_t), bytes)) return false;
        value = detail::read_scalar_le<int32_t>(bytes);
        return true;
    }

    bool reader::read_int_values(uint32_t count, std::vector<int32_t>& values) {
        if (count > remaining() / sizeof(int32_t)) {
            fail(parse_error::invalid_array_length);
            return false;
        }
        values.resize(static_cast<size_t>(count));
        const byte_t* bytes = nullptr;
        if (!take(static_cast<size_t>(count) * sizeof(int32_t), bytes)) return false;
        if constexpr (std::endian::native == std::endian::little) {
            if (!values.empty()) std::memcpy(values.data(), bytes, values.size() * sizeof(int32_t));
        } else {
            for (size_t index = 0; index < values.size(); ++index) {
                values[index] = detail::read_scalar_le<int32_t>(bytes + index * sizeof(int32_t));
            }
        }
        return true;
    }

    bool reader::skip_values(tag_type type, uint32_t count, size_t depth) {
        if (depth > MAX_NBT_DEPTH) {
            fail(parse_error::resource_exhausted);
            return false;
        }
        if (const size_t fixed = fixed_payload_size(type); fixed != 0) {
            const size_t value_count = static_cast<size_t>(count);
            if (value_count > std::numeric_limits<size_t>::max() / fixed) {
                fail(parse_error::truncated_data);
                return false;
            }
            return skip(value_count * fixed);
        }
        for (uint32_t index = 0; index < count; ++index) {
            if (!skip_payload(type, depth + 1)) return false;
        }
        return true;
    }

    bool reader::skip_payload(tag_type type, size_t depth) {
        if (depth > MAX_NBT_DEPTH) {
            fail(parse_error::resource_exhausted);
            return false;
        }
        if (const size_t fixed = fixed_payload_size(type); fixed != 0) return skip(fixed);

        int32_t signed_count = 0;
        switch (type) {
            case ByteArray:
                if (!read_i32(signed_count) || signed_count < 0) {
                    fail(parse_error::invalid_array_length);
                    return false;
                }
                return skip(static_cast<size_t>(signed_count));
            case String: {
                std::string_view value;
                return read_string(value);
            }
            case List: {
                tag_type child_type{};
                if (!read_type(child_type) || !read_i32(signed_count) || signed_count < 0 ||
                    (signed_count != 0 && child_type == End)) {
                    fail(parse_error::invalid_list_length);
                    return false;
                }
                return skip_values(child_type, static_cast<uint32_t>(signed_count), depth);
            }
            case Compound:
                while (true) {
                    if (remaining() == 0) {
                        fail(parse_error::missing_compound_end);
                        return false;
                    }
                    tag_type child_type{};
                    if (!read_type(child_type)) return false;
                    if (child_type == End) return true;
                    std::string_view key;
                    if (!read_string(key) || !skip_payload(child_type, depth + 1)) return false;
                }
            case IntArray:
                if (!read_i32(signed_count) || signed_count < 0) {
                    fail(parse_error::invalid_array_length);
                    return false;
                }
                return skip(static_cast<size_t>(signed_count) * sizeof(int32_t));
            case LongArray:
                if (!read_i32(signed_count) || signed_count < 0) {
                    fail(parse_error::invalid_array_length);
                    return false;
                }
                return skip(static_cast<size_t>(signed_count) * sizeof(int64_t));
            default:
                fail(parse_error::invalid_tag_type);
                return false;
        }
    }

    std::unique_ptr<abstract_tag> reader::read_tag(tag_type type, std::string_view key, size_t depth) {
        if (depth > MAX_NBT_DEPTH) {
            fail(parse_error::resource_exhausted);
            return {};
        }
        const byte_t* bytes = nullptr;
        int32_t signed_count = 0;
        switch (type) {
            case Byte: {
                if (!take(1, bytes)) return {};
                return std::make_unique<byte_tag>(key, static_cast<int8_t>(*bytes));
            }
            case Short:
                if (!take(sizeof(int16_t), bytes)) return {};
                return std::make_unique<short_tag>(key, detail::read_scalar_le<int16_t>(bytes));
            case Int:
                if (!read_i32(signed_count)) return {};
                return std::make_unique<int_tag>(key, signed_count);
            case Long:
                if (!take(sizeof(int64_t), bytes)) return {};
                return std::make_unique<long_tag>(key, detail::read_scalar_le<int64_t>(bytes));
            case Float:
                if (!take(sizeof(float), bytes)) return {};
                return std::make_unique<float_tag>(key, detail::read_scalar_le<float>(bytes));
            case Double:
                if (!take(sizeof(double), bytes)) return {};
                return std::make_unique<double_tag>(key, detail::read_scalar_le<double>(bytes));
            case ByteArray: {
                if (!read_i32(signed_count) || signed_count < 0 || static_cast<size_t>(signed_count) > remaining()) {
                    fail(parse_error::invalid_array_length);
                    return {};
                }
                std::vector<int8_t> values(static_cast<size_t>(signed_count));
                if (!take(values.size(), bytes)) return {};
                if (!values.empty()) std::memcpy(values.data(), bytes, values.size());
                return std::make_unique<byte_array_tag>(key, std::move(values));
            }
            case String: {
                std::string_view value;
                if (!read_string(value)) return {};
                return std::make_unique<string_tag>(key, std::string(value));
            }
            case List: {
                tag_type child_type{};
                if (!read_type(child_type) || !read_i32(signed_count)) return {};
                if (signed_count < 0 || (signed_count != 0 && child_type == End)) {
                    fail(parse_error::invalid_list_length);
                    return {};
                }
                if (static_cast<size_t>(signed_count) > remaining()) {
                    fail(parse_error::invalid_list_length);
                    return {};
                }
                auto tag = std::make_unique<list_tag>(key);
                tag->value.reserve(static_cast<size_t>(signed_count));
                for (int32_t index = 0; index < signed_count; ++index) {
                    auto child = read_tag(child_type, {}, depth + 1);
                    if (!child) {
                        fail(parse_error::invalid_list_length);
                        return {};
                    }
                    auto* raw = child.get();
                    tag->value.push_back(raw);
                    child.release();
                }
                return tag;
            }
            case Compound: {
                auto tag = std::make_unique<compound_tag>(key);
                while (true) {
                    if (remaining() == 0) {
                        fail(parse_error::missing_compound_end);
                        return {};
                    }
                    tag_type child_type{};
                    if (!read_type(child_type)) return {};
                    if (child_type == End) return tag;
                    std::string_view child_key;
                    if (!read_string(child_key)) return {};
                    auto child = read_tag(child_type, child_key, depth + 1);
                    if (!child) return {};
                    auto* raw = child.get();
                    tag->value.assign(raw);
                    child.release();
                }
            }
            case IntArray: {
                if (!read_i32(signed_count) || signed_count < 0) {
                    fail(parse_error::invalid_array_length);
                    return {};
                }
                std::vector<int32_t> values;
                if (!read_int_values(static_cast<uint32_t>(signed_count), values)) return {};
                return std::make_unique<int_array_tag>(key, std::move(values));
            }
            case LongArray: {
                if (!read_i32(signed_count) || signed_count < 0) {
                    fail(parse_error::invalid_array_length);
                    return {};
                }
                const size_t count = static_cast<size_t>(signed_count);
                if (count > remaining() / sizeof(int64_t)) {
                    fail(parse_error::invalid_array_length);
                    return {};
                }
                std::vector<int64_t> values(count);
                for (size_t index = 0; index < count; ++index) {
                    if (!take(sizeof(int64_t), bytes)) return {};
                    values[index] = detail::read_scalar_le<int64_t>(bytes);
                }
                return std::make_unique<long_array_tag>(key, std::move(values));
            }
            default:
                fail(parse_error::invalid_tag_type);
                return {};
        }
    }

    parse_result parse_one(std::span<const byte_t> data) {
        parse_result result;
        if (data.empty()) {
            result.error_code = parse_error::empty_input;
            return result;
        }

        try {
            reader input(data);
            tag_type type{};
            if (!input.read_type(type)) {
                result.error_code = input.error();
                return result;
            }
            if (type == End) {
                result.error_code = parse_error::invalid_root_type;
                return result;
            }
            std::string_view key;
            if (!input.read_string(key)) {
                result.error_code = input.error();
                return result;
            }
            auto parsed = input.read_tag(type, key);
            if (!parsed) {
                result.error_code = input.error();
                return result;
            }
            if (type != Compound) {
                result.error_code = parse_error::invalid_root_type;
                return result;
            }
            result.root = parsed.release()->as<compound_tag*>();
            result.consumed_length = input.position();
            return result;
        } catch (const std::bad_alloc&) {
            result.error_code = parse_error::resource_exhausted;
            return result;
        } catch (const std::length_error&) {
            result.error_code = parse_error::resource_exhausted;
            return result;
        }
    }

    parse_all_result parse_all(std::span<const byte_t> data) {
        parse_all_result result;
        if (data.empty()) {
            result.error_code = parse_error::empty_input;
            return result;
        }

        size_t ptr = 0;
        std::vector<compound_tag*> parsed;
        try {
            while (ptr < data.size()) {
                auto item = parse_one(data.subspan(ptr));
                if (!item) {
                    delete item.root;
                    for (auto* value : parsed) delete value;
                    result.error_code = item.error_code;
                    result.consumed_length = ptr;
                    return result;
                }
                if (item.consumed_length == 0 || item.consumed_length > data.size() - ptr) {
                    delete item.root;
                    for (auto* value : parsed) delete value;
                    result.error_code = parse_error::invalid_consumed_length;
                    result.consumed_length = ptr;
                    return result;
                }
                ptr += item.consumed_length;
                parsed.push_back(item.root);
            }
        } catch (const std::bad_alloc&) {
            for (auto* value : parsed) delete value;
            result.error_code = parse_error::resource_exhausted;
            result.consumed_length = ptr;
            return result;
        } catch (const std::length_error&) {
            for (auto* value : parsed) delete value;
            result.error_code = parse_error::resource_exhausted;
            result.consumed_length = ptr;
            return result;
        }
        result.consumed_length = ptr;
        result.roots = std::move(parsed);
        return result;
    }
    list_tag::~list_tag() {
        for (auto tag : this->value) {
            delete tag;
        }
    }

    abstract_tag* abstract_tag::get_by_path(std::string_view path) {
        abstract_tag* cur = this;
        size_t i = 0;
        while (cur && i < path.size()) {
            if (path[i] == '.') {
                i++;
                continue;
            }
            if (path[i] != '[') {
                auto end = path.find_first_of(".[", i);
                auto name = path.substr(i, end == std::string_view::npos ? std::string_view::npos : end - i);
                i = (end == std::string_view::npos) ? path.size() : end;
                auto* comp = cur->as<compound_tag*>();
                if (!comp) return nullptr;
                cur = comp->get(name);
            }
            while (cur && i < path.size() && path[i] == '[') {
                auto close = path.find(']', i);
                if (close == std::string_view::npos) return nullptr;
                int idx = 0;
                bool valid = close > i + 1;
                for (auto k = i + 1; k < close && valid; k++) {
                    if (path[k] < '0' || path[k] > '9') {
                        valid = false;
                    } else {
                        idx = idx * 10 + (path[k] - '0');
                    }
                }
                auto* list = cur->as<list_tag*>();
                if (!valid || !list || idx >= static_cast<int>(list->value.size())) return nullptr;
                cur = list->value[idx];
                i = close + 1;
            }
        }
        return cur;
    }
}  // namespace bl::nbt
