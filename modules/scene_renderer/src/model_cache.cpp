// SPDX-License-Identifier: Apache-2.0
#include "nexforge/scene_renderer/model_cache.hpp"

#include "nexforge/core/log.hpp"

#include <algorithm>
#include <system_error>
#include <tuple>
#include <utility>

namespace nf {
namespace {

std::filesystem::file_time_type time_of(const std::optional<std::filesystem::path>& path) {
    std::error_code error;
    return path ? std::filesystem::last_write_time(*path, error)
                : std::filesystem::file_time_type{};
}

} // namespace

void ModelCache::set_finder(Finder finder) {
    clear();
    finder_ = std::move(finder);
}

void ModelCache::clear() {
    for (const auto& [id, entry] : entries_) {
        release(entry);
    }
    entries_.clear();
}

const ModelCache::Model* ModelCache::get(AssetId id) {
    auto found = entries_.find(id);
    if (found == entries_.end()) {
        found = entries_.emplace(id, load(id)).first;
        if (!found->second.problem.empty()) {
            log::error("models", "{}", found->second.problem);
        }
    }
    return found->second.model.get();
}

std::string ModelCache::problem(AssetId id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? "" : found->second.problem;
}

void ModelCache::refresh() {
    std::erase_if(entries_, [this](const auto& item) {
        const auto& [id, entry] = item;
        const auto path = finder_ ? finder_(id) : std::nullopt;
        if (path == entry.path && time_of(path) == entry.time) {
            return false;
        }
        release(entry);
        return true;
    });
}

ModelCache::Entry ModelCache::load(AssetId id) const {
    Entry entry;
    entry.path = finder_ ? finder_(id) : std::nullopt;
    entry.time = time_of(entry.path);
    if (!entry.path) {
        entry.problem =
            "The file of a model is not in the project any more. Its ID is " + id.to_string();
        return entry;
    }
    auto loaded = model::load_model(*entry.path);
    if (!loaded) {
        entry.problem = loaded.error().message;
        return entry;
    }
    entry.model = std::make_unique<Model>();
    entry.model->data = std::move(loaded).value();
    if (const auto uploaded = upload(*entry.model); !uploaded) {
        release(entry);
        entry.model.reset();
        entry.problem = uploaded.error().message;
        return entry;
    }
    entry.model->data.images = {};
    for (const std::string& warning : entry.model->data.warnings) {
        log::warning("models", "{}: {}", display_path(entry.path->filename()), warning);
    }
    return entry;
}

Status ModelCache::upload(Model& target) const {
    const model::Model& data = target.data;
    for (const geometry::MeshData& mesh : data.meshes) {
        const auto handle = renderer_.create_mesh(mesh);
        if (!handle) {
            return handle.error();
        }
        target.meshes.push_back(handle.value());
    }

    // The same picture is often used by several materials.
    using Use = std::tuple<std::size_t, bool, Wrap, Wrap, bool>;
    std::vector<std::pair<Use, ray::TextureHandle>> known;
    const auto texture = [&](const std::optional<model::Texture>& source, bool srgb,
                             ray::TextureHandle& out) -> Status {
        if (!source) {
            return {};
        }
        const Use use{source->image, srgb, source->wrap_u, source->wrap_v, source->smooth};
        const auto found =
            std::ranges::find_if(known, [&](const auto& entry) { return entry.first == use; });
        if (found != known.end()) {
            out = found->second;
            return {};
        }
        const auto handle =
            renderer_.create_texture(data.images[source->image], {.srgb = srgb,
                                                                  .mipmaps = true,
                                                                  .smooth = source->smooth,
                                                                  .wrap_u = source->wrap_u,
                                                                  .wrap_v = source->wrap_v});
        if (!handle) {
            return handle.error();
        }
        target.textures.push_back(handle.value());
        known.emplace_back(use, handle.value());
        out = handle.value();
        return {};
    };
    for (const model::Material& material : data.materials) {
        ray::MaterialTextures textures;
        NF_RETURN_IF_ERROR(texture(material.colour_map, true, textures.colour));
        NF_RETURN_IF_ERROR(
            texture(material.metallic_roughness_map, false, textures.metallic_roughness));
        NF_RETURN_IF_ERROR(texture(material.normal_map, false, textures.normal));
        NF_RETURN_IF_ERROR(texture(material.occlusion_map, false, textures.occlusion));
        NF_RETURN_IF_ERROR(texture(material.emission_map, true, textures.emission));
        const auto handle = renderer_.create_material(textures);
        if (!handle) {
            return handle.error();
        }
        target.materials.push_back(handle.value());
    }
    return {};
}

void ModelCache::release(const Entry& entry) const {
    if (!entry.model) {
        return;
    }
    for (const ray::MaterialHandle material : entry.model->materials) {
        (void)renderer_.destroy_material(material);
    }
    for (const ray::TextureHandle texture : entry.model->textures) {
        (void)renderer_.destroy_texture(texture);
    }
    for (const ray::MeshHandle mesh : entry.model->meshes) {
        (void)renderer_.destroy_mesh(mesh);
    }
}

} // namespace nf
