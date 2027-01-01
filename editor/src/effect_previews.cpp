// SPDX-License-Identifier: Apache-2.0
#include "effect_previews.hpp"

#include "nexforge/core/log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace nf::editor {

namespace {

using scene::ModuleType;
using scene::ModuleValue;

float longest(const scene::ParticlesComponent& particles) {
    const scene::ParticleModule* begin = particles.find(ModuleType::Initialize);
    if (begin == nullptr) {
        return 1.0F;
    }
    const ModuleValue& life = begin->inputs[0];
    return std::max(life.value.x, life.mode == ModuleValue::Mode::Random ? life.other.x : 0.0F);
}

/// Roughly where a particle is, as particle_motion.glsl does it, but without what swirls them
/// around. Good enough to know what a camera has to show.
class RoughParticle {
  public:
    RoughParticle(const scene::ParticlesComponent& particles, std::mt19937& random)
        : particles_(particles), random_(random) {
        for (std::size_t i = 0; i < chances_.size(); ++i) {
            chances_.at(i) = number(0.0F, 1.0F);
        }
    }

    [[nodiscard]] Vec3 after(float age, float life, const Mat4& world) {
        Vec3 place;
        Vec3 velocity;
        size_ = 0.1F;
        const float dt = std::max(age / 24.0F, 1e-3F);
        scene::FormulaValues now{};
        now[2] = life;
        now[4] = chances_[0];
        now[5] = chances_[1];
        now[6] = chances_[2];
        const auto value = [&](const scene::ParticleModule& module, std::size_t input) -> Vec3 {
            const ModuleValue& from = module.inputs[input];
            const float chance = chances_.at((input + 3) % chances_.size());
            switch (from.mode) {
            case ModuleValue::Mode::Constant:
                return from.value;
            case ModuleValue::Mode::Random:
                return {from.value.x + (from.other.x - from.value.x) * chance,
                        from.value.y + (from.other.y - from.value.y) * chances_[1],
                        from.value.z + (from.other.z - from.value.z) * chances_[2]};
            case ModuleValue::Mode::Curve:
                return from.at(now[1]);
            case ModuleValue::Mode::Formula:
                break;
            }
            const auto steps = scene::compile_formula(
                from.formula, scene::info_of(module.type).inputs[input].components());
            return steps ? scene::run_formula(steps.value(), now) : Vec3{};
        };
        const Vec3 side = direction();
        for (const scene::ParticleModule& module : particles_.modules) {
            if (!module.enabled) {
                continue;
            }
            const auto first = [&] { return value(module, 0); };
            switch (module.type) {
            case ModuleType::Initialize:
                size_ = value(module, 1).x;
                break;
            case ModuleType::BoxLocation: {
                const Vec3 size = first();
                place = place + Vec3{size.x * number(-0.5F, 0.5F), size.y * number(-0.5F, 0.5F),
                                     size.z * number(-0.5F, 0.5F)};
                break;
            }
            case ModuleType::SphereLocation:
                place = place + side * first().x;
                break;
            case ModuleType::RingLocation:
            case ModuleType::CylinderLocation: {
                const float around = number(0.0F, 6.28F);
                const float up =
                    module.type == ModuleType::RingLocation ? 0.0F : value(module, 1).x;
                place = place + Vec3{std::cos(around) * first().x, up * number(-0.5F, 0.5F),
                                     std::sin(around) * first().x};
                break;
            }
            case ModuleType::AddVelocity:
                velocity = velocity + first();
                break;
            case ModuleType::ConeVelocity: {
                const float height =
                    1.0F - number(0.0F, 1.0F) * (1.0F - std::cos(radians(value(module, 1).x)));
                const float around = number(0.0F, 6.28F);
                const float wide = std::sqrt(std::max(1.0F - height * height, 0.0F));
                velocity =
                    velocity +
                    Vec3{std::cos(around) * wide, height, std::sin(around) * wide} * first().x;
                break;
            }
            case ModuleType::PointVelocity: {
                const Vec3 away = place - value(module, 1);
                velocity = velocity + (length(away) > 1e-3F ? normalise(away) : side) * first().x;
                break;
            }
            default:
                break;
            }
        }
        float ground = -1e9F;
        for (float t = 0.0F; t < age; t += dt) {
            now[0] = t;
            now[1] = std::clamp(t / std::max(life, 1e-3F), 0.0F, 1.0F);
            Vec3 force;
            float drag = 0.0F;
            for (const scene::ParticleModule& module : particles_.modules) {
                if (!module.enabled) {
                    continue;
                }
                switch (module.type) {
                case ModuleType::Gravity:
                    force.y -= value(module, 0).x;
                    break;
                case ModuleType::Acceleration:
                    force = force + value(module, 0);
                    break;
                case ModuleType::Drag:
                    drag += value(module, 0).x;
                    break;
                case ModuleType::Wind:
                    force = force + value(module, 0) * value(module, 1).x;
                    drag += value(module, 1).x;
                    break;
                case ModuleType::Vortex: {
                    const float far = std::max(std::hypot(place.x, place.z), 1e-3F);
                    const Vec3 away{place.x / far, 0.0F, place.z / far};
                    force = force + Vec3{away.z, 0.0F, -away.x} * value(module, 0).x -
                            away * value(module, 1).x;
                    break;
                }
                case ModuleType::PointAttraction: {
                    const Vec3 to = value(module, 2) - place;
                    force = force + to * (value(module, 0).x / std::max(length(to), 0.25F));
                    break;
                }
                case ModuleType::Collision:
                    ground = value(module, 0).x;
                    break;
                default:
                    break;
                }
            }
            velocity = (velocity + force * dt) * std::exp(-drag * dt);
            place = place + velocity * dt;
        }
        now[0] = age;
        now[1] = std::clamp(age / std::max(life, 1e-3F), 0.0F, 1.0F);
        now[8] = place.x;
        now[9] = place.y;
        now[10] = place.z;
        for (const scene::ParticleModule& module : particles_.modules) {
            if (module.enabled && module.type == ModuleType::SetValue && module.choice <= 1) {
                place = module.choice == 0 ? value(module, 0) : place + value(module, 0);
            }
            if (module.enabled && module.type == ModuleType::SizeOverLife) {
                size_ *= value(module, 0).x;
            }
            if (module.enabled && module.type == ModuleType::OpacityOverLife) {
                opacity_ *= value(module, 0).x;
            }
        }
        place = transform_point(world, place);
        place.y = std::max(place.y, ground);
        return place;
    }
    [[nodiscard]] float size() const { return size_; }
    /// Of the time in after(), without what it has from the beginning.
    [[nodiscard]] float opacity() const { return opacity_; }

  private:
    float number(float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random_);
    }
    Vec3 direction() {
        const Vec3 any{number(-1, 1), number(-1, 1), number(-1, 1)};
        return length(any) > 1e-3F ? normalise(any) : Vec3{0, 1, 0};
    }
    const scene::ParticlesComponent& particles_;
    std::mt19937& random_;
    std::array<float, 7> chances_{};
    float size_ = 0.1F;
    float opacity_ = 1.0F;
};

} // namespace

double best_moment(const scene::Scene& scene) {
    double streams = 0.0; // When a stream is as long as it gets.
    std::vector<double> bursts;
    scene.visit([&](scene::Entity entity, const Mat4&) {
        const auto& particles = scene.components(entity).particles;
        if (!particles || !particles->enabled) {
            return;
        }
        const auto delay = static_cast<double>(particles->number(ModuleType::EmitterState, 1));
        const auto life = static_cast<double>(longest(*particles));
        if (const scene::ParticleModule* from = particles->find(ModuleType::SpawnFromOther)) {
            for (const scene::Entity other : scene.children(scene.parent(entity))) {
                const auto& source = scene.components(other).particles;
                if (source && scene.name(other) == from->source) {
                    const double time = static_cast<double>(longest(*source)) + 0.35 * life;
                    bursts.push_back(time);
                    streams = source->number(ModuleType::SpawnRate, 0) > 0.0F
                                  ? std::max(streams, time)
                                  : streams;
                }
            }
            return;
        }
        if (particles->number(ModuleType::SpawnRate, 0) > 0.0F) {
            const scene::ParticleModule* state = particles->find(ModuleType::EmitterState);
            const double duration =
                static_cast<double>(particles->number(ModuleType::EmitterState, 0, 2.0F));
            const bool repeat = state == nullptr || state->choice == 0;
            streams =
                std::max(streams, delay + std::min(repeat ? life : std::min(life, duration), 20.0));
        } else if (particles->number(ModuleType::SpawnBurst, 0) > 0.0F) {
            bursts.push_back(delay +
                             static_cast<double>(particles->number(ModuleType::SpawnBurst, 1)) +
                             0.35 * life);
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
    std::array<std::vector<float>, 3> places;
    float largest = 0.0F;
    bool follows_any = false;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const auto& particles = scene.components(entity).particles;
        if (!particles || !particles->enabled) {
            return;
        }
        const float life = longest(*particles);
        const float delay = particles->number(ModuleType::EmitterState, 1);
        // One that follows another begins where a particle of that ends.
        const scene::ParticleModule* follows = particles->find(ModuleType::SpawnFromOther);
        const scene::ParticlesComponent* source = nullptr;
        Mat4 there = world;
        if (follows != nullptr) {
            follows_any = true;
            for (const scene::Entity other : scene.children(scene.parent(entity))) {
                const auto& from = scene.components(other).particles;
                if (from && scene.name(other) == follows->source) {
                    source = &*from;
                    there = scene.world_matrix(other);
                }
            }
        }
        for (int i = 0; i < 48; ++i) {
            const float most = std::min(life, std::max(static_cast<float>(time) - delay, 0.0F));
            const float age = particles->number(ModuleType::SpawnRate, 0) > 0.0F
                                  ? std::uniform_real_distribution<float>(0.0F, most)(random)
                                  : most;
            RoughParticle particle(*particles, random);
            Mat4 from = world;
            if (source != nullptr) {
                RoughParticle parent(*source, random);
                const float whole = longest(*source);
                from = translation(parent.after(whole, whole, there));
            }
            const Vec3 place = particle.after(age, life, from);
            // Those that are hardly visible any more do not count.
            constexpr float faint = 0.35F;
            if (!is_finite(place) || particle.opacity() < faint) {
                continue;
            }
            largest = std::max(largest, particle.size());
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
    // Fireworks burst high up, and are large.
    const float far = follows_any ? 4.2F : 2.6F;
    // The picture is wider than high. From very far away, one would not see single drops.
    bounds.radius =
        std::clamp(std::max(half.y, std::max(half.x, half.z) / EffectPreviews::aspect) * 1.25F +
                       largest * 0.35F,
                   0.35F, far);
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
