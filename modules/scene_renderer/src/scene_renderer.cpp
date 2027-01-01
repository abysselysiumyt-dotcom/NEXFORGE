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

ray::ParticleInput input_of(const scene::ModuleValue& from, const scene::InputInfo& info) {
    using Mode = scene::ModuleValue::Mode;
    ray::ParticleInput to;
    to.mode = static_cast<ray::ParticleInput::Mode>(from.mode); // In the same order.
    to.a = from.value;
    to.b = from.other;
    to.together = info.kind != scene::InputInfo::Kind::Direction;
    if (from.mode == Mode::Curve) {
        constexpr int samples = 33;
        for (int i = 0; i < samples; ++i) {
            to.curve.push_back(from.at(static_cast<float>(i) / float{samples - 1}));
        }
    } else if (from.mode == Mode::Formula) {
        if (const auto steps = scene::compile_formula(from.formula, info.components())) {
            for (const scene::FormulaStep& step : steps.value()) {
                to.formula.push_back({static_cast<float>(step.op), step.number});
            }
        }
    }
    return to;
}

ray::ParticleEmitter emitter_of(const scene::ParticlesComponent& from) {
    using T = scene::ModuleType;
    static_assert(static_cast<std::size_t>(T::SetValue) - static_cast<std::size_t>(T::Initialize) +
                      1 ==
                  ray::particle_op_count);
    ray::ParticleEmitter to;
    to.duration = from.number(T::EmitterState, 0, 2.0F);
    to.delay = from.number(T::EmitterState, 1);
    for (const scene::ParticleModule& module : from.modules) {
        if (!module.enabled) {
            continue;
        }
        const auto setting = [&module](std::size_t i) { return module.inputs[i].value.x; };
        switch (module.type) {
        case T::EmitterState:
            to.repeat = module.choice == 0;
            break;
        case T::SpawnRate:
            to.rate = setting(0);
            break;
        case T::SpawnBurst:
            to.bursts.push_back({static_cast<std::uint32_t>(setting(0)), setting(1)});
            break;
        case T::SpawnFromOther:
            to.source = ray::ParticleSource{0, module.choice == 1, setting(0), setting(1)};
            break;
        case T::Sprite:
            to.sprite = ray::ParticleSprite{static_cast<ray::ParticleLook>(module.choice),
                                            setting(0),
                                            setting(1),
                                            setting(2),
                                            {},
                                            static_cast<std::uint32_t>(setting(3)),
                                            static_cast<std::uint32_t>(setting(4))};
            break;
        case T::Trail:
            to.trail = ray::ParticleTrail{setting(0), setting(1), setting(2), setting(3)};
            break;
        default: {
            ray::ParticleOperation& operation = to.operations.emplace_back();
            operation.op = static_cast<ray::ParticleOp>(static_cast<std::size_t>(module.type) -
                                                        static_cast<std::size_t>(T::Initialize));
            operation.choice = module.choice;
            const auto inputs = scene::info_of(module.type).inputs;
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                operation.inputs.at(i) = input_of(module.inputs[i], inputs[i]);
            }
            break;
        }
        }
    }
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

SceneRenderer::Picture SceneRenderer::collect(const scene::Scene& whole, float seconds,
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
    struct EmitterPlace {
        std::uint32_t instance; // Of an effect file, or 0.
        scene::Entity parent;
        std::string name;
        std::string source;
    };
    std::vector<EmitterPlace> emitter_places; // One for each of particles_.
    ray::Surface plain;                       // For weights as colours.
    plain.roughness = 0.9F;
    const auto add = [&](const auto& self, const scene::Scene& scene, const Mat4& above,
                         std::uint32_t instance, int depth) -> void {
        scene.visit([&](scene::Entity entity, const Mat4& inner) {
            const Mat4 world = depth == 0 ? inner : above * inner;
            const scene::Components& components = scene.components(entity);
            constexpr int deepest = 4; // An effect could contain itself.
            if (components.effect && depth < deepest) {
                if (const scene::Scene* effect = effects_.get(components.effect->effect)) {
                    // Each one looks different. Never 0, which means that it is no effect.
                    const auto own = static_cast<std::uint32_t>(scene.id(entity).low) | 1U;
                    self(self, *effect, world, instance * 31U + own, depth + 1);
                }
            }
            if (const auto& shape = components.shape) {
                ray::Surface surface;
                surface.metallic = shape->metallic;
                surface.roughness = shape->roughness;
                surface.emission = shape->colour * shape->glow;
                const Bent* bent = bent_for(scene, entity, nullptr);
                const auto mesh =
                    bent != nullptr ? std::optional(bent->meshes[0]) : mesh_for(*shape);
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
                const scene::ParticleModule* sprite =
                    components.particles->find(scene::ModuleType::Sprite);
                if (sprite != nullptr && sprite->picture) {
                    const PictureCache::Picture* found = pictures_.get(*sprite->picture);
                    emitter.sprite->picture =
                        found != nullptr ? found->texture : ray::TextureHandle{};
                }
                emitter.transform = world;
                emitter.time = effect_seconds;
                emitter.seed = static_cast<std::uint32_t>(scene.id(entity).low) ^ instance;
                const scene::ParticleModule* other =
                    components.particles->find(scene::ModuleType::SpawnFromOther);
                emitter_places.push_back({instance, scene.parent(entity), scene.name(entity),
                                          other != nullptr ? other->source : std::string()});
            }
            if (components.water) {
                ray::Water& water =
                    waters_.emplace_back(water_of(*components.water, world, effect_seconds));
                const auto moved =
                    std::ranges::find(ripples, scene.id(entity), &scene::Ripples::water);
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
    };
    add(add, whole, {}, 0, 0);
    for (std::size_t i = 0; i < particles_.size(); ++i) {
        if (!particles_[i].source) {
            continue;
        }
        const EmitterPlace& own = emitter_places[i];
        // Without the other one, nothing begins.
        particles_[i].source->emitter = static_cast<std::uint32_t>(particles_.size());
        for (std::size_t k = 0; k < particles_.size(); ++k) {
            const EmitterPlace& other = emitter_places[k];
            if (k != i && other.instance == own.instance && other.parent == own.parent &&
                other.name == own.source) {
                particles_[i].source->emitter = static_cast<std::uint32_t>(k);
                break;
            }
        }
    }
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
