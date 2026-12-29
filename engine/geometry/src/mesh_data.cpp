// SPDX-License-Identifier: Apache-2.0
#include "nexforge/geometry/mesh_data.hpp"

#include <cmath>
#include <limits>

namespace nf::geometry {

Status validate(const MeshData& mesh) {
    constexpr std::size_t max_count = std::numeric_limits<std::uint32_t>::max();
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        return make_error(ErrorCode::InvalidArgument, "The mesh is empty");
    }
    if (mesh.vertices.size() > max_count || mesh.indices.size() > max_count) {
        return make_error(ErrorCode::InvalidArgument, "The mesh is too large");
    }
    if (mesh.indices.size() % 3 != 0) {
        return make_error(ErrorCode::InvalidArgument,
                          "The mesh has {} indices, which is not a multiple of 3",
                          mesh.indices.size());
    }
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        if (mesh.indices[i] >= mesh.vertices.size()) {
            return make_error(ErrorCode::InvalidArgument,
                              "Index {} refers to vertex {}, but the mesh has {}", i,
                              mesh.indices[i], mesh.vertices.size());
        }
    }
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const Vertex& vertex = mesh.vertices[i];
        if (!is_finite(vertex.position) || !is_finite(vertex.normal) || !is_finite(vertex.colour) ||
            !std::isfinite(vertex.uv.x) || !std::isfinite(vertex.uv.y)) {
            return make_error(ErrorCode::InvalidArgument,
                              "Vertex {} contains a number that is not finite", i);
        }
    }
    return {};
}

} // namespace nf::geometry
