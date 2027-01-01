// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/material_cache.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/image.hpp"
#include "nexforge/core/log.hpp"
#include "nexforge/material/material_file.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <system_error>

namespace nf {
namespace {

constexpr std::uintmax_t max_picture_size = 256ULL * 1024 * 1024;

/// What Ray has to know besides the code.
ray::ShaderOptions options_of(const material::Program& program) {
    ray::ShaderOptions options;
    using material::Blend;
    options.blend = program.behind                              ? ray::Blend::Opaque
                    : program.settings.blend == Blend::Modulate ? ray::Blend::Multiply
                    : program.settings.transparent()            ? ray::Blend::Layer
                                                                : ray::Blend::Opaque;
    options.holes = program.holes;
    options.offset = program.offset;
    options.behind = program.behind;
    options.depth_test = program.settings.depth_test || !program.settings.transparent();
    options.wireframe = program.settings.wireframe;
    return options;
}

/// Materials with the same key can share a shader. The code says the rest.
std::string key_of(const material::Program& program) {
    const ray::ShaderOptions options = options_of(program);
    return std::format("{}{}{}\n", static_cast<int>(options.blend), options.depth_test ? "" : "d",
                       options.wireframe ? "w" : "") +
           program.code;
}

} // namespace

MaterialCache::File MaterialCache::file_of(AssetId id) const {
    File file;
    file.path = finder_ ? finder_(id) : std::nullopt;
    if (file.path) {
        std::error_code error;
        file.time = std::filesystem::last_write_time(*file.path, error);
        if (error) {
            file.time = {};
        }
    }
    return file;
}

MaterialCache::PictureKey MaterialCache::key_for(const material::Program::Picture& picture) {
    return {picture.id, picture.use == material::PictureUse::Colour, picture.wrap};
}

void MaterialCache::set_finder(Finder finder) {
    for (auto& [id, entry] : entries_) {
        release(entry);
    }
    entries_.clear();
    sweep();
    finder_ = std::move(finder);
}

const MaterialCache::Material* MaterialCache::get(AssetId id) {
    auto found = entries_.find(id);
    if (found == entries_.end()) {
        found = entries_.try_emplace(id).first;
        load(id, found->second);
    }
    return found->second.code.empty() ? nullptr : &found->second.material;
}

std::string MaterialCache::problem(AssetId id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? "" : found->second.problem;
}

void MaterialCache::load(AssetId id, Entry& entry) {
    entry.file = file_of(id);
    entry.problem.clear();
    if (!entry.file.path) {
        entry.problem =
            "The file of a material is not in the project any more. Its ID is " + id.to_string();
    } else if (auto graph = material::load_material(*entry.file.path); !graph) {
        entry.problem = graph.error().message;
    } else {
        entry.graph = std::move(graph).value();
        apply(entry);
        if (entry.problem.empty()) {
            return;
        }
    }
    log::error("materials", "{}", entry.problem);
    entry.graph.reset();
    release(entry);
    sweep();
}

void MaterialCache::edit(AssetId id, const material::Graph& graph) {
    Entry& entry = entries_[id];
    entry.edited = true;
    entry.whole = true;
    entry.problem.clear();
    entry.graph = graph;
    apply(entry);
    if (!entry.problem.empty()) {
        log::error("materials", "{}", entry.problem);
    }
}

void MaterialCache::settle(AssetId id) {
    if (const auto found = entries_.find(id); found != entries_.end()) {
        found->second.edited = false;
        found->second.file = file_of(id);
    }
}

std::set<MaterialCache::PictureKey> MaterialCache::pictures_of(const Entry& entry) {
    std::set<PictureKey> keys;
    for (const material::Program::Picture& picture : entry.pictures) {
        keys.insert(key_for(picture));
    }
    for (std::size_t i = 0; entry.whole && entry.graph && i < entry.graph->nodes().size(); ++i) {
        if (const material::Node& node = entry.graph->nodes()[i]; node.picture) {
            keys.insert(key_for({*node.picture, node.use, node.wrap}));
        }
    }
    return keys;
}

void MaterialCache::apply(Entry& entry) {
    for (const PictureKey& key : pictures_of(entry)) {
        (void)picture_for(key);
    }
    const material::Program program = material::make_program(*entry.graph);
    entry.material.holes = program.holes;
    entry.material.moves = program.moves;
    entry.material.double_sided = program.settings.double_sided;
    entry.material.mask_clip = program.settings.mask_clip;
    entry.material.casts_shadow = program.settings.casts_shadow;
    entry.material.problems = program.problems;
    const auto add_picture_problems = [&] {
        for (const material::Program::Picture& picture : program.pictures) {
            const std::string& problem = pictures_.at(key_for(picture)).problem;
            for (const material::Node& node : entry.graph->nodes()) {
                if (!problem.empty() && node.picture == picture.id && node.use == picture.use &&
                    node.wrap == picture.wrap) {
                    entry.material.problems.push_back({node.id, problem});
                }
            }
        }
    };
    const std::string key = key_of(program);
    if (key == entry.code && program.pictures == entry.pictures) {
        add_picture_problems();
        if (const Status given = renderer_.set_values(entry.material.handle, program.values);
            !given) {
            entry.problem = given.error().message;
        }
        sweep();
        return;
    }

    auto shader = shaders_.find(key);
    if (shader == shaders_.end()) {
        shader = shaders_.try_emplace(key).first;
        const auto made = renderer_.create_shader(program.code, options_of(program));
        if (made) {
            shader->second.handle = made.value();
        } else {
            shader->second.problem = made.error().message;
        }
    }
    if (!shader->second.problem.empty()) {
        entry.problem = shader->second.problem;
        return; // What it looked like before is better than nothing.
    }
    std::vector<ray::TextureHandle> textures;
    for (const material::Program::Picture& picture : program.pictures) {
        textures.push_back(picture_for(key_for(picture)).texture);
    }
    add_picture_problems();
    const auto made = renderer_.create_material({shader->second.handle, textures, program.values});
    if (!made) {
        entry.problem = made.error().message;
        return;
    }
    release(entry);
    entry.material.handle = made.value();
    entry.code = key;
    entry.pictures = program.pictures;
    sweep();
}

void MaterialCache::release(Entry& entry) {
    if (!entry.code.empty()) {
        (void)renderer_.destroy_material(entry.material.handle);
    }
    entry.code.clear();
    entry.pictures.clear();
}

const MaterialCache::Picture& MaterialCache::picture_for(PictureKey key) {
    const auto [found, is_new] = pictures_.try_emplace(key);
    Picture& picture = found->second;
    if (!is_new) {
        return picture;
    }
    picture.file = file_of(key.id);
    const auto load = [&]() -> Result<ray::TextureHandle> {
        if (!picture.file.path) {
            return make_error(ErrorCode::NotFound, "This picture is not in the project any more");
        }
        const auto file = read_file(*picture.file.path, max_picture_size);
        if (!file) {
            return file.error();
        }
        const auto image = decode_image(
            {reinterpret_cast<const std::uint8_t*>(file.value().data()), file.value().size()});
        if (!image) {
            return image.error();
        }
        return renderer_.create_texture(
            image.value(),
            {.srgb = key.colour, .mipmaps = true, .wrap_u = key.wrap, .wrap_v = key.wrap});
    };
    if (const auto texture = load()) {
        picture.texture = texture.value();
    } else {
        picture.problem = (picture.file.path ? display_path(picture.file.path->filename()) + ": "
                                             : std::string()) +
                          texture.error().message;
        log::error("materials", "{}", picture.problem);
        // Grey is a harmless colour, and nearly flat as a normal map.
        if (const auto grey =
                renderer_.create_texture({1, 1, {128, 128, 255, 255}}, {.srgb = false})) {
            picture.texture = grey.value();
        }
    }
    return picture;
}

std::optional<ray::TextureHandle> MaterialCache::picture(const material::Node& node) {
    if (!node.picture) {
        return std::nullopt;
    }
    const auto found = pictures_.find(key_for({*node.picture, node.use, node.wrap}));
    return found != pictures_.end() && found->second.problem.empty()
               ? std::optional(found->second.texture)
               : std::nullopt;
}

void MaterialCache::sweep() {
    std::set<PictureKey> needed;
    std::set<std::string_view> codes;
    for (const auto& [id, entry] : entries_) {
        codes.insert(entry.code);
        needed.merge(pictures_of(entry));
    }
    std::erase_if(shaders_, [&](const auto& item) {
        if (codes.contains(item.first)) {
            return false;
        }
        if (item.second.problem.empty()) {
            (void)renderer_.destroy_shader(item.second.handle);
        }
        return true;
    });
    std::erase_if(pictures_, [&](const auto& item) {
        if (needed.contains(item.first)) {
            return false;
        }
        (void)renderer_.destroy_texture(item.second.texture);
        return true;
    });
}

void MaterialCache::refresh() {
    std::set<PictureKey> changed;
    for (const auto& [key, picture] : pictures_) {
        if (file_of(key.id) != picture.file) {
            changed.insert(key);
        }
    }
    std::vector<Entry*> again;
    for (auto& [id, entry] : entries_) {
        if (!entry.edited && file_of(id) != entry.file) {
            load(id, entry);
        }
        if (entry.graph && std::ranges::any_of(pictures_of(entry), [&](const PictureKey& key) {
                return changed.contains(key);
            })) {
            release(entry);
            again.push_back(&entry);
        }
    }
    if (changed.empty()) {
        return;
    }
    for (const PictureKey& key : changed) { // Nobody uses them any more.
        if (const auto old = pictures_.find(key); old != pictures_.end()) {
            (void)renderer_.destroy_texture(old->second.texture);
            pictures_.erase(old);
        }
    }
    for (Entry* entry : again) {
        entry->problem.clear();
        apply(*entry);
    }
}

} // namespace nf
