// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/unique_id.hpp"

namespace nf::scene {

using EntityId = UniqueId<struct EntityIdTag>;
using EntityIdHash = UniqueIdHash;

} // namespace nf::scene
