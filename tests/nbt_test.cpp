//
// Created by xhy on 2023/3/29.
//

#include "nbt.h"

#include <gtest/gtest.h>

#include <span>
#include <string>

namespace {
    // root -> A(compound) -> B(list) -> [0]/[1] compounds, each with an int "C"
    bl::nbt::compound_tag* make_tree() {
        auto* root = new bl::nbt::compound_tag("");
        auto* a = new bl::nbt::compound_tag("A");
        auto* b = new bl::nbt::list_tag("B");
        auto* e0 = new bl::nbt::compound_tag("");
        auto* e1 = new bl::nbt::compound_tag("");
        e0->put(new bl::nbt::int_tag("C", 42));
        e1->put(new bl::nbt::int_tag("C", 43));
        b->append(e0);
        b->append(e1);
        a->put(b);
        root->put(a);
        return root;
    }
}  // namespace

TEST(NbtGetByPath, FindsNestedNodes) {
    auto* root = make_tree();

    auto* c1 = root->get_by_path("A.B[1].C");
    ASSERT_NE(c1, nullptr);
    EXPECT_EQ(c1->as<bl::nbt::int_tag*>()->value, 43);

    auto* c0 = root->get_by_path("A.B[0].C");
    ASSERT_NE(c0, nullptr);
    EXPECT_EQ(c0->as<bl::nbt::int_tag*>()->value, 42);

    // direct compound->compound path without a list
    EXPECT_EQ(root->get_by_path("A"), root->get("A"));

    delete root;
}

TEST(NbtGetByPath, ReturnsNullOnAnyMiss) {
    auto* root = make_tree();

    EXPECT_EQ(root->get_by_path("A.X"), nullptr);       // missing key
    EXPECT_EQ(root->get_by_path("A.B[5].C"), nullptr);  // index out of range
    EXPECT_EQ(root->get_by_path("A.B.C"), nullptr);     // B is a list, not a compound
    EXPECT_EQ(root->get_by_path("A.B[x]"), nullptr);    // malformed index
    EXPECT_EQ(root->get_by_path("A.B[]"), nullptr);     // empty index
    EXPECT_EQ(root->get_by_path(""), root);             // empty path returns the node itself

    delete root;
}

TEST(NbtReader, ReadsCompactIntListAndSkipsPayloads) {
    auto root = std::make_unique<bl::nbt::compound_tag>("");
    auto* values = new bl::nbt::list_tag("values");
    values->append(new bl::nbt::int_tag("", 4));
    values->append(new bl::nbt::int_tag("", 7));
    values->append(new bl::nbt::int_tag("", 9));
    root->put(values);

    auto* ignored = new bl::nbt::compound_tag("ignored");
    auto* nested = new bl::nbt::list_tag("nested");
    auto* nested_value = new bl::nbt::compound_tag("");
    nested_value->put(new bl::nbt::string_tag("name", "value"));
    nested->append(nested_value);
    ignored->put(nested);
    root->put(ignored);

    const auto raw = root->serialize();
    bl::nbt::reader reader(std::span<const byte_t>(reinterpret_cast<const byte_t*>(raw.data()), raw.size()));
    bl::nbt::tag_type type{};
    ASSERT_TRUE(reader.read_type(type));
    EXPECT_EQ(type, bl::nbt::Compound);
    std::string_view root_name;
    ASSERT_TRUE(reader.read_string(root_name));

    ASSERT_TRUE(reader.read_type(type));
    EXPECT_EQ(type, bl::nbt::Compound);
    std::string_view key;
    ASSERT_TRUE(reader.read_string(key));
    EXPECT_EQ(key, "ignored");
    ASSERT_TRUE(reader.skip_payload(type));

    ASSERT_TRUE(reader.read_type(type));
    EXPECT_EQ(type, bl::nbt::List);
    ASSERT_TRUE(reader.read_string(key));
    EXPECT_EQ(key, "values");
    bl::nbt::tag_type value_type{};
    ASSERT_TRUE(reader.read_type(value_type));
    EXPECT_EQ(value_type, bl::nbt::Int);
    int32_t count = 0;
    ASSERT_TRUE(reader.read_i32(count));
    EXPECT_EQ(count, 3);
    std::vector<int32_t> compact;
    ASSERT_TRUE(reader.read_int_values(static_cast<uint32_t>(count), compact));
    EXPECT_EQ(compact, (std::vector<int32_t>{4, 7, 9}));

    ASSERT_TRUE(reader.read_type(type));
    EXPECT_EQ(type, bl::nbt::End);
    EXPECT_EQ(reader.error(), bl::nbt::parse_error::none);
}
