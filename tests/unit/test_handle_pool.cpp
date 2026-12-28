// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/handle_pool.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {
struct TestTag;
using Pool = nf::HandlePool<std::unique_ptr<int>, TestTag>;
} // namespace

TEST_CASE("HandlePool finds what was inserted") {
    Pool pool;
    const auto a = pool.insert(std::make_unique<int>(1));
    const auto b = pool.insert(std::make_unique<int>(2));
    REQUIRE(pool.find(a) != nullptr);
    CHECK(**pool.find(a) == 1);
    CHECK(**pool.find(b) == 2);
    CHECK(pool.size() == 2);
}

TEST_CASE("A removed handle stays invalid when its slot is reused") {
    Pool pool;
    const auto old_handle = pool.insert(std::make_unique<int>(1));
    const auto removed = pool.remove(old_handle);
    REQUIRE(removed.has_value());
    CHECK(**removed == 1);
    CHECK(pool.size() == 0);

    const auto new_handle = pool.insert(std::make_unique<int>(2));
    CHECK(new_handle.index == old_handle.index);
    CHECK(pool.find(old_handle) == nullptr);
    CHECK_FALSE(pool.remove(old_handle).has_value());
    CHECK(**pool.find(new_handle) == 2);
}

TEST_CASE("Default and foreign handles are invalid") {
    Pool pool;
    CHECK(pool.find({}) == nullptr);
    (void)pool.insert(std::make_unique<int>(1));
    CHECK(pool.find({}) == nullptr);
    CHECK(pool.find({99, 1}) == nullptr);
}
