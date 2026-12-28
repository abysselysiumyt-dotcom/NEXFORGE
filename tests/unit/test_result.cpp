// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/result.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {

nf::Result<int> half(int value) {
    if (value % 2 != 0) {
        return nf::make_error(nf::ErrorCode::InvalidArgument, "{} is odd", value);
    }
    return value / 2;
}

nf::Status check_half(int value, bool &reached_end) {
    NF_RETURN_IF_ERROR(half(value));
    reached_end = true;
    return {};
}

} // namespace

TEST_CASE("Result holds a value or an error") {
    const auto good = half(10);
    REQUIRE(good.ok());
    CHECK(good.value() == 5);

    const auto bad = half(3);
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().code == nf::ErrorCode::InvalidArgument);
    CHECK(bad.error().message == "3 is odd");
}

TEST_CASE("Errors record where they were created") {
    const nf::Error error = half(1).error();
    CHECK(error.describe().starts_with("invalid argument: 1 is odd (test_result.cpp:"));
}

TEST_CASE("Result can carry a move-only value out") {
    nf::Result<std::unique_ptr<int>> result(std::make_unique<int>(7));
    const std::unique_ptr<int> value = std::move(result).value();
    REQUIRE(value != nullptr);
    CHECK(*value == 7);
}

TEST_CASE("NF_RETURN_IF_ERROR stops at the first error only") {
    bool reached_end = false;
    CHECK_FALSE(check_half(3, reached_end).ok());
    CHECK_FALSE(reached_end);
    CHECK(check_half(4, reached_end).ok());
    CHECK(reached_end);
}
