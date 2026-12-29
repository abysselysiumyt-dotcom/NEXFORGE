// SPDX-License-Identifier: Apache-2.0
#include "../support/gltf_builder.hpp"
#include "nexforge/model/model.hpp"

#include <doctest/doctest.h>

#include <random>

using namespace nf;
using model::model_from_gltf;
using test::GltfBuilder;

namespace {

std::string error_of(std::string_view file) {
    const auto model = model_from_gltf(file);
    return model ? "no error" : model.error().message;
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("A GLB file gives its mesh, material, picture and place") {
    const auto read = model_from_gltf(test::square_glb());
    REQUIRE_MESSAGE(read.ok(), error_of(test::square_glb()));
    const model::Model& square = read.value();
    CHECK(square.warnings.empty());
    REQUIRE(square.parts.size() == 1);
    CHECK(transform_point(square.parts[0].transform, {}) == Vec3{0.0F, 1.0F, 0.0F});
    CHECK(square.bounds.min == Vec3{-1.0F, 0.0F, 0.0F});
    CHECK(square.bounds.max == Vec3{1.0F, 2.0F, 0.0F});

    REQUIRE(square.meshes.size() == 1);
    const geometry::MeshData& mesh = square.meshes[0];
    CHECK(mesh.indices.size() == 6);
    // There are no normals in the file, so each triangle gets its own.
    REQUIRE(mesh.vertices.size() == 6);
    for (const geometry::Vertex& vertex : mesh.vertices) {
        CHECK(vertex.normal == Vec3{0.0F, 0.0F, 1.0F});
    }
    CHECK(mesh.vertices[0].uv == Vec2{0.0F, 1.0F});

    const model::Material& paint = square.materials[square.parts[0].material];
    CHECK(paint.name == "Paint");
    CHECK(paint.metallic == 1.0F);
    CHECK(paint.roughness == 0.25F);
    REQUIRE(paint.colour_map.has_value());
    CHECK(*paint.colour_map == model::Texture{0, Wrap::Clamp, Wrap::Mirror, false});
    CHECK(square.images[0].at(1, 0) == std::array<std::uint8_t, 4>{0, 255, 0, 255});
}

TEST_CASE("Strips and fans become triangles that face the same way") {
    for (const auto& [mode, corners] :
         {std::pair{5, std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0}},
          std::pair{6, std::vector<float>{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0}}}) {
        GltfBuilder builder;
        builder.view_accessor(builder.add(corners), test::gl_float, 4, "VEC3",
                              R"(,"min":[0,0,0],"max":[1,1,0])");
        const auto read = model_from_gltf(builder.glb(std::format(
            R"("meshes":[{{"primitives":[{{"attributes":{{"POSITION":0}},"mode":{}}}]}}],)"
            R"("nodes":[{{"mesh":0}}])",
            mode)));
        REQUIRE(read.ok());
        REQUIRE(read.value().meshes[0].vertices.size() == 6);
        for (const geometry::Vertex& vertex : read.value().meshes[0].vertices) {
            CHECK(vertex.normal == Vec3{0.0F, 0.0F, 1.0F});
        }
    }
}

TEST_CASE("Models that cannot be read say why, and never open other files") {
    CHECK(contains(error_of(""), "incomplete"));
    CHECK(contains(error_of("This text is not a model at all."), "glTF 2.0"));
    const std::string square = test::square_glb();
    CHECK(contains(error_of(square.substr(0, square.size() / 2)), "incomplete"));

    const std::string start = R"({"asset":{"version":"2.0"},)";
    const std::string mesh = R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
                             R"("nodes":[{"mesh":0}],"accessors":[{"bufferView":0,)"
                             R"("componentType":5126,"count":3,"type":"VEC3"}],)"
                             R"("bufferViews":[{"buffer":0,"byteLength":36}],)";
    for (const char* other : {"model.bin", "/etc/passwd", "file:///etc/passwd", "http://x/y"}) {
        CHECK(contains(
            error_of(start + mesh + R"("buffers":[{"byteLength":36,"uri":")" + other + R"("}]})"),
            "other files"));
    }
    CHECK(contains(error_of(start + R"("extensionsRequired":["KHR_draco_mesh_compression"],)"
                                    R"("extensionsUsed":["KHR_draco_mesh_compression"]})"),
                   "KHR_draco_mesh_compression"));
    CHECK(contains(error_of(start + R"("nodes":[{}]})"), "nothing to show"));
    // Two nodes that contain each other.
    CHECK(error_of(start + R"("nodes":[{"children":[1]},{"children":[0]}],)"
                           R"("scenes":[{"nodes":[0]}]})") != "no error");
}

TEST_CASE("Damaged models are errors, not crashes") {
    const std::string original = test::square_glb();
    std::mt19937 random(7); // The same numbers in every run.
    int refused = 0;
    for (int round = 0; round < 3000; ++round) {
        std::string file = original;
        for (std::uint32_t i = 0; i <= random() % 4; ++i) {
            file[random() % file.size()] = static_cast<char>(random());
        }
        if (round % 8 == 0) {
            file.resize(random() % file.size());
        }
        refused += model_from_gltf(file).ok() ? 0 : 1;
    }
    CHECK(refused > 500);
}

TEST_CASE("Pictures are read back as they were written, and damaged ones refused") {
    const Image image{
        3, 2, {1, 2, 3, 255, 4, 5, 6, 128, 7, 8, 9, 0, 9, 8, 7, 255, 6, 5, 4, 255, 3, 2, 1, 255}};
    auto file = encode_png(image).value();
    const auto read = decode_image(file);
    REQUIRE(read.ok());
    CHECK(read.value().width == 3);
    CHECK(read.value().height == 2);
    CHECK(read.value().pixels == image.pixels);

    CHECK_FALSE(decode_image({}).ok());
    CHECK_FALSE(decode_image(std::span(file).first(40)).ok());
    file[16] = 0x7F; // A width of two billion.
    CHECK_FALSE(decode_image(file).ok());
}
