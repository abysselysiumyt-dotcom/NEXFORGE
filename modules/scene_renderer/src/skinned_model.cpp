// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/skinned_model.hpp"

#include "nexforge/scene/shape_mesh.hpp"

#include <utility>

namespace nf {

std::vector<geometry::MeshData> parts_in_place(const model::Model& model) {
    std::vector<geometry::MeshData> parts;
    parts.reserve(model.parts.size());
    for (const model::Part& part : model.parts) {
        geometry::MeshData& mesh = parts.emplace_back(model.meshes[part.mesh]);
        const auto normals = normal_matrix(part.transform);
        for (geometry::Vertex& vertex : mesh.vertices) {
            vertex.position = transform_point(part.transform, vertex.position);
            const Vec3 normal = normals[0] * vertex.normal.x + normals[1] * vertex.normal.y +
                                normals[2] * vertex.normal.z;
            vertex.normal = length(normal) > 0.0F ? normalise(normal) : vertex.normal;
        }
        if (determinant3(part.transform) < 0.0F) { // Mirrored, so the other side is outside.
            for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
            }
        }
    }
    return parts;
}

std::optional<geometry::Surface> skin_surface(const scene::Scene& scene, scene::Entity entity,
                                              ModelCache* models) {
    const scene::Components& components = scene.components(entity);
    if (components.shape) {
        return geometry::surface_of(*scene::modeled(*components.shape));
    }
    const ModelCache::Model* model =
        components.model && models != nullptr ? models->get(components.model->model) : nullptr;
    if (model == nullptr) {
        return std::nullopt;
    }
    geometry::Surface surface;
    for (const geometry::MeshData& part : parts_in_place(model->data)) {
        const auto first = static_cast<std::uint32_t>(surface.points.size());
        for (const geometry::Vertex& vertex : part.vertices) {
            surface.points.push_back(vertex.position);
        }
        for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            surface.triangles.push_back({first + part.indices[i], first + part.indices[i + 1],
                                         first + part.indices[i + 2]});
        }
    }
    return surface;
}

} // namespace nf
