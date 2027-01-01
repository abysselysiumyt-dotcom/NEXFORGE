// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/scene_renderer.hpp"

#include "nexforge/core/log.hpp"
#include "nexforge/scene/shape_mesh.hpp"
#include "nexforge/scene_renderer/scene_picker.hpp"

#include <cmath>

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

SceneRenderer::Picture SceneRenderer::collect(const scene::Scene& scene, float seconds,
                                              double effect_seconds) {
    draws_.clear();
    particles_.clear();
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
    scene.visit([&](scene::Entity entity, const Mat4& world) {
        const scene::Components& components = scene.components(entity);
        if (const auto& shape = components.shape) {
            ray::Surface surface;
            surface.metallic = shape->metallic;
            surface.roughness = shape->roughness;
            surface.emission = shape->colour * shape->glow;
            if (const auto mesh = mesh_for(*shape)) {
                draws_.push_back({*mesh, world, shape->colour, true, surface});
                if (const auto* material = material_for(shape->material)) {
                    use(*material, draws_.back());
                }
            }
        }
        if (components.model) {
            if (const ModelCache::Model* model = models_.get(components.model->model)) {
                add_model(*model, world, material_for(components.model->material));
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
    Picture picture{draws_, std::nullopt, particles_, static_cast<float>(effect_seconds),
                    moves || !particles_.empty()};
    modeled_.sweep([this](ray::MeshHandle mesh) { (void)renderer_.destroy_mesh(mesh); });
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
                              const MaterialCache::Material* own) {
    for (const model::Part& part : model.data.parts) {
        const model::Material& material = model.data.materials[part.material];
        ray::DrawItem& item = draws_.emplace_back();
        item.mesh = model.meshes[part.mesh];
        item.transform = world * part.transform;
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
