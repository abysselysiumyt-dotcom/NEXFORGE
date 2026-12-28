// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace nf {

/// Refers to an item in a HandlePool. `Tag` keeps handles to different kinds of
/// things from being mixed up. A default handle refers to nothing.
template <typename Tag>
struct Handle {
    std::uint32_t index = 0;
    std::uint32_t generation = 0; ///< Zero is never used by a pool.

    friend bool operator==(const Handle&, const Handle&) = default;
};

/// Stores items and hands out handles to them. Slots are reused, but each reuse
/// gets a new generation, so an old handle is recognised instead of silently
/// referring to a different item. Not thread-safe.
template <typename T, typename Tag>
class HandlePool {
  public:
    [[nodiscard]] Handle<Tag> insert(T item) {
        std::uint32_t index = 0;
        if (free_.empty()) {
            index = static_cast<std::uint32_t>(slots_.size());
            slots_.emplace_back();
        } else {
            index = free_.back();
            free_.pop_back();
        }
        Slot& slot = slots_[index];
        slot.item.emplace(std::move(item));
        return {index, slot.generation};
    }

    /// Null when the handle is not valid (any more).
    [[nodiscard]] const T* find(Handle<Tag> handle) const {
        return contains(handle) ? &*slots_[handle.index].item : nullptr;
    }

    [[nodiscard]] T* find(Handle<Tag> handle) {
        return const_cast<T*>(std::as_const(*this).find(handle));
    }

    /// Takes the item out, or returns nothing when the handle is not valid.
    [[nodiscard]] std::optional<T> remove(Handle<Tag> handle) {
        if (!contains(handle)) {
            return std::nullopt;
        }
        Slot& slot = slots_[handle.index];
        std::optional<T> item = std::exchange(slot.item, std::nullopt);
        // A slot whose generations are used up is never used again.
        if (slot.generation != std::numeric_limits<std::uint32_t>::max()) {
            ++slot.generation;
            free_.push_back(handle.index);
        }
        return item;
    }

    [[nodiscard]] std::size_t size() const {
        std::size_t count = 0;
        for (const Slot& slot : slots_) {
            count += slot.item.has_value() ? 1U : 0U;
        }
        return count;
    }

  private:
    struct Slot {
        std::optional<T> item;
        std::uint32_t generation = 1;
    };

    [[nodiscard]] bool contains(Handle<Tag> handle) const {
        return handle.index < slots_.size() &&
               slots_[handle.index].generation == handle.generation &&
               slots_[handle.index].item.has_value();
    }

    std::vector<Slot> slots_;
    std::vector<std::uint32_t> free_;
};

} // namespace nf
