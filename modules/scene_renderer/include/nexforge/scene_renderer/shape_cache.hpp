// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/scene/scene.hpp"

#include <functional>
#include <map>
#include <tuple>

namespace nf {

/// Keeps something that takes a while to make from a modeled shape, such as its triangles.
/// Two entities with the same mesh share it.
template <typename T>
class ShapeCache {
  public:
    /// Null if `make` gives nothing. Valid until the next sweep().
    template <typename Make>
    const T* get(const scene::ShapeComponent& shape, Make&& make) {
        const Key key{shape.mesh.get(), shape.smooth, shape.rounding};
        auto found = entries_.find(key);
        if (found == entries_.end()) {
            found = entries_.emplace(key, Entry{shape.mesh, make(shape), true}).first;
        }
        found->second.used = true;
        return found->second.value ? &*found->second.value : nullptr;
    }
    /// Forgets what was not asked for since the last sweep.
    void sweep(const std::function<void(const T&)>& before = {}) {
        for (auto entry = entries_.begin(); entry != entries_.end();) {
            if (!std::exchange(entry->second.used, false)) {
                if (before && entry->second.value) {
                    before(*entry->second.value);
                }
                entry = entries_.erase(entry);
            } else {
                ++entry;
            }
        }
    }

  private:
    using Key = std::tuple<const geometry::PolyMesh*, bool, int>;
    struct Entry {
        scene::MeshRef mesh; ///< Kept, so that no other mesh gets the same address.
        std::optional<T> value;
        bool used = false;
    };
    std::map<Key, Entry> entries_;
};

} // namespace nf
