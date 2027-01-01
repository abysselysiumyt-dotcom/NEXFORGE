// SPDX-License-Identifier: Apache-2.0
#include "vulkan/mesh_store.hpp"

#include <algorithm>
#include <limits>

namespace nf::ray::vulkan {
namespace {

static_assert(sizeof(geometry::Vertex) == 11 * sizeof(float), "skin.comp counts on this");
static_assert(sizeof(geometry::PointWeights) == 24, "skin.comp counts on this");

constexpr float infinity = std::numeric_limits<float>::infinity();
constexpr Skin::Box nothing{{infinity, infinity, infinity}, {-infinity, -infinity, -infinity}};

void include(Skin::Box& box, Vec3 p) {
    box.low = {std::min(box.low.x, p.x), std::min(box.low.y, p.y), std::min(box.low.z, p.z)};
    box.high = {std::max(box.high.x, p.x), std::max(box.high.y, p.y), std::max(box.high.z, p.z)};
}

/// Where the points of each bone are.
std::vector<Skin::Box> reach_of(std::span<const geometry::Vertex> vertices,
                                std::span<const geometry::PointWeights> weights) {
    std::size_t bones = 0;
    for (const geometry::PointWeights& point : weights) {
        for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
            if (point.weights.at(k) > 0.0F) {
                bones = std::max<std::size_t>(bones, point.bones.at(k) + 1U);
            }
        }
    }
    std::vector<Skin::Box> reach(bones + 1, nothing);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
            if (weights[i].weights.at(k) > 0.0F) {
                include(reach[weights[i].bones.at(k)], vertices[i].position);
            }
        }
        if (weights[i].sum() < 0.9999F) {
            include(reach.back(), vertices[i].position);
        }
    }
    return reach;
}

/// A bent point is always somewhere between where its bones alone would take it. So a box
/// around those contains everything.
void find_ball(GpuMesh& mesh) {
    const Skin& skin = *mesh.skin;
    Skin::Box all = nothing;
    for (std::size_t i = 0; i < skin.reach.size(); ++i) {
        const Skin::Box& box = skin.reach[i];
        if (box.low.x > box.high.x) {
            continue;
        }
        const Mat4 matrix =
            i + 1 < skin.reach.size() && i < skin.bones.size() ? skin.bones[i] : Mat4{};
        for (unsigned corner = 0; corner < 8; ++corner) {
            include(all, transform_point(matrix, {(corner & 1U) != 0 ? box.high.x : box.low.x,
                                                  (corner & 2U) != 0 ? box.high.y : box.low.y,
                                                  (corner & 4U) != 0 ? box.high.z : box.low.z}));
        }
    }
    mesh.centre = (all.low + all.high) * 0.5F;
    mesh.radius = length(all.high - all.low) * 0.5F;
}

Status check_weights(std::span<const geometry::PointWeights> weights, std::size_t vertices) {
    return weights.size() == vertices
               ? Status()
               : make_error(ErrorCode::InvalidArgument,
                            "A mesh with {} vertices cannot have weights for {}", vertices,
                            weights.size());
}

} // namespace

Status MeshStore::copy(std::span<const Copy> copies) const {
    VkDeviceSize total = 0;
    for (const Copy& one : copies) {
        total += one.size;
    }
    const auto staging =
        Buffer::create(device_, total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferMemory::Upload);
    if (!staging) {
        return staging.error();
    }
    VkDeviceSize place = 0;
    for (const Copy& one : copies) {
        NF_RETURN_IF_ERROR(staging.value().write(one.data, place, one.size));
        place += one.size;
    }
    return uploader_.run([&](VkCommandBuffer commands) {
        const VolkDeviceTable& vk = device_.vk();
        constexpr VkPipelineStageFlags2 users =
            VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        // The memory may have belonged to a mesh that was drawn a moment ago. That frame has
        // finished, but the validation layer only knows so if the order is also stated here.
        VkMemoryBarrier2 before{};
        before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        before.srcStageMask = users;
        before.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        before.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        before.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        VkDependencyInfo order{};
        order.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        order.memoryBarrierCount = 1;
        order.pMemoryBarriers = &before;
        vk.vkCmdPipelineBarrier2(commands, &order);
        VkDeviceSize from = 0;
        for (const Copy& one : copies) {
            const VkBufferCopy region{from, 0, one.size};
            vk.vkCmdCopyBuffer(commands, staging.value().handle(), one.to->handle(), 1, &region);
            from += one.size;
        }

        // Also covers later submissions, so drawing needs no barrier of its own.
        VkMemoryBarrier2 barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = users;
        barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
                                VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                                VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vk.vkCmdPipelineBarrier2(commands, &dependency);
    });
}

Result<Buffer> MeshStore::make_weights(std::span<const geometry::PointWeights> weights) const {
    return Buffer::create(device_, weights.size_bytes(),
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                          BufferMemory::Gpu);
}

Result<MeshHandle> MeshStore::add(const geometry::MeshData& data,
                                  std::span<const geometry::PointWeights> weights) {
    NF_RETURN_IF_ERROR(geometry::validate(data));
    const bool bends = !weights.empty();
    const VkDeviceSize vertex_bytes = data.vertices.size() * sizeof(geometry::Vertex);
    const VkDeviceSize index_bytes = data.indices.size() * sizeof(std::uint32_t);
    if (bends) {
        NF_RETURN_IF_ERROR(check_weights(weights, data.vertices.size()));
        if (vertex_bytes > device_.gpu().max_storage_buffer ||
            data.vertices.size() > std::size_t{65535} * 64) { // So many groups always work.
            return make_error(ErrorCode::InvalidArgument,
                              "This mesh has too many points to be bent by bones");
        }
    }
    constexpr VkBufferUsageFlags target = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    constexpr VkBufferUsageFlags storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    auto vertices = Buffer::create(
        device_, vertex_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | target | (bends ? storage : 0U),
        BufferMemory::Gpu);
    if (!vertices) {
        return vertices.error();
    }
    auto indices = Buffer::create(device_, index_bytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | target,
                                  BufferMemory::Gpu);
    if (!indices) {
        return indices.error();
    }
    GpuMesh mesh{std::move(vertices).value(), std::move(indices).value(),
                 static_cast<std::uint32_t>(data.indices.size()), Vec3{}, 0.0F};
    std::vector<Copy> copies{{data.vertices.data(), vertex_bytes, &mesh.vertices},
                             {data.indices.data(), index_bytes, &mesh.indices}};
    if (bends) {
        auto rest = Buffer::create(device_, vertex_bytes, storage | target, BufferMemory::Gpu);
        if (!rest) {
            return rest.error();
        }
        auto own = make_weights(weights);
        if (!own) {
            return own.error();
        }
        copies.push_back({data.vertices.data(), vertex_bytes, &rest.value()});
        copies.push_back({weights.data(), weights.size_bytes(), &own.value()});
        NF_RETURN_IF_ERROR(copy(copies));
        auto connected = skins_.connect(rest.value(), mesh.vertices, std::move(own).value());
        if (!connected) {
            return connected.error();
        }
        mesh.skin.emplace(Skin{std::move(rest).value(),
                               static_cast<std::uint32_t>(data.vertices.size()),
                               std::move(connected).value(),
                               {},
                               std::nullopt,
                               reach_of(data.vertices, weights)});
        find_ball(mesh);
    } else {
        NF_RETURN_IF_ERROR(copy(copies));
        Skin::Box box = nothing;
        for (const geometry::Vertex& vertex : data.vertices) {
            include(box, vertex.position);
        }
        mesh.centre = (box.low + box.high) * 0.5F;
        mesh.radius = length(box.high - box.low) * 0.5F;
    }
    return meshes_.insert(std::move(mesh));
}

Status MeshStore::remove(MeshHandle handle, std::uint64_t last_submitted_frame) {
    auto mesh = meshes_.remove(handle);
    if (!mesh) {
        return make_error(ErrorCode::NotFound, "The mesh does not exist or was already destroyed");
    }
    retired_.push_back({std::move(mesh), std::nullopt, last_submitted_frame});
    return {};
}

void MeshStore::collect(std::uint64_t last_finished_frame) {
    std::erase_if(retired_, [last_finished_frame](const Retired& retired) {
        return retired.last_frame <= last_finished_frame;
    });
}

void MeshStore::pose_again(MeshHandle handle) {
    if (std::ranges::find(posed_, handle) == posed_.end()) {
        posed_.push_back(handle);
    }
}

Status MeshStore::set_weights(MeshHandle handle, std::span<const geometry::PointWeights> weights,
                              std::uint64_t last_submitted_frame) {
    GpuMesh* mesh = meshes_.find(handle);
    if (mesh == nullptr || !mesh->skin) {
        return make_error(ErrorCode::NotFound, "There is no such mesh that bones can bend");
    }
    Skin& skin = *mesh->skin;
    NF_RETURN_IF_ERROR(check_weights(weights, skin.vertex_count));
    auto buffer = make_weights(weights);
    if (!buffer) {
        return buffer.error();
    }
    const Copy one{weights.data(), weights.size_bytes(), &buffer.value()};
    NF_RETURN_IF_ERROR(copy({&one, 1}));
    auto connected = skins_.connect(skin.rest, mesh->vertices, std::move(buffer).value());
    if (!connected) {
        return connected.error();
    }
    // The last frame may still read the old ones.
    retired_.push_back({std::nullopt, std::move(skin.weights), last_submitted_frame});
    skin.weights = std::move(connected).value();
    // Every bone could now have any point. That is a bit more than needed, and always safe.
    Skin::Box whole = nothing;
    for (const Skin::Box& box : skin.reach) {
        if (box.low.x <= box.high.x) {
            include(whole, box.low);
            include(whole, box.high);
        }
    }
    std::ranges::fill(skin.reach, whole);
    skin.reach.resize(std::max(skin.reach.size(), skin.bones.size() + 1), whole);
    find_ball(*mesh);
    pose_again(handle);
    return {};
}

Status MeshStore::set_pose(MeshHandle handle, std::span<const Mat4> bones,
                           std::optional<std::uint32_t> shown_bone) {
    GpuMesh* mesh = meshes_.find(handle);
    if (mesh == nullptr || !mesh->skin) {
        return make_error(ErrorCode::NotFound, "There is no such mesh that bones can bend");
    }
    if (bones.size() > geometry::max_bones) {
        return make_error(ErrorCode::InvalidArgument, "A mesh can have {} bones at most",
                          geometry::max_bones);
    }
    Skin& skin = *mesh->skin;
    if (std::ranges::equal(skin.bones, bones) && skin.shown_bone == shown_bone) {
        return {};
    }
    skin.bones.assign(bones.begin(), bones.end());
    skin.shown_bone = shown_bone;
    find_ball(*mesh);
    pose_again(handle);
    return {};
}

std::vector<SkinPass::Job> MeshStore::jobs() const {
    std::vector<SkinPass::Job> jobs;
    for (const MeshHandle handle : posed_) {
        if (const GpuMesh* mesh = meshes_.find(handle)) { // It may be gone by now.
            jobs.push_back({&*mesh->skin, mesh->vertices.handle()});
        }
    }
    return jobs;
}

} // namespace nf::ray::vulkan
