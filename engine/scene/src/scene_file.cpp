// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene/scene_file.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/scene/effects.hpp"
#include "nexforge/scene/water.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <initializer_list>
#include <type_traits>

namespace nf::scene {
namespace {

using Json = nlohmann::json;

constexpr std::string_view format_name = "nexforge-scene";
constexpr std::uintmax_t max_file_size = 512ULL * 1024 * 1024;

struct ShapeName {
    Shape shape;
    std::string_view name;
};
constexpr std::array shape_names{ShapeName{Shape::Cube, "cube"}, ShapeName{Shape::Sphere, "sphere"},
                                 ShapeName{Shape::Plane, "plane"},
                                 ShapeName{Shape::Custom, "mesh"}};
struct LightName {
    LightComponent::Type type;
    std::string_view name;
};
constexpr std::array light_names{LightName{LightComponent::Type::Directional, "directional"},
                                 LightName{LightComponent::Type::Point, "point"},
                                 LightName{LightComponent::Type::Moon, "moon"}};
struct BodyName {
    BodyComponent::Type type;
    std::string_view name;
};
constexpr std::array body_names{BodyName{BodyComponent::Type::Fixed, "fixed"},
                                BodyName{BodyComponent::Type::Moving, "moving"}};
struct LookName {
    SimpleParticles::Look look;
    std::string_view name;
};
constexpr std::array look_names{LookName{SimpleParticles::Look::Glow, "glow"},
                                LookName{SimpleParticles::Look::Smoke, "smoke"},
                                LookName{SimpleParticles::Look::Flame, "flame"},
                                LookName{SimpleParticles::Look::Spark, "spark"},
                                LookName{SimpleParticles::Look::Drop, "drop"},
                                LookName{SimpleParticles::Look::Picture, "picture"}};
struct EasingName {
    Easing easing;
    std::string_view name;
};
constexpr std::array easing_names{EasingName{Easing::Smooth, "smooth"},
                                  EasingName{Easing::Linear, "linear"},
                                  EasingName{Easing::Hold, "hold"}};

// --- Writing. Done by hand, because each vector should stay on one line, which
// --- keeps files short and makes changes easy to compare and merge.

/// The shortest text that reads back as the same number.
std::string text_of(float number) {
    // JSON readers treat "-0" as the whole number 0, so do not write it.
    return number == 0.0F ? "0" : std::format("{}", number);
}
std::string text_of(Vec3 v) {
    return std::format("[{}, {}, {}]", text_of(v.x), text_of(v.y), text_of(v.z));
}
std::string text_of(Quat q) {
    return std::format("[{}, {}, {}, {}]", text_of(q.x), text_of(q.y), text_of(q.z), text_of(q.w));
}

template <typename T>
std::string text_of(const char* channel, const std::vector<Key<T>>& keys) {
    std::string text = std::format("\n        \"{}\": [", channel);
    bool first = true;
    for (const Key<T>& key : keys) {
        const auto easing = std::ranges::find(easing_names, key.easing, &EasingName::easing);
        text += std::format("{}\n          {{ \"time\": {}, \"value\": {}, \"easing\": \"{}\" }}",
                            first ? "" : ",", text_of(key.time), text_of(key.value), easing->name);
        first = false;
    }
    return text + "\n        ]";
}

std::string text_of(const AnimationComponent& animation) {
    std::vector<std::string> channels;
    if (!animation.position.empty()) {
        channels.push_back(text_of("position", animation.position));
    }
    if (!animation.rotation.empty()) {
        channels.push_back(text_of("rotation", animation.rotation));
    }
    if (!animation.scale.empty()) {
        channels.push_back(text_of("scale", animation.scale));
    }
    std::string text;
    for (const std::string& channel : channels) {
        text += (text.empty() ? "" : ",") + channel;
    }
    return "{" + text + "\n      }";
}

/// Points and faces in rows, so that a file with a mesh does not have endless lines, and small
/// changes stay small in Git.
std::string text_of(const geometry::PolyMesh& mesh) {
    constexpr std::size_t in_a_row = 6;
    std::string text = "{\n        \"points\": [";
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        text += i % in_a_row == 0 ? (i == 0 ? "\n          " : ",\n          ") : ", ";
        text += text_of(mesh.points[i]);
    }
    text += "\n        ],\n        \"faces\": [";
    for (std::size_t i = 0; i < mesh.faces.size(); ++i) {
        text += i % in_a_row == 0 ? (i == 0 ? "\n          " : ",\n          ") : ", ";
        text += "[";
        for (std::size_t k = 0; k < mesh.faces[i].size(); ++k) {
            text += std::format("{}{}", k == 0 ? "" : ", ", mesh.faces[i][k]);
        }
        text += "]";
    }
    return text + "\n        ]\n      }";
}

/// The name of a choice in files: "When it dies" is "when_it_dies".
std::string key_of(std::string_view choice) {
    std::string key(choice);
    std::ranges::transform(key, key.begin(), [](char c) {
        return c == ' ' ? '_' : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return key;
}

std::string text_of(const ModuleValue& value, std::size_t components) {
    const auto one = [components](Vec3 v) { return components == 1 ? text_of(v.x) : text_of(v); };
    switch (value.mode) {
    case ModuleValue::Mode::Constant:
        return one(value.value);
    case ModuleValue::Mode::Random:
        return std::format("{{ \"random\": [{}, {}] }}", one(value.value), one(value.other));
    case ModuleValue::Mode::Curve: {
        std::string text = "{ \"curve\": [";
        for (const CurveKey& key : value.curve) {
            text += std::format("{}[{}, {}]", &key == value.curve.data() ? "" : ", ",
                                text_of(key.time), one(key.value));
        }
        return text + std::format("], \"smooth\": {} }}", value.smooth);
    }
    case ModuleValue::Mode::Formula:
        return std::format("{{ \"formula\": {} }}", Json(value.formula).dump());
    }
    return "0";
}

std::string text_of(const ParticlesComponent& particles) {
    std::string text =
        std::format("{{\n        \"enabled\": {},\n        \"modules\": [", particles.enabled);
    for (const ParticleModule& module : particles.modules) {
        const ModuleInfo& info = info_of(module.type);
        text += std::format("{}\n          {{ \"type\": \"{}\"",
                            &module == particles.modules.data() ? "" : ",", info.key);
        if (!module.enabled) {
            text += ", \"enabled\": false";
        }
        if (!info.choices.empty()) {
            text += std::format(", \"choice\": \"{}\"", key_of(info.choices[module.choice]));
        }
        if (module.picture) {
            text += std::format(", \"picture\": \"{}\"", module.picture->to_string());
        }
        if (!module.source.empty()) {
            text += std::format(", \"source\": {}", Json(module.source).dump());
        }
        for (std::size_t i = 0; i < info.inputs.size(); ++i) {
            text += std::format(",\n            \"{}\": {}", info.inputs[i].key,
                                text_of(module.inputs[i], info.inputs[i].components()));
        }
        text += " }";
    }
    return text + "\n        ]\n      }";
}

/// Bones with where they are at rest, and for each point pairs of a bone and its weight.
std::string text_of(const SkinComponent& skin) {
    std::string text = std::format("{{\n        \"bend\": {},\n        \"bones\": [", skin.bend);
    for (std::size_t i = 0; i < skin.bones.size(); ++i) {
        text += std::format("{}\n          {{ \"id\": \"{}\", \"rest\": [", i == 0 ? "" : ",",
                            skin.bones[i].bone.to_string());
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                text += std::format("{}{}", row + column == 0 ? "" : ", ",
                                    text_of(skin.bones[i].rest.at(row, column)));
            }
        }
        text += "] }";
    }
    text += skin.bones.empty() ? "]" : "\n        ]";
    if (skin.weights) {
        constexpr std::size_t in_a_row = 8;
        text += ",\n        \"weights\": [";
        for (std::size_t i = 0; i < skin.weights->size(); ++i) {
            text += i % in_a_row == 0 ? (i == 0 ? "\n          " : ",\n          ") : ", ";
            text += "[";
            const geometry::PointWeights& point = (*skin.weights)[i];
            bool first = true;
            for (std::size_t k = 0; k < geometry::bones_per_point; ++k) {
                if (point.weights.at(k) > 0.0F) {
                    text += std::format("{}{}, {}", first ? "" : ", ", point.bones.at(k),
                                        text_of(point.weights.at(k)));
                    first = false;
                }
            }
            text += "]";
        }
        text += "\n        ]";
    }
    return text + "\n      }";
}

std::string_view name_of(Shape shape) {
    for (const ShapeName& entry : shape_names) {
        if (entry.shape == shape) {
            return entry.name;
        }
    }
    panic("this shape has no name in scene files");
}

// --- Reading. `where` is a path such as "entities[3].scale" for messages.

Error problem(const std::string& where, std::string_view what) {
    return make_error(ErrorCode::InvalidArgument, "{}: {}", where, what);
}

/// Unknown fields are errors: ignoring them would lose them on the next save.
Status check_fields(const Json& object, const std::string& where,
                    std::initializer_list<std::string_view> known) {
    if (!object.is_object()) {
        return problem(where, "should be an object");
    }
    for (const auto& [key, value] : object.items()) {
        if (std::ranges::find(known, std::string_view(key)) == known.end()) {
            return problem(where, std::format("has an unknown field \"{}\"", key));
        }
    }
    return {};
}

/// Reads `count` numbers into `out`. A missing field leaves the defaults.
Status read_numbers(const Json& object, const char* field, const std::string& where,
                    std::initializer_list<float*> out) {
    const auto found = object.find(field);
    if (found == object.end()) {
        return {};
    }
    const std::string place = where + "." + field;
    if (!found->is_array() || found->size() != out.size()) {
        return problem(place, std::format("should be a list of {} numbers", out.size()));
    }
    std::size_t i = 0;
    for (float* number : out) {
        const Json& element = (*found)[i++];
        // Also catches numbers that fit a double but not a float.
        if (!element.is_number() ||
            !std::isfinite(*number = static_cast<float>(element.get<double>()))) {
            return problem(place, std::format("should be a list of {} numbers", out.size()));
        }
    }
    return {};
}

/// The same for a single number.
Status read_number(const Json& object, const char* field, const std::string& where, float& out) {
    const auto found = object.find(field);
    if (found != object.end() &&
        (!found->is_number() || !std::isfinite(out = static_cast<float>(found->get<double>())))) {
        return problem(where + "." + field, "should be a number");
    }
    return {};
}

/// The same for true or false.
Status read_flag(const Json& object, const char* field, const std::string& where, bool& out) {
    const auto found = object.find(field);
    if (found == object.end()) {
        return {};
    }
    if (!found->is_boolean()) {
        return problem(where + "." + field, "should be true or false");
    }
    out = found->get<bool>();
    return {};
}

template <typename Id>
Result<Id> read_id(const Json& object, const char* field, const std::string& where) {
    const auto found = object.find(field);
    if (found != object.end() && found->is_string()) {
        if (const auto id = Id::parse(found->get_ref<const std::string&>())) {
            return *id;
        }
    }
    return problem(where + "." + field, "should be an ID of 32 hexadecimal digits");
}

Status read_material(const Json& object, const std::string& where, std::optional<AssetId>& out) {
    if (object.contains("material")) {
        const auto id = read_id<AssetId>(object, "material", where);
        if (!id) {
            return id.error();
        }
        out = id.value();
    }
    return {};
}

/// Finds the entry of a table with `name` whose field is the object's "type".
template <typename Table>
const typename Table::value_type* find_type(const Json& object, const Table& table) {
    const auto type = object.find("type");
    if (type == object.end() || !type->is_string()) {
        return nullptr;
    }
    const auto found = std::ranges::find_if(table, [&](const auto& entry) {
        return type->get_ref<const std::string&>() == entry.name;
    });
    return found == table.end() ? nullptr : &*found;
}

template <typename T>
Status read_keys(const Json& animation, const char* channel, const std::string& where,
                 std::vector<Key<T>>& out) {
    const auto found = animation.find(channel);
    if (found == animation.end()) {
        return {};
    }
    const std::string place = where + "." + channel;
    if (!found->is_array()) {
        return problem(place, "should be a list of keys");
    }
    for (const Json& item : *found) {
        const std::string at = std::format("{}[{}]", place, out.size());
        NF_RETURN_IF_ERROR(check_fields(item, at, {"time", "value", "easing"}));
        if (!item.contains("time") || !item.contains("value")) {
            return problem(at, "should have a \"time\" and a \"value\"");
        }
        Key<T>& key = out.emplace_back();
        NF_RETURN_IF_ERROR(read_number(item, "time", at, key.time));
        if constexpr (std::is_same_v<T, Quat>) {
            NF_RETURN_IF_ERROR(read_numbers(
                item, "value", at, {&key.value.x, &key.value.y, &key.value.z, &key.value.w}));
        } else {
            NF_RETURN_IF_ERROR(
                read_numbers(item, "value", at, {&key.value.x, &key.value.y, &key.value.z}));
        }
        if (const auto easing = item.find("easing"); easing != item.end()) {
            const auto known = std::ranges::find_if(easing_names, [&](const EasingName& entry) {
                return easing->is_string() &&
                       easing->template get_ref<const std::string&>() == entry.name;
            });
            if (known == easing_names.end()) {
                return problem(at + ".easing", R"(should be "smooth", "linear" or "hold")");
            }
            key.easing = known->easing;
        }
    }
    return {};
}

/// The parts of the sky.
Status read_environment(const Json& object, const std::string& where, Components& out) {
    if (const auto found = object.find("sky"); found != object.end()) {
        const std::string place = where + ".sky";
        NF_RETURN_IF_ERROR(check_fields(*found, place, {"brightness", "stars"}));
        SkyComponent& sky = out.sky.emplace();
        NF_RETURN_IF_ERROR(read_number(*found, "brightness", place, sky.brightness));
        NF_RETURN_IF_ERROR(read_number(*found, "stars", place, sky.stars));
    }
    if (const auto found = object.find("clouds"); found != object.end()) {
        const std::string place = where + ".clouds";
        NF_RETURN_IF_ERROR(check_fields(
            *found, place,
            {"coverage", "density", "height", "thickness", "wind", "wind_direction", "shadows"}));
        CloudsComponent& clouds = out.clouds.emplace();
        NF_RETURN_IF_ERROR(read_number(*found, "coverage", place, clouds.coverage));
        NF_RETURN_IF_ERROR(read_number(*found, "density", place, clouds.density));
        NF_RETURN_IF_ERROR(read_number(*found, "height", place, clouds.height));
        NF_RETURN_IF_ERROR(read_number(*found, "thickness", place, clouds.thickness));
        NF_RETURN_IF_ERROR(read_number(*found, "wind", place, clouds.wind));
        NF_RETURN_IF_ERROR(read_number(*found, "wind_direction", place, clouds.wind_direction));
        NF_RETURN_IF_ERROR(read_number(*found, "shadows", place, clouds.shadows));
    }
    if (const auto found = object.find("fog"); found != object.end()) {
        const std::string place = where + ".fog";
        NF_RETURN_IF_ERROR(check_fields(*found, place, {"colour", "density", "height"}));
        FogComponent& fog = out.fog.emplace();
        NF_RETURN_IF_ERROR(
            read_numbers(*found, "colour", place, {&fog.colour.x, &fog.colour.y, &fog.colour.z}));
        NF_RETURN_IF_ERROR(read_number(*found, "density", place, fog.density));
        NF_RETURN_IF_ERROR(read_number(*found, "height", place, fog.height));
    }
    return {};
}

Status read_vector(const Json& value, const std::string& where, std::size_t components, Vec3& out) {
    if (components == 1 ? !value.is_number()
                        : !value.is_array() || value.size() != 3 || !value[0].is_number() ||
                              !value[1].is_number() || !value[2].is_number()) {
        return problem(where, components == 1 ? "should be a number" : "should be 3 numbers");
    }
    const auto one = [](const Json& number) { return static_cast<float>(number.get<double>()); };
    out = components == 1 ? Vec3{one(value), one(value), one(value)}
                          : Vec3{one(value[0]), one(value[1]), one(value[2])};
    return {};
}

Status read_value(const Json& json, const std::string& where, std::size_t components,
                  ModuleValue& out) {
    using Mode = ModuleValue::Mode;
    if (!json.is_object()) {
        out.mode = Mode::Constant;
        NF_RETURN_IF_ERROR(read_vector(json, where, components, out.value));
        out.other = out.value;
        return {};
    }
    NF_RETURN_IF_ERROR(check_fields(json, where, {"random", "curve", "smooth", "formula"}));
    if (const auto random = json.find("random"); random != json.end()) {
        if (!random->is_array() || random->size() != 2) {
            return problem(where + ".random", "should be two values");
        }
        out.mode = Mode::Random;
        NF_RETURN_IF_ERROR(read_vector((*random)[0], where + ".random", components, out.value));
        return read_vector((*random)[1], where + ".random", components, out.other);
    }
    if (const auto curve = json.find("curve"); curve != json.end()) {
        if (!curve->is_array() || curve->empty() || curve->size() > max_curve_keys) {
            return problem(where + ".curve", "should be a list of 1 to 32 points");
        }
        out.mode = Mode::Curve;
        for (const Json& point : *curve) {
            CurveKey& key = out.curve.emplace_back();
            if (!point.is_array() || point.size() != 2 || !point[0].is_number()) {
                return problem(where + ".curve", "should have points of a time and a value");
            }
            key.time = static_cast<float>(point[0].get<double>());
            NF_RETURN_IF_ERROR(read_vector(point[1], where + ".curve", components, key.value));
        }
        out.value = out.other = out.curve.front().value;
        return read_flag(json, "smooth", where, out.smooth);
    }
    const auto formula = json.find("formula");
    if (formula == json.end() || !formula->is_string()) {
        return problem(where, "should have \"random\", \"curve\" or \"formula\"");
    }
    out.mode = Mode::Formula;
    out.formula = formula->get<std::string>();
    return {};
}

Status read_modules(const Json& object, const std::string& where, ParticlesComponent& out) {
    NF_RETURN_IF_ERROR(check_fields(object, where, {"enabled", "modules"}));
    NF_RETURN_IF_ERROR(read_flag(object, "enabled", where, out.enabled));
    const Json& list = object["modules"];
    if (!list.is_array() || list.size() > max_modules) {
        return problem(where + ".modules", "should be a list of modules");
    }
    out.modules.clear();
    for (const Json& json : list) {
        const std::string place = std::format("{}.modules[{}]", where, out.modules.size());
        const auto type = json.is_object() ? json.find("type") : json.end();
        const auto info = std::ranges::find_if(module_catalogue(), [&](const ModuleInfo& known) {
            return json.is_object() && type != json.end() && type->is_string() &&
                   type->get_ref<const std::string&>() == known.key;
        });
        if (info == module_catalogue().end()) {
            return problem(place + ".type", "is not a module that this version knows");
        }
        ParticleModule module = make_module(info->type);
        for (const auto& [key, value] : json.items()) {
            const std::string at = place + "." + key;
            if (key == "type") {
                continue;
            }
            if (key == "enabled") {
                NF_RETURN_IF_ERROR(read_flag(json, "enabled", place, module.enabled));
            } else if (key == "choice" && !info->choices.empty()) {
                const auto choice = std::ranges::find_if(info->choices, [&](const char* name) {
                    return value.is_string() && value.get_ref<const std::string&>() == key_of(name);
                });
                if (choice == info->choices.end()) {
                    return problem(at, "is not one of the choices");
                }
                module.choice = static_cast<std::uint8_t>(choice - info->choices.begin());
            } else if (key == "picture" && info->type == ModuleType::Sprite) {
                const auto id = read_id<AssetId>(json, "picture", place);
                if (!id) {
                    return id.error();
                }
                module.picture = id.value();
            } else if (key == "source" && info->type == ModuleType::SpawnFromOther) {
                if (!value.is_string()) {
                    return problem(at, "should be a name");
                }
                module.source = value.get<std::string>();
            } else {
                const auto input = std::ranges::find_if(
                    info->inputs, [&](const InputInfo& known) { return key == known.key; });
                if (input == info->inputs.end()) {
                    return problem(place, std::format("has an unknown field \"{}\"", key));
                }
                ModuleValue& target =
                    module.inputs[static_cast<std::size_t>(input - info->inputs.begin())];
                target = {};
                NF_RETURN_IF_ERROR(read_value(value, at, input->components(), target));
            }
        }
        out.modules.push_back(std::move(module));
    }
    return {};
}

Status read_particles(const Json& object, const std::string& where, Components& out) {
    const auto found = object.find("particles");
    if (found == object.end()) {
        return {};
    }
    const std::string place = where + ".particles";
    if (!found->is_object()) {
        return problem(place, "should be an object");
    }
    if (found->contains("modules")) {
        return read_modules(*found, place, out.particles.emplace());
    }
    // Up to format 12.
    for (const auto& [key, value] : found->items()) {
        const std::string_view name = key;
        if (name != "type" && name != "repeat" && name != "ground" && name != "area" &&
            name != "enabled" && name != "picture" &&
            std::ranges::find(particle_numbers(), name, &ParticleNumber::name) ==
                particle_numbers().end() &&
            std::ranges::find(particle_colours(), name, &ParticleColour::name) ==
                particle_colours().end()) {
            return problem(place, std::format("has an unknown field \"{}\"", key));
        }
    }
    const LookName* look = find_type(*found, look_names);
    if (look == nullptr) {
        return problem(place + ".type",
                       R"(should be "glow", "smoke", "flame", "spark", "drop" or "picture")");
    }
    SimpleParticles particles;
    bool enabled = true;
    particles.look = look->look;
    if (found->contains("picture")) {
        const auto id = read_id<AssetId>(*found, "picture", place);
        if (!id) {
            return id.error();
        }
        particles.picture = id.value();
    }
    NF_RETURN_IF_ERROR(read_flag(*found, "enabled", place, enabled));
    NF_RETURN_IF_ERROR(read_flag(*found, "repeat", place, particles.repeat));
    NF_RETURN_IF_ERROR(read_flag(*found, "ground", place, particles.ground));
    NF_RETURN_IF_ERROR(read_numbers(*found, "area", place,
                                    {&particles.area.x, &particles.area.y, &particles.area.z}));
    for (const ParticleColour& colour : particle_colours()) {
        Vec3& value = particles.*colour.value;
        NF_RETURN_IF_ERROR(
            read_numbers(*found, colour.name, place, {&value.x, &value.y, &value.z}));
    }
    for (const ParticleNumber& number : particle_numbers()) {
        NF_RETURN_IF_ERROR(read_number(*found, number.name, place, particles.*number.value));
        if (!(particles.*number.value >= number.low && particles.*number.value <= number.high)) {
            return problem(place + "." + number.name,
                           std::format("has to be from {} to {}", number.low, number.high));
        }
    }
    out.particles.emplace(modules_from(particles)).enabled = enabled;
    return {};
}

Status read_water(const Json& object, const std::string& where, Components& out) {
    const auto found = object.find("water");
    if (found == object.end()) {
        return {};
    }
    const std::string place = where + ".water";
    if (!found->is_object()) {
        return problem(place, "should be an object");
    }
    for (const auto& [key, value] : found->items()) {
        const std::string_view name = key;
        if (name != "endless" && name != "ripples" && name != "colour" &&
            std::ranges::find(water_numbers(), name, &WaterNumber::name) == water_numbers().end()) {
            return problem(place, std::format("has an unknown field \"{}\"", key));
        }
    }
    WaterComponent& water = out.water.emplace();
    NF_RETURN_IF_ERROR(read_flag(*found, "endless", place, water.endless));
    NF_RETURN_IF_ERROR(read_flag(*found, "ripples", place, water.ripples));
    NF_RETURN_IF_ERROR(
        read_numbers(*found, "colour", place, {&water.colour.x, &water.colour.y, &water.colour.z}));
    for (const WaterNumber& number : water_numbers()) {
        NF_RETURN_IF_ERROR(read_number(*found, number.name, place, water.*number.value));
    }
    return {};
}

Result<geometry::PolyMesh> read_mesh(const Json& object, const std::string& where) {
    NF_RETURN_IF_ERROR(check_fields(object, where, {"points", "faces"}));
    geometry::PolyMesh mesh;
    const auto points = object.find("points");
    const auto faces = object.find("faces");
    if (points == object.end() || !points->is_array() || faces == object.end() ||
        !faces->is_array()) {
        return problem(where, "should have lists of \"points\" and \"faces\"");
    }
    if (points->size() > geometry::max_mesh_points) {
        return problem(where + ".points", "are too many");
    }
    mesh.points.reserve(points->size());
    for (const Json& point : *points) {
        Vec3& p = mesh.points.emplace_back();
        std::size_t i = 0;
        for (float* number : {&p.x, &p.y, &p.z}) {
            if (!point.is_array() || point.size() != 3 || !point[i].is_number()) {
                return problem(std::format("{}.points[{}]", where, mesh.points.size() - 1),
                               "should be a list of 3 numbers");
            }
            *number = static_cast<float>(point[i++].get<double>());
        }
    }
    mesh.faces.reserve(faces->size());
    for (const Json& face : *faces) {
        auto& corners = mesh.faces.emplace_back();
        bool fine = face.is_array();
        for (std::size_t i = 0; fine && i < face.size(); ++i) {
            fine =
                face[i].is_number_unsigned() && face[i].get<std::uint64_t>() < mesh.points.size();
            if (fine) {
                corners.push_back(face[i].get<std::uint32_t>());
            }
        }
        if (!fine) {
            return problem(std::format("{}.faces[{}]", where, mesh.faces.size() - 1),
                           "should be a list of numbers of points");
        }
    }
    return mesh;
}

Result<geometry::PointWeights> read_weights(const Json& list, const std::string& where) {
    geometry::PointWeights point;
    bool fine =
        list.is_array() && list.size() % 2 == 0 && list.size() <= 2 * geometry::bones_per_point;
    for (std::size_t k = 0; fine && 2 * k < list.size(); ++k) {
        const Json& bone = list[2 * k];
        const Json& weight = list[2 * k + 1];
        fine = bone.is_number_unsigned() && bone.get<std::uint64_t>() < geometry::max_bones &&
               weight.is_number();
        if (fine) {
            point.bones.at(k) = bone.get<std::uint16_t>();
            point.weights.at(k) = static_cast<float>(weight.get<double>());
        }
    }
    if (!fine) {
        return problem(where, "should be a list of up to four bones, each with its weight");
    }
    return point;
}

Status read_skeleton(const Json& object, const std::string& where, Components& out) {
    if (const auto found = object.find("bone"); found != object.end()) {
        NF_RETURN_IF_ERROR(check_fields(*found, where + ".bone", {"length"}));
        out.bone.emplace();
        NF_RETURN_IF_ERROR(read_number(*found, "length", where + ".bone", out.bone->length));
    }
    const auto found = object.find("skin");
    if (found == object.end()) {
        return {};
    }
    const std::string place = where + ".skin";
    NF_RETURN_IF_ERROR(check_fields(*found, place, {"bend", "bones", "weights"}));
    SkinComponent& skin = out.skin.emplace();
    NF_RETURN_IF_ERROR(read_flag(*found, "bend", place, skin.bend));
    const auto bones = found->find("bones");
    if (bones == found->end() || !bones->is_array()) {
        return problem(place + ".bones", "should be a list");
    }
    for (const Json& item : *bones) {
        const std::string at = std::format("{}.bones[{}]", place, skin.bones.size());
        NF_RETURN_IF_ERROR(check_fields(item, at, {"id", "rest"}));
        const auto id = read_id<EntityId>(item, "id", at);
        if (!id) {
            return id.error();
        }
        if (!item.contains("rest")) {
            return problem(at, "should have a \"rest\"");
        }
        Mat4 rest;
        NF_RETURN_IF_ERROR(
            read_numbers(item, "rest", at,
                         {&rest.at(0, 0), &rest.at(0, 1), &rest.at(0, 2), &rest.at(0, 3),
                          &rest.at(1, 0), &rest.at(1, 1), &rest.at(1, 2), &rest.at(1, 3),
                          &rest.at(2, 0), &rest.at(2, 1), &rest.at(2, 2), &rest.at(2, 3)}));
        skin.bones.push_back({id.value(), rest});
    }
    if (const auto weights = found->find("weights"); weights != found->end()) {
        if (!weights->is_array()) {
            return problem(place + ".weights", "should be a list");
        }
        std::vector<geometry::PointWeights> points;
        points.reserve(weights->size());
        for (const Json& item : *weights) {
            const auto point =
                read_weights(item, std::format("{}.weights[{}]", place, points.size()));
            if (!point) {
                return point.error();
            }
            points.push_back(point.value());
        }
        skin.weights = WeightsRef(std::move(points));
    }
    return {};
}

Status read_components(const Json& object, const std::string& where, Components& out) {
    if (const auto found = object.find("shape"); found != object.end()) {
        const std::string place = where + ".shape";
        NF_RETURN_IF_ERROR(check_fields(*found, place,
                                        {"type", "colour", "metallic", "roughness", "glow",
                                         "smooth", "rounding", "mesh", "material"}));
        const ShapeName* type = find_type(*found, shape_names);
        if (type == nullptr) {
            return problem(place + ".type", R"(should be "cube", "sphere", "plane" or "mesh")");
        }
        ShapeComponent& shape = out.shape.emplace();
        shape.shape = type->shape;
        NF_RETURN_IF_ERROR(read_material(*found, place, shape.material));
        NF_RETURN_IF_ERROR(read_numbers(*found, "colour", place,
                                        {&shape.colour.x, &shape.colour.y, &shape.colour.z}));
        NF_RETURN_IF_ERROR(read_number(*found, "metallic", place, shape.metallic));
        NF_RETURN_IF_ERROR(read_number(*found, "roughness", place, shape.roughness));
        NF_RETURN_IF_ERROR(read_number(*found, "glow", place, shape.glow));
        NF_RETURN_IF_ERROR(read_flag(*found, "smooth", place, shape.smooth));
        if (const auto rounding = found->find("rounding"); rounding != found->end()) {
            if (!rounding->is_number_unsigned() ||
                rounding->get<std::uint64_t>() > static_cast<std::uint64_t>(max_rounding)) {
                return problem(place + ".rounding",
                               std::format("should be a whole number from 0 to {}", max_rounding));
            }
            shape.rounding = rounding->get<int>();
        }
        if (const auto mesh = found->find("mesh"); mesh != found->end()) {
            auto read = read_mesh(*mesh, place + ".mesh");
            if (!read) {
                return read.error();
            }
            shape.mesh = MeshRef(std::move(read).value());
        }
    }
    if (const auto found = object.find("light"); found != object.end()) {
        const std::string place = where + ".light";
        NF_RETURN_IF_ERROR(check_fields(*found, place, {"type", "colour", "strength", "shadows"}));
        const LightName* type = find_type(*found, light_names);
        if (type == nullptr) {
            return problem(place + ".type", R"(should be "directional", "point" or "moon")");
        }
        LightComponent& light = out.light.emplace();
        light.type = type->type;
        NF_RETURN_IF_ERROR(read_numbers(*found, "colour", place,
                                        {&light.colour.x, &light.colour.y, &light.colour.z}));
        NF_RETURN_IF_ERROR(read_number(*found, "strength", place, light.strength));
        NF_RETURN_IF_ERROR(read_flag(*found, "shadows", place, light.shadows));
    }
    if (object.contains("model")) {
        const auto id = read_id<AssetId>(object, "model", where);
        if (!id) {
            return id.error();
        }
        out.model = ModelComponent{id.value()};
        NF_RETURN_IF_ERROR(read_material(object, where, out.model->material));
    } else if (object.contains("material")) {
        return problem(where + ".material", "needs a model. Shapes have one of their own");
    }
    if (const auto found = object.find("body"); found != object.end()) {
        const std::string place = where + ".body";
        NF_RETURN_IF_ERROR(check_fields(*found, place, {"type", "mass", "friction", "bounce"}));
        const BodyName* type = find_type(*found, body_names);
        if (type == nullptr) {
            return problem(place + ".type", R"(should be "fixed" or "moving")");
        }
        BodyComponent& body = out.body.emplace();
        body.type = type->type;
        NF_RETURN_IF_ERROR(read_number(*found, "mass", place, body.mass));
        NF_RETURN_IF_ERROR(read_number(*found, "friction", place, body.friction));
        NF_RETURN_IF_ERROR(read_number(*found, "bounce", place, body.bounce));
    }
    if (const auto found = object.find("animation"); found != object.end()) {
        const std::string place = where + ".animation";
        NF_RETURN_IF_ERROR(check_fields(*found, place, {"position", "rotation", "scale"}));
        AnimationComponent animation;
        NF_RETURN_IF_ERROR(read_keys(*found, "position", place, animation.position));
        NF_RETURN_IF_ERROR(read_keys(*found, "rotation", place, animation.rotation));
        NF_RETURN_IF_ERROR(read_keys(*found, "scale", place, animation.scale));
        if (!animation.empty()) {
            out.animation = std::move(animation);
        }
    }
    NF_RETURN_IF_ERROR(read_environment(object, where, out));
    NF_RETURN_IF_ERROR(read_particles(object, where, out));
    NF_RETURN_IF_ERROR(read_water(object, where, out));
    if (object.contains("effect")) {
        const auto id = read_id<AssetId>(object, "effect", where);
        if (!id) {
            return id.error();
        }
        out.effect = EffectComponent{id.value()};
    }
    NF_RETURN_IF_ERROR(read_skeleton(object, where, out));
    const Status valid = out.check();
    return valid ? valid : problem(where, valid.error().message);
}

struct EntityRecord {
    EntityId id;
    EntityId parent; // Not valid for the top level.
    std::string name;
    Transform local;
    Components components;
    std::string where;
    std::vector<std::size_t> children;
};

Result<EntityRecord> read_entity(const Json& object, std::string where) {
    NF_RETURN_IF_ERROR(
        check_fields(object, where,
                     {"id",    "name",      "parent",   "position", "rotation",  "scale", "shape",
                      "light", "model",     "material", "body",     "animation", "sky",   "clouds",
                      "fog",   "particles", "bone",     "skin",     "water",     "effect"}));
    EntityRecord record;
    const auto id = read_id<EntityId>(object, "id", where);
    if (!id) {
        return id.error();
    }
    record.id = id.value();
    if (object.contains("parent")) {
        const auto parent = read_id<EntityId>(object, "parent", where);
        if (!parent) {
            return parent.error();
        }
        record.parent = parent.value();
    }
    const auto name = object.find("name");
    if (name == object.end() || !name->is_string()) {
        return problem(where + ".name", "should be text");
    }
    record.name = name->get<std::string>();

    Transform& t = record.local;
    NF_RETURN_IF_ERROR(
        read_numbers(object, "position", where, {&t.position.x, &t.position.y, &t.position.z}));
    NF_RETURN_IF_ERROR(read_numbers(object, "rotation", where,
                                    {&t.rotation.x, &t.rotation.y, &t.rotation.z, &t.rotation.w}));
    NF_RETURN_IF_ERROR(read_numbers(object, "scale", where, {&t.scale.x, &t.scale.y, &t.scale.z}));
    if (!t.valid()) {
        return problem(where + ".rotation", "should be a quaternion of length 1");
    }

    NF_RETURN_IF_ERROR(read_components(object, where, record.components));
    record.where = std::move(where);
    return record;
}

Status check_header(const Json& root) {
    // Before the fields, since another version may have other fields.
    if (!root.is_object() || !root.contains("format") || root["format"] != Json(format_name)) {
        return make_error(ErrorCode::InvalidArgument, "This is not a NEXFORGE scene");
    }
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_integer() || *version < 1) {
        return problem("version", "should be a positive whole number");
    }
    if (*version > scene_format_version) {
        return make_error(ErrorCode::Unsupported,
                          "This scene was made with a newer version of NEXFORGE. It has format {}, "
                          "and this version reads up to {}",
                          version->dump(), scene_format_version);
    }
    NF_RETURN_IF_ERROR(check_fields(root, "scene", {"format", "version", "timeline", "entities"}));
    const auto entities = root.find("entities");
    if (entities == root.end() || !entities->is_array()) {
        return problem("entities", "should be a list");
    }
    return {};
}

Result<Scene> build_scene(std::vector<EntityRecord>& records) {
    // A parent may come after its children in the file, because merging two versions
    // can change the order.
    std::unordered_map<EntityId, std::size_t, EntityIdHash> index_of;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto [other, is_new] = index_of.emplace(records[i].id, i);
        if (!is_new) {
            return problem(records[i].where + ".id",
                           std::format("is the same as that of {}", records[other->second].where));
        }
    }
    std::vector<std::size_t> top_level;
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (!records[i].parent.valid()) {
            top_level.push_back(i);
            continue;
        }
        const auto parent = index_of.find(records[i].parent);
        if (parent == index_of.end()) {
            return problem(records[i].where + ".parent", "does not exist in this scene");
        }
        records[parent->second].children.push_back(i);
    }

    Scene scene;
    std::vector<bool> created(records.size(), false);
    std::vector<std::pair<std::size_t, Entity>> pending;
    const auto add_pending = [&pending](const std::vector<std::size_t>& items, Entity parent) {
        for (auto item = items.rbegin(); item != items.rend(); ++item) {
            pending.emplace_back(*item, parent);
        }
    };
    add_pending(top_level, {});
    while (!pending.empty()) {
        const auto [i, parent] = pending.back();
        pending.pop_back();
        EntityRecord& record = records[i];
        const auto entity = scene.create_with_id(record.id, std::move(record.name), parent);
        if (!entity) {
            return entity.error();
        }
        NF_RETURN_IF_ERROR(scene.set_local(entity.value(), record.local));
        NF_RETURN_IF_ERROR(scene.set_components(entity.value(), record.components));
        created[i] = true;
        add_pending(record.children, entity.value());
    }
    // Entities that cannot be reached from the top level are below themselves.
    for (std::size_t i = 0; i < records.size(); ++i) {
        if (!created[i]) {
            return problem(records[i].where + ".parent", "leads back to the entity itself");
        }
    }
    return scene;
}

/// Without the library's own prefix, such as "[json.exception.parse_error.101] ".
std::string clean_message(const Json::exception& exception) {
    const std::string_view message = exception.what();
    const auto prefix_end = message.find("] ");
    return std::string(prefix_end == std::string_view::npos ? message
                                                            : message.substr(prefix_end + 2));
}

} // namespace

Result<std::string> scene_to_text(const Scene& scene) {
    std::string text = std::format(
        "{{\n  \"format\": \"{}\",\n  \"version\": {},\n  \"timeline\": {{ \"length\": {}, "
        "\"loop\": {} }},\n  \"entities\": [",
        format_name, scene_format_version, text_of(scene.timeline().length), scene.timeline().loop);
    std::optional<Error> error;
    bool first = true;
    scene.visit([&](Entity entity, const Mat4&) {
        std::string name;
        try {
            name = Json(scene.name(entity)).dump(); // Quotes and escapes it.
        } catch (const Json::exception&) {
            error = make_error(ErrorCode::InvalidArgument,
                               "The name of entity {} is not valid UTF-8 text",
                               scene.id(entity).to_string());
            return;
        }
        text += first ? "\n" : ",\n";
        first = false;
        text += std::format("    {{\n      \"id\": \"{}\",\n      \"name\": {}",
                            scene.id(entity).to_string(), name);
        if (const Entity parent = scene.parent(entity); parent != Entity{}) {
            text += std::format(",\n      \"parent\": \"{}\"", scene.id(parent).to_string());
        }
        const Transform& t = scene.local(entity);
        text +=
            std::format(",\n      \"position\": {},\n      \"rotation\": {},\n      \"scale\": {}",
                        text_of(t.position), text_of(t.rotation), text_of(t.scale));
        const Components& components = scene.components(entity);
        if (const auto& shape = components.shape) {
            text +=
                std::format(",\n      \"shape\": {{ \"type\": \"{}\", \"colour\": {}, "
                            "\"metallic\": {}, \"roughness\": {}, \"glow\": {}",
                            name_of(shape->shape), text_of(shape->colour), text_of(shape->metallic),
                            text_of(shape->roughness), text_of(shape->glow));
            if (shape->material) {
                text += std::format(", \"material\": \"{}\"", shape->material->to_string());
            }
            if (shape->shape == Shape::Custom && shape->mesh) {
                text += std::format(", \"smooth\": {}, \"rounding\": {}, \"mesh\": {} }}",
                                    shape->smooth, shape->rounding, text_of(*shape->mesh));
            } else {
                text += " }";
            }
        }
        if (const auto& light = components.light) {
            const auto type = std::ranges::find(light_names, light->type, &LightName::type);
            text += std::format(",\n      \"light\": {{ \"type\": \"{}\", \"colour\": {}, "
                                "\"strength\": {}, \"shadows\": {} }}",
                                type->name, text_of(light->colour), text_of(light->strength),
                                light->shadows);
        }
        if (const auto& model = components.model) {
            text += std::format(",\n      \"model\": \"{}\"", model->model.to_string());
            if (model->material) {
                text += std::format(",\n      \"material\": \"{}\"", model->material->to_string());
            }
        }
        if (const auto& body = components.body) {
            const bool moving = body->type == BodyComponent::Type::Moving;
            text += std::format(",\n      \"body\": {{ \"type\": \"{}\", \"mass\": {}, "
                                "\"friction\": {}, \"bounce\": {} }}",
                                body_names.at(moving ? 1 : 0).name, text_of(body->mass),
                                text_of(body->friction), text_of(body->bounce));
        }
        if (const auto& sky = components.sky) {
            text += std::format(",\n      \"sky\": {{ \"brightness\": {}, \"stars\": {} }}",
                                text_of(sky->brightness), text_of(sky->stars));
        }
        if (const auto& clouds = components.clouds) {
            text += std::format(",\n      \"clouds\": {{ \"coverage\": {}, \"density\": {}, "
                                "\"height\": {}, \"thickness\": {}, \"wind\": {}, "
                                "\"wind_direction\": {}, \"shadows\": {} }}",
                                text_of(clouds->coverage), text_of(clouds->density),
                                text_of(clouds->height), text_of(clouds->thickness),
                                text_of(clouds->wind), text_of(clouds->wind_direction),
                                text_of(clouds->shadows));
        }
        if (const auto& fog = components.fog) {
            text += std::format(",\n      \"fog\": {{ \"colour\": {}, \"density\": {}, "
                                "\"height\": {} }}",
                                text_of(fog->colour), text_of(fog->density), text_of(fog->height));
        }
        if (const auto& particles = components.particles) {
            text += ",\n      \"particles\": " + text_of(*particles);
        }
        if (const auto& effect = components.effect) {
            text += std::format(",\n      \"effect\": \"{}\"", effect->effect.to_string());
        }
        if (const auto& water = components.water) {
            text += std::format(",\n      \"water\": {{ \"endless\": {}, \"ripples\": {}, "
                                "\"colour\": {}",
                                water->endless, water->ripples, text_of(water->colour));
            for (const WaterNumber& number : water_numbers()) {
                text += std::format(", \"{}\": {}", number.name, text_of((*water).*number.value));
            }
            text += " }";
        }
        if (const auto& bone = components.bone) {
            text += std::format(",\n      \"bone\": {{ \"length\": {} }}", text_of(bone->length));
        }
        if (const auto& skin = components.skin) {
            text += ",\n      \"skin\": " + text_of(*skin);
        }
        if (const auto& animation = components.animation; animation && !animation->empty()) {
            text += ",\n      \"animation\": " + text_of(*animation);
        }
        text += "\n    }";
    });
    if (error) {
        return *error;
    }
    text += first ? "]\n}\n" : "\n  ]\n}\n";
    return text;
}

Result<Scene> scene_from_text(std::string_view text) {
    Json root;
    // The library reports errors with exceptions. They must not leave this function.
    try {
        root = Json::parse(text);
    } catch (const Json::exception& exception) {
        return make_error(ErrorCode::InvalidArgument, "The scene file is damaged: {}",
                          clean_message(exception));
    }
    NF_RETURN_IF_ERROR(check_header(root));

    std::vector<EntityRecord> records;
    const Json& entities = root["entities"];
    records.reserve(entities.size());
    for (const Json& object : entities) {
        auto record = read_entity(object, std::format("entities[{}]", records.size()));
        if (!record) {
            return record.error();
        }
        records.push_back(std::move(record).value());
    }
    auto scene = build_scene(records);
    if (scene && root.contains("timeline")) {
        const Json& object = root["timeline"];
        NF_RETURN_IF_ERROR(check_fields(object, "timeline", {"length", "loop"}));
        Timeline timeline;
        NF_RETURN_IF_ERROR(read_number(object, "length", "timeline", timeline.length));
        if (const auto loop = object.find("loop"); loop != object.end()) {
            if (!loop->is_boolean()) {
                return problem("timeline.loop", "should be true or false");
            }
            timeline.loop = loop->get<bool>();
        }
        if (const auto set = scene.value().set_timeline(timeline); !set) {
            return problem("timeline.length", set.error().message);
        }
    }
    return scene;
}

Status save_scene(const Scene& scene, const std::filesystem::path& path) {
    const auto text = scene_to_text(scene);
    if (!text) {
        return text.error();
    }
    return write_file_atomic(path, text.value());
}

Result<Scene> load_scene(const std::filesystem::path& path) {
    const auto text = read_file(path, max_file_size);
    if (!text) {
        return text.error();
    }
    auto scene = scene_from_text(text.value());
    if (!scene) {
        Error error = scene.error();
        error.message = std::format("{}: {}", display_path(path), error.message);
        return error;
    }
    return scene;
}

} // namespace nf::scene
