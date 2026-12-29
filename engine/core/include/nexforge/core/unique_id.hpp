// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nf {

namespace detail {
struct Random128 {
    std::uint64_t high;
    std::uint64_t low;
};
[[nodiscard]] Random128 random_id();
[[nodiscard]] std::optional<Random128> parse_id(std::string_view text);
[[nodiscard]] std::string id_text(Random128 id);
} // namespace detail

/// Identifies something for as long as it exists: in files, across sessions and on
/// other computers. It is 128 random bits, so IDs made by different people do not
/// clash when their work is merged. The tag keeps different kinds of IDs apart.
template <typename Tag>
struct UniqueId {
    std::uint64_t high = 0;
    std::uint64_t low = 0;

    [[nodiscard]] static UniqueId generate() {
        const auto id = detail::random_id();
        return {id.high, id.low};
    }
    /// Reads 32 hexadecimal digits. Returns nothing for any other text and for zero.
    [[nodiscard]] static std::optional<UniqueId> parse(std::string_view text) {
        const auto id = detail::parse_id(text);
        return id ? std::optional(UniqueId{id->high, id->low}) : std::nullopt;
    }
    /// 32 lower-case hexadecimal digits.
    [[nodiscard]] std::string to_string() const { return detail::id_text({high, low}); }

    /// False for the default ID, which nothing has.
    [[nodiscard]] bool valid() const { return (high | low) != 0; }

    friend auto operator<=>(const UniqueId&, const UniqueId&) = default;
};

struct UniqueIdHash {
    template <typename Tag>
    [[nodiscard]] std::size_t operator()(const UniqueId<Tag>& id) const noexcept {
        // The bits are random already.
        return static_cast<std::size_t>(id.high ^ id.low);
    }
};

/// Identifies an imported file, such as a model, wherever it is in its project.
using AssetId = UniqueId<struct AssetTag>;

} // namespace nf
