// SPDX-License-Identifier: Apache-2.0
#include "effect_previews.hpp"

#include "nexforge/core/log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace nf::editor {

double best_moment(const scene::Scene& scene) {
    double streams = 0.0; // When a stream is as long as it gets.
    std::vector<double> bursts;
    scene.visit([&](scene::Entity entity, const Mat4&) {
        const auto& particles = scene.components(entity).particles;
        if (!particles || !particles->enabled) {
            return;
        }
        const auto delay = static_cast<double>(particles->delay);
        const auto life = static_cast<double>(particles->lifetime);
        if (particles->rate > 0.0F) {
            const double lasts =
                particles->repeat ? life : std::min(life, static_cast<double>(particles->duration));
            streams = std::max(streams, delay + std::min(lasts, 20.0));
        } else if (particles->burst > 0.0F) {
            bursts.push_back(delay + 0.35 * life);
        }
    });
    if (streams > 0.0 || bursts.empty()) {
        return streams;
    }
    // Neither the short flash at the beginning nor the smoke that stays.
    std::ranges::sort(bursts);
    return bursts[(bursts.size() - 1) / 2];
}

EffectBounds bounds_of(const scene::Scene& scene, double time) {
    std::mt19937 random(1);
    const auto number = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::array<std::vector<float>, 3> places;
    float largest = 0.0F;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto& particles = scene.components(entity).particles;
        if (!particles || !particles->enabled) {
            return;
        }
        largest = std::max({largest, particles->size_start, particles->size_end});
        // Roughly as particle.vert does it, for some particles of any age.
        for (int i = 0; i < 48; ++i) {
            const float most = std::min(
                particles->lifetime, std::max(static_cast<float>(time) - particles->delay, 0.0F));
            const float age = particles->rate > 0.0F ? number(0.0F, most) : most;
            const float height =
                1.0F - number(0.0F, 1.0F) * (1.0F - std::cos(radians(particles->angle)));
            const float around = number(0.0F, radians(360.0F));
            const float wide = std::sqrt(std::max(1.0F - height * height, 0.0F));
            const float speed =
                particles->speed * (1.0F + particles->speed_spread * number(-1.0F, 1.0F));
            const float k = particles->drag;
            const float reach = k > 1e-3F ? (1.0F - std::exp(-k * age)) / k : age;
            const float fall = k > 1e-3F ? (age - reach) / k : 0.5F * age * age;
            const Vec3 begin{particles->area.x * number(-0.5F, 0.5F),
                             particles->area.y * number(-0.5F, 0.5F),
                             particles->area.z * number(-0.5F, 0.5F)};
            const Vec3 way = Vec3{std::cos(around) * wide, height, std::sin(around) * wide};
            Vec3 place = transform_point(world, begin + way * (speed * reach));
            place.y -= particles->gravity * fall;
            if (particles->ground) {
                place.y = std::max(place.y, 0.0F);
            }
            places[0].push_back(place.x);
            places[1].push_back(place.y);
            places[2].push_back(place.z);
        }
    });
    if (places[0].empty()) {
        return {{}, 0.47F}; // A ball that shows a material.
    }
    // Without the few that fly farthest.
    const auto middle = [](std::vector<float>& all, float& half) {
        std::ranges::sort(all);
        const float low = all[all.size() / 12];
        const float high = all[all.size() - 1 - all.size() / 12];
        half = (high - low) * 0.5F;
        return (low + high) * 0.5F;
    };
    Vec3 half;
    EffectBounds bounds;
    bounds.centre = {middle(places[0], half.x), middle(places[1], half.y),
                     middle(places[2], half.z)};
    // The picture is wider than high. From very far away, one would not see single drops.
    bounds.radius =
        std::clamp(std::max(half.y, std::max(half.x, half.z) / EffectPreviews::aspect) * 1.25F +
                       largest * 0.35F,
                   0.35F, 2.6F);
    return bounds;
}

Result<std::unique_ptr<EffectPreviews>> EffectPreviews::create(ray::Renderer& renderer) {
    std::unique_ptr<EffectPreviews> previews(new EffectPreviews(renderer));
    auto scenes = SceneRenderer::create(renderer);
    if (!scenes) {
        return scenes.error();
    }
    previews->scenes_ = std::move(scenes).value();
    return previews;
}

EffectPreviews::~EffectPreviews() {
    for (const auto& [key, entry] : entries_) {
        if (entry.texture != ray::TextureHandle{}) {
            (void)renderer_.destroy_texture(entry.texture);
        }
    }
}

std::optional<ray::TextureHandle>
EffectPreviews::show(const std::string& key, std::uint64_t version, bool moving, const Make& make) {
    const auto [found, is_new] = entries_.try_emplace(key);
    Entry& entry = found->second;
    entry.last_shown = frame_;
    if (is_new || entry.version != version) {
        entry.version = version;
        entry.scene = make();
        entry.drawn = false;
        if (entry.scene) {
            entry.still_time = best_moment(*entry.scene);
            const EffectBounds bounds = bounds_of(*entry.scene, entry.still_time);
            const float angle = radians(38.0F);
            const float distance = bounds.radius / std::tan(angle * 0.5F) + bounds.radius * 0.6F;
            const Vec3 way = normalise(Vec3{0.25F, 0.22F, 1.0F});
            entry.camera = perspective(angle, aspect, 0.05F) *
                           look_at(bounds.centre + way * distance, bounds.centre, {0, 1, 0});
        }
    }
    if (moving != entry.moving) {
        entry.moving = moving;
        entry.time = 0.0;
        entry.drawn = false; // Shows the still one again afterwards.
    }
    return entry.texture != ray::TextureHandle{} && entry.scene ? std::optional(entry.texture)
                                                                : std::nullopt;
}

void EffectPreviews::collect(float seconds, std::vector<ray::OffscreenView>& views) {
    // Some at a time, so that opening the panel does not stop everything for a moment.
    constexpr int most_at_once = 3;
    constexpr std::uint64_t forgotten_after = 600;
    int drawn = 0;
    busy_ = false;
    std::erase_if(entries_, [&](const auto& item) {
        const Entry& entry = item.second;
        if (entry.last_shown + forgotten_after >= frame_) {
            return false;
        }
        if (entry.texture != ray::TextureHandle{}) {
            (void)renderer_.destroy_texture(entry.texture);
        }
        return true;
    });
    for (auto& [key, entry] : entries_) {
        const bool visible = entry.last_shown == frame_;
        if (!visible || !entry.scene || (entry.drawn && !(entry.moving && entry.moves))) {
            continue;
        }
        busy_ = true;
        if (!entry.moving && drawn++ >= most_at_once) {
            continue;
        }
        if (entry.texture == ray::TextureHandle{}) {
            const auto texture = renderer_.create_render_texture(size, true);
            if (!texture) {
                log::warning("studio", "Cannot make a preview: {}", texture.error().message);
                entry.scene.reset();
                continue;
            }
            entry.texture = texture.value();
        }
        entry.time += static_cast<double>(std::min(seconds, 0.1F));
        const auto picture =
            scenes_->collect(*entry.scene, 0.0F, entry.moving ? entry.time : entry.still_time);
        // The next scene overwrites what was collected.
        entry.moves = picture.moves;
        entry.draws.assign(picture.draws.begin(), picture.draws.end());
        entry.particles.assign(picture.particles.begin(), picture.particles.end());
        entry.lights.clear();
        if (picture.lighting) {
            entry.lights.assign(picture.lighting->lights.begin(), picture.lighting->lights.end());
        }
        ray::Light& sun = entry.lights.emplace_back();
        sun.direction = normalise(Vec3{-0.6F, -0.8F, -0.5F});
        ray::OffscreenView& view = views.emplace_back();
        view.target = entry.texture;
        view.clear_colour = {0.020F, 0.024F, 0.036F, 1.0F};
        view.view_projection = entry.camera;
        view.draws = entry.draws;
        view.particles = entry.particles;
        view.time = picture.time;
        view.lighting.emplace().lights = entry.lights;
        entry.drawn = true;
    }
    ++frame_;
}

void EffectPreviews::refresh() {
    for (auto& [key, entry] : entries_) {
        entry.drawn = false;
    }
}

} // namespace nf::editor
