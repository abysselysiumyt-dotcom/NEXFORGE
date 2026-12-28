// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nf::scene {

/// Identifies an entity for as long as it exists: in files, across sessions and on
/// other computers. It is 128 random bits, so IDs made by different people do not
/// clash when their work is merged.
struct EntityId {
    std::uint64_t high = 0;
    std::uint64_t low = 0;

    [[nodiscard]] static EntityId generate();
    /// Reads 32 hexadecimal digits. Returns nothing for any other text and for zero.
    [[nodiscard]] static std::optional<EntityId> parse(std::string_view text);
    /// 32 lower-case hexadecimal digits.
    [[nodiscard]] std::string to_string() const;

    /// False for the default ID, which no entity has.
    [[nodiscard]] bool valid() const { return (high | low) != 0; }

    friend auto operator<=>(const EntityId&, const EntityId&) = default;
};

struct EntityIdHash {
    [[nodiscard]] std::size_t operator()(const EntityId& id) const noexcept {
        // The bits are random already.
        return static_cast<std::size_t>(id.high ^ id.low);
    }
};

} // namespace nf::scene
