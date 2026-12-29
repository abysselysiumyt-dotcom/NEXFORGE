// SPDX-License-Identifier: Apache-2.0
#include "nexforge/model/model.hpp"

#include "nexforge/core/file.hpp"
#include "nexforge/core/log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace nf::model {
namespace {

// A small file can ask for a lot of memory, for example by using the same data many times.
constexpr std::uintmax_t max_file_size = 1024ULL * 1024 * 1024;
constexpr std::size_t max_vertices = 20'000'000;
constexpr std::size_t max_pixels = 256'000'000;
constexpr std::size_t max_parts = 100'000;

struct Freed {
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};
using Data = std::unique_ptr<cgltf_data, Freed>;

Error problem(std::string_view what) {
    return make_error(ErrorCode::InvalidArgument, "The model cannot be read: {}", what);
}

cgltf_result refuse_other_files(const cgltf_memory_options* /*memory*/,
                                const cgltf_file_options* /*file*/, const char* /*path*/,
                                cgltf_size* /*size*/, void** /*data*/) {
    return cgltf_result_file_not_found;
}

/// Extensions that a file may insist on.
constexpr std::array<std::string_view, 3> known_extensions{
    "KHR_materials_emissive_strength", "KHR_materials_unlit", "KHR_mesh_quantization"};

class Reader {
  public:
    explicit Reader(const cgltf_data& data) : data_(data) {}

    [[nodiscard]] Result<Model> read();

  private:
    [[nodiscard]] Status read_image(const cgltf_image& image, std::size_t index);
    [[nodiscard]] Result<std::optional<Texture>> read_texture(const cgltf_texture_view& view);
    [[nodiscard]] Result<Material> read_material(const cgltf_material& source);
    [[nodiscard]] Result<geometry::MeshData> read_mesh(const cgltf_primitive& source);
    [[nodiscard]] Status add_node(const cgltf_node& node, const Mat4& transform);
    [[nodiscard]] Status read_nodes();
    void measure();
    void warn(std::string text) {
        if (std::ranges::find(model_.warnings, text) == model_.warnings.end()) {
            model_.warnings.push_back(std::move(text));
        }
    }

    const cgltf_data& data_;
    Model model_;
    /// Where things of the file ended up in the model.
    std::unordered_map<const cgltf_primitive*, std::size_t> meshes_;
    std::unordered_map<const cgltf_material*, std::size_t> materials_;
    std::unordered_map<const cgltf_image*, std::size_t> images_;
    std::size_t vertices_ = 0;
    std::size_t pixels_ = 0;
};

Status Reader::read_image(const cgltf_image& source, std::size_t index) {
    const auto failed = [index](std::string_view what) {
        return problem(std::format("picture {}: {}", index + 1, what));
    };
    std::optional<Result<Image>> image;
    if (source.buffer_view != nullptr) {
        const std::uint8_t* bytes = cgltf_buffer_view_data(source.buffer_view);
        if (bytes == nullptr) {
            return failed("its data is missing");
        }
        image = decode_image({bytes, source.buffer_view->size});
    } else if (source.uri != nullptr && std::string_view(source.uri).starts_with("data:")) {
        const std::string_view uri = source.uri;
        const auto comma = uri.find(";base64,");
        if (comma == std::string_view::npos) {
            return failed("its data is damaged");
        }
        std::string_view text = uri.substr(comma + 8);
        while (text.ends_with('=')) {
            text.remove_suffix(1);
        }
        const std::size_t size = text.size() * 3 / 4;
        const cgltf_options options{};
        void* bytes = nullptr;
        if (size == 0 ||
            cgltf_load_buffer_base64(&options, size, text.data(), &bytes) != cgltf_result_success) {
            return failed("its data is damaged");
        }
        image = decode_image({static_cast<const std::uint8_t*>(bytes), size});
        std::free(bytes);
    }
    if (!image) {
        return failed("it is in another file. Export the model as GLB instead");
    }
    if (!image->ok()) {
        return failed(image->error().message);
    }
    pixels_ += std::size_t{image->value().width} * image->value().height;
    if (pixels_ > max_pixels) {
        return problem("its pictures are too large");
    }
    images_.emplace(&source, model_.images.size());
    model_.images.push_back(std::move(*image).value());
    return {};
}

/// The loader stores these numbers unchecked, so they may not be valid values of the enum.
template <typename T>
std::int32_t raw_number(const T& value) {
    static_assert(sizeof(T) == sizeof(std::int32_t));
    std::int32_t number = 0;
    std::memcpy(&number, &value, sizeof(number));
    return number;
}

Wrap wrap_of(std::int32_t gl_name) {
    switch (gl_name) {
    case 33071:
        return Wrap::Clamp;
    case 33648:
        return Wrap::Mirror;
    default:
        return Wrap::Repeat;
    }
}

Result<std::optional<Texture>> Reader::read_texture(const cgltf_texture_view& view) {
    if (view.texture == nullptr) {
        return std::optional<Texture>();
    }
    if (view.texture->image == nullptr) {
        warn("It has pictures in a format that is not supported. Only PNG and JPEG are.");
        return std::optional<Texture>();
    }
    if (view.texcoord != 0) {
        warn("It places some pictures with a second set of coordinates. The first is used.");
    }
    if (view.has_transform) {
        warn("It moves or scales pictures on the surface (KHR_texture_transform), which is not "
             "supported.");
    }
    const cgltf_image& image = *view.texture->image;
    if (!images_.contains(&image)) {
        NF_RETURN_IF_ERROR(read_image(image, cgltf_image_index(&data_, &image)));
    }
    Texture texture;
    texture.image = images_.at(&image);
    if (const cgltf_sampler* sampler = view.texture->sampler) {
        texture.wrap_u = wrap_of(raw_number(sampler->wrap_s));
        texture.wrap_v = wrap_of(raw_number(sampler->wrap_t));
        constexpr int gl_nearest = 9728;
        texture.smooth = raw_number(sampler->mag_filter) != gl_nearest;
    }
    return std::optional(texture);
}

/// Damaged files can have any number here.
float limited(float number, float low, float high) {
    return std::isfinite(number) ? std::clamp(number, low, high) : low;
}

Result<Material> Reader::read_material(const cgltf_material& source) {
    Material material;
    material.name = source.name != nullptr ? source.name : "";
    const auto set = [this](std::optional<Texture>& target, const cgltf_texture_view& view) {
        auto texture = read_texture(view);
        if (texture) {
            target = texture.value();
        }
        return texture ? Status() : Status(texture.error());
    };
    constexpr float large = 1.0e6F;
    float alpha = 1.0F;
    if (source.has_pbr_metallic_roughness) {
        const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
        const auto& factor = pbr.base_color_factor;
        material.colour = {limited(factor[0], 0.0F, large), limited(factor[1], 0.0F, large),
                           limited(factor[2], 0.0F, large)};
        alpha = limited(factor[3], 0.0F, 1.0F);
        material.metallic = limited(pbr.metallic_factor, 0.0F, 1.0F);
        material.roughness = limited(pbr.roughness_factor, 0.0F, 1.0F);
        NF_RETURN_IF_ERROR(set(material.colour_map, pbr.base_color_texture));
        NF_RETURN_IF_ERROR(set(material.metallic_roughness_map, pbr.metallic_roughness_texture));
    } else if (source.has_pbr_specular_glossiness) {
        warn("It uses an old kind of material (specular-glossiness), which is not supported.");
    }
    NF_RETURN_IF_ERROR(set(material.normal_map, source.normal_texture));
    NF_RETURN_IF_ERROR(set(material.occlusion_map, source.occlusion_texture));
    NF_RETURN_IF_ERROR(set(material.emission_map, source.emissive_texture));
    material.normal_strength = limited(source.normal_texture.scale, -large, large);
    material.occlusion_strength = limited(source.occlusion_texture.scale, 0.0F, 1.0F);
    const float strength = source.has_emissive_strength
                               ? limited(source.emissive_strength.emissive_strength, 0.0F, large)
                               : 1.0F;
    material.emission = Vec3{limited(source.emissive_factor[0], 0.0F, large),
                             limited(source.emissive_factor[1], 0.0F, large),
                             limited(source.emissive_factor[2], 0.0F, large)} *
                        strength;
    if (source.alpha_mode == cgltf_alpha_mode_mask) {
        // The shader compares only the picture, so the factor goes to the other side.
        material.alpha_cutoff = alpha > 0.0F ? std::min(source.alpha_cutoff / alpha, large) : large;
    } else if (source.alpha_mode == cgltf_alpha_mode_blend) {
        warn("It has transparent parts. They are shown solid, or cut out by their picture.");
        material.alpha_cutoff = 0.5F;
    }
    material.double_sided = source.double_sided != 0;
    material.lit = source.unlit == 0;
    return material;
}

/// Reads all numbers of an attribute, `width` for each vertex.
Result<std::vector<float>> read_floats(const cgltf_accessor& accessor, std::size_t width) {
    std::vector<float> numbers(accessor.count * width);
    if (cgltf_num_components(accessor.type) != width ||
        cgltf_accessor_unpack_floats(&accessor, numbers.data(), numbers.size()) != numbers.size()) {
        return problem("a mesh has data of the wrong kind");
    }
    return numbers;
}

/// Turns strips and fans into separate triangles.
Result<std::vector<std::uint32_t>> to_triangles(const std::vector<std::uint32_t>& order,
                                                cgltf_primitive_type type) {
    if (type == cgltf_primitive_type_triangles) {
        // Some exporters leave an incomplete triangle at the end.
        return std::vector<std::uint32_t>(
            order.begin(), order.end() - static_cast<std::ptrdiff_t>(order.size() % 3));
    }
    std::vector<std::uint32_t> triangles;
    for (std::size_t i = 2; i < order.size(); ++i) {
        if (type == cgltf_primitive_type_triangle_fan) {
            triangles.insert(triangles.end(), {order[0], order[i - 1], order[i]});
        } else {
            // Every second triangle of a strip is the other way round.
            triangles.insert(triangles.end(),
                             {order[i - 2], order[i - 1 + i % 2], order[i - i % 2]});
        }
    }
    return triangles;
}

/// Gives each triangle its own corners and the direction it faces, as glTF asks for when
/// there are no normals.
void make_flat(geometry::MeshData& mesh) {
    std::vector<geometry::Vertex> vertices;
    vertices.reserve(mesh.indices.size());
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const std::array corners{mesh.vertices[mesh.indices[i]], mesh.vertices[mesh.indices[i + 1]],
                                 mesh.vertices[mesh.indices[i + 2]]};
        const Vec3 normal = cross(corners[1].position - corners[0].position,
                                  corners[2].position - corners[0].position);
        for (geometry::Vertex corner : corners) {
            corner.normal = normal; // Its length is corrected later.
            vertices.push_back(corner);
        }
    }
    mesh.vertices = std::move(vertices);
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        mesh.indices[i] = static_cast<std::uint32_t>(i);
    }
}

Result<geometry::MeshData> Reader::read_mesh(const cgltf_primitive& source) {
    const cgltf_accessor* positions = nullptr;
    const cgltf_accessor* normals = nullptr;
    const cgltf_accessor* colours = nullptr;
    const cgltf_accessor* uvs = nullptr;
    for (const cgltf_attribute& attribute : std::span(source.attributes, source.attributes_count)) {
        if (attribute.type == cgltf_attribute_type_position) {
            positions = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_normal) {
            normals = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_color && attribute.index == 0) {
            colours = attribute.data;
        } else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0) {
            uvs = attribute.data;
        }
    }
    if (positions == nullptr || positions->count == 0) {
        return problem("a mesh has no positions");
    }
    const std::size_t count = positions->count;
    const std::size_t index_count = source.indices != nullptr ? source.indices->count : count;
    vertices_ = std::max(vertices_, vertices_ + count); // Stays large if it overflows.
    if (count > max_vertices || vertices_ > max_vertices || index_count > 3 * max_vertices) {
        return problem("it is too detailed");
    }
    for (const cgltf_accessor* other : {normals, colours, uvs}) {
        if (other != nullptr && other->count != count) {
            return problem("a mesh has data for a different number of points");
        }
    }

    geometry::MeshData mesh;
    mesh.vertices.resize(count);
    const auto position = read_floats(*positions, 3);
    if (!position) {
        return position.error();
    }
    for (std::size_t i = 0; i < count; ++i) {
        const float* p = &position.value()[i * 3];
        mesh.vertices[i].position = {p[0], p[1], p[2]};
    }
    if (normals != nullptr) {
        const auto normal = read_floats(*normals, 3);
        if (!normal) {
            return normal.error();
        }
        for (std::size_t i = 0; i < count; ++i) {
            const float* n = &normal.value()[i * 3];
            mesh.vertices[i].normal = {n[0], n[1], n[2]};
        }
    }
    if (colours != nullptr) {
        const std::size_t width = colours->type == cgltf_type_vec4 ? 4 : 3;
        const auto colour = read_floats(*colours, width);
        if (!colour) {
            return colour.error();
        }
        for (std::size_t i = 0; i < count; ++i) {
            const float* c = &colour.value()[i * width];
            mesh.vertices[i].colour = {c[0], c[1], c[2]};
        }
    }
    if (uvs != nullptr) {
        const auto uv = read_floats(*uvs, 2);
        if (!uv) {
            return uv.error();
        }
        for (std::size_t i = 0; i < count; ++i) {
            mesh.vertices[i].uv = {uv.value()[i * 2], uv.value()[i * 2 + 1]};
        }
    }

    std::vector<std::uint32_t> order(index_count);
    for (std::size_t i = 0; i < index_count; ++i) {
        order[i] = static_cast<std::uint32_t>(
            source.indices != nullptr ? cgltf_accessor_read_index(source.indices, i) : i);
    }
    auto triangles = to_triangles(order, source.type);
    if (!triangles) {
        return triangles.error();
    }
    mesh.indices = std::move(triangles).value();
    if (const Status valid = geometry::validate(mesh); !valid) {
        return problem(valid.error().message);
    }
    if (normals == nullptr) {
        make_flat(mesh);
    }
    for (geometry::Vertex& vertex : mesh.vertices) {
        // Scaled first, so that very large and very small ones do not overflow.
        const Vec3 n = vertex.normal;
        const float largest = std::max({std::abs(n.x), std::abs(n.y), std::abs(n.z)});
        vertex.normal = largest > 0.0F && std::isfinite(1.0F / largest)
                            ? normalise(n * (1.0F / largest))
                            : Vec3{0.0F, 1.0F, 0.0F};
    }
    return mesh;
}

Status Reader::add_node(const cgltf_node& node, const Mat4& transform) {
    if (node.mesh == nullptr) {
        return {};
    }
    for (const float element : transform.elements) {
        if (!std::isfinite(element)) {
            return problem("a part has no valid place");
        }
    }
    if (node.skin != nullptr) {
        warn("It is made to be moved by a skeleton. It is shown in the pose in which it was made.");
    }
    if (node.has_mesh_gpu_instancing) {
        warn("It repeats parts with EXT_mesh_gpu_instancing, which is not supported.");
    }
    for (const cgltf_primitive& primitive :
         std::span(node.mesh->primitives, node.mesh->primitives_count)) {
        if (primitive.type != cgltf_primitive_type_triangles &&
            primitive.type != cgltf_primitive_type_triangle_strip &&
            primitive.type != cgltf_primitive_type_triangle_fan) {
            warn("It has points or lines, which are not shown.");
            continue;
        }
        if (primitive.targets_count > 0) {
            warn("It can change its shape (morph targets), which is not supported.");
        }
        if (!meshes_.contains(&primitive)) {
            auto mesh = read_mesh(primitive);
            if (!mesh) {
                return mesh.error();
            }
            meshes_.emplace(&primitive, model_.meshes.size());
            model_.meshes.push_back(std::move(mesh).value());
        }
        if (!materials_.contains(primitive.material)) {
            // None means glTF's default, which is what Material starts with.
            auto material = primitive.material != nullptr ? read_material(*primitive.material)
                                                          : Result<Material>(Material{});
            if (!material) {
                return material.error();
            }
            materials_.emplace(primitive.material, model_.materials.size());
            model_.materials.push_back(std::move(material).value());
        }
        model_.parts.push_back(
            {meshes_.at(&primitive), materials_.at(primitive.material), transform});
        if (model_.parts.size() > max_parts) {
            return problem("it has too many parts");
        }
    }
    return {};
}

Status Reader::read_nodes() {
    std::vector<std::pair<const cgltf_node*, Mat4>> pending;
    const cgltf_scene* scene = data_.scene;
    if (scene == nullptr && data_.scenes_count > 0) {
        scene = data_.scenes;
    }
    if (scene != nullptr) {
        for (std::size_t i = scene->nodes_count; i-- > 0;) {
            pending.emplace_back(scene->nodes[i], Mat4{});
        }
    } else {
        for (std::size_t i = data_.nodes_count; i-- > 0;) {
            if (data_.nodes[i].parent == nullptr) {
                pending.emplace_back(&data_.nodes[i], Mat4{});
            }
        }
    }
    // A sound file has every node at one place only.
    std::size_t visits = 0;
    while (!pending.empty()) {
        if (++visits > data_.nodes_count) {
            return problem("its parts contain each other");
        }
        const auto [node, parent] = pending.back();
        pending.pop_back();
        Mat4 local;
        cgltf_node_transform_local(node, local.elements.data());
        const Mat4 transform = parent * local;
        NF_RETURN_IF_ERROR(add_node(*node, transform));
        for (std::size_t i = node->children_count; i-- > 0;) {
            pending.emplace_back(node->children[i], transform);
        }
    }
    return {};
}

void Reader::measure() {
    constexpr float infinity = std::numeric_limits<float>::infinity();
    Bounds& bounds = model_.bounds;
    bounds = {{infinity, infinity, infinity}, {-infinity, -infinity, -infinity}};
    for (const Part& part : model_.parts) {
        for (const geometry::Vertex& vertex : model_.meshes[part.mesh].vertices) {
            const Vec3 p = transform_point(part.transform, vertex.position);
            bounds.min = {std::min(bounds.min.x, p.x), std::min(bounds.min.y, p.y),
                          std::min(bounds.min.z, p.z)};
            bounds.max = {std::max(bounds.max.x, p.x), std::max(bounds.max.y, p.y),
                          std::max(bounds.max.z, p.z)};
        }
    }
}

Result<Model> Reader::read() {
    if (data_.animations_count > 0) {
        warn("It has animations, which are not supported yet.");
    }
    NF_RETURN_IF_ERROR(read_nodes());
    if (model_.parts.empty()) {
        return problem("it has nothing to show");
    }
    measure();
    if (!is_finite(model_.bounds.min) || !is_finite(model_.bounds.max)) {
        return problem("it is too large");
    }
    return std::move(model_);
}

/// glTF demands that numbers begin at a multiple of their size, and the loader relies on it.
bool aligned(const cgltf_data& data) {
    const auto at = [](const cgltf_buffer_view* view, std::size_t offset,
                       cgltf_component_type type) {
        const std::uint8_t* start = view != nullptr ? cgltf_buffer_view_data(view) : nullptr;
        const std::size_t size = cgltf_component_size(type);
        return start == nullptr || size == 0 ||
               (reinterpret_cast<std::uintptr_t>(start) + offset) % size == 0;
    };
    return std::ranges::all_of(
        std::span(data.accessors, data.accessors_count), [&](const cgltf_accessor& accessor) {
            const std::size_t size = cgltf_component_size(accessor.component_type);
            const cgltf_accessor_sparse& sparse = accessor.sparse;
            return at(accessor.buffer_view, accessor.offset, accessor.component_type) &&
                   (size == 0 || accessor.stride % size == 0) &&
                   (!accessor.is_sparse ||
                    (at(sparse.indices_buffer_view, sparse.indices_byte_offset,
                        sparse.indices_component_type) &&
                     at(sparse.values_buffer_view, sparse.values_byte_offset,
                        accessor.component_type)));
        });
}

std::string_view reason(cgltf_result result) {
    switch (result) {
    case cgltf_result_data_too_short:
        return "the file is incomplete";
    case cgltf_result_unknown_format:
    case cgltf_result_invalid_json:
        return "this is not a glTF 2.0 file, or it is damaged";
    case cgltf_result_legacy_gltf:
        return "it uses glTF 1.0. Export it again as glTF 2.0";
    case cgltf_result_out_of_memory:
        return "there is not enough memory";
    case cgltf_result_file_not_found:
        return "parts of it are in other files. Export it as GLB, which has everything inside";
    default:
        return "the file is damaged";
    }
}

} // namespace

Result<Model> model_from_gltf(std::string_view file) {
    cgltf_options options{};
    options.file.read = refuse_other_files;
    cgltf_data* parsed = nullptr;
    cgltf_result result = cgltf_parse(&options, file.data(), file.size(), &parsed);
    if (result != cgltf_result_success) {
        return problem(reason(result));
    }
    const Data data(parsed);
    for (const char* name : std::span(data->extensions_required, data->extensions_required_count)) {
        if (std::ranges::find(known_extensions, std::string_view(name)) == known_extensions.end()) {
            return problem(std::format("it needs {}, which is not supported. Export it without, "
                                       "for example without compression",
                                       name));
        }
    }
    result = cgltf_load_buffers(&options, data.get(), "");
    if (result == cgltf_result_unknown_format) { // An address such as "https://".
        result = cgltf_result_file_not_found;
    }
    if (result == cgltf_result_success) {
        // The first check makes the second one safe.
        result = aligned(*data) ? cgltf_validate(data.get()) : cgltf_result_invalid_gltf;
    }
    if (result != cgltf_result_success) {
        return problem(reason(result));
    }
    return Reader(*data).read();
}

Result<Model> load_model(const std::filesystem::path& path) {
    const auto file = read_file(path, max_file_size);
    if (!file) {
        return file.error();
    }
    auto model = model_from_gltf(file.value());
    if (!model) {
        Error error = model.error();
        error.message = std::format("{}: {}", display_path(path), error.message);
        return error;
    }
    return model;
}

} // namespace nf::model
