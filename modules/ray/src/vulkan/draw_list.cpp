// SPDX-License-Identifier: Apache-2.0
#include "vulkan/draw_list.hpp"

#include "vulkan/scene_buffers.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <unordered_map>

namespace nf::ray::vulkan {
namespace {

constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

Batch state_of(const ResolvedDraw& draw) {
    const DrawItem& item = *draw.item;
    Batch batch;
    batch.mesh = draw.mesh;
    batch.material = draw.material;
    batch.mirrored = determinant3(item.transform) < 0.0F;
    batch.double_sided = item.surface.double_sided;
    batch.holes = item.surface.alpha_cutoff > 0.0F;
    batch.lit = item.lit;
    const GpuShader* program = draw.material->program;
    batch.transparent = program != nullptr && program->options.transparent();
    batch.casts = item.casts_shadow && item.lit && !batch.transparent;
    return batch;
}

/// Its surface can be somewhere else than its mesh says.
bool moves(const ResolvedDraw& draw) {
    return draw.material->program != nullptr && draw.material->program->options.offset;
}

struct HashState {
    std::size_t operator()(const Batch& batch) const {
        const std::size_t flags = (batch.mirrored ? 1U : 0U) + (batch.double_sided ? 2U : 0U) +
                                  (batch.holes ? 4U : 0U) + (batch.lit ? 8U : 0U) +
                                  (batch.casts ? 16U : 0U);
        return (std::hash<const void*>()(batch.mesh) * 31 +
                std::hash<const void*>()(batch.material)) *
                   31 +
               flags;
    }
};
struct SameState {
    bool operator()(const Batch& a, const Batch& b) const { return a.same_state(b); }
};

} // namespace

DrawLists DrawListBuilder::add(std::span<const ResolvedDraw> draws, const Mat4& clip_from_world,
                               const std::array<Cascade, cascade_count>* cascades) {
    // Batches are numbered as they first appear, and objects stay in their order in each of
    // them. So the picture is the same every time, also where two surfaces touch.
    std::unordered_map<Batch, std::uint32_t, HashState, SameState> known;
    std::vector<Batch> states;
    std::vector<std::uint32_t> state_numbers;
    std::vector<Ball> balls;
    state_numbers.reserve(draws.size());
    balls.reserve(draws.size());
    for (const ResolvedDraw& draw : draws) {
        const Batch state = state_of(draw);
        if (state_numbers.empty() || !states[state_numbers.back()].same_state(state)) {
            const auto [entry, is_new] =
                known.try_emplace(state, static_cast<std::uint32_t>(states.size()));
            if (is_new) {
                states.push_back(state);
            }
            state_numbers.push_back(entry->second);
        } else {
            state_numbers.push_back(state_numbers.back()); // Usually there are many in a row.
        }
        balls.push_back(transformed({draw.mesh->centre, draw.mesh->radius}, draw.item->transform));
    }
    std::vector<std::uint32_t> order(draws.size());
    std::vector<std::uint32_t> places(states.size() + 1);
    for (const std::uint32_t state : state_numbers) {
        ++places[state + 1];
    }
    for (std::size_t i = 1; i < places.size(); ++i) {
        places[i] += places[i - 1];
    }
    for (std::uint32_t i = 0; i < draws.size(); ++i) {
        order[places[state_numbers[i]]++] = i;
    }

    // Only objects that something draws are handed to the GPU.
    std::vector<std::uint32_t> object_numbers(draws.size(), none);
    const auto collect = [&](auto wanted) {
        std::vector<Batch> list;
        std::uint32_t current = none;
        for (const std::uint32_t i : order) {
            const std::uint32_t state = state_numbers[i];
            if (!wanted(states[state], balls[i], moves(draws[i]))) {
                continue;
            }
            if (state != current) {
                current = state;
                list.push_back(states[state]);
                list.back().first = static_cast<std::uint32_t>(numbers_.size());
            }
            if (object_numbers[i] == none) {
                object_numbers[i] = static_cast<std::uint32_t>(objects_.size());
                objects_.push_back(&draws[i]);
            }
            numbers_.push_back(object_numbers[i]);
            ++list.back().count;
        }
        return list;
    };
    DrawLists lists;
    lists.visible = collect([&](const Batch& state, const Ball& ball, bool anywhere) {
        return !state.transparent && (anywhere || in_view(clip_from_world, ball));
    });
    // What is transparent has to go over what is behind it.
    const Vec4 eye = eye_from(clip_from_world);
    std::vector<std::pair<float, std::uint32_t>> far;
    for (const std::uint32_t i : order) {
        if (states[state_numbers[i]].transparent &&
            (moves(draws[i]) || in_view(clip_from_world, balls[i]))) {
            const Vec3 place = balls[i].centre;
            const Vec3 to_eye{eye.x - place.x * eye.w, eye.y - place.y * eye.w,
                              eye.z - place.z * eye.w};
            const float distance =
                eye.w > 0.5F ? length(to_eye) : -dot(place, Vec3{eye.x, eye.y, eye.z});
            far.emplace_back(distance, i);
        }
    }
    std::ranges::stable_sort(far, [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::uint32_t> sorted;
    for (const auto& [distance, i] : far) {
        sorted.push_back(i);
    }
    std::swap(order, sorted);
    lists.transparent = collect([](const Batch&, const Ball&, bool) { return true; });
    std::swap(order, sorted);
    for (std::size_t c = 0; cascades != nullptr && c < cascade_count; ++c) {
        lists.shadows.at(c) = collect([&](const Batch& state, const Ball& ball, bool anywhere) {
            return state.casts && (anywhere || in_reach(cascades->at(c), ball));
        });
    }
    return lists;
}

} // namespace nf::ray::vulkan
