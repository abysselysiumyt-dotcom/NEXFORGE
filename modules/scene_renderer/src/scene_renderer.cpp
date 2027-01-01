// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include "nexforge/core/log.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene/skin.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"
#include "nexforge/scene_renderer/skinned_model.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace nf {
namespace {

std::size_t index_of(scene::Shape shape) { return static_cast<std::size_t>(shape); }

ray::ParticleEmitter emitter_of(const scene::ParticlesComponent& from) {
    ray::ParticleEmitter to;
    to.look = static_cast<ray::ParticleLook>(from.look); // In the same order.
    to.rate = from.rate;
    to.burst = static_cast<std::uint32_t>(from.burst);
    to.duration = from.duration;
    to.delay = from.delay;
    to.repeat = from.repeat;
    to.lifetime = from.lifetime;
    to.lifetime_spread = from.lifetime_spread;
    to.area = from.area;
    to.angle = radians(from.angle);
    to.speed = from.speed;
    to.speed_spread = from.speed_spread;
    to.gravity = from.gravity;
    to.drag = from.drag;
    to.turbulence = from.turbulence;
    to.orbit = radians(from.orbit);
    to.ground = from.ground;
    to.size_start = from.size_start;
    to.size_end = from.size_end;
    to.size_spread = from.size_spread;
    to.stretch = from.stretch;
    to.colour_start = from.colour_start;
    to.colour_middle = from.colour_middle;
    to.colour_end = from.colour_end;
    to.opacity = from.opacity;
    to.glow = from.glow;
    to.additive = from.additive;
    to.spin = radians(from.spin);
    to.columns = static_cast<std::uint32_t>(from.columns);
    to.rows = static_cast<std::uint32_t>(from.rows);
    return to;
}

ray::Water water_of(const scene::WaterComponent& from, const Mat4& world, double seconds) {
    static_assert(ray::Water::wave_count == scene::wave_count);
    static_assert(ray::Water::tall_wave_count == scene::tall_wave_count);
    const scene::WaterArea area = scene::water_area(from, world);
    ray::Water to;
    to.centre = area.centre;
    to.axis = area.axis;
    to.half_size = area.half_size;
    to.depth = area.depth;
    to.endless = area.endless;
    const scene::Waves waves = scene::waves_of(from, area.depth, seconds);
    for (std::size_t i = 0; i < scene::wave_count; ++i) {
        const scene::Wave& wave = waves.waves.at(i);
        to.waves.at(i) = {wave.turn, wave.height, wave.phase};
    }
    to.pinch = waves.pinch;
    to.wave_height = from.wave_height;
    to.colour = from.colour;
    to.clarity = from.clarity;
    to.foam = from.foam;
    return to;
}

/// A material of its own replaces what the object looks like.
void use(const MaterialCache::Material& material, ray::DrawItem& item) {
    item.material = material.handle;
    item.lit = true;
    item.surface = {};
    item.surface.alpha_cutoff = material.holes ? material.mask_clip : 0.0F;
    item.surface.double_sided = material.double_sided;
    item.casts_shadow = material.casts_shadow;
}

} // namespace

Result<std::unique_ptr<SceneRenderer>> SceneRenderer::create(ray::Renderer& renderer) {
    std::unique_ptr<SceneRenderer> result(new SceneRenderer(renderer));
    for (const auto shape : {scene::Shape::Cube, scene::Shape::Sphere, scene::Shape::Plane}) {
        const auto mesh = renderer.create_mesh(make_shape(shape));
        if (!mesh) {
            return mesh.error();
        }
        result->meshes_[index_of(shape)] = mesh.value();
    }
    return result;
}

SceneRenderer::~SceneRenderer() {
    for (const auto& [id, bent] : bent_) {
        release(bent);
    }
    modeled_.sweep(); // Marks all as unused, and the second one removes them.
    modeled_.sweep([this](ray::MeshHandle mesh) { (void)renderer_.destroy_mesh(mesh); });
    for (const ray::MeshHandle mesh : meshes_) {
        if (mesh != ray::MeshHandle{}) {
            (void)renderer_.destroy_mesh(mesh);
        }
    }
}

std::optional<ray::MeshHandle> SceneRenderer::mesh_for(const scene::ShapeComponent& shape) {
    if (shape.shape != scene::Shape::Custom) {
        return meshes_[index_of(shape.shape)];
    }
    const ray::MeshHandle* mesh = modeled_.get(shape, [this](const scene::ShapeComponent& wanted) {
        const auto created = renderer_.create_mesh(scene::mesh_of(wanted));
        if (!created) {
            log::error("scene", created.error());
        }
        return created ? std::optional(created.value()) : std::nullopt;
    });
    return mesh != nullptr ? std::optional(*mesh) : std::nullopt;
}

void SceneRenderer::release(const Bent& bent) {
    for (const ray::MeshHandle mesh : bent.meshes) {
        (void)renderer_.destroy_mesh(mesh);
    }
}

const SceneRenderer::Bent* SceneRenderer::bent_for(const scene::Scene& scene, scene::Entity entity,
                                                   const ModelCache::Model* model) {
    const scene::Components& components = scene.components(entity);
    const scene::EntityId id = scene.id(entity);
    if (!components.skin || !components.skin->weights || id == at_rest) {
        return nullptr;
    }
    const scene::SkinComponent& skin = *components.skin;
    const bool colours = weight_view && weight_view->object == id;
    const std::vector<Mat4> pose = scene::pose_of(scene, entity);
    if (pose.empty() && !colours) {
        return nullptr; // The ordinary mesh shows the same.
    }
    const auto& shape = components.shape;
    Bent wanted;
    wanted.weights = skin.weights;
    wanted.used = true;
    if (shape) {
        if (shape->shape != scene::Shape::Custom || !shape->mesh ||
            shape->mesh->points.size() != skin.weights->size()) {
            return nullptr;
        }
        wanted.shape = shape->mesh;
        wanted.smooth = shape->smooth;
        wanted.rounding = shape->rounding;
    } else if (model != nullptr) {
        wanted.model = model->meshes;
    } else {
        return nullptr;
    }

    const auto [entry, is_new] = bent_.try_emplace(id);
    Bent& bent = entry->second;
    bent.used = true;
    const bool same_shape = !is_new && bent.shape.get() == wanted.shape.get() &&
                            bent.smooth == wanted.smooth && bent.rounding == wanted.rounding &&
                            bent.model == wanted.model;
    if (!same_shape || bent.weights.get() != wanted.weights.get()) {
        // The weights of each mesh, one after the other.
        std::vector<scene::SkinnedMesh> parts;
        if (shape) {
            parts.push_back(scene::skinned_mesh_of(*shape, *skin.weights));
        } else {
            std::size_t first = 0;
            for (geometry::MeshData& mesh : parts_in_place(model->data)) {
                const std::size_t count = mesh.vertices.size();
                if (first + count > skin.weights->size()) {
                    break;
                }
                const auto begin = skin.weights->begin() + static_cast<std::ptrdiff_t>(first);
                parts.push_back(
                    {std::move(mesh), {begin, begin + static_cast<std::ptrdiff_t>(count)}});
                first += count;
            }
            if (first != skin.weights->size() || parts.size() != model->data.parts.size()) {
                parts.clear(); // The file has changed since.
            }
        }
        const bool repaint = same_shape && parts.size() == bent.meshes.size();
        if (repaint) {
            wanted.meshes = bent.meshes;
        } else {
            release(bent);
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            Status done;
            if (repaint) {
                done = renderer_.set_weights(wanted.meshes[i], parts[i].weights);
            } else if (const auto made = renderer_.create_mesh(parts[i].mesh, parts[i].weights)) {
                wanted.meshes.push_back(made.value());
            } else {
                done = made.error();
            }
            if (!done) {
                log::error("scene", done.error());
                release(wanted);
                wanted.meshes.clear();
                break;
            }
        }
        bent = std::move(wanted);
    }
    for (const ray::MeshHandle mesh : bent.meshes) {
        const Status posed = renderer_.set_pose(
            mesh, pose, colours ? std::optional(weight_view->bone) : std::nullopt);
        if (!posed) {
            log::error("scene", posed.error());
        }
    }
    return bent.meshes.empty() ? nullptr : &bent;
}

SceneRenderer::Picture SceneRenderer::collect(const scene::Scene& scene, float seconds,
                                              double effect_seconds) {
    draws_.clear();
    particles_.clear();
    waters_.clear();
    lights_.clear();
    ray::Lighting lighting;
    ray::Sky sky;
    bool has_sky = false;
    bool moves = false;
    const auto material_for =
        [&](const std::optional<AssetId>& id) -> const MaterialCache::Material* {
        const MaterialCache::Material* found = id ? materials_.get(*id) : nullptr;
        moves |= found != nullptr && found->moves;
        return found;
    };
    ray::Surface plain; // For weights as colours.
    plain.roughness = 0.9F;
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const scene::Components& components = scene.components(entity);
        if (const auto& shape = components.shape) {
            ray::Surface surface;
            surface.metallic = shape->metallic;
            surface.roughness = shape->roughness;
            surface.emission = shape->colour * shape->glow;
            const Bent* bent = bent_for(scene, entity, nullptr);
            const auto mesh = bent != nullptr ? std::optional(bent->meshes[0]) : mesh_for(*shape);
            if (mesh) {
                draws_.push_back({*mesh, world, shape->colour, true, surface});
                if (bent != nullptr && weight_view && weight_view->object == scene.id(entity)) {
                    draws_.back().colour = {1.0F, 1.0F, 1.0F};
                    draws_.back().surface = plain;
                } else if (const auto* material = material_for(shape->material)) {
                    use(*material, draws_.back());
                }
            }
        }
        if (components.model) {
            if (const ModelCache::Model* model = models_.get(components.model->model)) {
                // With a shape, the skin is for that.
                const Bent* bent = components.shape ? nullptr : bent_for(scene, entity, model);
                add_model(*model, world, material_for(components.model->material), bent);
                if (bent != nullptr && weight_view && weight_view->object == scene.id(entity)) {
                    for (std::size_t i = draws_.size() - model->data.parts.size();
                         i < draws_.size(); ++i) {
                        draws_[i].colour = {1.0F, 1.0F, 1.0F};
                        const bool both_sides = draws_[i].surface.double_sided;
                        draws_[i].surface = plain;
                        draws_[i].surface.double_sided = both_sides;
                        draws_[i].material = {};
                        draws_[i].lit = true;
                    }
                }
            }
        }
        if (components.particles && components.particles->enabled) {
            ray::ParticleEmitter& emitter =
                particles_.emplace_back(emitter_of(*components.particles));
            if (const auto& picture = components.particles->picture) {
                const PictureCache::Picture* found = pictures_.get(*picture);
                emitter.picture = found != nullptr ? found->texture : ray::TextureHandle{};
            }
            emitter.transform = world;
            emitter.time = effect_seconds;
            emitter.seed = static_cast<std::uint32_t>(scene.id(entity).low);
        }
        if (components.water) {
            ray::Water& water =
                waters_.emplace_back(water_of(*components.water, world, effect_seconds));
            const auto moved = std::ranges::find(ripples, scene.id(entity), &scene::Ripples::water);
            if (moved != ripples.end()) {
                water.ripples = moved->points;
                water.ripple_columns = moved->columns;
                water.ripple_rows = moved->rows;
                water.ripple_size = moved->half_size;
            }
        }
        if (const auto& light = components.light) {
            using Type = scene::LightComponent::Type;
            const bool point = light->type == Type::Point;
            if (!point) {
                auto& role = light->type == Type::Moon ? sky.moon : sky.sun;
                role = role.value_or(lights_.size());
            }
            lights_.push_back({point ? ray::Light::Type::Point : ray::Light::Type::Directional,
                               transform_point(world, {}), light_direction(world),
                               light->colour * light->strength, light->shadows && !point});
        }
        if (components.sky && !has_sky) {
            has_sky = true;
            sky.brightness = components.sky->brightness;
            sky.stars = components.sky->stars;
        }
        if (const auto& clouds = components.clouds; clouds && !sky.clouds) {
            const float angle = radians(clouds->wind_direction);
            const Vec2 blows{std::sin(angle), -std::cos(angle)};
            const float way = clouds->wind * seconds;
            ray::Clouds& layer = sky.clouds.emplace();
            layer.coverage = clouds->coverage;
            layer.density = clouds->density;
            layer.height = clouds->height;
            layer.thickness = clouds->thickness;
            layer.shadows = clouds->shadows;
            // The pattern moves against the clouds: it says what is above a place.
            layer.drift = {-blows.x * way, -blows.y * way};
        }
        if (const auto& fog = components.fog; fog && !lighting.fog) {
            lighting.fog = ray::Fog{fog->colour, fog->density, 1.0F / fog->height};
        }
    });
    Picture picture{draws_,
                    std::nullopt,
                    particles_,
                    waters_,
                    static_cast<float>(effect_seconds),
                    moves || !particles_.empty() || !waters_.empty()};
    modeled_.sweep([this](ray::MeshHandle mesh) { (void)renderer_.destroy_mesh(mesh); });
    std::erase_if(bent_, [this](auto& entry) {
        const bool unused = !std::exchange(entry.second.used, false);
        if (unused) {
            release(entry.second);
        }
        return unused;
    });
    if (has_sky) {
        lighting.sky = sky;
    }
    if (!lights_.empty() || has_sky || lighting.fog) {
        lighting.lights = lights_;
        picture.lighting = lighting;
    }
    return picture;
}

void SceneRenderer::add_model(const ModelCache::Model& model, const Mat4& world,
                              const MaterialCache::Material* own, const Bent* bent) {
    for (std::size_t i = 0; i < model.data.parts.size(); ++i) {
        const model::Part& part = model.data.parts[i];
        const model::Material& material = model.data.materials[part.material];
        ray::DrawItem& item = draws_.emplace_back();
        item.mesh = bent != nullptr ? bent->meshes[i] : model.meshes[part.mesh];
        item.transform = bent != nullptr ? world : world * part.transform;
        item.colour = material.colour;
        item.lit = material.lit;
        item.surface = {material.metallic,           material.roughness,
                        material.emission,           material.normal_strength,
                        material.occlusion_strength, material.alpha_cutoff,
                        material.double_sided};
        item.material = model.materials[part.material];
        if (own != nullptr) {
            use(*own, item);
        }
    }
}

Vec3 light_direction(const Mat4& world) {
    const Vec3 back{world.at(0, 2), world.at(1, 2), world.at(2, 2)};
    const float size = length(back);
    return size > 0.0F && std::isfinite(size) ? back * (-1.0F / size) : Vec3{0.0F, -1.0F, 0.0F};
}

} // namespace nf
